# MT6897: why the tablet lost its power in a deep sleep after memory scaling

Study of 2026-12-25, without the tablet. It is about the restart of 17:37:38 (kernel `-17`, `mtk_dvfsrc.scale=2 scale_dram=6`), see
[`screen-on-power.md`](../issues/screen-on-power.md), "Memory clock and core voltage never go down". Each claim is **proven** (read in the code
that runs on this tablet) or **not proven**.

Sources: disassembly of the EL3 firmware in slot B, of the preloader and of LK; the stock device tree; the vendor driver `mtk-dvfsrc.c`; the stock
register names in `spm_reg.h`; public Arm TF-A for MT8196, which has the same structure. The firmware of the SPM and the SSPM was not decoded.

## Result

- **The cause is not proven.** One restart in 45 starts, and no record of the steps in the sleep.
- **It is not the `START` call itself** (proven). `START` clears one request register of DVFSRC and does not talk to the SPM, SSPM or PMIC.
- **Measured, awake:** each level change swaps the clock and the register bank of the memory. After an uneven number of changes the top level runs from the second bank,
  and patch 0375 went to sleep with that. A sleep without scaling never starts from it. Nothing else in the compared registers is different.
- **Most probable, not proven:** the sleep firmware cannot handle the second bank.
- **Patch 0410** (`source`, branch `job/memory-sleep-2`) repairs the bank before each sleep and has a test of that without a sleep. After use it allows stage 3 only with
  `mtk_dvfsrc.scale_deep=1`, and only if the bank and all compared registers are as before. Compiled and run against a model. **Not tested on the tablet.**

## What `ocp` says

- LK writes `ocp` for reason `0x1e` (proven: table at `0xe3ca4` of LK). The preloader sets `0x1e` in one place, with the text
  `pmic: power exception(OC/PG)!` (proven: `0x657f0`).
- It does that if the power-off status of the main PMIC (MT6363, register `0x0e`) has bit 1 or bit 2 (proven: `0x67dcc`). **Bit 1 is a power-good failure:** a
  supply that must be on is out of its range. **Bit 2 is an over-current.** So `ocp` can also be a supply that went too low.
- **It is a hardware switch-off by the PMIC,** not a watchdog and not a kernel crash. That agrees with the missing pstore record: the memory lost its supply.
- **The supply is not known.** VCORE is `VBUCK6` of the MT6363. The memory supplies `VMDDR` and `VMDDQ` are on the second PMIC (MT6368), and a failure there
  can come in as `EXT_PMIC_PG` (inference). The preloader prints the name of the supply, then clears the status. So only its log has it.

## What the calls do

| Step | What it changes | Proven at (EL3) |
|---|---|---|
| `INIT`, each time | DVFSRC `0x200` = `0x3ff` (holds the top), two voltage commands of the PMIC wrapper, SPM flags for level changes | `0x3d3c8`, `0x3a2a0` |
| `INIT`, first time only | SPM `0x39c` `DVS_DFS_LEVEL`, `0x3a0` `DVFS_LEVEL`, `0x3ac` `DVFS_CON`, `0x988`; the table of DVFSRC | `0x3a2f0` |
| `START` | DVFSRC `0x200` = 0, a pulse on `0x5f4`. Nothing else | `0x3d790` |
| Entry of stage 3 | DVFSRC `0x0e0` `MD_TURBO` = `0x1fff0000`, SPM flags = suspend flags with the level bits of `INIT` | `0x3d7ec`, `0x3cd8` |

**Does `START` let the firmware change VCORE or the memory level in the sleep?** No new permission comes from it (proven). `INIT` already allows both to the
SPM: a good sleep without scaling had `SPM_SW_FLAG_0` = `0x02680060`, with the bits "no VCORE change" (`0x100`) and "no memory change" (`0xe00`) clear.
What the SPM does with that permission in the sleep is not known.

