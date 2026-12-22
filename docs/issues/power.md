# Sleep and battery

## Sleep uses too much power

- **State:** open. Nothing is measured on this tablet yet. The recorder, two test
  modules and one kernel patch are ready; none of them has run in a real sleep.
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
- **PLLs without a user (seen awake on 2026-12-22 and 23):** `msdcpll`, `adsppll`,
  `apll1`, `apll2` and `imgpll` run with 0 users, because the kernel starts with
  `clk_ignore_unused`. The stock kernel switches off all unused PLLs, and three of
  these (`adsppll`, `apll1`, `apll2`) are in its list of PLLs that must be off for
  the deep states. The gain is not measured.
- **Votes that count as done too early:** the stock kernel waits until a vote of a
  mux or gate shows, then for "done". BuntOS did not wait for the first part for the
  muxes and for three peripheral gates. `patches/to-apply/0003-*` (kernel patch 0277)
  adds it. This may be why the voter does not release `univpll`; that is not proven,
  so 0187 stays. The changed files compile; no kernel was built with it.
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

1. **Baseline.** No module. Read `/var/lib/sleep-log/log`, the newest `state-*` file and
   the journal. Check that Wi-Fi, the fingerprint reader and the screen came back.
2. **`plloff.ko mask=1`**, then `mask=14`. No sleep is needed to see if a device fails.
   Play a sound after `mask=14`.
3. **`stocksleep.ko stage=1`:** the call on each CPU, same idle state.
4. **`stage=2`** (after a restart): also the interrupt of the power controller.
5. **`stage=3`** (after a restart): also the state `0x020180ff`. Highest risk of a
   freeze.
6. **Kernel with patch 0277**, 0187 still in. Then a second kernel without 0187. The
   previous kernel stays in the recovery menu.

A step is a success if the current falls, or if the 26 MHz or core voltage counter is
more than 0. Record each result here, also a failure.

**Earlier attempts, no result:** on 2026-12-22 at 19:21 the tablet slept for about 1 s,
with the dock and charger, and returned normally. A scripted sleep at 23:37 did not
start: polkit did not permit it.

**On the Mac, for step 6:** `git am` the files in `patches/to-apply/` on branch
`tablet`, export, then [build the kernel](../build.md#kernel).

## The tablet stays awake with the screen off

- **State:** installed on 2026-12-22 (`patches/to-apply/0001-*`). The retry itself
  was not seen on the tablet yet.
- **Cause:** the compositor asked for sleep one time. If a program blocked sleep at
  that moment, it did not ask again. Upstream saw 8.8 hours awake at 285 mA.
- **Fix:** it asks again each 60 seconds. A refused press of the power key turns
  the screen off, and the tablet sleeps when the block is gone.
- **T3 Code blocks sleep while an agent works.** That is its design. See
  `systemd-inhibit --list`.

## The shell asks for the sound volume every 3 seconds

- **State:** found by the speed thread on 2026-12-23, not fixed.
- **Cause:** `POLL_INTERVAL` in `shell/src/sound.rs` starts `wpctl` and `pw-dump` each 3 seconds,
  all the time.
- **Measured** (30 s, user's desktop, one sample): 550 ms CPU time in these commands and 520 ms in
  `bunt-shell` itself, together 3.6% of one core. How much of the 520 ms is from this is not known.
- **Possible fix:** wait for a change event from PipeWire instead of a poll.
