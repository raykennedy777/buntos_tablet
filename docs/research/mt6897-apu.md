# MT6897: what the APU needs to run models

Source study of 2026-12-26 on the tablet. Nothing was loaded or tested. Each claim is a **fact** (seen in a source, a file or an earlier log) or an
**inference**. The APU is the AI processor. Its parts: 2 MDLA 5.0 cores (they calculate the networks), 1 MVPU (a vector processor) and a small RISC-V
processor that runs the APU firmware and gives work to the other two.

Sources: `L` = `~/buntos-build/ref/lmod/drivers` (public Lenovo kernel modules for MT8792, the tablet name of MT6897). `A` = `~/buntos-build/android/vendor`
(stock system). `K` = our kernel 7.2.12. `D` = `~/buntos-build/img/vb/stock.dts`.

## Result

- **It looks possible, and the start is done:** `apuboot` already powers the APU, sets up its IOMMU, starts the signed firmware and answers its first messages (fact).
- **Missing: a kernel driver behind `/dev/apusys`, and a chroot for the stock libraries.** No open replacement for those libraries was found.
- **Greatest risk: the restart of the APU after it has gone off.** `apuboot` never does this, and a second start by it reset the tablet (fact).
- **Gain:** only programs that use the Neuron API get faster. No program on the desktop does this by itself.

## What is there

| Part | State |
|---|---|
| Firmware | The bootloader loads and checks it (`apusys_b`), it runs (fact, `docs/issues/power.md`) |
| Power | The stock driver only makes the firmware calls that `apuboot` makes, and waits. It uses no regulator in the production mode (fact, `L/misc/mediatek/apusys/power/3.0/platform/mt6897_aputop.c`, `env = MP`). So the firmware must handle the voltage itself (inference) |
| IOMMU | `K` has an APU type for MT8189, and our patches 0213 and 0216 know the hypervisor and the protected banks, but only for the display IOMMUs (fact) |
| Driver source | Complete for MT6897, GPL (fact, `L/misc/mediatek/apusys`): about 8,000 lines for the firmware and its messages, 10,700 for commands and memory, 5,400 for the address tables |
| Device tree | All registers and interrupts are in `D`, line 11186 on (fact) |
| User libraries | `libneuron_runtime.7.so` (NeuroPilot 7, runs compiled `.dla` files) and `libneuron_adapter_mgvi.so` (has code for MDLA 5.0 and compiles models on the tablet). Below them, `libapu_mdw.so` opens `/dev/apusys` (fact) |
| Test models | `A/etc/nn/ot/neuron_detection.mdla5_0` is a tar file with ready `.dla` files for this chip (fact) |

## What is missing

1. **IOMMU data for the APU.** Two IOMMUs, `0x19010000` and `0x19015000`, share table 1. Ranges: data 0x1000 to 16 GB, secure 0 to 512 MB, code 1 to 4 GB, reserved 32 MB at
   `0x106000000` (fact, `L/iommu/mtk_iommu.c:568`). `mtk_iommu_hyp_sync()` always names table 0 and `MTK_IOMMU_SEC_CMD` always type 0: both need a 1 here (fact).
   Stock writes no IOMMU register at a restart, only a flush of the translation cache (`PM_OPS_SKIP` in `mtk_iommu.c`, fact). So the registers must
   survive the power off, or the secure firmware puts them back (inference). `apu/warm/apuwarm.c` reads them after each start.
2. **A driver for the firmware:** messages by interrupt in place of polling, power off when idle, restart when work comes.
   The stock restart only writes the time again, switches the power on and waits for the start message. It does **not** repeat the reset and start calls
   (fact, `apusys_rv/apu_deepidle.c`, `apu_deepidle_power_on_aputop()`). `apuboot` repeats them, probably the cause of the reset (inference).
3. **The interface `/dev/apusys`:** handshake, memory, commands (`midware/2.0`), with exactly the stock ioctl numbers and structures, because `libapu_mdw.so` is closed. It needs the
   address tables (`apummu`) and the start values for the MDLA (`mdla/platform/rv`).
4. **A chroot for the libraries,** as for the fingerprint reader. Still needed there: `libnativewindow.so` and `libz.so` (from the stock `system` partition),
   a readable `ro.` property set, and access to `/dev/apusys` and `/dev/dma_heap`.
5. **A bridge to normal Linux programs.** They use glibc, the stock libraries use bionic. Smallest form: a service in the chroot that takes a model and data over a socket.

**Leave out at first:** shared system cache (`slbc`), bandwidth control (`mnoc`), MVPU, secure APU (`sapu`), the camera path to the SCP (`aov`), all debug and dump code. Networks with
operations that need the MVPU fail or go to the CPU until it is there (inference).

**Do not port the whole stock driver.** It has about 96,000 lines for many chips and depends on Android parts. A focused driver is the way that worked for GPS
([gps.md](../issues/gps.md)).

## Order of work

Each step ends with a test. Ask the user before each load. A fault can reset the tablet.

| Step | Work | Done when |
|---|---|---|
| 1 | Module `apuboot` with a restart in the stock way: time, power on, IOMMU, wait for the start message | 20 restarts in a row, each with a start message and a clean power off, and the APU answers the SPM after the last one |
| 2 | Handshake over the message channel | The firmware reports its version, the number of MDLA cores and its memory |
| 3 | IOMMU in the kernel, focused driver, `/dev/apusys` | `apusysSession_createInstance()` from `libapu_mdw.so` works, memory comes and goes without an IOMMU fault |
| 4 | Chroot and a small test program | A `.dla` file of the stock system runs, and its result is right for a known picture |
| 5 | A model of our own through the Neuron API | The same result as on the CPU within the rounding, with the time and the current of both |
| 6 | Sleep, heat, a hung command | 10 deep sleeps, each with a run before and after |
| 7 | The service, and one real use | A normal program gets an answer |

**Step 1 decides.** If the restart fails, the APU must stay on after its first use, and then INFRA cannot go off in a sleep (inference).

## Traps

- **`apuboot` has already started the APU in a normal start.** The restart test (`apu/test-warm.sh`) needs no restart of the
  tablet: it takes over the buffers of `apuboot`. A new cold start needs one without it: move `/var/lib/deep-sleep/infra` away before the restart. The service then
  stays on and leaves INFRA on. Never turn the service off.
- **The new driver takes over the job of `apuboot`:** `sleep/deep/deep-sleep` reads `apuboot/parameters/result`. Change both together.
- **Never write to `0x190f0000`** (power controller): SError and reset.
- **The buffers that the firmware knows must stay** until a restart of the tablet.
- **Vendor files stay out of git:** libraries, `.dla` files, firmware.

## Other ways that were checked

- **Linux libraries of MediaTek (Genio):** made for other chips. A table of MediaTek's forum has MT6897 with NeuroPilot 7 and MDLA 5.0, and MT8189 (Genio 520/720) with NeuroPilot 8 and MDLA 5.3
  ([source](https://genio-community.mediatek.com/t/where-to-download-the-correct-neuropilot-sdk-for-iot-platforms/898)). No Linux build for MT6897 was found.
- **The mainline kernel:** no driver for a MediaTek APU was found, only the IOMMU of MT8189.
- **LiteRT of Google** names MT6897 as supported, with Android as the target ([source](https://developers.google.com/edge/litert/next/mediatek)).
- **MVPU and the large language models:** not studied. The tablet has 7.4 GB of memory for everything.
