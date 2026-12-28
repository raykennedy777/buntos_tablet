# AI processor (NPU)

**Name:** we call it the NPU. MediaTek and the code call it the APU, so names there stay: the folder `apu/`, `apuboot`, `apuwarm`, `/dev/apusys`, `VAPU`.

State on 2026-12-26: **the NPU starts again and goes off again, 20 of 20 times, and its firmware answers questions.** No model can run yet: the driver for programs is
missing. The study with the parts and the order of work is in `docs/research/mt6897-npu.md`.
Ideas for its use, for after step 4: [report by Neon](../research/mt6897-npu-uses-neon.md).

| Step | State |
|---|---|
| 1. Restart in the stock way | **Good.** 20 of 20 in a row, two times. Start message after about 0.6 ms, off when asked, the SPM gets its answer after each one |
| 2. Questions to the firmware | **Good.** Command format 4. Units: MDLA 1, MVPU 1, EDMA 2, controller 1, sample 2 |
| 3 to 7. IOMMU, driver, `/dev/apusys`, chroot, models, sleep | Not started |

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

1. Build: `apu/build.sh`. It needs no root and loads nothing.
2. Ask the user. A fault of the NPU can reset the tablet, and open apps close.
3. As `ray`: `scripts/tablet-lock.sh take npu 10`.
4. As root: `apu/test-warm.sh starts`, about 00:00:35. Good is: result 0 and 20 good starts.
5. As `ray`: `scripts/tablet-lock.sh free npu`.

The log is `/var/lib/apu-test/last.log`, the log of the firmware `/var/lib/apu-test/firmware.log`. The first one goes to the disk line by line, so it survives a reset.

**After a failure** the module keeps the tablet awake. As root: `rmmod apuwarm`, then `apu/test-warm.sh resume`. It asks the running NPU for its power status, so that it goes
off (2 of 2 times good). If that fails too, restart the tablet before a sleep.

## Traps

- **Never repeat the cold start.** The firmware calls 7, 30, 9, 10 and 11 of `apuboot` reset the tablet the second time.
- **Never write to the power controller at `0x190f0000`** from Linux, and read IOMMU registers only while the NPU has power.
- **`apuboot` stays loaded.** The firmware knows its buffers until the tablet restarts, and the sleep needs its result.
- **The message counter to the NPU goes on over all starts.** `apuwarm` uses and moves on the one of `apuboot`.
