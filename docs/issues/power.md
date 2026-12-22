# Sleep and battery

## Sleep uses too much power

- **State:** open. Nothing is measured on this tablet yet.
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
- **Next:**
  1. Get a baseline. The user removes the USB cable and lets the tablet sleep for
     at least 30 minutes while no agent works. The recorder writes
     `/var/lib/sleep-log/log`.
  2. Then follow section 5 of the research. The first steps only read.
- **Danger:** a write to a vote slot of another processor restarts the tablet
  after about 30 seconds (upstream, `0xEC4`/`0xECC`/`0xED4`). A failed switch-off
  of a display domain does the same.

## The tablet stays awake with the screen off

- **State:** installed on 2026-12-22 (`patches/to-apply/0001-*`). The retry itself
  was not seen on the tablet yet.
- **Cause:** the compositor asked for sleep one time. If a program blocked sleep at
  that moment, it did not ask again. Upstream saw 8.8 hours awake at 285 mA.
- **Fix:** it asks again each 60 seconds. A refused press of the power key turns
  the screen off, and the tablet sleeps when the block is gone.
- **T3 Code blocks sleep while an agent works.** That is its design. See
  `systemd-inhibit --list`.
