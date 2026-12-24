# MT6897: why the tablet does not wake up with INFRA off

Source study of 2026-12-24, without the tablet. Each claim is a **fact** (seen in a source or in a log) or an **inference**. The kernel part
is in `source`, branch `job/infra`: patches 0340 to 0345, all off by default, compiled, **never run on hardware**.

Sources: `V` = `kernel/kernel_device_modules-6.1` of the public OnePlus tree for MT6897 (commit `76792af`). `T` = `plat/mediatek` of public
Arm TF-A (commit `87cc230`). TF-A has no MT6897. The nearest chips there are MT8189, MT8188 and MT8196, so what `T` shows is only an
inference for this tablet.

## Result

- **The cause was found later on 2026-12-24, and it is none of the six below:** the AI processor (APU) never ran, so it never answers the SPM, and the SPM waits without a limit.
  Cause 2 was the nearest: a step of INFRA off that does not end. See [`power.md`](../issues/power.md), "INFRA, 26 MHz and VCORE off".
- The rest of this file is the state before that. The six candidates and the tests:
- **The common factor of the five resets is INFRA off,** not 26 MHz or VCORE. In the three runs with resource 1 masked, UART3 still held 26M,
  PMIC and VCORE (fact). With the UART3 clock off, all requests of UART3 go, INFRA too (fact).
- **Most probable: no CPU comes back at all.** The crash dumps say "all CPUs off", no bus timeout, and the SSPM is idle (fact). So a
  register that Linux forgot to restore is not the first cause: no Linux code has run yet (inference).
- **First test:** keep the MCUPM on while INFRA goes off (`flagset 0x4`). It needs no new kernel.

## Ranked causes

| # | Cause | For it | Against it | Test |
|---|---|---|---|---|
| 1 | The MCUPM, which switches the CPUs on, goes off with INFRA and does not come back | Its firmware waits at start for a time base from the kernel, and EL3 refuses CPU states until then (fact, seen here). The SPM has the flag `DISABLE_MCUPM_PDN` and a step `MCUPM_RESTORE` (fact, `lpm_spm_comm.h:72`). The vendor kernel writes the time base again around each sleep, ours only at probe (fact, `V/drivers/misc/mediatek/mcupm/v2/mcupm_timesync.c:207`). MT8196 keeps the MCUPM on in suspend (fact, `T/drivers/spm/mt8196/mt_spm_suspend.c`) | MT8189 lets it go off in its normal suspend (fact). Not known if it goes off on MT6897 | flag `0x4`, then `sleep_sync=1` |
| 2 | The SPM firmware stops in a step of INFRA off or on: power, bus clock, SRAM, AXI to 26 MHz | Each step has its own flag and its own footprint bit (fact). A bus master that is still active stops such a step | No name for the master | flags `0x1`, `0x80`; flags1 `0x1`, `0x100000`, `0x200000` |
| 3 | The SPM sleeps well, but the wake-up event does not reach it | The retained interrupts are not sent (fact) | The RTC alarm comes through SPMI and EINT, which are in the always-on VLP part (inference). It works with INFRA on | `wake_timer=8`: the timer is inside the SPM |
| 4 | EL3 works on UART0 while its clock is off | TF-A saves and restores UART0 around the suspend, and warns "uart not support will crash when infra off" (fact, `T/drivers/spm/mt8189/mt_spm_conservation.c:218`). `clkoff` had UART0 off in all five resets (fact) | The same save and restore also runs in the good sleeps (inference) | `CLKOFF=7935` |
| 5 | The boot setup of the stock kernel is missing | 15 retained interrupts, 8 resources, 3 sleep levels are never sent (fact) | The values are defaults: `SET` with 0 for each resource and level | `boot_setup=1`, `2`, `4` |
| 6 | The DEVAPC or other registers of INFRA are lost | Stock saves and restores them (fact, `devapc-mtk-multi-ao.c:1760`) | They matter only after a CPU is back | `devapc_restore=1` |

All six are inferences as a cause.

## The two facts to explain

