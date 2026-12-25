# MT6897: why the tablet lost its power in a deep sleep after memory scaling

Study of 2026-12-25, without the tablet. It is about the restart of 17:37:38 (kernel `-17`, `mtk_dvfsrc.scale=2 scale_dram=6`), see
[`screen-on-power.md`](../issues/screen-on-power.md), "Memory clock and core voltage never go down". Each claim is **proven** (read in the code
that runs on this tablet) or **not proven**.

Sources: disassembly of the EL3 firmware in slot B, of the preloader and of LK; the stock device tree; the vendor driver `mtk-dvfsrc.c`; the stock
register names in `spm_reg.h`; public Arm TF-A for MT8196, which has the same structure. The firmware of the SPM and the SSPM was not decoded.

## Result

- **The cause is not proven.** One restart in 45 starts, and no record of the steps in the sleep.
- **It is not the `START` call itself** (proven). `START` clears one request register of DVFSRC and does not talk to the SPM, SSPM or PMIC.
- **Most probable, not proven:** the level changes after `START` leave the SPM or the memory controller in a state that patch 0375 does not put back.
- **Patch 0410** (`source`, branch `job/memory-sleep-2`) makes that state visible, repairs the part that Linux can repair, and does not allow stage 3 after
  scaling, unless `mtk_dvfsrc.scale_deep` says so. Compiled and run against a model. **Not tested on the tablet.**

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
| 1 | The SPM and the memory controller are in another state after level changes: level notes (SPM `0x398` to `0x3ac`), PLL and register bank of the memory (`0x10238e98`, bits 21 and 15:14) | At stage 3 the SPM switches off VCORE and the memory and brings both back by itself. Without scaling there is not one level change after `INIT`, so our good sleeps never tested this | The stock kernel changes levels all the time and sleeps. But it sleeps with DVFSRC running, not with the hold of `INIT` on top | Steps 2 to 4, awake |
| 2 | `suspend_late` failed. 0375 then repeats `INIT` or goes on after the error, and the sleep starts | The code allows it (`dvfsrc_scale_give_back()`, `mtk_dvfsrc_suspend_late()`). The journal could not show it: its last line is older | The way back worked each time by hand | `dmesg` of 0410 |
| 3 | A change of the level was still on its way when the supplies went down | The driver sees the level register, not the voltage | There is much time between `suspend_late` and stage 3 | The same as 1 |
| 4 | Not the scaling: the dock went out some seconds before | One event only. A second run without scaling was good, which shows little for a rare fault | 44 other starts without `ocp` | Repeat of step 7 |

**Is a PMIC switch-off plausible from candidate 1?** Yes, more as a power-good failure than as an over-current: the SPM sends VCORE and the memory supplies down
and up again, and a wrong order or level is a supply out of its range. A wrong PLL alone would more likely hang the tablet, and the watchdog would say `wdt`.

## Patch 0410

- **Before the first `START`** it keeps 24 registers and the 32 voltage commands. **`mtk_dvfsrc.scale_state`** (root) shows them and the values of now. Voltages show only
  as "same" or "DIFFERENT".
- **On the way back** (`echo 0`, and before each sleep) it compares the PLL and the bank of the memory. If they are different, it makes three level changes: 8 to 7, to 6, to 8.
  That works only if each change takes the other PLL, which is not proven. Three tries, then it gives up.
- **`mtk_dvfsrc.scale_deep`:** 0 (default) no stage 3 after scaling was used in this start; 1 stage 3 if all registers are as before; 2 always (test). Never after an
  error, and never after a second `INIT`.
- **Without stage 3** the CPUs use their normal idle state for this one sleep (`mt6897_sleep_no_deep()`), and UART3 holds its resources again. `dmesg` says
  `memory scaling was used, no stage 3 in this sleep`.
- **It writes no register of the SPM or of the memory controller.** If a register of the SPM is different, the patch refuses stage 3 and names it.
- **If `scale` was never used, nothing changes.**

**The fallback is not a daily setting.** A sleep at stage 1 took 136 mA on the old kernel `-2`, the deepest one takes 12 mA. If that is still so, one hour of light sleep
costs what two hours of scaling save. Not measured with the settings of now. Scaling is worth it only when `scale_deep=1` has passed.

## Results of steps 1, 2 and 4 (2026-12-25 18:13 to 18:16, kernel `-18`, awake, 4K monitor connected)

- **Step 1:** no PMIC line in `expdb`. The supply stays unknown.
- **Step 2:** 0 different in 18 s, also with `dram=1`. Only `DEBUG_STA` `0x2a4` moves.
- **Step 4, no load:** ten times `scale` 2 and 0, five with memory level 4 and five with 6: 0 different each time. On and off is an even number of level changes.
- **Step 4 with short processor load while it is on:** 6 runs, and in 3 of them the memory stayed on the other clock after the way back to the top level:

  | State | `DRAM_PLL`, all 4 channels |
  |---|---|
  | Never used, and top level after an even number of changes | `02080100` |
  | Top level after an uneven number of changes | `00884100` (bits 23 and 14 set, bit 25 clear) |
  | Level 4, the two banks | `02280500`, `00a84500` |
  | Level 6 (one bank seen) | `02180300` |

  Nothing else is different: all registers of the SPM and of DVFSRC are the same as before.