**Does `suspend_late` stop it?** It puts the hold of `INIT` back (`0x200` = `0x3ff`) and all requests that 0375 changed. So DVFSRC asks for the same as when
scaling was never used (proven in the code). It does not switch the SPM part off, and nothing can: that is also on without scaling.

## Ranked candidates

| # | Candidate | For it | Against it | Test |
|---|---|---|---|---|
| 1 | The SPM and the memory controller are in another state after level changes: level notes (SPM `0x398` to `0x3ac`), PLL and register bank of the memory (`0x10238e98`, bits 21 and 15:14) | At stage 3 the SPM switches off VCORE and the memory and brings both back by itself. Without scaling there is not one level change after `INIT`, so our good sleeps never tested this | The stock kernel changes levels all the time and sleeps. But it sleeps with DVFSRC running, not with the hold of `INIT` on top | Measured, see below |
| 2 | `suspend_late` failed. 0375 then repeats `INIT` or goes on after the error, and the sleep starts | The code allows it (`dvfsrc_scale_give_back()`, `mtk_dvfsrc_suspend_late()`). The journal could not show it: its last line is older | The way back worked each time by hand | `dmesg` of 0410 |
| 3 | A change of the level was still on its way when the supplies went down | The driver sees the level register, not the voltage | There is much time between `suspend_late` and stage 3 | The same as 1 |
| 4 | Not the scaling: the dock went out some seconds before | One event only. A second run without scaling was good, which shows little for a rare fault | 44 other starts without `ocp` | Step 6 |

**Is a PMIC switch-off plausible from candidate 1?** Yes, more as a power-good failure than as an over-current: the SPM sends VCORE and the memory supplies down
and up again, and a wrong order or level is a supply out of its range. A wrong PLL alone would more likely hang the tablet, and the watchdog would say `wdt`.

## Patch 0410

- **Before the first `START`** it keeps the registers of DVFSRC, of the SPM and of the memory, and the 32 voltage commands. **`mtk_dvfsrc.scale_state`** (root) shows them and the
  values of now. Voltages show only as "same" or "DIFFERENT". `MD_TURBO` is not compared: the firmware sets it at each sleep.
- **The repair,** before each sleep, at `echo 0` and when the driver goes (not at shutdown, only the level comes back there): top level, read the bank on all 4 channels two times. If it is not the first one, change the
  level 8 to 7, to 6, to 8. It waits for each change until DVFSRC reports the level (2 ms at most) and the bank is the other one. A load can add a change of its own, so it reads
  again and tries again, 10 times at most. **Since kernel `-20`: 8 to 7, 6, 5 and 8,** see "The first awake test". While the video processor holds the top level it does not try, and stage 3 is then refused.
- **`mtk_dvfsrc.scale_deep`:** 0 (default) no stage 3 after scaling was used in this start; 1 stage 3 if all is as before. Never after an error or a second `INIT`. There is no value
  that goes to stage 3 from the wrong bank. Proposal: 0 for the first tests, 1 as the default after step 6 of the plan.
- **Without stage 3** the CPUs use their normal idle state for this one sleep (`mt6897_sleep_no_deep()`), and UART3 holds its resources again. Each sleep after use logs
  `memory scaling was used, registers as before, 1 repairs, stage 3 allowed` or `NOT as before … not allowed`, with the names of the registers.
- **`mtk_dvfsrc.scale_test`** (root, `scale` on) runs the same function as a sleep, then the same function as a wake-up: 1 as the memory is, 2 with the memory put on the wrong bank
  first, 0 clears the counts. An error is `-EIO`. Reading it gives rounds, good, repaired, most tries and the memory word.
- **It writes no register of the SPM or of the memory controller.** If a register of the SPM is different, the patch refuses stage 3 and names it.
- **If `scale` was never used, nothing changes.**

**Which levels are safe for the extra steps:** 7 and 6, the two highest under the top.

| Memory level | Bandwidth (stock table) | Compared with the need of 9.7 GB/s |
|---|---|---|
| 7 | about 35 GB/s | 3.6 times |
| 6 | about 26.9 GB/s | 2.8 times |
| 4 | about 13.2 GB/s | 1.4 times, so not used for the repair |

