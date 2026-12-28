# AI processor (NPU)

**Name:** we call it the NPU. MediaTek and the code call it the APU, so names there stay: the folder `apu/`, `apuboot`, `apuwarm`, `/dev/apusys`, `VAPU`.

State on 2026-12-28: **the driver is ready for its first load, but it has not run on the NPU yet.** In a virtual machine with a simulated NPU it passes all tests,
and the stock libraries work with it there. The NPU itself starts and goes off (20 of 20 times, 2026-12-26). The next step needs the user's yes: `apu/test-driver.sh`.
The study with the parts and the order of work is in `docs/research/mt6897-npu.md`. Ideas for its use, for after step 4:
[report by Neon](../research/mt6897-npu-uses-neon.md).

| Step | State |
|---|---|
| 1. Restart in the stock way | **Good.** 20 of 20 in a row, two times. Start message after about 0.6 ms, off when asked, the SPM gets its answer after each one |
| 2. Questions to the firmware | **Good.** Command format 4. Units: MDLA 1, MVPU 1, EDMA 2, controller 1, sample 2 |
| 3. IOMMU and driver | **Builds without warnings as a module for `-21`,** so no new kernel is needed. Reviewed. In the virtual machine: `apusysSession_createInstance()` works, 20 sessions with 1280 buffers, no error, all memory comes back. **Not loaded on the tablet** |
| 4. Chroot and a stock model | The Android folder is ready. Six stock models load and give commands in the right format in the virtual machine. **No result yet:** the simulated NPU does not calculate |
| 5. A model of our own | The stock compiler makes it (3 convolutions, 8 bits), and the same on the CPU is ready to compare. **Not run on the NPU** |
| 6. Robustness | In the virtual machine: hangs, errors, killed clients, wrong commands, 8 recoveries under load. **Not on the tablet** |
| 7. A service and a real use | Not part of the all clear |

Open: the first deep sleep after these tests used 30 mA, not 12 mA (2026-12-26, night). GPS was tested on the same evening, so the cause is not known: [power.md](power.md).

## Facts from the test

- **A warm start needs only power:** new time values, power calls 0, 1 and 2, a flush of the translation cache. The IOMMUs keep their state: no fault in any start.
- **The IOMMU table register shows `f9f10000`, not our table.** It is the same value as after the cold start, so the hypervisor puts its own copy there (inference).
- **The firmware goes off only after a message that starts its timer of 1000 ms.** The question for the power status (message 6, command 4) starts it. The questions for
  version, units and memory do not, and a start without a message does not. The NPU then stays on until such a message comes. After the cold start the timer is 6 s.
- **The driver must therefore** end each start with a message that starts the timer. Check in step 4 that a real command does it (stock needs nothing else, inference).
- **Memory areas of the firmware:** type 1 (VLM) `0x2000000`, 6 MB; type 2 (local) 3 MB; type 4 (system, ISP) 3 MB; type 5 (system, NPU) 1 MB.
- **The firmware reports 1 MDLA unit,** the stock device tree 2 cores. One unit entry can stand for both (inference).
- **The firmware log** has a few lines as text. The others are numbers for texts in the encrypted image. `apu/fwlog.py` shows both. At each start it writes
  `[thermal]: WdevErr:0,not RDY`: this does no harm here, the temperature of the NPU reads 47 °C.

## Test of the restart

1. Build: `apu/build.sh warm`. It needs no root and loads nothing.
2. Ask the user. A fault of the NPU can reset the tablet, and open apps close.
3. As `ray`: `scripts/tablet-lock.sh take npu 10`.
4. As root: `apu/test-warm.sh starts`, about 00:00:35. Good is: result 0 and 20 good starts.
5. As `ray`: `scripts/tablet-lock.sh free npu`.

The log is `/var/lib/apu-test/last.log`, the log of the firmware `/var/lib/apu-test/firmware.log`. The first one goes to the disk line by line, so it survives a reset.

**After a failure** the module keeps the tablet awake. As root: `rmmod apuwarm`, then `apu/test-warm.sh resume`. It asks the running NPU for its power status, so that it goes
off (2 of 2 times good). If that fails too, restart the tablet before a sleep.

## Test of the driver

**In a virtual machine**. It loads nothing on the tablet, but it uses 6 CPUs for 40 s: take the lock first, because another thread can measure:

- `apu/sim/run.sh`: `mdw.c` with the simulated NPU of `apu/sim/fake.c`. Three machines at the same time: fixed tests, random operations, and hangs with recovery.
- `apu/sim/run.sh stock "session" "model 2 64"`: the stock libraries there. Each command is checked and shown.
- QEMU is unpacked in `~/buntos-build/apu/qemu`, not installed. The kernel is the one of the tablet, with one call left out: it restarts without the device tree of the
  bootloader. That place is for `-21` only; `run.sh` stops if another kernel comes.

**On the tablet:**

1. Build: `apu/build.sh driver` and `apu/user/make.sh`. The second makes the Android folder `~/buntos-build/apu/root`.
2. Ask the user. No GPS module may be loaded. As `ray`: `scripts/tablet-lock.sh take npu 30`.
3. As root: `apu/test-driver.sh load`, then `apu/test-driver.sh first`. Good is: "first test good", and the picture `dog.jpg` gives a dog, a bicycle and a truck.
4. As root: `apu/test-driver.sh unload`. As `ray`: `scripts/tablet-lock.sh free npu`.

**After a failure** the driver gives no more work and stops each sleep. `apu/test-driver.sh recover` asks the NPU to go off. If that fails, restart the tablet before a sleep.

What the review and the virtual machine found, all repaired:

- The kernel read offsets from memory that the NPU can write. Now it keeps its own copy.
- A buffer of another driver could be larger than its address range.
- A fence that never comes held the session and the module for ever. Now it ends after `cmd_timeout` (30 s).
- Memory of a failed command was lost until a restart. `recover` now gives it back.
- One program could take all memory. The limit for all together is `mem_limit`, 1536 MB.
- A command buffer in the memory of the NPU gave a kernel warning.

Facts about the stock software:

- The compiler stops without `/dev/apusys`, `libnir_neon_driver.so` and the `libmvpu` libraries, also for the MDLA only. It names three devices; use `mtk-mdla`.
- `bh3.dla` and `genshin.dla` are for an older runtime (V222104, ours wants V230703). The models in `etc/nn/ot/` are good.
- The stock models use the EDMA too, not only the MDLA. They do not use the MVPU.

## Traps

- **Never repeat the cold start.** The firmware calls 7, 30, 9, 10 and 11 of `apuboot` reset the tablet the second time.
- **Never write to the power controller at `0x190f0000`** from Linux, and read IOMMU registers only while the NPU has power.
- **`apuboot` stays loaded.** The firmware knows its buffers until the tablet restarts, and the sleep needs its result.
- **The message counter to the NPU goes on over all starts.** `apuwarm` uses and moves on the one of `apuboot`.
