# Sleep and battery

## Sleep uses too much power

- **State:** open. The baseline is **162 mA** (2026-12-23). **Best test: 112 mA**, with the display domains, the audio processor, unused
  clocks and the radios off (sleep 2 of [step 6](#step-6-the-test-kernel)). The core voltage still stays on, because of `MM_INFRA` and PLLs.
  Nothing of this is permanent yet. The kernel patch for it (0285) is in kernels `-6` and `-7` (2026-12-24), not installed: see [the patch](#kernel-patch-0285).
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
3. Copy `spmlog.ko` to `/var/lib/sleep-log/7.2.12-tb375fc-<n>/`.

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
  4. A sleep that starts with the screen on, with `console_suspend` off. Install the service only together with the fix of that crash (above).

### Kernel patches 0287 to 0290

- **State of 0287 to 0289:** now `patches/0034-*`, in kernel `-8` (built 2026-12-24, on the tablet, not installed). Both QEMU package tests pass, but
  QEMU has none of this hardware, so the patches have not run yet. Read from the built kernel: `keep_univpll` is on, `mmdvfs_init` and `gce_idle` are off. So
  without a switch `-8` does what `-7` does.
- **State of 0290:** in `patches/to-apply/0002-*`, compiled only. **Not in `-8`:** it came to `main` during that build, so it needs kernel `-9`. It has no switch:
  the sound driver suspends in each sleep. Test it first on `-9`: play sound, sleep 1 minute, wake. Sound must come back, from the speakers and
  Bluetooth, and `AUDIO` must be gone from `[last]`.

| Patch | Switch | What it does |
|---|---|---|
| 0287 | `/sys/module/clk_mt6897_apmixedsys/parameters/keep_univpll` = 0 | `univpll` goes off with its last user, in a sleep. **Highest risk:** before 0279, I2C and USB did not come back, and the tablet restarted |
| 0288 | `/sys/module/mt6897_vcp/parameters/mmdvfs_init` = 1 | The video firmware drops its PLL votes at each start, as with the vendor |
| 0289 | `/sys/module/mtk_smi/parameters/gce_idle` = 1 | The command queue does not ask for memory in a sleep |

- **Test order on `-8`, one at a time, each with the user's yes:**
  1. `mmdvfs_init` = 1, then `1` and `0` to `/sys/kernel/debug/mt6897-vcp/hold`. `hwv.py`: `0xf90` must go to 0. Then `race.sh`, a face unlock, and `0xf90` again.
  2. `gce_idle` = 1, a sleep of 1 minute. `dmesg`: `command queue request 0x… -> 0`. `GCE` must be gone from `[last]`. Then a video.
  3. `mm-infra 0` in `always_on` (0280), a sleep of 1 minute.
  4. `keep_univpll` = 0, with 1 done and `0xf90` = 0, a sleep of 1 minute with `console_suspend` off. A failure now prints the registers of the voter.
- **Compile without `sudo`:** `~/buntos-build/k5/userchroot.sh "bash ~/buntos-build/k5/scan8.sh"`.

### Kernel patches for `-9`: UFS LP, radios `fw_own`, built-in s2idle and sleep watchdog (`patches/to-apply/0003` to `0007`)

- **State:** written and cross-compiled with `W=1` offline against Linux 7.2.12 + `0001`..`0290` (0 warnings, DTB builds cleanly, clean-room `git am` verified); **not tested on hardware yet**. Ready in `patches/to-apply/` on top of `0002` (`0290`) for kernel `-9`. All new kernel behavior except the `vufs_vccq` DTS mode list is **off by default** until toggled.

| `to-apply/` | Kernel patch | Switch (default off) | What it does |
|---|---|---|---|
| `0003` | DTS (`mt6897-lenovo-tb375fc.dts`) | none (`regulator-allowed-modes = <0 2>`) | Allows AUTO (`0`) and LP (`2`) modes on `vufs_vccq` (`mt6319_8_vbuck3`), fixing `vufs_vccq: mode operation not allowed` |
| `0004` | `0291` (`mt7921soc`) | `/sys/module/mt7921soc/parameters/sleep_fw_own` = 1 | Quiesces work/timers/NAPI/WFDMA/IRQ and hands WF MCU ownership to firmware in suspend; reclaims driver own and restores DMASHDL on WFDMA reinit in resume |
| `0004` | `0292` (`mtk_connsys`) | `/sys/module/mtk_connsys/parameters/lp_mode` = 1 | Switches the five active connectivity LDOs (`VRFIO18`, `VCN13`, `VCN33_1`, `VCN33_2`, `VANT18`) between `REGULATOR_MODE_NORMAL` and `REGULATOR_MODE_IDLE` |
| `0005` | `0293` (`btmtkbeif`) | `/sys/module/btmtkbeif/parameters/sleep_fw_own` = 1 or 2; `/sys/kernel/debug/btmtkbeif/own` | Wakes conninfra around `driver_own`, reclaims ownership on `sw_irq`, logs the six BGF ownership CSRs (`0x60030/34/38/3c/22c/a10`), adds awake `fw`/`drv`/`fw_blank`/`drv_unblank`/`cycle` debugfs commands, and adds suspend/resume `fw_own` (`2` also sends `WMT_MISC_BLANK`) |
| `0006` | `0294` (`mt6897_sleep`) | `/sys/module/mt6897_sleep/parameters/stage` = 1..3 (or `mt6897_sleep.stage=`) | Built-in replacement for `stocksleep.ko` calling `psci_cpu_suspend_enter()` directly (no `kallsyms` lookup or out-of-tree module rebuild) |
| `0007` | `0295` (`mtk_wdt`) | `/sys/module/mtk_wdt/parameters/sleep_timeout` = 2..31 (default 0) | One-shot hardware reset watchdog for the next single short sleep (`<= 20 s` `rtcwake`). Disables pretimeout during that sleep so a `noirq`/EL3 hang auto-reboots into `pstore`/`kedump`; `mtk_wdt_resume()` restores the original settings and clears `sleep_timeout` back to `0` automatically |

- **Upgraded sleep diagnostics (`sleep/`, compiled with `W=1` / mock-tested offline, not rebuilt on tablet yet):**
  - `sleep/spmlog/spmlog.c`: adds SPM `PWR_STATUS` (`0xfb0..0xfbc`) and opt-in `extra=1` passive reads of `SRCLKEN_RC` (`0x1c00d114..0x148`, including UFS sub-ID 13) and `DVFSRC` (`+0x18`, `+0x80`, `+0x5f0`). Default `extra=0` makes no new MMIO reads outside SPM.
  - `sleep/spm-requests.py`: also decodes `0x978`/`0x97c` milestones and aborts, `R13` (`0x110`), `wake` (`0x634`/`0x800`), `hwv` PLL/domain enable bits, `pcm_timer` 26M/VCORE percentages, `suspend` counter deltas, and optional `rc`/`dvfsrc` lines (accepts `-` for `SPM_REG_H` to inspect these without `spm_reg.h`).
  - `sleep/clkoff/clkoff.c`: adds optional group 9 (`peri_ao_disp_pwm1`, `mask` bit 9 = `512`) and group 10 (`peri_ao_spi0_bclk`, bit 10 = `1024`) — both unused on TB375FC (backlight is `disp_pwm0`, fingerprint is `spi1`, touch/pen is `spi2`) — and reports `peri_ao_uart3` and `peri_ao_disp_pwm0` read-only.
  - `sleep/hooks/radio-off-test`: auto-detects `/sys/module/mt6897_sleep/parameters/stage` on kernel `-9`+ before falling back to `stocksleep.ko`.
  - `sleep/auto-test.sh`: unattended `rtcwake` + `systemctl suspend` ladder runner (see below).
- **Test order on `-9`, one at a time, each with the user's yes:**
  1. Check `dmesg | grep vufs_vccq`: confirm `mode operation not allowed` is gone and storage works normally across boot and sleep.
  2. Test `0290` (audio suspend): play sound, sleep 1 minute, wake; confirm speakers + Bluetooth return and `AUDIO` is gone from `[last]`.
  3. Test `mt6897_sleep` (`0294`): set `stage=1`, then `stage=2`, then `stage=3` (with radios off first) and confirm `suspend ap` ticks advance without `stocksleep.ko`.
  4. Test `btmtkbeif` awake first: `cat /sys/kernel/debug/btmtkbeif/own`, then `echo cycle > /sys/kernel/debug/btmtkbeif/own` (and `fw_blank`/`drv_unblank` if needed); inspect the six CSRs in `dmesg`. Only after awake cycling passes, test `sleep_fw_own=1` (or `2`) across a short sleep.
  5. Test `mt7921soc` `sleep_fw_own=1` across a short sleep (check `dmesg` for `WF: driver own after sleep (reinit=...)` and Wi-Fi reconnect); then combine Wi-Fi + BT `sleep_fw_own` with `mt6897_sleep` `stage=3` and verify `CONN2AP` (`0x20`) no longer wakes the tablet.
  6. Test `mtk_connsys` `lp_mode=1` while awake (check Wi-Fi + BT traffic), then measure current across a 30-minute `soak` sleep.

### Unattended remote sleep testing (`sleep/auto-test.sh`)

- **Why unplugged + detached over Wi-Fi/Tailscale:** plugging in USB triggers `charge-sleep` (10 s wakes), skips `sleep-log` mA recording (`mt6375-charger/online != 0`), and keeps `mtu3` / `PERISYS` bit 17 / `univpll` active. Instead, leave the tablet unplugged on battery and kick off `sleep/auto-test.sh --detach` over SSH from the Mac or Legion. Because `bunt-comp` (`patches/0033`) handles `PrepareForSleep`, `rtcwake -m no -s <secs>` + `systemctl suspend` blanks the screen, sleeps, and wakes automatically without anyone touching the tablet.
- **Safety guards (verified offline against a mock `/sys`, not yet run on hardware):**
  - Refuses to start if USB charger is online (unless `--allow-usb` for awake checks) or battery `< 20%`.
  - Waits for blocking `systemd-inhibit` sleep locks (e.g. T3 Code's 60 s lock) while allowing `delay` inhibitors (`bunt-comp`).
  - Persists `STEP`/`PHASE` to `/var/lib/sleep-log/auto-latest/state` and calls `sync` *before* each suspend so a hard crash/reboot leaves exact evidence of the failing step.
  - On kernels with patch `0295`, automatically arms `mtk_wdt` `sleep_timeout=31` **only** for short pass/fail sleeps (`<= 20 s`, default `15 s`), clears it immediately on resume and in an `EXIT` trap, and **never** arms it for long `soak` sleeps (`> 20 s`).
  - Sets `console_suspend=N` on risky steps (`k8-mm-infra`, `k8-univpll`), checks `hwv 0xf90 == 0` before `keep_univpll=0`, scans each step's `dmesg` delta for `off failed`, IOMMU faults, voter timeouts, `no driver own`, or `BUG:`/`Oops:` (aborting immediately on first error), checks Wi-Fi returns, and appends `sleep-log` + `sleep/spm-requests.py` output to `/var/lib/sleep-log/auto-latest/report.log`.
- **Remote commands (from Mac or Legion, tablet unplugged):**
  ```sh
  # Check switches, battery, inhibitors, and last run
  ssh ray@xiaoxin-pad '/home/ray/Projects/buntos_tablet/sleep/auto-test.sh status'

  # Kernel -8 ladder (mmdvfs_init, gce_idle, mm-infra, keep_univpll)
  ssh ray@xiaoxin-pad 'sudo /home/ray/Projects/buntos_tablet/sleep/auto-test.sh --detach --release-display k8'

  # Kernel -9 ladder (vufs, stage 1/2/3, btmtkbeif awake+sleep, mt7921soc, combined stage=3, connsys lp)
  ssh ray@xiaoxin-pad 'sudo /home/ray/Projects/buntos_tablet/sleep/auto-test.sh --detach --release-display k9'

  # Single step or 30-minute battery current soak (watchdog NOT armed for soak)
  ssh ray@xiaoxin-pad 'sudo /home/ray/Projects/buntos_tablet/sleep/auto-test.sh --detach step k9-bt-sleep-blank'
  ssh ray@xiaoxin-pad 'sudo /home/ray/Projects/buntos_tablet/sleep/auto-test.sh --detach soak 1800'

  # Read report after wake (or after watchdog auto-reboot)
  ssh ray@xiaoxin-pad '/home/ray/Projects/buntos_tablet/sleep/auto-test.sh last'
  ssh ray@xiaoxin-pad 'cat /var/lib/sleep-log/auto-latest/state'
  ```
- **If a risky step triggers a watchdog reboot or SSPM reset:** SSH back in after ~60 s and inspect `/var/lib/sleep-log/auto-latest/state`, `/var/lib/sleep-log/auto-latest/report.log`, `/sys/fs/pstore/`, and `/var/lib/buntos/kedump/`.

### Handoff for Mac/tablet thread (next steps for Claude)

1. **Kernel `-8` (already built, in `~/buntos-build/debs/` and `modules-8/` on the tablet):**
   - Ask the user before installing `-8` and rebooting.
   - Test `-8` either manually (steps 1–4 above) or unplugged via `sleep/auto-test.sh --detach --release-display k8` (note: `-8` does not have `0295` watchdog yet, so `k8-mm-infra` and `k8-univpll` will still require a manual hard reboot if they hang — consider testing `k8-mmdvfs` + `k8-gce-idle` first, or jumping straight to `-9` once `-8`'s `mmdvfs_init`/`gce_idle` check passes so `0295` protects the risky steps).
2. **Apply `patches/to-apply/0002`–`0007` on the Mac and build kernel `-9`:**
   ```sh
   git pull --rebase origin main
   git -C source checkout tablet
   git -C source am "$PWD"/patches/to-apply/000[2-7]-*.patch
   rm -f patches/[0-9]*.patch
   git -C source format-patch origin/main -o ../patches
   rm -f patches/to-apply/000[2-7]-*.patch
   ```
   Then build kernel `-9` in `buntos-dev` (`docs/build.md`), plus `scripts/modules-vm.sh 9` (which picks up the updated `sleep/spmlog/spmlog.c` and `sleep/clkoff/clkoff.c`), copy the deb + `modules-9/` to the tablet, install `/var/lib/sleep-log/7.2.12-tb375fc-9/spmlog.ko` and updated `sleep/hooks/radio-off-test` (if using `k9-stage3-noradio`), and commit + push the re-exported `patches/`.
3. **Run kernel `-9` tests with `sleep/auto-test.sh`:**
   - Enable `spmlog` `extra=1` (`step spmlog-extra`) before a sleep so `SRCLKEN_RC` (including UFS sub-ID 13) and `DVFSRC` are captured in `state-*`.
   - Run `k9` (and `k8` steps if not yet proven) on battery, then run `soak 1800` once all switches are active to measure real deep-sleep mA and verify `suspend 26m` / `suspend vcore` counters advance > 0.
4. **Known remaining hardware unknowns to watch in `[last]` / `spmlog extra=1`:**
   - `PERISYS` bits 4–6 (`UART3`, backlight PWM `disp_pwm0`, `SPI0`): test `clkoff` bits 9/10 (`mask=1536`) for `disp_pwm1`/`spi0`; if `UART3` or `disp_pwm0` still holds `PERISYS` in `[last]`, investigate `mtk-uart` / `pwm-mtk-disp` runtime suspend next.
   - `DVFSRC` (`dvfsrc` lines in `spmlog extra=1`): if `26m` turns off (`suspend 26m > 0`) while `vcore` stays `0`, check `dvfsrc` `sw_req`/`vcore`/`level` for a leftover VCORE floor vote.
   - `tvdpll` / `imgpll`: unused HWV-gated PLLs; check whether they still appear in `hwv` `pll_en` once `mmdvfs_init=1`, `mm-infra=0`, and `keep_univpll=0` are proven.

### What still blocks the deep state

- **Kernel `-5` alone will probably not reach the deep state:** Linux still holds `univpll` (0187).
- **The video firmware also held PLLs:** in the last recorded sleep (`state-1797974543`) `0xf90` was 6 (`univpll` and `mmpll`). After a video it is 0, measured on
  2026-12-23 with `~/buntos-build/k5/cam/hwv.py` (reads only). It was 6 again a few
  seconds after the wake-up of sleep 1, probably from the face unlock on the lock screen. So play a video as the last step before a sleep test.
- **After these tests, in one kernel:** 0187 out, the firmware set up at the start, and the command queue switched off before `mm-infra`.
- **Seen beside it:** `vufs_vccq: mode operation not allowed` in each boot (26 to 465 times). `ufs-mediatek.c:1762` asks for `REGULATOR_MODE_IDLE`/`NORMAL` on `mt6319_8_vbuck3`, which had no `regulator-allowed-modes`. Fixed in `patches/to-apply/0003` (compiled only, not tested on hardware yet).
- **Radios:** draft opt-in patches for `mt7921soc` (`0291`), `mtk_connsys` (`0292`) and `btmtkbeif` (`0293`) are ready in `patches/to-apply/0004`–`0005` for kernel `-9`. Until tested, `stage=3` deep sleep still needs both drivers unloaded.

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