The need is 7.3 GB/s for the panel at 144 Hz and 2.4 GB/s for a monitor with 4K at 60 Hz. Level 6 and level 4 ran with a 4K monitor connected. Before a sleep the screens are already off;
at `echo 0` and in `scale_test` they are on. Level 7 was in use for short times only and its word was not read.

**The memory word** `0x10238e98` (+ `0x10000` for each channel), from the measured values: bank 1 = bit 25 set, bits 23 and 14 clear; bank 2 = bit 25 clear, bits 23 and 14 set.
Bits 22:19 and 11:8 both hold 9 minus the level (level 7 follows from that, it was not measured).

**Does the wake-up from stage 3 leave the memory on the first bank?** Not known: the sources do not say it, and no register was read after such a sleep. 0410 does not depend on it:
it reads all registers in `resume_early` and logs `after the sleep: … is not as before`, scaling starts again from either bank (only from the top level), and the next sleep repairs the
bank again. Step 2 of the plan gives the answer. **If a good sleep without scaling ends on the second bank and the next one is good too, the theory of the bank is wrong.**

**The fallback is not a daily setting.** A sleep at stage 1 took 136 mA on the old kernel `-2`, the deepest one takes 12 mA. If that is still so, one hour of light sleep
costs what two hours of scaling save. Not measured with the settings of now. Scaling is worth it only when `scale_deep=1` has passed.

## Results of the first awake measurements (2026-12-25 18:13 to 18:16, kernel `-18`, awake, 4K monitor connected)

- **The supply:** no PMIC line in `expdb`. It stays unknown.
- **Never used:** 0 different in 18 s, also with `dram=1`. Only `DEBUG_STA` `0x2a4` moves.
- **On and off, no load:** ten times `scale` 2 and 0, five with memory level 4 and five with 6: 0 different each time. On and off is an even number of level changes.
- **On and off with short processor load:** 6 runs, and in 3 of them the memory stayed on the other clock after the way back to the top level:

  | State | `DRAM_PLL`, all 4 channels |
  |---|---|
  | Never used, and top level after an even number of changes | `02080100` |
  | Top level after an uneven number of changes | `00884100` (bits 23 and 14 set, bit 25 clear) |
  | Level 4, the two banks | `02280500`, `00a84500` |
  | Level 6 (one bank seen) | `02180300` |

  Nothing else is different: all registers of the SPM and of DVFSRC are the same as before.

**So candidate 1 has its evidence:** each level change swaps the clock and the register bank, `suspend_late` brings back the level and not the bank, and a sleep without `scale` never
starts from the second bank. About half of all sleeps after use would start from it. Still not proven: that the sleep firmware cannot handle that bank. The rule that 0410 uses
(each change swaps) is right.

## The first awake test found two faults in 0410 (2026-12-25 18:54, kernel `-19`)

`scale_test`: **40 of 40 rounds failed**, `repaired 0`. The memory stayed on its first bank, also in the rounds that must start on the wrong one. No sleep ran. Causes, measured with
`sleep/dvfsstep` (it writes only the level request of Linux, levels 4 to 8):

1. **The repair never changed the bank.** A direct change swaps the bank, 5 of 5 for each pair. But a change between level 8 and a level under 7 always goes through 7:

   | Change | Swaps of the bank |
   |---|---|
   | Between two of the levels 4, 5, 6, 7 | 1 |
   | 8 to 7, 7 to 8 | 1 |
   | 8 to 6, 5 or 4, and back | 2: the bank stays |

   So 8, 7, 6, 8 has 4 changes and ends on the same bank. **8, 7, 6, 5, 8 has 5 and ends on the other one,** 4 of 4 on the tablet. Level 7 reads `00904200` or `02100200`, level 5 `02200400` or `00a04400`.