**So candidate 1 has its evidence:** each level change swaps the clock and the register bank, `suspend_late` brings back the level and not the bank, and a sleep without `scale` never
starts from the second bank. About half of all sleeps after use would start from it. Still not proven: that the sleep firmware cannot handle that bank. The assumption of 0410 (each
change swaps) is right.

## Test plan

Lowest risk first. Steps 1 to 5 are with the tablet awake and find a difference before any sleep. Ask the user, take `scripts/tablet-lock.sh`, save all files.
`D=/sys/kernel/debug/dvfsstate`, `V=/sys/module/mtk_dvfsrc/parameters`, `P=/sys/module/mt6897_sleep/parameters`. **Outputs stay out of git if they have voltages.**

1. **The supply that failed** (reads only, any kernel):
   `grep -aoE '\[(PMIC|SECOND_PMIC|MT6319)\][^][]{0,16}(POFFSTS|PG_SDN|OC_SDN)[^=]{0,40}=0x[0-9a-f]+|[A-Z0-9_]+_(OC|PG),' /dev/disk/by-partlabel/expdb`.
   Expected: perhaps nothing. The copy of 2026-12-22 has no PMIC status line, so the log can lack this part. A name such as `VBUCK6_PG` settles the supply.
2. **What moves by itself** (kernel `-18`, fresh start, `scale` never used, charger in): load `dvfsstate.ko`, `echo 1 >$D/save`, `cat $D/diff` three times in a minute. Then unload it, and
   the same with `dram=1`. Pass: 0 different, or the same few names. A new risk is only the read of the memory controller; the stock kernel does it too.
3. **What a good deep sleep changes** (same start, `scale` never used): `echo 1 >$D/save`, one normal sleep on battery, `cat $D/diff`. These names are harmless, and 0410 must not
   compare them.
4. **What scaling leaves** (new start, charger in): `echo 1 >$D/save`; ten times `echo 2 >$V/scale; sleep 5; echo 0 >$V/scale; sleep 1; cat $D/diff`.
   **After this no stage 3 in this start:** `echo 1 >$P/stage`, leave the charger in, and restart at the end (the user agrees first).

   | Seen | Meaning | Next |
   |---|---|---|
   | `DRAM_PLL` is different in about half of the runs | Candidate 1, and the assumption of 0410 is right | Step 5 |
   | `DRAM_PLL` stays different or never changes | The assumption is wrong | Correct `dvfsrc_scale_match_dram()` |
   | A register of the SPM is different and was not in step 3 | Candidate 1, not repaired by 0410 | No deep sleep. A new study of that register |
   | 0 different in all runs | The state is not in these registers | Step 5, more care in step 7 |

5. **Kernel with 0410, awake:** step 4 again, with `cat $V/scale_state` and `dmesg`. Pass: 0 different after each `echo 0`, and the screen shows no fault in the three level changes.
6. **Light sleep** with `scale=2 scale_dram=6`, `scale_deep=0`, on battery, 30 s. Pass: `no stage 3 in this sleep`, `stage 2`, awake by the power key, `scale` works again.
7. **Deep sleep,** only after 5 and 6: `scale=2 scale_dram=6 scale_deep=1`, then one more part of the chip off at a time with `sleep/infra-step.sh -d <label> wake_timer=8 …`. The service
   `tb375fc-deep-sleep` must be off for it, because its hook sets the same switches. Three passes before the next line:
   1. `infra_sleep=0`: the memory goes off, VCORE stays on.
   2. `infra_sleep=1`: INFRA goes off too.
   3. `infra_sleep=2`: VCORE goes off too, `released 0x1f`. This is the state of the restart.
8. **The same order as at the restart:** monitor on, power key, a failed sleep, dock out, power key. Then ten sleeps with the service on, then one night.

If step 7 restarts the tablet, the last line that passed names the part, and step 1 names the supply. The marks of `crumbs` survive a watchdog, not a switch-off by the PMIC.
Take back at any time: `echo 0 >$V/scale` and a restart.

## Risk

- **Steps 1 to 6:** low. No sleep in the state of the restart. Step 4 does only what the measurement of 17:08 did.
- **Step 7:** a restart, and data that is not saved is lost. A PMIC switch-off is a protection and the tablet started again after it. That it never does harm is not proven.
- **0410 on, scaling never used:** no change of a register, so the risk is a fault in the code only.

## Checks that ran

- Kernel tree `-18`: `mtk-dvfsrc.ko` and `mt6897-sleep.o` with `W=1`, no compiler warning. `modpost` does not know the new symbol `mt6897_sleep_no_deep` until `vmlinux` is built with it.
- `scripts/kernel-test/dvfsrc-model/run.sh`: 0 failed. **The model has the assumption about the PLL built in,** so it proves the steps, not the hardware.
- `sleep/dvfsstate`: compiled for `-18` with `W=1`, never loaded. Build: `sleep/build.sh`, or in a job of `scripts/vm-job.sh`.
- Not run: `sparse`, a full kernel build, anything on the tablet.