- **`released 0x1c` wakes, INFRA does not.** Resources 2 to 4 are SYSPLL, APSRC/EMI and DDREN. The SPM handles them without a change
  to the power of the bus. Resource 1 adds the steps of the INFRA sequence. In the footprints they are bits 2 and 3 of `0x978` and bits 5, 6, 15 and 16 of
  `0x97c`. No good sleep of this tablet has done them (inference).
- **UART3 clock off resets too.** The SPM reads a running UART clock as a request for every resource. With the clock off, the request for
  INFRA goes as well. So it is the same failure, not a second one (inference).
- **The failed read of `0x10207000` by `0x6c6`.** The vendor table maps this master to `SSPM_M` (fact). TF-A sends the SSPM a message at the
  entry of a suspend (fact for MT8192, `mt_spm_rc_bus26m.c:191`), so work of the SSPM in that second is normal. The read shows an access
  violation, or an access to a part that has no power. It is not known if a good sleep has it too. **It does not prove a cause.**
- **`SPM_reboot` as boot reason does not prove the armed watchdog.** TF-A for MT8189 also sets a watchdog inside the SPM, at the wake-up timer plus 30 s (fact,
  `mt_spm_internal.c:772`). Compare the time from the entry to the reset with 31 s, and read the reset reason (patch 0345).

## Stock against BuntOS around a sleep

| Part | Stock | BuntOS | Loses its state with INFRA? |
|---|---|---|---|
| Retained interrupts (`lpm_irqremain.c`) | sent at boot | missing, **0342** | the GIC side is in EL3 |
| Resource control, sleep levels (`lpm_resource_ctrl.c`, `lpm_rc.c`) | sent at boot | missing, **0342** | no |
| DEVAPC (`devapc-mt6897.c:628`) | save and restore, noirq | missing, **0343** | yes: INFRA, INFRA1, PERI_PAR. Stock also restores VLP |
| MCUPM time base | written at suspend and resume | only at probe, **0344** | not known |
| SSPM time base | written at suspend and resume | missing, no patch | the SSPM is in VLP (inference) |
| `VALIDATE_PWR_STATE_CTRL` (`lpm_plat.c:70`) | sent | missing, no patch | effect not known |
| `cpupm` SRAM `0x11b000` | cleared at boot | missing, no patch | it holds statistics (inference) |
| EINT and pin control | only the wake masks, noirq | the same | VLP, no |
| CIRQ | syscore operations, which do not run in s2idle | the same | EL3 does it |
| SCP | optional messages at suspend | no messages | no |
| LVTS, SRCLKEN_RC, clock buffer | callbacks only log | none needed | no |
| UART | nothing for INFRA | the same | EL3 saves UART0 and UART1 |
| Keypad, PMIC, SPMI, system timer, watchdog | no restore | the same | VLP, no (inference) |

`infracfg` clocks, the command queue and the IOMMU have no restore for INFRA off in the stock clock, SSPM, MCUPM and SCP drivers that were read.
The display side went off and came back in the good sleeps.

## What else holds 26 MHz, PMIC and VCORE

- **`suspend` (0) in SRCLKEN_RC is the request of the SPM itself** (inference). It stays while one resource needs 26 MHz, and UART3 holds
  resource 0 (26M, PMIC, VCORE). So it must go only after `infra_sleep=2`.
- **EL3 can ask too.** MT8189 sets `reg_spm_vcore_req = 1` for the suspend (fact, `mt_spm_suspend.c:81`). For MT6897 the fields 21, 22, 23 and
  27 of `SUSPEND_PWR_CTRL` show it. Read them with `spmlog` (step 1 below).
- **Bluetooth:** with its driver loaded, connsys asks for 26 MHz (fact, measured on `-10`).
- **Long sleeps:** the SPM timer of MT8189 is 5370 s (fact), so a sleep can wake each 89.5 minutes (inference). Field 8 shows the value here.

## The patches

All parameters are in `/sys/module/mt6897_sleep/parameters/`, except `sleep_sync`. They work only at stage 3, except `sleep_sync` and `boot_setup`.