2. **The value for `SW_REQ_BOOT` (`0x10`) was read too early.** It is not only a request of the boot loader. The firmware writes it itself, about 0.38 ms after the init call and after each level change:
   `0x7000` at the top, `0x3000` under it. The probe read `0`, so the way back wrote `0`. At the top level a written `0x7000` stays. The same effect gave `scale=1` no floor: it always worked as `scale=2`.

Kernel `-20` has both corrections. The model in `scripts/kernel-test/dvfsrc-model` now has both rules, and the version of `-19` fails in it.

**How a load leaves the wrong bank:** for example 8, 4, 6, 8. That is normal work of the scaling, so about half of all sleeps after use would start there.

## The second awake test (2026-12-25 19:39, kernel `-20`): the bank is right, two notes are not

- **From the wrong bank: 20 of 20 good,** one try each, and `SW_REQ_BOOT` is `0x7000` again.
- **Under load, as it is: 14 of 20 good.** In the others `SPM_DVFS_LEVEL` read `0x10`, not `0x20`, and `SPM_DVFS_OPP` 4, not 5. It stays so (same after 100 ms).
- **Cause:** these two notes hold the voltage step **before the last change**. From level 7 straight to 8 it is 4: 30 of 30. From level 6 or lower the hardware goes through 7 at the top voltage, so it is 5: 10 of 10.
- **The voltage itself is right** each time: the regulators `vcore`, `vmm`, `vbuck4` and `vbuck5` read lower at levels 6 and 7, and as at the start after the way back, with right and with wrong notes.
- That the notes matter for a sleep is not known. Kernel `-21` brings them back too, so that all compared registers are as before the first use: 8, 7, 6, 8 if only the notes are wrong (the bank stays), 8, 7, 6, 5, 8 if the bank is wrong.

## The third awake test passed (2026-12-25 19:54, kernel `-21`)

`rounds 40 good 40`, 27 with a repair, one try each, 0 registers different in `scale_state` and `diff`. Only the panel, no monitor. **Step 1 is done** but for the round with a 4K monitor. Next is step 2, on battery.

## Steps 2 and 3 passed (2026-12-25 20:36 to 20:39, kernel `-21`, on battery)

`sleep/scale-sleep-test.sh`, three sleeps of 45 s that the clock ended:

- **Two good deep sleeps without `scale`** (stage 3, `released 0x1f`, all 8 CPUs, one entry each): the memory is on its **first bank** after both, all compared registers are as before. Of 90 registers only
  `SW_RSV_4_8` (SPM `0x620`) changes, with a new value each time; 0410 does not compare it. So a good deep sleep starts from the first bank and ends on it: the theory of the bank stands,
  and `scale_deep=1` would not refuse a sleep because of what a good one leaves.
- **One light sleep after memory level 6:** `registers as before, 0 repairs, stage 3 not allowed`, stage 2, `released 0x0`, 43.5 s in one piece. Scaling was on again after it (level 6), and off
  brought back every register and voltage command.

## Step 4, first try (2026-12-25 21:09): a good sleep, and a stop rule that was too strict

- **The first deep sleep with scaling on was good:** part 0, stage 3, `released 0x1c`, bank and registers as before. The script stopped, because 8 of the 32 voltage commands of the SPM (0 to 5, 21, 23)
  were different in `resume_early`.
- **The deep sleep does that, not the scaling** (`sleep/scale-commands-test.sh`, 21:11, scaling off, same start): the same 8 commands are different directly after the wake-up, and all 32 are as before 0.5 s later,
  with no action of Linux. Step 2 missed it, because it read some seconds later. A light sleep does not do it. Not measured: a start in which scaling was never used.
- **Who writes them:** not the EL3 firmware. It loads its set (commands 0 to 21) only at boot, and changes some in `INIT` (disassembly, `0x289e0`, `0x28978`). So probably the firmware of the SPM (inference).
- **Rule now:** these 8 are allowed if at most 2 are different 3 s later (22 and 23 stay different while scaling is on). Any other one stops the test. The next sleep compares all 32 again.
- **Open:** 0410 starts scaling in `resume_early`, so in the first 0.5 s level changes use these other commands. Whether their voltages are higher or lower was not read. A start of scaling 1 s after the wake-up would avoid the question.

