# AI processor (NPU)

**Name:** we call it the NPU. MediaTek and the code call it the APU, so names there stay: the folder `apu/`, `apuboot`, `apuwarm`, `/dev/apusys`, `VAPU`.

State on 2026-12-30, 14:10: **ALL CLEAR.** Steps 1 to 6 are good, with one exception that the user decided: the stock model `tcut` gives wrong results at times and is not used.
The cause of `tcut` is not proven, and our driver is not ruled out as it. The all clear means: the hardware, the driver, the stock libraries and the sleep work together. It does not mean that apps can use the NPU:
the driver is not installed, and there is no service for it (step 7). Each load needs the user's yes: `apu/test-driver.sh`.
The study with the parts and the order of work is in `docs/research/mt6897-npu.md`. Ideas for its use, for after step 4:
[report by Neon](../research/mt6897-npu-uses-neon.md).

| Step | State |
|---|---|
| 1. Restart in the stock way | **Good.** 20 of 20 in a row, two times. Start message after about 0.6 ms, off when asked, the SPM gets its answer after each one |
| 2. Questions to the firmware | **Good.** Command format 4. Units: MDLA 1, MVPU 1, EDMA 2, controller 1, sample 2 |
| 3. IOMMU and driver | **Good.** Builds without warnings as a module for `-21`, so no new kernel is needed. `apusysSession_createInstance()` works, 20 sessions with 1280 buffers, no error, all memory comes back, 0 IOMMU faults. Start in 0.57 to 0.65 ms |
| 4. Chroot and a stock model | **Good, with one exception.** The detector `yxs` finds the right objects in `dog.jpg`, 1.1 ms on the unit, each run equal. `tiny` and `reid` also give equal runs. `project` and `filter` too, but our input makes no sense for them, so this shows only that they run. **`tcut` gives wrong results at times: not used, by a decision of the user (2026-12-29), see below** |
| 5. A model of our own | **Good.** 97 % of the bytes equal to the CPU, the rest differs by 1. Size 128: 0.3 to 0.4 ms, on the CPU with 4 threads 76 ms. **Current of the same work, 10 runs per second, screen off (2026-12-29): NPU +66 mA (±10), CPU +162 mA (±8).** The NPU works for only 0.3 % of that time, so nearly all of its 66 mA is probably the cost of being on: with 10 runs per second it never goes off |
| 6. Robustness | **Good.** On the tablet: 159 checks with wrong requests, 8 commands with a wrong content, 60 killed programs, 5 hangs next to a second program, 10 minutes of full load. No wrong result in the other programs, no IOMMU fault, all memory back. See below. Deep sleeps of 20 s: 10 of 10 on `-21`, 4 of 4 on `-22`. **The long sleep after NPU use is good too: 10 mA over 6.9 h** (2026-12-30, `-22`, driver loaded), against 11 mA in the night without the NPU ([power.md](power.md)). A run after it was right. Hangs, killed programs and the long load ran only on `-21` |
| 7. A service and a real use | Not part of the all clear |

The sleep at 30 mA after the first tests (2026-12-26, night) did not come back, not after GPS and not after the NPU: [power.md](power.md).

## Not used: `tcut` gives a wrong result at times

**Decision by the user on 2026-12-29: do not use `tcut`, and do not look for the cause now.** So it does not block the all clear. Our driver is not ruled out as the cause:
check each new model for equal runs under a load on the memory (as in the table) before you trust it.

`tcut.dla` is a stock model for object tracking. In a wrong run, half to three quarters of its 4096 bytes are off, by 8 at most. All tests on 2026-12-28:

| Test | Wrong runs |
|---|---|
| `tcut`, no other load | 0.7 to 2 % |
| `tcut`, with a load on the memory (`dd` with blocks of 64 MB on two CPUs) | 6 to 27 %, with 20 to 50 different results |
| Same load: `yxs`, `project`, `filter` with two inputs in turn, `tiny` and `reid` with one input | 0 of 1000 each |
| Same load: our own model with two inputs in turn, sizes 64, 128, 256 and 512 | 0 of 3240 |

So a step of `tcut` probably reads data before the step before it has written it (inference). **The cause is not proven.** The model file is the first suspect, because
no other model does this. But `tcut` can also use an operation that the others do not have, and then our driver could still be the cause.
A test of `tcut` in Android (slot A) with a load on the memory would show if stock has the fault too.

No effect, each with 1000 runs or more: all memory uncached for the CPU, 500 us of pause before the start or after the end, the VLM given to each part, another input,
a wish for the one or the other MDLA core (which core then ran was not checked). The registers for the write order of the IOMMU (`0x48`, `0x54`) are not written by
our driver, and stock does not change them. A lower speed (`boost_max`) helps only without the load: with it, 8 % are wrong at 40.

