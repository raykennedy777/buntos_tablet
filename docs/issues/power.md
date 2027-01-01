# Sleep and battery

## Sleep uses too much power

- **State:** solved, one longer measurement is left. The baseline was **162 mA** (2026-12-23). Since 2026-12-24 23:07 each sleep on battery switches everything off
  (`sleep/deep/`): memory, SYSPLL, INFRA, 26 MHz and VCORE.
- **First night (2026-12-24 23:50 to 06:16, 23129 s in one piece, kernel `-13`): 16 mAh by the gauge, 2.5 mA.** VCORE was off for more than 99.9 % of the time. The gauge does not see a
  small current and corrects itself later in one jump, up to 40 mAh seen. 6 minutes after the wake-up, with the screen on, it had counted 80 mAh in all. So the real current is
  **at most about 12 mA**, or at least 4 weeks of standby. A sleep of some days gives the exact value.
- **Second long sleep (2026-12-25 08:25 to 09:42, 4653 s in one piece, kernel `-13`, login screen, unplugged): 16 mAh by the gauge, 12 mA, `released 0x1f`.**
  The gauge corrects itself in jumps, so 78 minutes are too short for an exact value. Both long sleeps together: 32 mAh in 27782 s, 4.1 mA.
- **Second night (2026-12-25 22:10 to 06:10, 28791 s in one piece, kernel `-21`, memory scaling on): 106 mAh with 2 minutes of screen, about 11 to 13 mA.**
  A measurement of 1 to 2 days is still necessary for the exact value.