## Step 4 passed (2026-12-25 21:14 to 21:29, kernel `-21`, on battery)

- **24 of 24 deep sleeps with scaling on were good** (18 s each, no restart, no failed sleep): 10 with memory floor 6, 14 with floor 4. Scaling came back after each, and at the end all compared registers and all
  32 voltage commands were as before the first use.
- **Floor 4, the run that counts:**

  | Part | Off | Good sleeps | After a repair of the bank |
  |---|---|---|---|
  | 0 | memory, `released 0x1c` | 4 | 1 |
  | 1 | and INFRA, `0x1e` | 3 | 1 |
  | 2 | and VCORE, `0x1f`, the daily sleep | 7 | 1 |

- **The repair is rare.** Awake with bursts of processor load: 0 of 12 rounds needed it with floor 6, 0 of 12 with floor 5, 5 of 12 with floor 4. Under load at the moment of the way back it also happens with floor 6
  (second awake test). So the test now uses floor 4 (`DRAM=4`).
- **What this does not show:** only 3 sleeps came after a repair, and one restart in 45 starts is a rare fault. Step 5 follows below, ten sleeps and a night (step 6) passed too, see below.
  `scale=0` and `scale_deep=0` stay the default until then.

## Step 5 passed (2026-12-25 21:57 to 21:59, kernel `-21`, floor 6 as at the restart, the user at the tablet)

Dock with a monitor and power in, power key, dock out, power key. No restart, the user saw no fault.

- **Three light sleeps at the dock** (stage 1, 8.8, 8.8 and 6.6 s, awake between them for the check of the charger), then the dock went out.
- **2 s later one deep sleep on battery:** stage 3, `released 0x1f`, 50.8 s in one piece. That is the moment of the restart at 17:37.
- **Not the same as then:** the sleep at the dock did not fail this time (fixed since then), and the bank needed no repair in any of the four sleeps. One run only.

## Step 6, first half passed: ten deep sleeps (2026-12-25 22:00 to 22:05, kernel `-21`, floor 4, on battery)

`NEED=10 scale-deep-test.sh 2`: **10 of 10 good, 8 of them after a repair of the bank,** all with `released 0x1f`, all registers as before at the end. Together with steps 4 and 5: 35 of 35 deep sleeps good,
11 after a repair. Without 0410 those 11 would have started from the second bank. That this bank was the cause of the restart is still not proven. Left: one night with scaling on.

## Step 6 passed: one night (2026-12-25 22:10 to 2026-12-26 06:10, kernel `-21`, floor 6, on battery)

- **One deep sleep of 28791 s (7:59:51) in one piece,** all 8 CPUs, 0 refused, `released 0x1f`. **It started after 1 repair of the bank,** so the repair also happens in daily use with floor 6.
- **Charge:** 8378 to 8272 mAh by the gauge, 106 mAh with about 2 minutes of screen. So about 11 to 13 mA in the sleep, as without scaling. The gauge corrects itself in jumps, so this is not exact.
- **At the end** scaling off gave back all registers and all 32 voltage commands.
- **In all: 36 of 36 deep sleeps good, 12 after a repair.** Left before it can be on for good: a day of use with it, with a video, the camera and a monitor.

## Test plan

Kernel `-21` with 0410. Ask the user, take `scripts/tablet-lock.sh`, save all files. `D=/sys/kernel/debug/dvfsstate` (module `sleep/dvfsstate`, built for `-21`),
`V=/sys/module/mtk_dvfsrc/parameters`. **Outputs stay out of git if they have voltages.** Go on only after a pass.