## Robustness on the tablet (2026-12-28, 17:41 to 18:06, on the charger)

| Test | Result |
|---|---|
| Wrong requests to `/dev/apusys` (`simtest real`) | 159 checks, 0 failed |
| 60 programs killed at a random time, 47 with their memory in use, next to a program that checks each result | 0 of 61,136 results wrong, memory back |
| Command buffers for the EDMA and the MDLA with 0, ff and random content (`simtest wrong`) | 7 of 8 refused in 2 ms or less, the EDMA takes the empty one as "no work". Our model is right after each |
| `tiny` with an input that hangs it, 5 times, next to a second program | Ends after 2 s with an error each time. The second program is right, but waits for these 2 s |
| 3 programs without a pause for 10 minutes (`apu/test-heat.sh`) | 706,576 runs, 0 of 44,164 checked results wrong. NPU 84 °C on average, peak 86, battery 37 °C at most |
| 10 deep sleeps of 20 s with the driver loaded, on battery, 20 runs before and after each (`apu/test-sleep.sh`, 2026-12-29 13:07 to 13:13) | 10 of 10: `stage 3`, `released 0x1f`, all runs right, 0 IOMMU faults, the NPU off and the memory level back after each |
| In the last 3 of them a program works on the NPU while the tablet goes to sleep | It goes on after the wake-up: 0 of 24,221 results wrong |

**Heat:** at full speed the NPU goes from 65 to 90 °C in 2 s, and nothing else slows it. So the driver reads its two sensors each 50 ms and sets the speed from them:
100 up to 78 °C, 10 from 88 °C on (`heat_limit`, `heat_speed`). A long load then runs at a speed of about 45, with about half of the work. The first control changed the
speed in steps, went over by 5 °C and is replaced. Without sensors the speed stays at 40. The hard limit of the chip is 115 °C.

## Facts from the test

- **The first command after a load of the driver can take 1.4 s:** the kernel then has to find the 192 MB (see below).

- **Test each model with two inputs in turn and a load on the memory** (`ALT=1` for `npu dla`, and `dd`). With one input, old data looks right. Compare with the most
  frequent result: the first run can be the wrong one.
- **The stock runtime wants `setOutput` before each run** (`SET=2`). Without it, it does not fill the buffer of the program from the second run on.
- **Numbers without sense can hang a model:** `tiny` with 10^32 in its second input, `reid` with inverted bytes. The firmware ends it after 2 s (report of unit 9, `ret` -5).
- **A real command alone starts the timer to go off** (2026-12-30, driver parameter `ask=0`, which leaves out the question for the power status): off 2.0 s after the last command, 3 of 3 times, and the
  same with the question. Our driver still sends it, because other messages do not start the timer.
- **A short run takes longer on an idle tablet:** the NPU works for 0.08 ms on our model (size 128), but a run took 0.8 to 1 ms on 2026-12-30, because the CPU cores wake from their idle state each time.
  With all cores awake it took 0.25 ms. Heat control was not active.
- **The firmware wants 192 MB** (32 parts of 6 MB) in place of the VLM. Stock gives it back 5 s after the last session, our driver only at the unload. To do before step 7.
- **An answer of the MDLA firmware has 24 bytes** for a question of 16. Stock does not look at the length.

- **A warm start needs only power:** new time values, power calls 0, 1 and 2, a flush of the translation cache. The IOMMUs keep their state: no fault in any start.
- **The IOMMU table register shows `f9f10000`, not our table.** It is the same value as after the cold start, so the hypervisor puts its own copy there (inference).
- **The firmware goes off only after a message that starts its timer of 1000 ms.** The question for the power status (message 6, command 4) or a real command starts it. The questions for
  version, units and memory do not, and a start without a message does not. The NPU then stays on until such a message comes. After the cold start the timer is 6 s.
- **The driver therefore** ends each work with a message that starts the timer.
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
2. Ask the user. GPS must not be in use. As `ray`: `scripts/tablet-lock.sh take npu 30`.
3. As root: `apu/test-driver.sh load`, then `apu/test-driver.sh first`. Good is: "first test good", and the picture `dog.jpg` gives a dog, a bicycle and a truck.
   Then `~/buntos-build/apu/out/simtest real` (made by `apu/sim/run.sh`), and `apu/test-heat.sh` for the long load. It stops at 90 °C.
4. As root: `apu/test-driver.sh run ARGUMENTS` for one program. The module parameter `times=1` logs each part and each buffer, `boost_max` limits the speed.
5. As root: `apu/test-driver.sh unload`. As `ray`: `scripts/tablet-lock.sh free npu`.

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