| Patch | Switch | What it does |
|---|---|---|
| 0340 | `infra_sleep` = 1 or 2 | With `mem_sleep`: UART3 may not hold INFRA (1), and also 26M, PMIC, VCORE (2). `released` in `dmesg` becomes `0x1e` or `0x1f` |
| 0341 | `pcm_flags_set`, `pcm_flags1_set` | More SPM flags for one sleep, taken back after it |
| 0341 | `wake_timer` = 1 to 600 | The SPM wakes the CPUs after this many seconds |
| 0342 | `boot_setup` = 1, 2, 4 or a sum | Retained interrupts, resource control, sleep levels. Stays until a restart |
| 0343 | `devapc_restore` = 1 | Saves and restores four DEVAPC parts. Prints how many masks were lost: above 0 means that INFRA was really off |
| 0344 | `/sys/module/mtk_mcupm/parameters/sleep_sync` = 1 | Writes the MCUPM time base before and after a sleep |
| 0345 | `crumbs` = 1 or 2 | Marks that survive a reset, see below |

With all of them at the default, a sleep makes the same firmware calls and register writes as `-11`. At boot, 0345 reads nine registers and
writes none.

## Better evidence for a failed wake-up

The kernel log cannot show it: the last line is written before the CPUs go to EL3. 0345 writes marks to the last page of the pstore memory
(`0x4816f000`), and that memory survives the watchdog. `crumbs=1` after the restart prints them.

| Marks of the failed sleep | Meaning |
|---|---|
| no CPU has `out` above its last good value | No CPU came back from EL3: causes 1 to 4 |
| one CPU has `out` = `in`, but `done` is lower | Linux ran and stopped in the CPU restore |
| `done` = `in` on one CPU, "DID NOT END" | Linux stopped later, in the resume of a driver: cause 6, or see the log |

| SPM register, `at boot` lines | Meaning |
|---|---|
| `0x978` bit 3 without bit 2 | INFRA went to sleep and did not wake |
| `0x978` bit 9 without bit 8 | the same for VCORE |
| `0x97c` bit 5 without bit 6 | INFRA power went off and not on |
| `0x97c` bit 15 without bit 16 | the bus clock went off and not on |
| `0x97c` bit 29 | the SPM restored the MCUPM |
| `0x634` | wake-up event: bit 0 SPM timer, bit 6 EINT, bit 18 system timer |

The bootloader can change these registers before Linux reads them. That is not known, so check it once after a good sleep and a normal restart.
`crumbs=2` also prints the latches `0x8d4` to `0x99c`, where the SPM keeps its state at a watchdog reset.

## Test ladder

Ask the user before each step. **Each failed step restarts the tablet:** open apps close.

**For all steps:** on battery, no cable, no dock, work saved, no other thread measures. Commands run as root. The service of `sleep/deep/` must be off
(`systemctl disable tb375fc-deep-sleep`, then a restart), because it switches the same parameters and counts the resets as its own failures.

- **PREP**, after each restart: `cd /home/ray/Projects/buntos_tablet && sleep/prep.sh && insmod /var/lib/sleep-log/$(uname -r)/lpmset.ko`
- **SLEEP**: `sleep/auto-test.sh --detach step k9-stage3-noradio`. 15 s, radios off, stage 3. It arms the watchdog for 31 s.
- **RESULT**: `sleep/auto-test.sh last`. Pass: `PASSED`. Fail: no answer over SSH, a restart after about 31 s, and `auto-latest/state` stays at
  `pre-suspend`.
- **Undo** for each step: a restart. All switches are gone after it.

### Part A: kernel `-11`, no new build

`D=/sys/kernel/debug`. After a pass, go to the next step without PREP. After a reset, do PREP first.

1. **Control and readings.** PREP, SLEEP, RESULT. Expected: pass, `released 0x1c`. Then read the fields, and keep the output:
   ```sh
   for q in "2 0 0" "2 4 0" "2 8 0" "2 12 0" "2 21 0" "2 22 0" "2 23 0" "2 27 0"; do echo "$q" >$D/spmlog/get; echo "$q = $(cat $D/spmlog/get)"; done
   grep -E '^\[|^spm (634|978|97c) ' "$(ls -t /var/lib/sleep-log/state-* | head -1)"
   tr ' ' '\n' </proc/cmdline | grep -i ramoops; grep -i 'ramoops\|48090000' /proc/iomem
   ```