1. **Awake, about 00:02:00.** Charger in, no video open, `scale` never used in this start. As root:

   ```bash
   sleep/scale-awake-test.sh <dvfsstate.ko of this kernel>
   ```

   Pass: `rounds 40 good 40`, `repaired` 20 or more, `most tries` below 10, both memory words `02080100`, 0 different in `scale_state` and in `diff`, and no fault on the screens.
   Do it once with only the panel and once with the 4K monitor. **Any failed round: stop, no sleep with `scale`.**
2. **What a good deep sleep changes.** New start, `scale` never used, `echo 1 >$D/save`, one normal sleep on battery, `cat $D/diff`, two times. It answers the question of the bank after
   the wake-up. If a compared register of the SPM changes here, `scale_deep=1` would refuse each later sleep: take that register out of the list of 0410 first.
3. **Light sleep,** same start: `scale_dram=6 scale=2 scale_deep=0`, on battery, 30 s. Pass: `stage 3 not allowed` in `dmesg`, stage 2, awake by the power key, `scale` works again.
4. **Deep sleep, one part of the chip at a time** (about 00:07:00, no restart before or after): `systemd-run --unit=scale-deep sleep/scale-deep-test.sh`, progress with
   `scale-deep-test.sh read`. The service `tb375fc-deep-sleep` stays on, so each sleep goes the daily way, and the AI processor has started. **Without that, INFRA off resets the tablet
   (`docs/issues/power.md`): do not disable the service for this test, as this plan said before.**
   1. Part 0: the memory goes off, INFRA and VCORE stay on.
   2. Part 1: INFRA goes off too, `released 0x1e`.
   3. Part 2: VCORE goes off too, `released 0x1f`. This is the state of the restart.

   Pass for each part: three good sleeps, with `stage 3 allowed`, and at least one of them with 1 or more repairs. A sleep with 0 repairs says nothing about the repair. The script stops
   at the first sleep that is not good, and has the watchdog on in each. Its own test: `sleep/deep/test-scale.sh`, 23 checks with a simulated tablet.
5. **The same order as at the restart,** with the service on again: monitor on, power key, a failed sleep, dock out, power key.
6. **Ten sleeps (`NEED=10 scale-deep-test.sh 2`), then one night.** After that `scale_deep=1` can become the default.

If step 4 restarts the tablet, the last line that passed names the part. The marks of `crumbs` survive a watchdog, not a switch-off by the PMIC.
Take back at any time: `echo 0 >$V/scale`. Stage 3 without the rule of `scale_deep` comes back with a restart.

## Risk

- **Steps 1 to 3:** low. No deep sleep after scaling. Step 1 does level changes that scaling does too, but 7 to 6 directly after each other is new.
- **Step 4 and later:** a restart, and data that is not saved is lost. A PMIC switch-off is a protection and the tablet started again after it. That it never does harm is not proven.
- **0410 on, scaling never used:** no change of a register, so the risk is a fault in the code only.

## Not proven

- That the second bank is the cause of the restart. A pass of step 6 makes it probable. Only a deep sleep from the second bank would prove it, and 0410 does not offer that.
- Which supply failed.
- The repair under a real load (the step order alone ran on the tablet).
- The bank and the registers of the SPM after a wake-up from stage 3.
- That the memory controller can be read safely in `resume_early`, directly after INFRA was off.

## Checks that ran

- Kernel tree `-18`: `mtk-dvfsrc.ko` and `mt6897-sleep.o` with `W=1`, no compiler warning. `modpost` does not know the new symbol `mt6897_sleep_no_deep` until `vmlinux` is built with it.
  `checkpatch --strict`: 0 errors, 0 warnings.
- `scripts/kernel-test/dvfsrc-model/run.sh`: 0 failed. The model has the measured words, 400 runs with a random load (most tries 3) and `scale_test` (40 of 40 good, 20 repaired). Seven
  faults put into the driver on purpose are all seen. It proves the steps, not the hardware.
- `sleep/dvfsstate`: ran on `-18`.
- Not run: `sparse`, a full kernel build, anything of 0410 on the tablet.