- **Longest sleep (2026-12-26 06:20 to 19:30, 47394 s in one piece, kernel `-21`, memory scaling on): 169 mAh, 12 to 13 mA.** VCORE was off for more than 99.99 % of the time.
- **Third night, closed on 2026-12-30, probably a jump of the gauge (2026-12-26 22:37 to 2026-12-27 06:20, 27769 s in one piece, same start of the tablet): 232 mAh, 30 mA.** About 130 mAh more than expected.
  - VCORE was off for more than 99.99 % of the time, all registers of memory scaling were as before, 0 repairs. So memory scaling is probably not the cause.
  - **Suspect 1, not proven:** a part that the SPM counters do not show stayed on. Between the two sleeps, GPS (20:25 to 21:23) and the NPU (22:01 to 22:09) were
    tested for the first time. Both reported a clean power-off ([gps.md](gps.md), [npu.md](npu.md)). The compositor was also replaced and restarted (22:27, 22:34).
  - **Suspect 2, more probable, not proven:** the gauge corrected itself in the sleep. In the four long sleeps the loss follows the difference between the raw charge
    (as % of `charge_full`) and the shown %, not the time. All of them end at almost the same difference. Only four points, and the shown % is rounded:

    | Sleep | Time | Loss | Difference before | After |
    |---|---|---|---|---|
    | 2026-12-25 22:10 | 8.0 h | 85 mAh | +0.3 | -0.7 |
    | 2026-12-26 06:20 | 13.2 h | 169 mAh | +0.9 | -1.0 |
    | 2026-12-26 22:37 | 7.7 h | 232 mAh | +1.9 | -0.8 |
    | 2026-12-28 11:14 | 2.7 h | 174 mAh | +1.5 | -0.6 |

    **The fourth point (2026-12-28 11:14 to 13:57, 9775 s, new `bunt-comp`, the first long sleep after a restart) reads 64 mA,** but VCORE was off for 9773 of 9775 s,
    `released 0x1f`, 0 repairs. It is also the shortest of the four, so a constant leak does not explain the table.
    The sleep of 2026-12-27 09:20 (8399 s, VCORE off all the time, no charger at the start or end) **gained 186 mAh**: a jump of the gauge in a deep sleep, in the other direction.
    So 12 to 13 mA is not exact either. The shown % stands still in every sleep, so "60 % before and after" proves nothing.
    **Correction (2026-12-28): this table proves neither suspect.** The shown % stands still in a sleep, so the change of the difference is the loss itself, as % of `charge_full`.
    The same numbers come out for a leak and for a jump. The voltage of the rested battery does not depend on it: [gps.md](gps.md#current-of-the-night).
  - **Two sleeps of 20 s after GPS (2026-12-28 16:55), one with GPS open at the start:** both `released 0x1f`, VCORE off for 99.9 % or more. This shows no part that the SPM counters see. The
    current of a night is in the next point.
  - **GPS is not the cause (2026-12-29).** The night of 2026-12-28 22:30 to 06:43 (29577 s in one piece, after 11 GPS runs, no NPU in that start) took about 6 mA by the voltage of the rested
    battery, below 18 mA in any case ([gps.md](gps.md#current-of-the-night)). The gauge went **up** by 56 mAh in it, so a gauge jump explains the 30 mA too. Not excluded: the NPU.
  - **Against suspect 1:** before the sleep both radios and all their rails went off (`radios 0x0`), and awake `VAPU` (`0-08 vbuck1`) is off and `vsram-apu` is in the mode
    `idle`. Not excluded: a register that is always on.
  - **First deep sleep on `-22` is good (2026-12-29 18:21 to 18:30, 523 s, cover closed):** `released 0x1f`, 26 MHz and VCORE off for 522.6 s, 0 failures, Wi-Fi and Bluetooth back, memory scaling on 5 s later. GPS had run before it in this start.
  - **Normal night on `-22`, no NPU in that start (2026-12-29 22:24 to 2026-12-30 06:57, 30794 s in one piece): 96 mAh by the gauge, 11 mA.** `released 0x1f`, VCORE off for 30792 s, 0 repairs.
    GPS had run before it. Rested battery after it: 4306 mV. Before it 4303 mV at 230 mA, so about 4309 mV without load (27 mOhm from two loads), not fully rested. A full battery
    rests at 4322 mV, so the drop was 16 mV at most: at most 16 mA with 0.12 mV per mAh. This is the comparison for the NPU night.
  - **The NPU is not the cause (2026-12-30).** Sleep of 07:12 to 14:05 (24788 s in one piece, `-22`, after 15 starts of the NPU, `mtk_apu` still loaded): **69 mAh by the gauge, 10 mA,** `released 0x1f`,
    VCORE off for 24786 s, 0 repairs. By the voltage: about 4288 mV before it (4279 mV at 356 mA, 27 mOhm), 4287 mV rested after it. 30 mA would be 207 mAh and a drop of 25 mV or more.
    GPS had power for 0.15 s in that start, by a mistake (the debug file `probe_test`).
  - **So the 30 mA never came back,** not after GPS (6 mA), not on a normal night (11 mA), not after the NPU (10 mA). A jump of the gauge is the most probable cause. Not proven: that night cannot be repeated.
  - **First night on `-24` is good (2026-12-31 00:10 to 06:39, 23326 s in one piece, dock out 7 s before it):** `released 0x1f`, 26 MHz and VCORE off for 23325 s, no fault.
    A second sleep from 07:01 to 08:44 (6187 s) is the same, VCORE off for 6186.9 s. It needed 1 repair of the memory scaling registers, then `registers as before, stage 3 allowed`.
    The gauge says 6 mAh and 0 mAh. The battery was full in both, and the gauge jumps, so this gives **no value for the current**. The voltage of the rested battery was not read.
  - **Warnings of the USB gadget in the light sleep on a charger (seen 2026-12-30, from 2026-12-29 evening on `-22`):** `WARNING: drivers/usb/gadget/composite.c:1575 at composite_setup_complete`,
    `unknown request`, 31 times. Each brief wake-up (each 10 s) makes `buntos-usb-gadg` turn the gadget off and on, and `mtu3_gadget_stop()` gives back a request that the
    composite driver no longer knows. No crash, none in a sleep on battery. Not examined; whether `-21` had it is not known. A `grep` for faults must not be hidden by the `[TZ_LOG]` lines.
  - **`sleep/gauge-series.sh` does not fit this kernel and service:** it looks for `take back ok` in `dmesg`, which is gone after some hours, and the hook of
    `tb375fc-deep-sleep` loads the radios again after each sleep. 5 sleeps of 600 s are also too short: 12 and 30 mA differ by only 15 mAh.
- The rest of this section is the way to that result.
- **Baseline:** 06:23:46 to 06:53:21, 1775 s, 80 mAh from the gauge (8929 to 8849),
  screen off, no cable, kernel `7.2.12-tb375fc-2`. That is about 15 % of the battery in
  8 hours. It is one sleep, just after a full charge.
  - Each CPU entered the idle state one time and stayed there until the power key. So
    wake-ups of the CPUs are not the cause.
  - All firmware counters stayed 0, also the one for "CPUs asleep" of the suspend
    scenario. The firmware does not see a system sleep. That supports the test of
    `stocksleep` first.
  - PLL votes and display domain votes at the last reading before the sleep: `0x7` and
    `0x79`.
  - After the sleep: screen on, fingerprint matched after 1 s, Wi-Fi connected after 8 s.
- **Known from upstream**
  ([issue 56](https://github.com/blackmallangcow/buntos-TB375FC/issues/56), the
  same model): 132 mA asleep over a night, 119 mA in the best test, about 270 mA
  awake with the screen off. Android on the same chip is said to use 10–20 mA.
- **Cause, as far as known:** the CPUs sleep, but the rest of the chip does not.
  The 26 MHz clock and the core voltage never go off. The kernel holds the display
  power domains (patch 0188) and `univpll` (patch 0187) on, because the hardware
  voter does not complete their switch-off and the tablet then restarts.
- **Seen here, awake:** the firmware counters for deep sleep are all 0. PLL votes
  `0xf`, display domain votes `0x79`, `0xf90` = `0x6`.
- **Different from Android:** Linux asks the firmware for `0x01010001`
  (cluster-off). Android asks for `0x020180ff` and brackets it with a call on each
  CPU.
- **Research:** [`docs/research/mt6897-suspend-hwv.md`](../research/mt6897-suspend-hwv.md)
  compares the stock and the BuntOS code and gives a test order. Nothing in it was
  tried on hardware.
- **Votes that count as done too early:** the stock kernel waits until a vote of a
  mux or gate shows, then for "done". BuntOS did not wait for the first part for the
  muxes and for three peripheral gates. `patches/0024-*` (kernel patch 0279)
  adds it. This may be why the voter does not release `univpll`; that is not proven,
  so 0187 stays. It is in kernel `-5`, which runs since 2026-12-23.
- **Next:** the [test plan](#test-plan-for-sleep).
- **Danger:** a write to a vote slot of another processor restarts the tablet
  after about 30 seconds (upstream, `0xEC4`/`0xECC`/`0xED4`). A failed switch-off
  of a display domain does the same.

## Only the first sleep after a start is deep

- **State:** **works around it since 2026-12-28** (proposal 1), tested after a restart. Left: the current of a long sleep, and proposal 2 for the next kernel.
- **Test passed (2026-12-28, start 10:56):** at the boot `waits for the first deep sleep of this start`. Sleep 1 (10:58, 64 s): stage 3, `released 0x1f`. Scaling on 5 s after it.
  Sleep 2 (10:59, 64 s): `registers as before, 0 repairs, stage 3 allowed`, `released 0x1f`. Command 21 was now different directly after the sleep and normal again later, as in the long start.
- **Seen:** 2026-12-28 09:31 to 10:48, no video, display off: 142 mAh in 4610 s, **110 mA**. The log says `before the sleep: voltage command 21 is not as before`, then
  `registers NOT as before, 0 repairs, stage 3 not allowed`, and `stage 2 … released 0x0`. The sleep before it in the same start (09:17) was deep.
- **Cause (from the logs of two starts; the test above agrees):** the check of patch 0410 compares with the values from before the first use of memory scaling. The first deep sleep of a start
  changes voltage command 21 for good. So the check fails if scaling was used before that first deep sleep, and then it refuses each later one.

  | Start | Deep sleeps before the first use | Command 21 directly after a deep sleep | Later deep sleeps |
  |---|---|---|---|
  | 2026-12-25 19:55 | 3 | different, normal again 0.5 s later | allowed, more than 50 |
  | 2026-12-28 07:15 | 0 | the same as at the start | refused, 1 of 1 |

  The service `tb375fc-memory-scale` starts scaling at the boot, so this is the normal case after each restart. The long start before had it switched on by hand, after three sleeps.
- **Not the cause:** the decoder modules of 2026-12-28. They do not write these registers.
- **Proposal 1, installed, without a new kernel:** `scripts/memory-scale/` starts scaling only 5 s after the first deep sleep of a start (sleep hook `tb375fc-memory-scale`). Until then the
  memory stays fast, which costs more power while awake. `scripts/memory-scale/test.sh` tests the rule with simulated files.
- **Proposal 2, for the next kernel:** 0410 takes command 21 again after the first good deep sleep (1 s after the wake-up). What command 21 sets is not known: find that out first.
- **Test:** after a restart, two sleeps on battery, 30 s awake between them. Both must log `stage 3` and `released 0x1f`, the second also `registers as before … stage 3 allowed`.
  Between them `cat /sys/module/mtk_dvfsrc/parameters/scale` must be `2`.

## A sleep with a video open keeps the display hardware on

- **State:** **open**, a fix is installed (`patches/0123`, 457 tests pass, 2026-12-28 11:11). Not tested on the tablet yet.
- **Seen:** the night of 2026-12-27 23:56 to 06:40 took 415 mAh in 24233 s: **61 mA**. The other long sleeps took 12 to 30 mA.
- **Cause:** the four display domains stayed on for the whole sleep.
  - 23:56:47 `the built-in screen gets dark (the video decoder needs the display)`: the compositor only switched the backlight off.
  - 23:56:51 `the display is still on: its power stays on in this sleep`: the hook `tb375fc-display-power` waited 3 s, then held the domains, as it should. Without that the tablet resets.
  - The votes for the display domains (`hwv 0198`) read `0x79` in that sleep. In the good sleep of 2026-12-28 09:17 they read `0x01`.
  - So VCORE and the 26 MHz clock stayed on for the whole sleep: their counters (`stat suspend vcore` and `26m`) did not move. The CPUs slept all the time (`ap`, +24230 s).
  - No other long sleep has these lines. So they do not explain the night with 30 mA.
- **Rule in the code:** `Media::needs_display()` in `src/comp/src/media.rs` is true while the decoder has power, **and also while Firefox, Helium, Chromium or an Electron app has a
  media player on the session bus. A paused video is enough.** That rule is right for music with a dark screen. For a sleep it is not needed: `idle_blank()` uses it there too, but
  systemd freezes all programs of the user, so nothing can start the decoder.
- **Not proven:** that this is all of the 49 mA more. A sleep of 2 hours or more with a paused video, against one without, shows it.
- **Until the test is good:** close pages with a video before the power key. A pause is not enough.
- **Measured (2026-12-28, Helium, YouTube 1080p):** 10.3 s after a pause Helium gives the decoder back. Its media player stays on the session bus until the tab closes.
  So only the media player keeps the display on in most cases. At 480p Helium decodes in software.
- **Fix (`idle.rs`, `media.rs`, `udev.rs`):**
  - In a sleep the screen goes off if the decoder is stopped and no player of `DECODES_LATER` plays. No player gets a pause.
  - If the decoder still runs, the power key, the cover and the idle clock wait for it in the dark, 20 s at most. If it runs on, the sleep starts with a dark screen, as before.
  - A wake-up with a closed cover brings the dark screen back, because a media key can start the player then.
- **Limits:** "Sleep" in the power menu does not wait: less than 10 s after a pause the display stays on in that sleep. A browser that starts a video by itself in the first moment after
  the wake-up, before the screen is on, could reset the tablet. A browser without a media player had that risk before too.
- **Test on the tablet, on battery, work saved:** (1) pause a 1080p video, wait 15 s, power key, 60 s, wake, play. (2) The same with the power key 3 s after the pause: dark at once, asleep
  about 10 s later. (3) Pause, close the cover, open it after 60 s. Good: `released 0x1f`, no line `the display is still on`, `stat suspend vcore` goes up, the picture is back.

## Test plan for sleep

**Conditions for each test:** the user agrees, the USB cable and the dock are out, no
agent works, and open work is saved. Wake the tablet with the power key.

**Way back:** a restart removes a module. A frozen tablet does not restart by itself,
because the watchdog stops in sleep (0184): hold the power key and a volume key until it
restarts. Which volume key is not checked.

Each step first sleeps for 1 minute, then for 30 to 60 minutes. Build the modules with
`sleep/build.sh` and load them with `insmod` as root.

1. **Baseline.** Done, 162 mA. For each later sleep, read `/var/lib/sleep-log/log`, the
   newest `state-*` file and the journal. Check that Wi-Fi, the fingerprint reader and the
   screen came back.
2. **`clkoff.ko`** (was `plloff`): done awake on 2026-12-23, see step 5. No gain
   in a sleep.
3. **`stocksleep.ko stage=1`:** the call on each CPU, same idle state. Loaded on
   2026-12-23 at 06:57, before step 2. At 06:59:21 one sleep of 20 ms, ended by the
   power key: each CPU entered one time, no refusal, normal return, counters still 0. Too
   short for a result. T3 Code had blocked the sleep for the first minute.
   - **07:05:32 to 07:25:49: 1217 s, 46 mAh, 136 mA**, against 162 mA in the baseline. The
     gain is **not proven**: it is one sleep of each kind, at a different charge (8658
     against 8929 mAh), and upstream measured 132 to 156 mA without this change.
   - All firmware counters are still 0, so the firmware does not count this as a system
     sleep either. No call was refused. The votes are the same as in the baseline.
   - Screen, fingerprint reader (1 s) and Wi-Fi (7 s) came back.
   - To prove the gain, sleep again with stage 0 and stage 1 in the same boot.
4. **`stage=2`** (after a restart; load with `stage=3`, then set the parameter to 2):
   also the interrupt of the power controller. Loaded on 2026-12-23 at 07:33; the
   firmware accepted the interrupt (GIC 352).
   - 07:34:50 to 07:39:12: 262 s, 10 mAh, about 137 mA (1 mAh is 14 mA here). No refusal,
     normal return, sleep counters still 0, the new interrupt never came.
5. **`stage=3`** (same boot, set the parameter to 3): also the state `0x020180ff`.
   - 2026-12-23 at 07:41:20: the tablet woke by itself after 0.34 s and returned normally.
     No freeze, no refusal.
   - **First time that the firmware counts a system sleep:** `suspend ap` 93 entries, 821
     ticks of 32 kHz (25 ms). The 26 MHz and core voltage counters stay 0.
   - **Cause of the wake-up:** SPM stored the reason `0x20` (`SPM_BK_WAKE_EVENT`, 0x634),
     which is `CONN2AP_SPM_WAKEUP_B`: Wi-Fi and Bluetooth. That signal was on just before
     each recorded sleep of this day, and it is on while the tablet is awake. The state
     `0x01010001` does not look at it, so the sleeps in stages 0 to 2 lasted.
   - **Why the signal is on, probable:** the drivers never give their part of the chip
     back to its firmware. For Bluetooth that is patch 0190, because the adapter did not
     come back after a sleep; for Wi-Fi, `mt7921_soc_fw_own()` does nothing.
   - Set back to stage 1 after the test, because with stage 3 the tablet does not stay
     asleep.
   - **Radios off, 07:46:18 to 07:55:41: 563 s in the deep state, 21 mAh, 134 mA.** With
     both drivers unloaded the signal went off (`0x820` to `0x800`). The tablet stayed in
     the state the whole time (18456963 ticks, 1 entry). The power key woke it (reason
     `0x40`, EINT). Wi-Fi, Bluetooth and the fingerprint reader came back.
   - **Result: the deep state alone saves nothing.** The 26 MHz and core voltage counters
     are still 0, because other parts still ask for them.
   - **Who asks, just before the sleep** (`sleep/spm-requests.py`; not masked):
     `CG_CHECK` (clocks that are on) for 26 MHz, infra, PMIC, VCORE and VRF18. `DISP0` for
     PMIC, VRF18, APSRC and EMI. `DISP1` for APSRC and EMI. `PERISYS`, `SSPM` and `MCUPM`
     for 26 MHz and more. `CG_CHECK` is the only one that asks for the core voltage. The
     CPUs are awake at that reading, so `MCUPM` and `PERISYS` can change later.
   - **What is behind `CG_CHECK`** (`HWCG` in the firmware, `sleep/spm-requests.py`). It is
     mostly power domains, not clocks: bit = (offset of `xxx_PWR_CON` - 0xE00) / 4.
     Checked: bit 1 (`CONN`) went off when the radio drivers were unloaded.

     | On before the sleep | Blocks | Why it is on |
     |---|---|---|
     | `DIS0`, `DIS1`, `OVL0`, `OVL1`, `MM_INFRA` | VCORE, 26 MHz, PMIC, infra, VRF18 | Patches 0153 and 0188 |
     | `DP_TX` | the same | On while awake with no display. Goes off by itself in the sleep (2026-12-23, 22:30) |
     | `ADSP_TOP` (audio processor) | VCORE, 26 MHz | From the bootloader. Our device tree does not list the domain; Android switches it off |
     | `EMI0`, `EMI1` (memory) | the same as the display | Normal while the CPUs run |
     | Group 2, bits 1 to 4 | VCORE, 26 MHz | PLLs. Bit 3 is `msdcpll` (tested). Bits 1, 2 and 4 are probably from `univpll`, `mmpll`, `tvdpll` and `imgpll`, which are all on |
     | Peripheral clocks | 26 MHz, PMIC, infra, memory | About 20 gates of `pericfg_ao` with no user: MSDC 1 and 2, SPI 3 to 7, PWM, UART 0 to 2. Android switches off all of them |

   - **So VCORE stays on until the display domains, `ADSP_TOP` and group 2 are off.** One
     change alone will probably save little.
   - **The reading came too early:** the recorder looked before the power domains go off.
     The new `spmlog` looks again when the last CPU goes to sleep (`[last]`).
     In its first sleep (08:22) the idle CPUs of the wake-up overwrote that reading, so it is
     not valid. Corrected, loaded and installed at 08:29. Not used in a sleep yet.
   - **Second opinion by Gemini Neon, 2026-12-23:** it found the power domains and
     `ADSP_TOP`. Its proposal to use syscore operations is wrong: s2idle does not call them.
   - **`clkoff`, awake, 2026-12-23 08:17:** all groups off (`mask` 16, 32, 64, 128, 256, 1,
     2, 4, 8, one at a time). The blocking peripheral bits went from `0x3be7c` to `0x20070`.
     After each group, storage, Wi-Fi, Bluetooth and the fingerprint service worked, with no
     kernel error. A sound stream of silence played after it, and its PLL came on again by
     itself. The user checked the touchscreen and the fingerprint reader: both work. Log: `/var/lib/sleep-log/clkoff-test`.
   - **Peripheral bits:** 1 to 3 are UART 0 to 2, 9 to 13 are SPI 3 to 7, 15 and 16 are
     MSDC 1 and 2 (tested). From the order, 4 is UART 3, 5 the backlight PWM, 6 SPI 0 and
     17 USB. These four are left. The PWM group has no bit.
   - **Trap:** `clk_summary` always shows `Y` for a PLL, also when it is off. `clkoff.ko
     mask=0` shows the real state: `msdcpll`, `adsppll`, `apll1` and `apll2` are off.
   - **Sleep with stage 3, radios off and these clocks off, 08:22:24 to 08:28:22: 358 s,
     14 mAh, 140 mA (130 to 150, because the gauge counts whole mAh).** No gain against 134
     mA. `suspend ap` rose by 11734504 ticks, all of the sleep. 26 MHz and VCORE stay 0. The
     requesters did not change. Before the sleep, bits 4 to 6 were left of the peripherals.
     Wi-Fi, Bluetooth and the fingerprint service came back.
   - **So the display domains and `ADSP_TOP` are next, and both need a new kernel.** A test
     with modules on this kernel has nothing more to give at low risk.
   - **Not tried:** `tvdpll` and `imgpll` have no user, but go through the hardware voter,
     which got stuck with `univpll` (patch 0187). Ask the user first.
6. **[The test kernel](#step-6-the-test-kernel)**, 0187 still in. A kernel without 0187 comes
   after it.

A step is a success if the current falls, or if the 26 MHz or core voltage counter is
more than 0. Record each result here, also a failure.

**Earlier attempts, no result:** on 2026-12-22 at 19:21 the tablet slept for about 1 s,
with the dock and charger, and returned normally. A scripted sleep at 23:37 did not
start: polkit did not permit it.

### Step 6: the test kernel

- **State:** in kernel `7.2.12-tb375fc-5`, which runs since 2026-12-23.
- **Read the display MMU bits before and after a display domain goes off and on.** They
  probably come up as 1, and nothing clears them. That can give a gray or black half of the
  screen ([research, step 4](../research/mt6897-disp-ovl-iommu.md#step-4-the-same-bits-around-a-power-cycle)).
  Reading them without power can hang the tablet, so ask the user first.
- **0279** (`patches/0024`): waits for each vote to show.
- **0280** (`patches/0025`): a test switch. No domain goes off that stayed on before, until a
  write to one of these. It logs the voter at each change, and votes again after a failed
  switch-off. The device tree gets the two ADSP domains and the parent of `DP_TX`.

| Switch (root) | Effect |
|---|---|
| `/sys/kernel/debug/mtk-power-test/always_on` | Lists the 5 domains. `<domain> 0`: may go off. `<domain> 1`: stays on |
| `/sys/kernel/debug/mtk-power-test/off` | `adsp-top-dormant`, then `adsp-ao`: goes off now. Never the other order |
| `/sys/module/mediatek_drm/parameters/keep_power` | `0`: the screen gives its domains back when it goes off, also awake |

**On the Mac:** done for `-5`. It replaces `-3` and `-4`, which load no modules. For a later kernel, [build it](../build.md#kernel) up to the package, and copy
the package to the tablet. The user installs it and restarts.

**On the tablet, before the restart** (`<n>` is the new build number):

1. In the build VM: `scripts/modules-vm.sh <n>`. It builds the fingerprint and sleep modules against the tree of that
   kernel, into `~/buntos-build/modules-<n>/`. Copy them to the tablet.
2. Copy `ffa-core`, `ffa-module`, `isee-ffa`, `gf_tee` and `tb375fc_fp_hw` to
   `/var/lib/tb375fc-fp/modules/7.2.12-tb375fc-<n>/`. Without them, only the password works.
3. Nothing for the deep sleep: kernels from `-14` on bring those modules (patch 0360).

- **For `-5`:** built on 2026-12-23, on the tablet in `~/buntos-build/modules-5/`. Loaded in QEMU only.
- **Do not use the older builds in `~/buntos-build/out-3/`.** They have the configuration of `-2`, and `-3`
  and later refuse them: `struct module` has 0x440 bytes there, 0x480 is right. `module-tree.sh` copies that old
  configuration, so it works only for a kernel with the same options.

**Shorter order (2026-12-23), 3 sleeps on kernel `-5`.** From the [plan by Neon](../research/mt6897-deep-sleep-plan.md), which has the
commands. The rules below stay the same.

1. Sleep 1: no switch. **Done on 2026-12-23, 22:30:52 to 22:37:45: 413 s, 19 mAh, 165 mA (157 to 174, whole mAh).** The same as the
   baseline of 162 mA, so kernel `-5` alone changes nothing. One kernel sleep, no wake-up, no refusal. Wi-Fi and the
   fingerprint reader came back. First valid `[last]` reading (`state-1798025452`), against the reading before the domains go off:
   - `DP_TX` goes off by itself. It needs no work.
   - All else stays: the four display domains, `MM_INFRA`, `ADSP_TOP`, PLL bits 1, 3 and 4.
   - The command queue (`GCE`) still asks for memory (`APSRC`), as Neon said. `MCUPM`, `SSPM`, `DISP0`, `DISP1` and `PERISYS` still ask too.
   - `0xf90` was 0 in this sleep, because videos had played before. PLL bit 2 was off with it, so bit 2 is probably `mmpll`.
2. Awake: ADSP off, then the four display domains, one at a time, with the screen off for 20 s each.
   - **ADSP: done on 2026-12-23 at 22:39.** `adsp-top-dormant`, then `adsp-ao`: both `off 0, is off`. Bits 12, 13 (`ADSP_INFRA`) and 14 are
     gone from `HWCG` group 0. After it, the speakers played without an error, the microphone recorded, and the bits stayed off. A
     restart turns the processor on again.
   - Display domains: `~/buntos-build/k5/power/disp.sh <domain>` on the tablet, one at a time.
   - **`ovl1-shutdown`: 2026-12-23 22:42. The voter works now; the picture memory path does not.** Off after the screen went off, on 27 s
     later, both `0`, no `off failed`. With the screen on again, `1e810000.iommu` reports read faults (`type=0x5`, `larb=0 port=1`)
     without a stop, about 100,000 interrupts each second. The right
     half of the screen is lost (seen by the user). Log: `~/buntos-build/k5/power/ovl1-dmesg.log`. The other three domains wait.
   - **The MMU bit theory does not explain it.** In the healthy state after a restart, bit 0 is already 1 on all 8 ports of the right
     half (`1460c`, `1460d`) and 0 on the left half (`1440c`, `1440d`), with a good picture and 0 faults. So the power cycle did not set
     these bits. With the fault, all 16 were cleared by hand (`larb.py fixall`): they read 0, the faults go on, also after the screen
     went off and on at 22:46 with the domain held on.
   - **What changed in `ovlsys1` (`0x14600000`), healthy to broken:** `0x0f4` `f500` to `3ffff000`, `0x0f8` 3 to 0, `0x308` 3 to 0, `0x524`
     `7510` to `7500`, and most clock gates closed (`0x100`, `0x110`, `0x1a0`). `mmsys0` and `mmsys1` differ only in values that also
     change on the healthy side. Not proven which one matters. The healthy values were read before any video.
     Files on the tablet: `~/buntos-build/k5/power/compare.txt`, `healthy/`, `broken-ovl1/`.
   - **Two reports, the same conclusion** ([Neon](../research/mt6897-ovl1-neon.md), [Astra](../research/mt6897-ovl1-astra.md)), 2026-12-23. The most
     probable cause (Astra: 65 %, not proven): the start-up firmware lets the right half read physical addresses, with a setting in a
     **secure** register that Linux cannot read. The power cycle resets it to "translate", and Linux has no mapping for the picture.
     - Checked: the faults come from `L20_P1_DISP1_OVL0_2L_RDMA0` (`iommu_port.h:3027`); the message shows a wrong larb.
     - Checked: the clock gates that are open match the clocks that the right half uses. So the closed ones are probably harmless.
     - Checked: Android always lets the display read **through** the IOMMU, and sets the secure register with a firmware call
       (`mtk_drm_crtc.c:7861-7901`). A call for the opposite direction is not known.
   - **Fix, tested as a module:** map the picture memory (CMA, `0xe8000000` to `0xf7ffffff`) in the IOMMU at the same address, read only.
     Then the picture is right in both states, translated or not. As a module it needs no new kernel. The final way is the one of
     Android: attach the overlays to the IOMMU ([work list](../research/mt6897-disp-ovl-iommu.md#6-what-is-missing)).
     - Before it: one screen off and on with only `keep_power` 0 and all domains held. Astra: this control is missing.
     - Danger: the video decoder and the camera share this page table, and it has no permission bits. So they can also write there.
     - Module: `sleep/idmap/`, built for `-5` as `~/buntos-build/modules-5/idmap.ko`. It takes the range out of the address
       allocator, and refuses if a part is in use. `check=1` (default) only looks. `check=0` maps. A restart removes it.
     - **Control, 2026-12-23 23:08:** screen off and on with only `keep_power` 0 and all domains held: 0 faults. So the fault needs the power cycle
       of `ovl1`. `insmod idmap.ko` (look only): 9 address ranges in use, none of them in the picture memory.
     - **It works, 2026-12-23 23:09.** With `idmap.ko check=0` loaded, `ovl1` went off for 30 s and on again (voter `79`, `39`, `79`): **0 faults on
       both IOMMUs**, against about 100,000 interrupts each second without the map. So the right half does go through the IOMMU after a
       power cycle. The user: both halves good.
     - **`ovl0`, 23:11, with the map:** off for 21 s and on (voter `79`, `59`, `79`), 0 faults on both IOMMUs. The user: both halves good.
     - **`dis1` with `ovl1`, 23:13, with the map:** off for 20 s and on (voter `79`, `29`, `79`), 0 faults, no `off failed`. The user: both halves good.
     - **All four together, 23:15, with the map:** off for 25 s and on (voter `79`, `01`, `79`), 0 faults, no `off failed`. Order off: `ovl1`,
       `ovl0`, `dis1`, `dis0`. Order on: the reverse. In these tests, the holds of kernel patches 0153 and 0188 on the four domains were not needed. `mm-infra` stayed on.
       `ovl1` is a child of `dis1`, and `ovl0` of `dis0` (`pm_genpd_summary`). So a `dis` domain goes off only together with its `ovl` domain:
       `side.sh dis1-shutdown ovl1-shutdown`.
     - Scripts: `~/buntos-build/k5/power/`: `control.sh`, `part2.sh` (loads the module, cycles `ovl1`), `disp.sh <domain>`. Do not put a pipe
       behind them: the root permission gets lost.
     - **For a kernel:** [patch 0285](#kernel-patch-0285) maps only the framebuffers. The map of the whole picture memory lets the video decoder
       and the camera write there too.
   - Without the module, do not release a display domain.
   - Sleep 2 can run without the display domains, with ADSP off.
3. Sleep 2: all that passed, with `clkoff`, `stocksleep` stage 3 and the radios off. Play a short video before it.
   `~/buntos-build/k5/power/sleep2.sh` does all of this, and `sleep2.sh` with `mm` also releases `mm-infra` for sleep 3. It needs `idmap.ko`.
   - **Done on 2026-12-23, 23:24:29 to 23:40:29: 960 s, 30 mAh, 112 mA (109 to 116).** Before: 165 mA with nothing changed, 134 to 140 mA with
     the radios off and stage 3. So the display domains and the audio processor save about 25 mA more. That is 10 % of the battery in
     8 hours, against 15 %. Best value on this tablet until now.
   - One kernel sleep, all CPUs in one piece, no refusal. All four domains went off and on again, 0 IOMMU faults, both halves good, radios
     and sound came back. `state-1798028669`.
   - Gone from the requesters in the sleep: `DISP0`, `DISP1`, `CONN`. Gone from `CG_CHECK`: the four domains, `ADSP_TOP`, `DP_TX`.
   - **Still on:** `MM_INFRA`; PLL bits 1, 2 and 4; peripheral bits 4, 5 and 6 (UART 3, backlight PWM, SPI 0); `GCE` (memory); `MCUPM`, `SSPM`
     and `PERISYS`. 26 MHz and VCORE counters stay 0.
   - `0xf90` was `0x10` this time, also after a second video. So a video does not always release all votes of the video firmware.
4. **Sleep with the radios on, 2026-12-23 23:55:55: crash at the sleep entry.** Prepared with `sleep4.sh`: as sleep 2, but Wi-Fi and Bluetooth on
   and stage 1. The tablet stayed black until the user restarted it at 00:10. No sleep value.
   - **Restart reason:** `SSPM_reboot`. The last words of the power firmware (SSPM), from the dump in `/var/lib/buntos/kedump/`:
     `[4012.183144] ovl0 on bus_prot timeout, addr 0x5002c220(0x3f09030)`, `hwccf timeout, status=8`, `Assert`. So it had to turn `ovl0` **on**,
     and its bus gate did not answer. **Wrong, see the repeat below:** it had to turn it off.
   - **When:** within about 1 s of `PM: suspend entry`. The firmware clock is about 13 s ahead of the kernel's (measured on the next start).
   - **Difference from sleep 2, not planned:** there, the screen was dark and the domains were off for 62 s before the entry, because T3 Code
     blocked the sleep. Here the screen was on until the power key. So the domains had to go off inside the sleep entry. This way was never
     tested before. The radios probably have no part in it.
   - **Repeat, 2026-12-24 at 00:30** (`repeat.sh`, console on in the sleep): **the same crash**, so it can be repeated. The kernel log
     (`~/buntos-build/k5/power/crash5/console`):
     `PM: suspend entry` at 1131.087, `ovl0-shutdown: before off` at 1131.377, `off failed -110`, then `ovl1` the same. SSPM stopped at the
     same moment. So Linux asked for `ovl0` **off**, and `ovl0 on bus_prot timeout` is the step that closes the bus gate.
   - **Cause (from the code, not measured):** `genpd_power_off()` does nothing while a sleep is prepared. So a domain that is still on goes off
     only in the last phase (`noirq`). `mtk_iommu` has stopped before that (late phase), and with it `CLK_MMINFRA_SMI`, the bus clock behind
     the overlays. In sleep 2, the domains went off with the dark screen, 62 s before.
   - **Fixed, 2026-12-24 at 07:38 (kernel `-7`, `r1007`, the hook installed):** the same case, with the screen on and the radios on. No reset. The compositor
     turned the screen off at 29.369 s, all four domains were off at 29.529, `PM: suspend entry` at 29.996. Woke after 77 s, 0 faults. The hook had nothing to
     do, and 0286 was not needed, so **0286 itself is still not proven**. The current (93 mA) is not usable: 1 mAh of the meter is 47 mA here.
     The display domains are gone from the list of blockers in the sleep.
   - **T3 Code blocks sleep for about 1 minute after an agent stops.** A power key in that time only turns the screen off. `~/buntos-build/k5/power/ready.sh`
     shows a message when sleep is possible.
   - **Fix, three parts:**
     1. `patches/0033-*`: `bunt-comp` turns the screens off before it lets the system sleep. 379 tests pass. Built into the desktop
        packages `0.1.0+r1007` (2026-12-24).
     2. `patches/0032-*` (kernel patch 0286): the kernel refuses to turn a display domain off inside a sleep. In kernel `-7` (2026-12-24), not
        in `-6`. Both QEMU package tests pass, but QEMU has no display domains, so the patch itself has not run yet.
     3. `scripts/display-power/sleep-hook`: the same guard for `-5` and `-6`. Waits up to 3 s for the domains, or else holds them on for this sleep.
        Tested on a simulated `/sys`. A touch between the hook and the sleep can still turn the screen on, so 0286 is the better guard.
   - **Long sleep, 2026-12-24 at 07:42:** 990 s, 33 mAh, **120 mA** (about 5 mA uncertain), radios on, no `stocksleep`, no wake-up between, 0 faults, both
     halves good. Compare: 162 to 165 mA for a normal sleep, 112 mA in sleep 2 (radios off, `stocksleep` stage 3, PLLs of the video firmware off). So this is
     the value for daily use. Still open in the sleep: `MM_INFRA`, `AUDIO`, the PLL bits and the peripherals.
   - **`AUDIO` was on in this sleep: a sound stream was open at the entry.** The message on the screen opens the sound device. Checked on 2026-12-24 at 08:14: a
     sleep of 27 s with no open stream (`~/buntos-build/k5/power/quiet.sh`) had `AUDIO` off, no reset, 0 faults, both halves good. The sound driver had no
     sleep support. Kernel patch 0290 adds it (compiled only). PLL bit 3 (`msdcpll`) was on because `clkoff` did not run.
   - **`mmpll` waits for `mm-infra`:** Linux votes for it (`0x190` = 7) as long as `mm-infra` is on, because it is the parent of its clocks.
   - **Next:** sound and video with a dark screen, then the boot service of `scripts/display-power/`. Test 0286 later, with the hook deleted and the domains released in a sleep
     that `bunt-comp` does not start.
   - **The radio question, from older sleeps** (kernel `-2`, display domains on, `stocksleep` loaded): radios on, stage 1: 136 mA (1217 s). Radios
     off, stage 3: 134 mA (563 s, about 6 mA uncertain). So the radios cost little or nothing there. Not measured with the display domains off.
5. Sleep 3: the same and `mm-infra`. Highest risk: BuntOS does not switch off the memory request of the command queue first, as
   the stock kernel does.

### Kernel patch 0285

- **State:** written on 2026-12-23, now `patches/0031-*`, on top of 0284. It compiles without a warning (`W=1`, four files).
  Its list logic passes a test in user space with a simulated IOMMU. In kernel `-6` (2026-12-24): the full build and both QEMU package
  tests pass. **Runs on the tablet since 2026-12-24 (kernel `-7`), steps 1 and 2 are good:** 2 of 2 pictures mapped. `release-power`, then
  the screen off for 40 s and on (`~/buntos-build/k5/power/pic.sh`): all four domains and the audio processor off, all back, 0 faults, both
  halves good. The dock's monitor was not connected.
- **What it does:** each framebuffer gets a mapping at its own address in the media IOMMUs, and loses it when the buffer is freed. The new
  module `mtk-scanout` keeps the list, because the IOMMU driver loads after the display driver. The IOMMU driver keeps the addresses
  `0xe8000000` to `0xf7ffffff` free.
- **Nothing goes off by itself.** Write 1 to `/sys/module/mtk_scanout/parameters/required` first. The kernel refuses it while a picture has
  no mapping. After that it refuses a framebuffer without one. Then use the switches of 0280.
- **Do not release the domains for daily use yet.** The crash of 23:55:55 (above) used the same switches. Without them, 0285 changes no domain.
- **`scripts/display-power/`** does this at each start: `release-power` and a service. Tested on a simulated `/sys` only, **not installed**. It also
  turns the audio processor off.
- **Test order on the new kernel:**
  1. `cat /sys/module/mtk_scanout/parameters/pictures`: both numbers are equal (mapped, all) after `video-up`, and again with the dock's monitor on.
     No `no mapping for the picture` in `dmesg`.
  2. `sudo scripts/display-power/release-power`, then the screen off for 25 s and on: 0 faults, both halves good. A fault at the end of a picture
     means that the overlay reads past it. The map of the whole memory could hide that.
  3. Sound and a video with the screen off, with open work saved. The decoder can restart the tablet when it starts with a dark screen (known since
     2026-12-09, with the domains held). It is not known if the released domains make this worse.
     Script, not run yet (2026-12-24): `~/buntos-build/k5/power/av.sh` on the tablet, with `sudo`. Each part needs the user for one screen off and on:
     1. `MODE=released START=before`: the video and the sound run already when the screen goes off.
     2. `MODE=held START=dark`: the decoder starts 8 s and 17 s after the screen went off, with the domains held. **It can reset the tablet,** and the
        rule in `AGENTS.md` forbids it: ask the user first. On 2026-12-09 this stopped the SSPM two times (`vde0 on bus_prot timeout`).
     3. `MODE=released START=dark`, only if 2 is good.

     After it, hold the domains on again by hand.
  4. A sleep that starts with the screen on, with `console_suspend` off. Install the service only together with the fix of that crash (above).

### Kernel patches 0287 to 0290

- **State:** tested on the tablet in kernel `-9` on 2026-12-24, all four pass ([results](#results-on-kernel--9-2026-12-24)). Off after a restart, except 0290,
  which has no switch. Kernel `-8` was never installed: `-9` contains it, and only `-9` has the watchdog (0295) for the risky steps.

| Patch | Switch | What it does |
|---|---|---|
| 0287 | `/sys/module/clk_mt6897_apmixedsys/parameters/keep_univpll` = 0 | `univpll` goes off with its last user, in a sleep. **Highest risk:** before 0279, I2C and USB did not come back, and the tablet restarted |
| 0288 | `/sys/module/mt6897_vcp/parameters/mmdvfs_init` = 1 | The video firmware drops its PLL votes at each start, as with the vendor |
| 0289 | `/sys/module/mtk_smi/parameters/gce_idle` = 1 | The command queue does not ask for memory in a sleep |

- **Compile without `sudo`:** `~/buntos-build/k5/userchroot.sh "<command>"` runs a command in the build chroot.
  The test compile of these patches (`k5/scan8.sh`) does not work since 2026-12-27: its source tree `linux-scan` was deleted.
  To do it again, copy the kernel tree, apply the patches and set `S` in the script to the copy.

### Kernel patches for `-9`: UFS LP, radios `fw_own`, built-in s2idle and sleep watchdog (0291 to 0295)

- **State:** in `patches/0036-*` to `0040-*`, in kernel `-9`, tested on 2026-12-24 ([results](#results-on-kernel--9-2026-12-24)). Everything except the
  `vufs_vccq` mode list is off until switched on.

| Kernel patch | Switch (default off) | What it does |
|---|---|---|
| DTS (`mt6897-lenovo-tb375fc.dts`) | none (`regulator-allowed-modes = <0 2>`) | Allows AUTO (`0`) and LP (`2`) modes on `vufs_vccq` (`mt6319_8_vbuck3`), fixing `vufs_vccq: mode operation not allowed` |
| `0291` (`mt7921soc`) | `/sys/module/mt7921soc/parameters/sleep_fw_own` = 1 | Quiesces work/timers/NAPI/WFDMA/IRQ and hands WF MCU ownership to firmware in suspend; reclaims driver own and restores DMASHDL on WFDMA reinit in resume |
| `0292` (`mtk_connsys`) | `/sys/module/mtk_connsys/parameters/lp_mode` = 1 | Switches the five active connectivity LDOs (`VRFIO18`, `VCN13`, `VCN33_1`, `VCN33_2`, `VANT18`) between `REGULATOR_MODE_NORMAL` and `REGULATOR_MODE_IDLE` |
| `0293` (`btmtkbeif`) | `/sys/module/btmtkbeif/parameters/sleep_fw_own` = 1 or 2; `/sys/kernel/debug/btmtkbeif/own` | Wakes conninfra around `driver_own`, reclaims ownership on `sw_irq`, logs the six BGF ownership CSRs (`0x60030/34/38/3c/22c/a10`), adds awake `fw`/`drv`/`fw_blank`/`drv_unblank`/`cycle` debugfs commands, and adds suspend/resume `fw_own` (`2` also sends `WMT_MISC_BLANK`) |
| `0294` (`mt6897_sleep`) | `/sys/module/mt6897_sleep/parameters/stage` = 1..3 (or `mt6897_sleep.stage=`) | Built-in replacement for `stocksleep.ko` calling `psci_cpu_suspend_enter()` directly (no `kallsyms` lookup or out-of-tree module rebuild) |
| `0295` (`mtk_wdt`) | `/sys/module/mtk_wdt/parameters/sleep_timeout` = 2..31 (default 0) | One-shot hardware reset watchdog for the next single short sleep (`<= 20 s` `rtcwake`). Disables pretimeout during that sleep so a `noirq`/EL3 hang auto-reboots into `pstore`/`kedump`; `mtk_wdt_resume()` restores the original settings and clears `sleep_timeout` back to `0` automatically |

- **Sleep diagnostics (`sleep/`), in use on the tablet:**
  - `sleep/spmlog/spmlog.c`: adds SPM `PWR_STATUS` (`0xfb0..0xfbc`) and opt-in `extra=1` passive reads of `SRCLKEN_RC` (`0x1c00d114..0x148`, including UFS sub-ID 13) and `DVFSRC` (`+0x18`, `+0x80`, `+0x5f0`). Default `extra=0` makes no new MMIO reads outside SPM.
  - `sleep/spm-requests.py`: also decodes `0x978`/`0x97c` milestones and aborts, `R13` (`0x110`), `wake` (`0x634`/`0x800`), `hwv` PLL/domain enable bits, `pcm_timer` 26M/VCORE percentages, `suspend` counter deltas, and optional `rc`/`dvfsrc` lines (accepts `-` for `SPM_REG_H` to inspect these without `spm_reg.h`).
  - `sleep/clkoff/clkoff.c`: adds optional group 9 (`peri_ao_disp_pwm1`, `mask` bit 9 = `512`) and group 10 (`peri_ao_spi0_bclk`, bit 10 = `1024`) — both unused on TB375FC (backlight is `disp_pwm0`, fingerprint is `spi1`, touch/pen is `spi2`) — and reports `peri_ao_uart3` and `peri_ao_disp_pwm0` read-only.
  - `sleep/hooks/radio-off-test`: auto-detects `/sys/module/mt6897_sleep/parameters/stage` on kernel `-9`+ before falling back to `stocksleep.ko`.
  - `sleep/auto-test.sh`: unattended `rtcwake` + `systemctl suspend` ladder runner (see below).
  - `sleep/lpmset/`: test module. It masks the vote of a peripheral for one resource (`peri`), so that each resource can be released alone, and prints CPU
    entries and exits into the crash log (`trace`).

### Results on kernel `-9` (2026-12-24)

Sleeps of 15 s on battery, at the login screen, with `sleep/auto-test.sh`. "Radios off" is the hook `radio-off-test`.

| Step | Result |
|---|---|
| `k9-vufs` | Pass. No `mode operation not allowed`. `vufs_vccq` changes mode, storage reads back the same |
| `spmlog extra=1` | Pass, the first read is safe. DVFSRC has no VCORE vote. UFS drops its clock request |
| `k9-audio-0290` | Pass with an open stream: `AUDIO` gone, the stream runs on. Not checked: if it can be heard |
| `k8-mmdvfs` (0288) | Pass, `0xf90` 6 -> 0 and stays 0 |
| `k8-gce-idle` (0289) | Pass, `0x20002 -> 0x0`, `GCE` gone |
| `k8-mm-infra` | Pass, stage 1 and stage 3. `MM_INFRA` and `mmpll` gone |
| `k8-univpll` (0287) | Pass, stage 1 and stage 3. `univpll` gone |
| `k9-stage1`, `k9-stage2`, `k9-stage3-noradio` (0294) | Pass, 0 refused. At stage 3 `suspend ap` counts the full sleep |
| `clkoff` `mask=511`, then `1536` | Pass awake. Of the peripherals only bit 4 (UART3) stays in `[last]` |
| `k9-wifi-sleep` (0291) at stage 1 | Pass, the WFDMA is set up again, Wi-Fi is back in 2 s |
| Wi-Fi `sleep_fw_own` at stage 3, Bluetooth unloaded | **Fail**, 3 of 3: wakes after 0 to 4 s with `CONN2AP` (`0x20`), also with `wlan0` down |
| `k9-bt-awake` (0293) | **Fail**, see below. So `k9-bt-sleep`, `k9-bt-sleep-blank` and `k9-radios-stage3` did not run |
| `k9-connsys-lp` (0292) | Not run. It puts the radio regulators in low-power mode while the radios work. Stock does that only on a request of the hardware |

**The next resources.** After all of these, UART3 is the only vote that holds memory, SYSPLL, INFRA and PMIC on. `lpmset` removed it for one resource at a time,
radios off, stage 3:

| UART3 may no longer hold | Result |
|---|---|
| DDREN | Pass |
| and APSRC/EMI | Pass. First `APSRC_SLEEP` and `EMI_SLEEP` on this tablet: the memory slept and came back |
| and SYSPLL | Pass, 2 of 2, `SYSPLL_OFF` |
| and INFRA | **Reset by the watchdog**, 3 of 3 |
| all (UART3 clock off, keyboard driver unbound) | **Reset by the watchdog**, 2 of 2 |

- **INFRA does not come back.** The last line of the kernel is `mm-infra: off`. No resume line follows. All CPUs are off, no bus timeout, the SSPM is idle.
  `buntos.lk_bootreason=SPM_reboot` is the armed watchdog here.
  - Both crash dumps that were read have one failed read at the second of the sleep entry: address `0x10207000` (DEVAPC, INFRA part), master `0x6c6` (SSPM). It is not
    known if this also occurs in a good sleep.
  - The third run had `trace=40`, `tvdpll` and `imgpll` off, and the console on. The log ends 0.7 ms after `mm-infra: off`, at the entry of the first CPU: no interrupt
    was pending, and no exit follows. The entries of the other CPUs are missing too, so the console can have stopped before the sleep. This does not show if a CPU came back.
  - **Not done here, but in stock:** the list of retained interrupts and wake-up sources and the resource settings at boot (`lpm_irqremain.c`, `lpm_resource_ctrl.c`,
    `lpm_rc.c`), and the save and restore of the DEVAPC registers (`devapc-mt6897.c`).
  - **Do not switch the UART3 clock off in a sleep** (keyboard driver unbound) until this is solved: now that vote prevents the reset.
- **26 MHz and VCORE:** counters still 0. Group 2 bit 2 was a PLL: the bootloader leaves `tvdpll` and `imgpll` on without a vote. `clkoff` groups 11 and 12
  switch them off (pass), and the bit is gone in the next sleeps. What still asks for 26 MHz and PMIC: UART3 (with INFRA), and `suspend` (0) in SRCLKEN_RC.
- **Bluetooth (0293):** after firmware own, the chip sleeps and does not wake. Measured with a probe: the wake interrupt is enabled (`0x18001600` = `0x3ff`), the request stays
  pending (`0x18001640` = 2), the Bluetooth oscillator request is on (`0x18001344` bit 1) and its acknowledge (bit 22) never comes, the power acknowledges (`0x18000424`)
  stay 0. A cycle without a delay passes, because the chip does not sleep yet. To get Bluetooth back: unload `btmtkbeif` and `mt7921soc` together, then load them.
  - **Cause:** entry 7 of SRCLKEN_RC is `pcie-bt` in the stock device tree, shared with PCIe. It asks for the clock all the time, also with both radio drivers unloaded.
    So the request of the chip makes no change, and the acknowledge does not come.
  - **Works by hand** (`lpmset`, 2 of 2, 0.3 s and 3 s asleep): firmware own, `rcbt 1` (no request), sleep, driver own, 50 ms later `rcbt 0` (hardware).
    The chip wakes, Bluetooth is on, and a scan finds devices. Not tested across a system sleep. While `rcbt 1` is set, the chip cannot start its clock by itself, so it cannot wake the tablet.

**Long sleeps** (battery, stage 3, radios off, all switches above):

| Sleep | UART3 may hold | Gauge |
|---|---|---|
| 14:32, 1798 s, one piece | INFRA, PMIC | 8629 to 8628 mAh: **2 mA** |
| 15:06, 170 s, `tvdpll` and `imgpll` off too | everything | 5 mAh: **105 mA** |

- So the step from about 105 mA to a few mA is the release of memory and SYSPLL. The second sleep is short: 1 mAh is 21 mA there.
- **Doubt:** the gauge counts whole mAh and can ignore very small currents. It is right awake (560 mA, the same as `current_now`). A sleep of one night gives the real value.
- `suspend 26m` and `vcore` stay +0 in both.

### Kernel patches for `-10` (0296 to 0298)

Written on 2026-12-24, all off by default. Kernel `-10` runs since 16:01.

**Results (2026-12-24 16:01, battery, login screen):**
- 0298 awake, 3 s asleep: pass. The chip slept (`pwr` `…f6f0`), and driver own came back after 57 ms.
- 0298 in a sleep of 15 s at stage 1 (`k9-bt-sleep`): pass, back after 56 ms, Bluetooth on. Not tested: a Bluetooth device that is connected.
- 0298 at stage 3 (16:18, 15 s, Wi-Fi unloaded, Bluetooth loaded): pass. Asleep 14.85 s, memory and SYSPLL off, back after 56 ms, a scan finds devices. In this sleep
  connsys also asks for 26 MHz (`SRCCLKENA CONN`, `CONN(9)` in SRCLKEN_RC), which it does not without Bluetooth. The current of that is not measured.
- 0296 after `prep.sh`, radios off, stage 3, 15 s: pass, `released 0x1c`, `APSRC_SLEEP`, `EMI_SLEEP`, without `lpmset`.
  The lines `UART3 still holds resource` in `dmesg` of `-10` are wrong: the patch read the mask of resource 0. Corrected in `-11`.

| Patch | Switch | What it does |
|---|---|---|
| 0296 | `/sys/module/mt6897_sleep/parameters/mem_sleep` = 1 | At stage 3, UART3 may not hold SYSPLL, APSRC/EMI and DDREN, from the start of the sleep to its end. Replaces `lpmset` in the best set. INFRA and PMIC stay held |
| 0297, 0298 | `/sys/module/btmtkbeif/parameters/sleep_fw_own` = 1 (exists since 0293) | Switches the shared clock request of Bluetooth off after firmware own, and on again 50 ms after driver own starts. Needs the new `clk-req` register in the device tree, so the module alone is not enough |

Test order (ask the user before each): `auto-test.sh step k9-bt-awake` (now with 3 s asleep, because the old 50 ms cycle also passes without a wake-up), `k9-bt-sleep`,
then `sleep/prep.sh` and a sleep with the hook `radio-off-test`. `prep.sh` sets `mem_sleep` when it exists. The `released` value in `dmesg` must be `0x1c`.

**Still outside the kernel** for a permanent set: `clkoff` (unused clocks, `tvdpll`, `imgpll`), the release of the display domains, and the hook that unloads the radio drivers.

**Wake-up from stage 3** (2026-12-24 16:06 to 16:08, by the user, 4 sleeps with the memory released, 0 errors): the power key and the dock wake the tablet at once.
A key on the keyboard cover does not: upstream switched that off on 2026-11-19 (`70-buntos-tb375fc-wakeup.rules`), because a closed cover pressed keys in a bag. Not tested: a plain charger.

**For a permanent set:** with a charger the tablet wakes each 10 s, and the hook would unload and load the radio drivers each time. Use it only on battery.

### Permanent deep sleep (`sleep/deep/`)

- **State:** installed on 2026-12-24 and in use. `sleep/deep/test.sh` tests it with a simulated `/sys`.
- **Modules:** a kernel with patch 0360 (`-14` and later) brings `spmlog`, `clkoff`, `apuboot` and `usbback`, and the service loads them with `modprobe`. For an older
  kernel they are built by hand into `/var/lib/sleep-log/<release>/`. The sources stay in `sleep/`; after a change there, put it into 0360 too.
- **What it does:** the service sets the switches of `prep.sh` at each start. The hook unloads the radio drivers and sets stage 3 for a sleep on battery. With a
  charger the tablet stays at stage 1 with the radios on.
- **Protection:** a start or sleep that does not come back leaves a mark, and after 2 in a row it stays off. `deep-sleep retry` turns it on again. **Changed on 2026-12-25, not
  installed yet:** the limit is 3 in a row, and INFRA stays on only after 2 in a row (was 1). Reason: a restart in the first 10 s after a start left the
  mark of a failed INFRA sleep, and the tablet then slept without its deepest part until `retry`, with no message. Found at 08:11 in the restart tests,
  repaired with `retry`. A restart in that time is no failure any more. An empty battery or a long press of the power key in a sleep also counts as 1. On a kernel without its
  modules it changes nothing.
- **`keep_power`** is now the first switch that `release-power` sets, so a monitor that goes off later gives its power back.
- **Cost:** each wake-up connects Wi-Fi and Bluetooth again. Remote access ends during a sleep.

### Sleep and wake-up with the keyboard cover

- **State:** `patches/0042-*` and `0043-*`, installed on 2026-12-24 16:44 (user's decision). **Works in the normal sleep:** the user did the five tests at 16:46 to 16:50, and the log agrees. Open: a stage 3 sleep, and the login screen.
- **Before:** closing the cover locked the tablet and turned the screen off, no more. In Android the kernel driver (`hall.c`) reports both directions and can wake the
  tablet; what Android then does is not known.
- **Closing** (`comp/src/lid.rs`): without an external screen the compositor asks for sleep after 2 s. After a wake-up with the cover closed it sleeps again after 10 s, so a
  dock has time to bring its screen. A program that blocks sleep, or "stay awake", keeps the tablet awake. It asks again each minute.
- **Opening** wakes the tablet. `wakeup-event-action` in the device tree (kernel `-11`) lets the kernel wake for this direction only. With a charger, `charge-sleep` ends its loop.
- **Parts:** `bunt-comp`, kernel `-11`, and by hand `/usr/libexec/buntos/charge-sleep` and `/usr/lib/udev/rules.d/70-buntos-tb375fc-wakeup.rules`. Without `-11` closing also wakes.
- **Tested:** close and open on battery (sleep after 2 s) and with the charger (3 checks of `charge-sleep`, then "woken early"); close after the power key (stays asleep);
  open again within 2 s (only locks); close with the dock's monitor (clamshell as before).

**From a stage 3 sleep on `-11` (2026-12-24):** the cover wakes the tablet (16:52:54, `Lid opened`, `released 0x1c`), and the
radios come back. A second sleep at 16:53:13 also woke, but the log shows only the power key for it.

**Trap: the memory stayed on in both sleeps** (`978=0x10000000`, `DIS0`, `OVL0` and `MM_INFRA` on). When a monitor output goes
off, `mtk_crtc_atomic_disable()` reads `keep_power` once and keeps the domains if it is `Y`. The dock's monitor went off at
16:50:38, and `prep.sh` set `keep_power` to `0` at 16:51:12. So the hold stayed until the next use of the monitor or a restart.
On `-10`, `keep_power` was `0` before the dock was used, and the sleep after it was good (16:18). `prep.sh` now warns about it.
**Fix proven (16:57):** the dock's monitor in and out once with the switches on, then the cover closed for 25.6 s in one piece:
`978=d00000f0` (`APSRC_SLEEP`, `EMI_SLEEP`), all display domains and `MM_INFRA` off, 0 mAh on the gauge. The cover woke it, no faults.
The permanent version must set `keep_power` before a monitor can go off, or the kernel must release the hold when it changes.

### Battery level on the screen when a charger is plugged in

- **State:** works on the tablet (2026-12-27 17:09, by the user, 3 rings). The log shows the screen off before each sleep, and no ring with a closed cover. Seen: the lock screen for about 0.2 s after the ring, because it came back before the light was off. Fixed in `bunt-lock` (black first, installed 17:12). The user confirms: no flicker, and a touch opens the lock screen. Undo: `sudo scripts/charge-screen/install.sh undo`, then log out. Patch `patches/0120`, script `scripts/charge-screen/install.sh`, files in `~/buntos-build/charge-screen/ready`.
- **What it does:** a charger that comes while the tablet sleeps on battery turns the built-in screen on for 5 s with a ring and the level. Then it sleeps on, in the light sleep with a check each 10 s.
  With a closed cover the screen stays off. A touch or a key in the 5 s opens the lock screen, and the face check starts.
- **Who does what:** `charge-sleep` decides and writes `/run/buntos/charge-view`. `bunt-comp` (`charge_view.rs`) turns the screen on, and its light 0.4 s later. `bunt-lock` (`charge.rs`) draws.
- **Protection:** `charge-sleep` sleeps again only when `enabled` or `dpms` of the DSI connector said "off" for 0.5 s. A sleep with the screen on can reset the tablet. If the screen stays on for 4 s, the job
  ends and the lock screen shows. The hook `tb375fc-display-power` is the second line: it keeps the display power on if a domain is still on.
- **Limits:** the screen must be locked, so nothing shows if "Lock after" is "Never". Not again within 10 s. A charger that came while the port was muted shows nothing.
- **Hand test** (about 00:05:00, on battery, work saved, one step at a time):
  1. Power key, wait 60 s, plug in. **Good:** the ring for 5 s, then dark. `tail /var/log/buntos-charge/sleep.log` has `view: show`, and no `did not come on` or `stays on`.
  2. Pull out, wait 20 s, plug in, touch the screen during the ring. **Good:** the lock screen stays on.
  3. Close the cover, wait 60 s, plug in. **Good:** dark. Open it: the lock screen.
  4. Plug in during a sleep, wait 2 min, power key. **Good:** both the picture and Wi-Fi are back.

### Music with a closed cover or a dark screen

- **State:** `patches/0044-*` (user's decision, 2026-12-24) runs since 2026-12-24 18:12. The user on 2026-12-25: the buttons of the lock screen
  work, but the power key stops YouTube in Firefox. **Fix:** `patches/0051-*`. All 397 tests of `bunt-comp` pass in
  the VM. Installed on 2026-12-25 at 07:01.
- **Tested on the tablet (2026-12-25, YouTube in Firefox, on battery):** three tracks changed by themselves, one with the screen on, one on the lit
  lock screen, one with the dark screen. In the dark one the decoder stopped at 07:10:43 and ran again at 07:10:50 with the backlight at 0: no
  reset. A change of track takes 5 to 10 s, and the player says `Paused` for up to 3 s of it.
- **Sleep after the music (same day):** paused in the dark at 07:11:24, sleep at 07:12:27 by itself, deepest state (`released 0x1f`), awake by the
  alarm at 07:13:30, light and Wi-Fi back. The user then tested the closed cover with
  Firefox: "works great".
- **Repeat the test over SSH:** as root, `sudo -u ray XDG_RUNTIME_DIR=/run/user/1000 bunt agent …` drives Firefox (a plain SSH user is refused).
  Seek with `SetPosition` of MPRIS, also while locked. A write of `KEY_POWER` to the event device `mtk-pmic-keys` is a press of the power key.
- **Rule** (`comp/src/media.rs`): while a media player plays, the closed cover, the power key and the time without input turn only the screen off.
  60 s after the music stops, the tablet sleeps. If nothing played, it sleeps as before. "Sleep" in the power menu always sleeps.
- **A media player** is a program with a name `org.mpris.MediaPlayer2.*` on the session bus (MPRIS) and `PlaybackStatus` = `Playing`. Music and
  video players have it, and browsers have it for a page with sound or video. Games, notification sounds and calls do not.
- **Not counted:** `playerctld` and `kdeconnect` (they repeat another player). `patches/0044-*` also leaves out Firefox, and each player while
  `mt6897-vdec` runs: a hardware decoder that starts with the built-in screen off can reset the tablet (`docs/tb375fc/video-decode.md` 7.4 in
  `source/`).
- **Dark screen instead of off** (`patches/0051-*`): Firefox counts. While `mt6897-vdec` runs, or a program of the list `DECODES_LATER` in `media.rs` has
  a player, only the backlight goes off. The display hardware runs on and shows the lock screen, so the decoder can start. Touch and pen do not wake
  the dark screen. **Before Chromium or Helium decode in hardware for daily use, add their names to `DECODES_LATER`.** Helium decodes in software now.
- **Lock screen** (`greeter/src/lock/media.rs`): title, artist, previous, play or pause, next. No cover pictures: a program could name any file or
  address. The card hides while the screen keyboard is open. Media keys, also of a headset, work on a locked or dark screen.
- **The screen stays off:** a lock screen that came on during music goes dark after 15 s without input. If the music is paused, the tablet then sleeps.
- **Cost, measured on 2026-12-25 on battery, sound at 0** (`scripts/music-power/`):

  | State | Current |
  |---|---|
  | Sound, screen off (a player without a hardware decoder) | 330 mA |
  | Sound, dark screen at 120 Hz (with or without Firefox) | 637 to 654 mA |
  | YouTube in Firefox, dark screen at 120 Hz, decoder on | 706 mA |

  The CPU is 98.7 % idle in the dark. The display hardware takes the power: it reads the whole picture from memory for each frame. Without any
  desktop or sound (`scanout-power.sh`): screen off 261 mA, 30 Hz 377 to 399 mA, 60 Hz 435 mA, 120 Hz 546 mA. A picture of 64x64 points in
  place of the full one saves 110 mA at 120 Hz, but only 21 to 43 mA at 30 Hz.
- **Dark screen at 30 Hz** (`patches/0053-*`, 2026-12-25): the dark screen takes the lowest refresh rate of the panel. All 398 tests of `bunt-comp` pass.
  Tested on the second console: dark within 1.4 s, back to 120 Hz within 0.6 s. The change switches the display off for a moment, so the decoder
  was started 93 times during 16 changes: no reset, no bad picture. Installed on 2026-12-25 at 09:46. With YouTube music in Chromium and sound on (10:27):
  533 mA (software decode) and 582 mA (hardware decode, just after the start of a track), against 706 mA in Firefox at 120 Hz. Screen on: 1044 mA. Open: the same in Firefox.

### Unattended remote sleep testing (`sleep/auto-test.sh`)

- **Why unplugged + detached over Wi-Fi/Tailscale:** plugging in USB triggers `charge-sleep` (10 s wakes), skips `sleep-log` mA recording (`mt6375-charger/online != 0`), and keeps `mtu3` / `PERISYS` bit 17 / `univpll` active. Instead, leave the tablet unplugged on battery and kick off `sleep/auto-test.sh --detach` over SSH from the Mac or Legion. Because `bunt-comp` (`patches/0033`) handles `PrepareForSleep`, `rtcwake -m no -s <secs>` + `systemctl suspend` blanks the screen, sleeps, and wakes automatically without anyone touching the tablet.
- **Safety guards (used on hardware since 2026-12-24):**
  - Refuses to start if USB charger is online (unless `--allow-usb` for awake checks) or battery `< 20%`.
  - Waits for blocking `systemd-inhibit` sleep locks (e.g. T3 Code's 60 s lock) while allowing `delay` inhibitors (`bunt-comp`).
  - Waits for the real sleep. `systemctl suspend` returns before the sleep starts, so an earlier version took the watchdog away too early.
  - Fails a step that wakes before its alarm, and compares `dmesg` by time stamp, because the kernel buffer is full.
  - Persists `STEP`/`PHASE` to `/var/lib/sleep-log/auto-latest/state` and calls `sync` *before* each suspend so a hard crash/reboot leaves exact evidence of the failing step.
  - On kernels with patch `0295`, automatically arms `mtk_wdt` `sleep_timeout=31` **only** for short pass/fail sleeps (`<= 20 s`, default `15 s`), clears it immediately on resume and in an `EXIT` trap, and **never** arms it for long `soak` sleeps (`> 20 s`).
  - Sets `console_suspend=N` on risky steps (`k8-mm-infra`, `k8-univpll`), checks `hwv 0xf90 == 0` before `keep_univpll=0`, scans each step's `dmesg` delta for `off failed`, IOMMU faults, voter timeouts, `no driver own`, or `BUG:`/`Oops:` (aborting immediately on first error), checks Wi-Fi returns, and appends `sleep-log` + `sleep/spm-requests.py` output to `/var/lib/sleep-log/auto-latest/report.log`.
- **Remote commands (from Mac or Legion, tablet unplugged):**
  ```sh
  # Check switches, battery, inhibitors, and last run
  ssh ray@xiaoxin-pad '/home/ray/Projects/buntos_tablet/sleep/auto-test.sh status'

  # Single step or 30-minute battery current soak (watchdog NOT armed for soak)
  ssh ray@xiaoxin-pad 'sudo /home/ray/Projects/buntos_tablet/sleep/auto-test.sh --detach --release-display step baseline'
  ssh ray@xiaoxin-pad 'sudo /home/ray/Projects/buntos_tablet/sleep/auto-test.sh --detach --release-display soak 1800'

  # Read report after wake (or after watchdog auto-reboot)
  ssh ray@xiaoxin-pad '/home/ray/Projects/buntos_tablet/sleep/auto-test.sh last'
  ssh ray@xiaoxin-pad 'cat /var/lib/sleep-log/auto-latest/state'
  ```
- **If a risky step triggers a watchdog reboot or SSPM reset:** SSH back in after ~60 s and inspect `/var/lib/sleep-log/auto-latest/state`, `/var/lib/sleep-log/auto-latest/report.log`, `/sys/fs/pstore/`, and `/var/lib/buntos/kedump/`.

### Long sleeps on `-11` and Wi-Fi in the deep sleep on `-12` (2026-12-24)

| Sleep | Cover | Gauge | Memory |
|---|---|---|---|
| 17:01:55, 3494 s, one piece | Closed | 8327 to 8259 mAh: **70 mA** | Off (`978=d00000f0`), `released 0x1c` |
| 18:01:02, 600 s, same switches, same start | Open | 8247 to 8246 mAh: 6 mA | Off, the same |
| 18:50:01, 3498 s, one piece, kernel `-13` | Open | 41 mAh: **42 mA** | Off, the same. `26m=+0 vcore=+0`: 26 MHz and VCORE on for the whole hour |

- **Solved: the real current is 40 to 50 mA.** Five sleeps of 601 s in a row (`sleep/gauge-series.sh`) lost 1, 1, 1, 40 and 1 mAh by the gauge: 53 mA together, and
  about 39 mA by the voltage. The gauge (MM8013) ignores a small current and then corrects itself in one jump. So one short sleep proves nothing:
  measure 50 minutes or more, or a series. The 70 mA with the closed cover is one sleep, so an effect of the cover is not proven.
- **Wi-Fi can stay loaded** (`-12`, `sleep_fw_own=1`, Bluetooth unloaded, `scripts/wifi-test.sh sleep`): with the switches of `prep.sh` the memory went off in
  3 of 3 sleeps of 15 s, no early wake-up, and Wi-Fi is back after 2 s. Without the mask it passed too.
- **The wake-up signal, awake** (`own`): `sleep_prep` bits 1, 2, 4 and 8 change nothing. Bit 16 alone clears it, and so does `sleep_wake_mask=0x2100c` alone.

### INFRA, 26 MHz and VCORE off (patches 0340 to 0345)

- **State:** the cause is found and the cure works (2026-12-24, kernel `-13`). All 32 sleeps passed, with the
  permanent version too, 0 `off failed`. The user checked the power key, the cover and the external display by hand.
- **Cause (proven): the AI processor (NPU) never answers the SPM.** Before INFRA goes off, the SPM clears its request to the NPU (`0x1c001414` bit 4) and waits, without
  a limit, for the answer (bit 8) to clear. The NPU answers only after its processor has run one time. The bootloader loads that firmware, but the stock kernel starts it, and
  Linux has no driver for it. So the SPM waited until the watchdog reset the tablet. `sleep/apu-ack.py` shows the two bits.
- **How it was found:** the crash dump (`/var/lib/buntos/kedump/`) has the SPM registers (`SYS_LAST_SPM_DATA`, `PCM_WDT_LATCH_*`) and the SPM program
  (`SYS_LAST_SPM_SRAM_DATA`). The first latch is the program counter, a **byte** address: `0x150e` and `0x1468` are the half-words `0xa87` and `0xa34`, both in the INFRA
  part of the program. The marks of 0345 are at the file offset `0xe3000`, magic `CR42`. The dumps stay private.
- **Cure:** `insmod apuboot.ko` one time after each start (`sleep/apuwake/`). It starts the NPU firmware, answers its first messages and lets it go to sleep. It then tests
  the request of the SPM: `release ok, take back ok`. Never start it a second time: that reset the tablet. The module refuses it (`-EALREADY`).
- **Never write to the power registers of the NPU (`0x190f0000`) from Linux:** SError and reset (`apuwake.ko` with `steps=4`).

  | Time | Test on `-13` | Result |
  |---|---|---|
  | 18:44 | `infra_sleep=0`, two sleeps | Pass |
  | 18:45 to 18:49 | `infra_sleep=1` with MCUPM on (`0x4`), INFRA power on (`0x1`), or `0xe5` and flags1 `0x300001` | Reset, 3 of 3 |
  | later | `infra_sleep=1` with the setup of the stock kernel (`boot_setup=7`) | Reset |
  | 21:11, 21:14 | After `apuboot.ko`: `infra_sleep=1`, two sleeps | **Pass**, `released 0x1e`, 26M and VCORE off 99.9 % of the time |
  | 21:14 | After `apuboot.ko`: `infra_sleep=2` | **Pass**, `released 0x1f`, 6.4 s |
  | 21:15 | The same, but without `wake_timer` | **Pass**, 10.6 s in one piece, ended by the RTC. Wi-Fi did not log in after it, so the tablet seemed to be gone |
  | 23:03 to 23:05 | Five sleeps in a row of 12 to 20 s, `infra_sleep=2` | **Pass**, 5 of 5, `released 0x1f`, all ended by the RTC, Wi-Fi back each time |
  | 23:07 | After a restart, the permanent version, without `boot_setup` | **Pass**, 26M off for 18.6 s of 20 s |
  | 23:36 to 23:41 | 14 sleeps of 12 s in a row on battery | **Pass**, 14 of 14, Wi-Fi back after 4 s each time |
  | 23:44 | After a restart, permanent version with `usbback.ko` | **Pass**, USB set up again, Wi-Fi back after 5 s |

- **The RTC wakes the tablet with INFRA, 26 MHz and VCORE off** (`wake 0x40` = EINT). A `wake_timer` is still a good safety net: the SPM then looks for a missed wake-up.
- **Wi-Fi after the sleep of 21:15:** the known fault of the late connect (`docs/issues/kernel.md`): the radio hears all networks, each login has `authentication timed out`. A new load of
  the Wi-Fi driver alone did not cure it, also not a restart of NetworkManager. Both radio drivers off and on did (23:00). `sleep/deep/deep-sleep wifi` does that by itself.
  - **Cause found on 2026-12-25: Bluetooth powered on while Wi-Fi logged in.** See `docs/issues/kernel.md`, "Wi-Fi connects late". The sleep has no part in it.
- **USB loses its state in such a sleep** (found by the user at 23:11: no keyboard, mouse or sound at the dock). The controller comes back in reset (`SSUSB_IP_SW_RST`) and the
  PHY has its default values. `mtu3` expects that both keep their state: `clks of sts1 are not stable`, `Host halt failed -110`. Only a restart brought USB back.
  - **Repair:** `sleep/usbback/`, a module that sets both up again before `mtu3` resumes, and binds xHCI again. `deep-sleep on` loads it; without it INFRA stays on.
  - Checked: the Legion sees the tablet again and SSH over the cable works; the change to host and back works. **Checked by the user (2026-12-24): keyboard, mouse and sound at the
    dock work after a sleep.**
  - Later: the same repair in the kernel, in `mtu3_resume_common()`.
- **Older causes and the test ladder:** [`docs/research/mt6897-infra-off.md`](../research/mt6897-infra-off.md).

### Next steps

1. The current over a longer sleep, one or more days: `/var/lib/sleep-log/log`.
2. If a sleep fails, `/usr/local/libexec/tb375fc-deep-sleep status` shows it, and INFRA stays on until `retry`.
3. Done on 2026-12-25 at 09:46: kernel `-14` with its own sleep modules (patch 0360) and the new `deep-sleep` script. The service loads them with `modprobe`,
   and a sleep of 23 s gave `released 0x1f`. Wi-Fi and Bluetooth came back, no failed service.
4. The current with Bluetooth and Wi-Fi loaded, against one without them. Not needed for the goal: the user does not need messages in a sleep.

**Tests, one at a time.** Ask the user before each. Stop and restart at the first `off failed`
in `dmesg`, also when it voted again with success.

1. No switch: screen off and on, one normal sleep. Compare with 162 mA.
2. `adsp-top-dormant` and `adsp-ao` off. Check that `ADSP_TOP` is gone in `spmlog`, and
   that sound plays.
3. Awake, `keep_power` 0: release `ovl1-shutdown`, screen off for 20 s, on. Look at both halves
   of the screen for 2 minutes. Then `ovl0-shutdown`, `dis1-shutdown`, `dis0-shutdown`. An
   agent that works keeps the tablet awake with the screen off.
4. The same domains in a sleep.
5. `mm-infra` last, only in a sleep: the display IOMMU keeps it on while awake. Its stock
   driver also stops the command queue first, and this kernel does not.
6. All of these with `clkoff`, `stocksleep` stage 3 and the radios off. Read `[last]` in the
   newest `state-*` file.

## A dock with a monitor: the sleep ends at once, and the monitor is lost

- **State (2026-12-25 20:26):** solved, on kernel `-21` with the packages `r1100`. The user did steps 1 to 3 of the [hand test](#hand-test-for-the-dock-in-a-sleep)
  with a 3440x1440 monitor: all good, the monitor came back at its own resolution. Not tested by hand: steps 4 to 6 and the 4K monitor.
  Log: in the 60 s the tablet was up 5 times, for 0.4 to 0.9 s, to look at the charger (every 10 s with power, planned), with both screens off. Pulling out
  the dock and plugging it in ended two suspends, and the job slept again. Only the power key turned the screens on.
- **Seen (17:33, kernel `-17`):** dock and monitor good at 3840x2160 at 60 Hz. The power key: monitor dark, tablet off and on again after 1 s, monitor lost.
  A new plug cured it.

### The sleep ends at once: the dock reports the lost link (about 95 % sure)

- The suspend switches the DisplayPort link off. 10 ms after the CPUs slept, the dock sent a message over USB-C: DisplayPort "attention" with an interrupt pulse (Type-C log; the
  count `irq_hpd` was 1 after it, and 0 after a fresh plug). The interrupt of the Type-C chip may wake the tablet, for chargers and docks.
- Not the cause: the power key (one press, before the sleep), the RTC, USB devices, the cover. Their counters did not change.
- `charge-sleep` ended the job for each unknown wake-up. The compositor turns all screens on at each end of the job, also without the face check.
- **Fix, kernel:** the driver powers the monitor down before it cuts the link, so that the dock has nothing to report.
- **Fix, `charge-sleep`:** a wake-up by the USB-C port alone stays in the job. The screens stay off, the job waits until the port is quiet (1.5 s to 10 s) and sleeps again.
  Three such wake-ups in a row, each within a minute, mute the port for 10 s, then 20 s, up to 10 minutes. The power key and the cover always work.
  - A port that stops each suspend before it begins: after 5 of them every second suspend is one that it cannot stop.
  - Also new: a charger that is plugged in or pulled out in a sleep no longer turns the screen on.
  - As before: a timer, the fingerprint sensor and the charger's complaints end the job. A new dock ends it when the cover is closed (clamshell).
  - The job clears only its own alarm. An alarm that another program has set in the clock is kept.
  - Known limits: a muted port also does not see a new charger, for 10 minutes at most. A systemd timer that is due while the job waits for a quiet port runs, but does not end
    the job.
  - `/run/buntos/woke` says `person` (also for a finger) or `other`. `bunt-lock` starts the face check only for `person`.
- **Fix, compositor:** input, a closing cover or a monitor cannot turn screens on while the tablet is up for a moment in a sleep. Before, a mouse that moved in such a
  moment turned them on, and the tablet slept again with the screens on, which can reset it.
- **Fix, compositor, EDID:** a monitor whose EDID cannot be read for a moment keeps its modes. One that came without an EDID is set up again with its saved mode, place and scale when
  the EDID is there.

### The monitor is lost: the hot-plug level is gone after the sleep (proven)

- The transmitter sends on its AUX channel only while its hot-plug level is set (`0x11e13414`, bits 0 and 1). On USB-C the driver sets the level by software, once per plug. The sleep
  switches the power domain off, the level is lost, and the resume did not set it again.
- **Proof** (kernel `-18`, 17:51, [`scripts/dock-sleep/hpd-test.py`](../../scripts/dock-sleep/hpd-test.py)): `3414` was 3 before the sleep and 0 after it. 211 AUX failures in 2 s. The two bits
  set by hand: "Link trained" after 60 ms, and the picture came back.
- It came back with 640x480: the EDID was read while AUX failed, and nobody read it again.
- **Fix (0400):** the resume sets the level from what USB-C says then: 0 if the dock is out. The link is trained for the first picture, not in each resume, so the monitor stays dark when
  the tablet looks at its charger every 10 s. After a failed EDID read the driver tries again each second, 10 times, and tells the compositor when the monitor answers. After that it tries each 30 s, only while the
  output is on, and at once when the monitor sends a message. It also trains the link again when the monitor lost it, or when it came back with fewer lanes.
- The DRM resume comes after the resume of all devices (`complete`), and programs are frozen until then. So nothing reads the EDID before the level is set.
- **Tests without the tablet:** [`scripts/dock-sleep/model/run.py`](../../scripts/dock-sleep/model/run.py) runs the real functions of the driver against a simulated transmitter and dock. It shows the
  fault without 0400 and none in 35 checks with it. `source/tests/unit/charge-sleep-test.py`: 36 cases with a simulated tablet and clock. A dock with 5 messages a second for 2 h:
  awake for 1.3 % of the time on battery, 4.0 % with a charger (3 % without the messages).

### Hand test for the dock in a sleep

Kernel `-19` with 0400 and the new packages. Copy `charge-sleep` by hand, the packages do not bring it. About 00:05:00, open work saved.
The mouse at the dock cannot wake the tablet (see below): use the power key.

1. Dock and monitor on, picture good. Press the power key. **Good:** both screens off, still off after 60 s.
2. Press the power key. **Good:** both screens on, the monitor with its own mode and place, the face check starts.
3. Sleep again. Pull the dock out, wait 10 s, plug it in, wait 10 s. **Good:** all screens stay off. Power key: both come on.
4. Sleep again. Switch the monitor off and on. **Good:** screens stay off. Power key: both come on.
5. Close the cover with the monitor on. **Good:** clamshell as before. Open it.
6. Sleep without the dock, then plug the charger in. **Good:** the screen stays off, the battery charges.

If a step fails: `journalctl -b -k | grep -i "dp-tx\|PM: suspend"` and `/var/log/buntos-charge/sleep.log`.

### The desktop stands still for 32 s after the dock is plugged in with a closed cover

- **State (2026-12-31 00:01):** fixed in kernel `-24` (0444, `patches/0155`), which runs since 00:00. The user confirms. Before, the monitor stayed **black**, and the desktop stood still when the dock came out.
  Hand test on `-24`: cover closed 00:00:23, dock out 00:00:28, sleep 00:00:30, dock in, DP-1 on at 3440x1440 at 00:00:37 with the tablet's own screen off until 00:00:51. No `vblank wait timed out`, no `flip_done timed out`. The log had this one round when it was read.
- It looks like a crash: all screens dark, no answer to cover, finger or power key. No restart, no program ended.
- **Seen:** each start of DP-1 while the tablet's own screen is off gives no vblank (`[CRTC:65:crtc-1] vblank wait timed out`), 8 of 8 times: on `-22` at 23:07:26, 23:15:28, 23:19:36 and 23:21:59, on `-23` at 23:30:07, 23:39:42, 23:40:42 and 23:57:11.
  So `-23` is not the cause.
  - On `-22` the panel came on 1 s later each time. That cured it, so nobody saw it.
  - The monitor works when the panel starts first, and goes on when the panel is turned off later.
  - When a black DP-1 is removed, the kernel waits for its frames: 3 x 10 s (`flip_done timed out` for CRTC, connector and plane) and 1 s. The compositor has one thread for this and for input.
  - After the stop the old events run: "lid closed" sent the tablet to sleep again although the cover was open.
- **Cause:** `INTMERGE` (`0x008` of `dispsys0` and `ovlsys0`) must be 0, or the overlays have no interrupt line of their own. Only the panel path wrote it, and it goes back to 1 when the display domains go off.
  The driver writes the layers in the interrupt of the overlay, so without it there is no picture and no vblank. The vendor driver writes it for each display.
- **Proof (23:57:11, on `-23`, `scripts/dock-dark/intmerge-test.py`):** monitor black, `INTMERGE` 1 in both controllers, 0 interrupts in 1 s. After the write of 0 in `ovlsys0`: 60 interrupts in 1 s, and the user saw the picture.
- **Fix, kernel (0444):** the DisplayPort path writes `INTMERGE` and `EMI_REQ_CTL` too.
- **Change in the compositor, installed since 23:39 (`patches/0154`):** a DisplayPort monitor without an EDID stays off for up to 5 s (`edid_step` in `udev.rs`), so it no longer starts with 640x480. After a stop of the loop the idle clock skips one look.
  **It does not cure this fault:** at 23:39:41 the monitor got 3440x1440 and stayed black. 472 compositor tests pass, 2 are new. A monitor that answers after more than 5 s still starts with 640x480.
- **Hand test:** cover closed with the dock in, pull the dock out, wait for the sleep (about 5 s), plug it in. **Good:** the lock screen is on the monitor in about 5 s, no `vblank wait timed out`, no `flip_done timed out`. Do it 5 times.
- **On a kernel before `-24`:** open the cover before you plug in the dock. If the desktop stands still: wait 40 s, then press the power key one time. Do not hold it.

### Cover closed, screens dark for no use: a monitor that reports itself anew comes on and stays on

- **State (2026-12-25 20:57):** fixed in `source` (`tablet`, `up105b`), 405 compositor tests pass, **not installed**. The binary for the tablet is in the VM: `~/buntos-build/jobs/up-comp/bunt-comp.new`
  (sha256 `93cac26b…`). Found in the code, never seen on the tablet. It is outside a system sleep.
- **Cause:** with a closed cover a new monitor comes on, because it can make a clamshell (`plug_stays_dark` in `idle.rs`). `blanked` stayed true, so the idle clock did not turn it off
  again. Input cured it.
- **Fix:** a monitor at the same connector again within 30 s stays dark. A new one is a normal wake-up, so the clock runs again.
- **Hand test:** cover closed, monitor and keyboard at the dock, wait until the screens go dark, switch the monitor off and on: it stays dark, and a key turns it on.

### The monitor is blank at a closed cover, the login details are on the tablet's own screen

- **State (2026-12-31):** cause proven in the code and the log, fixed by a udev rule (`patches/0156`), installed 08:50. The user: "seems better now". Log of two plugs with a closed cover (08:52:50, 08:53:26): the keyboard is `external`,
  only the monitor is in the layout 2.5 s later, no false `lid opened`, and the tablet slept after the dock was pulled out (08:53:15). Not known: if a key was pressed on the keyboard in that test.
- **Seen by the user:** dock plugged in with a closed cover: the monitor shows the lock screen without the password field. The fingerprint still unlocks.
- **Cause:** the hub in the dock says "fixed", so `65-integration.rules` tags the keyboard behind it `ID_INTEGRATION=internal`. libinput pairs an internal keyboard with the lid switch
  (`fallback_lid_keyboard_event()`): a key press at a closed cover counts as "lid opened". On 2026-12-31 at 06:39:29 `bunt-comp` logged `lid opened`, logind did not, and the switch
  had no interrupt. From then on the desktop had an open cover: at 08:44 it turned the built-in screen on, and the lock screen put its field there, on the first screen it knows.
- **Also from it:** the built-in screen was on under the closed cover, and the tablet did not sleep when the dock was pulled out (06:56).
- **Fix:** `66-buntos-tb375fc-usb-external.rules` tags each USB input device `external`.
- **Hand test:** open and close the cover once (the desktop takes the real state again). Plug in the dock, unlock, type on its keyboard, pull the dock out, wait 10 s, plug it in.
  **Good:** the login details are on the monitor. For about 3 s they can be missing: until the keyboard is there, the desktop keeps the dark screen in the layout.
  `journalctl -b | grep -i "lid opened"` has a line from logind for each one from `bunt-comp`.
- **Open:** a dock with a monitor but **no** keyboard or mouse, cover closed: the field stays on the dark screen (read in the code, not tried). `bunt-lock` would have to move it.

### Browser and T3 Code draw one time per second on the monitor at a closed cover

- **State (2026-12-31):** fixed and installed at 09:04 (`patches/0157`, `up105b` `3a2b2193`, `bunt-comp` sha256 `e232b752…`). Hand test good: windows opened on the tablet's screen, cover closed 09:05:48, dock in, unlocked 09:06:03. The user: "both are fast now".
- **Seen by the user:** scrolling very slow, text seconds after the key, in the browser and T3 Code. The processor was 97 % idle, 3 picture changes in 6 s on the monitor.
- **Way out without the fix:** open the cover for 3 s, close it. The user: "fixed it" (09:01:27 to 09:01:30).
- **Cause:** a window takes its frame callbacks from one screen. smithay changes it only if the new screen shows twice the area or has the higher refresh rate. A window that was on the tablet's own screen (120 Hz) kept it
  against the monitor (60 Hz). That screen is dark and never gives the window back, so only the callback for hidden windows is left: one per second (`HIDDEN_FRAME_INTERVAL`).
- **Why only now:** before `patches/0156` the first key at the dock "opened" the cover, and the own screen drew again. The fault itself is older.
- **Fix:** a screen that is dark or not in the layout gives the window to the screen that shows it. One new test, all 473 tests of `bunt-comp` pass.
- **Hand test:** dock out, cover open, a browser window on the tablet's screen. Close the cover, plug the dock in, unlock, scroll and type. **Good:** as fast as with an open cover.

### A USB mouse or keyboard at the dock cannot wake the tablet

- **State:** not built, a separate item. It works only in a moment when the tablet is up in its sleep.
- **Cause:** the USB controller has no wake-up source. The stock kernel sets one up in `pericfg_ao` (`0x200`) with a layout of its own (vendor version 103), so the device tree leaves
  `mediatek,syscon-wakeup` and `wakeup-source` out. And in the deep sleep INFRA is off and the USB controller loses its state.
- **Next:** read the register layout from the stock USB driver, then see if INFRA must stay on while a dock is plugged in, and what that costs.

## The first five attempts to sleep fail

- **State:** solved. The fixed driver is active since the restart on 2026-12-23 at 07:32.
  At 07:34:50 the first attempt slept.
- **Seen:** after the power key, five attempts ended with "Device or resource busy". The
  sixth one slept, 5 s later.
- **Cause:** the sleep hook tells the fingerprint service to turn the sensor off. For
  that, the service switches on the clock of the sensor, and the driver reports a
  wake-up event for it (`GF_IOC_ENABLE_SPI_CLK`). `charge-sleep` stops a sleep when such
  an event comes. After five attempts it sleeps without this check, so a press of the
  power key in that moment can be lost.
- **With a charger** the tablet wakes each 10 s, and the same code can fail five times in
  each cycle. This was not measured.
- **Fix:** no event when the clock goes on. A touch still reports its own event.
- **Install:** copy `~/buntos-build/out/fingerprint/kernel/gf/gf_tee.ko` to
  `/var/lib/tb375fc-fp/modules/<kernel version>/`, then restart. The old file is
  `~/buntos-build/fp/gf/gf_tee.ko`.

## The tablet stays awake with the screen off

- **State:** solved. Installed on 2026-12-22 (`patches/0001-*`). Seen on
  2026-12-23: T3 Code blocked the sleep at 06:58:15, the screen went off, and the retry
  at 06:59:16 put the tablet to sleep.
- **Cause:** the compositor asked for sleep one time. If a program blocked sleep at
  that moment, it did not ask again. Upstream saw 8.8 hours awake at 285 mA.
- **Fix:** it asks again each 60 seconds. A refused press of the power key turns
  the screen off, and the tablet sleeps when the block is gone.
- **T3 Code blocks sleep while an agent works.** That is its design. See
  `systemd-inhibit --list`.

## Stay Awake stays on after the charger is unplugged

- **State:** built on 2027-01-01, not installed (`patches/to-apply/0018`, on top of Night Light `0017`). Source `~/buntos-build/stay-awake/src`, branch `stay-awake-unplug`.
- **Before:** Stay Awake stayed on after an unplug and after a new login. A tablet that is taken away from its desk then never slept, also with a closed cover.
- **Rule** (`Unplug` in `comp/src/idle.rs`): it turns off after 10 s without external power, so a short drop at a dock does not count. Turned on while on battery, it
  stays on until a charger came and went. Left on from the last login, it turns off 10 s after a start on battery.
- **It looks at power, not at the monitor:** a monitor or dock that gives no power changes nothing.
- **Choice, on by default:** Settings › Battery, and the menu of the cup in the menu bar. Both follow each other. `stay_awake_ends_unplugged` in `comp-state.toml`; D-Bus `GetStayAwakeEndsUnplugged`.
- **Picture and click test without the real screen:** `X1=1082 Y2=75 ~/buntos-build/stay-awake/rig/run-menu.sh`, with a stand-in for the compositor.
- **Hand test, left:** turn on Stay Awake at the charger, pull the charger. **Good:** after about 10 s the cup is gone from the menu bar, and the log of `bunt-comp` has `stay awake: the power was unplugged`.
  Then turn it on while on battery: the cup stays.

## The time left on the battery jumps by hours

- **State:** fixed, installed on 2026-12-28 15:06 as `buntos-upower` 1.91.5-1+buntos2, built on the tablet. Patch `patches/0133`, on top of `0120`.
- **Measured on the tablet** (13 readings in 5 min 30 s, mixed load of 2.8 to 8.6 W, both numbers from the same readings): the old time went between 1 h 38 and 5 h 02 with steps of up to 161 min, the new one between 2 h 01 and 3 h 13 with steps of up to 18 min. All 99 tests pass.
- **Seen:** the time left in the battery menu and in System Settings can change by hours from one look to the next.
- **Cause:** both show the number of UPower, which divides the energy that is left by a single reading of the power draw, about every 30 seconds. A short burst of work is enough to halve the time.
- **Fix:** the power draw is averaged with the filter that KDE uses for the same number: about 80 % of a change has come through after five minutes. It is a second small patch for the UPower that buntOS already builds for this tablet (about 15 lines). The shell and Settings do not change, and the energy rate and the time to full stay as they are.
- **Tested:** all 98 integration tests of UPower 1.91.5, with a new one that fails without the change (the time drops from 8 to 2 hours at the first reading of a peak). Old and new UPower also ran for 6 minutes against a simulated battery at 60 %, with a reading every 30 seconds.
- **To check on the tablet:** build the package (`bsp/lenovo-tb375fc/upower/build.sh`, not run here), install it, and compare the time in the battery menu over some minutes of mixed use.

## The shell asks for the sound volume every 3 seconds

- **State:** fixed with `patches/0009`, installed on 2026-12-23.
- **Cause:** `POLL_INTERVAL` in `shell/src/sound.rs` starts `wpctl` and `pw-dump` each 3 seconds,
  all the time.
- **Measured** (30 s, user's desktop, one sample each): before, 550 ms CPU time in these commands and
  520 ms in `bunt-shell` itself, together 3.6% of one core. After, 230 ms for the shell and its children
  together, 0.8% of one core.
- **Fix:** one `pw-dump --monitor` runs all the time and reports changes. `bunt-shell` reads the
  volume only after a change that matters.
- **Checked without the tablet** (real PipeWire, 20 s, nothing changes): 0 reads, before 6.
- **Still to check:** wake-ups, silent and with music; volume keys, slider and `wpctl` in a terminal; the
  Bluetooth output in the menu bar; then `systemctl --user restart pipewire wireplumber` and the keys again.