2. **MCUPM stays on, INFRA off.** `echo "flagset 0x4" >$D/lpmset; echo "peri 1 0x7ffed" >$D/lpmset`, SLEEP, RESULT. A pass with bit 5 of `0x97c`
   set (INFRA went off) points to cause 1. A pass without that bit says only that INFRA stayed on.
3. **INFRA power stays on, request gone.** `echo "flagset 0x1" >$D/lpmset; echo "peri 1 0x7ffed" >$D/lpmset`, SLEEP, RESULT. Expected: pass. Then the power-off
   itself matters. A reset means that another step of the sequence is the problem.
4. **Only if step 3 resets: the bus clock stays on too.** The same with `flagset 0x81`.
5. **UART0 clock on.** After a restart: PREP with `CLKOFF=7935` in front of `sleep/prep.sh`, then `echo "peri 1 0x7ffed" >$D/lpmset`, SLEEP, RESULT.
   A pass points to cause 4.

### Part B: a kernel with 0340 to 0345

`P=/sys/module/mt6897_sleep/parameters`. `lpmset` is not needed here. **After each reset:** `dmesg` after `echo 2 >$P/crumbs` is the evidence. Save it,
then do PREP.

6. **Nothing changed.** One normal sleep and the control of step 1. Expected: pass, `released 0x1c`, and no new lines from `mt6897-sleep`.
7. **Marks work.** PREP, `echo 1 >$P/crumbs`, SLEEP, `dmesg | grep mt6897-sleep`. Expected: pass and a line `wake …, timer …, footprints …`. Then a normal restart by the user, and
   `echo 2 >$P/crumbs`. Expected: `marks: sleep 1 ended` and the same footprints as before the restart.
8. **The SPM timer works.** PREP, `echo 1 >$P/crumbs; echo 8 >$P/wake_timer`, then `sleep/auto-test.sh --detach --secs 20 step k9-stage3-noradio`. Expected: awake after 8 s, bit 0 in
   `wake`. The runner then says `woke 12s before the alarm` and stops: here that is the pass.
9. **INFRA off with the timer.** As step 8, and `echo 1 >$P/infra_sleep`. Awake after 8 s: cause 3. A reset: read the marks, they give the next step.
10. **MCUPM time base.** PREP, `echo 1 >$P/crumbs; echo 1 >$P/infra_sleep; echo 1 >/sys/module/mtk_mcupm/parameters/sleep_sync`, SLEEP.
11. **One flag per sleep,** with `crumbs` and `infra_sleep` at 1: `pcm_flags_set` `0x4`, `0x1`, `0x80`; then with it at 0, `pcm_flags1_set` `0x1`, `0x100000`, `0x200000`. The
    first one that passes names the step that fails.
12. **Boot setup,** with `crumbs` and `infra_sleep` at 1: `echo 1 >$P/boot_setup`, SLEEP. Then 2, then 4. Each `firmware says` must be 0 or more. Below 0: the
    firmware does not know the call.
13. **DEVAPC.** First alone, with `infra_sleep` at 0: `echo 1 >$P/devapc_restore`, SLEEP. Expected: pass, `0 masks were lost`. Then with `infra_sleep` at 1. Use it also in the first sleep that passes with INFRA off: `masks were lost` above 0 proves that INFRA was off.
14. **26 MHz and VCORE,** only after a pass with `infra_sleep` = 1: `echo 2 >$P/infra_sleep`, SLEEP. Expected: `released 0x1f`, and `suspend 26m` and `vcore` count up in
    the report.
15. **Long sleep,** after three passes of step 14: `touch /run/radio-off-test; sleep/auto-test.sh --detach soak 1800`. **No watchdog here.** If it does not wake, the user holds the power key
    and a volume key. So the user must be near.

## Risks

- `boot_setup` changes the lists of EL3 for all idle states, also awake. Only a restart takes it back.
- `devapc_restore` reads and writes registers of the access checks. If EL3 forbids this to Linux, the kernel stops with an SError. So step 13 tests it with INFRA on first.
- `pcm_flags*` are test values. Use only the ones above: other bits change the voltage and the memory frequency.
- `crumbs` uses memory of pstore. It refuses the address if Linux uses that page itself. Step 1 shows if the area is where it is expected.
