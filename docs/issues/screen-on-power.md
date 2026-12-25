# Power with the screen on

Work of 2026-12-25. The deep sleep is in [power.md](power.md).

## How to measure, also with the USB cable in

`scripts/measure-power.sh` runs on the tablet as root. Take `scripts/tablet-lock.sh` first.

```bash
measure-power.sh run 30 "desktop"
measure-power.sh ab 25 2 "60 Hz against 120" "<command for 60 Hz>" "<command for 120 Hz>"
```

With a cable it stops charging and sets the USB input to its lowest limit, so the battery gives the rest. At
the end the charger goes back to `auto` and 3 A, also after an error or a kill (a systemd timer does it then).
It does not start under 35 % battery, or when charging is off already (the guard against heat uses the same switch).

**How exact** (2026-12-25, user's desktop, 15 readings each):

| Limit of the USB input | From the battery |
|---|---|
| 100 mA | 737 mA, and 737 mA again 87 s later |
| 300 mA | 499 mA |
| 500 mA | 261 mA |

- The line is straight: 100 mA of input takes 119 mA off the reading. So a total with the cable is 119 mA too low.
- One block of 25 s moves by 10 to 40 mA with the load of the desktop. A-B-B-A with 2 pairs gives an error of about 8 mA.
- A difference under about 15 mA needs more pairs, or is "no gain".

## What costs power

User's desktop, light 41 of 100, browsers open, no video, CPUs 96 % idle. Order A-B-B-A, 25 s blocks. Total at 120 Hz: about 855 mA.

| Change | Saves | Error |
|---|---|---|
| 60 Hz instead of 120 Hz | **133 mA** | 8 |
| 30 Hz instead of 120 Hz | **187 mA** | 8 |

## Cuts, best first

Follows when all blocks are measured. The first one: a lower rate for a still picture, below.

## Memory clock and core voltage never go down

- **State:** patch 0371 is ready, not installed, not run on the tablet.
- **Seen:** the level register of DVFSRC (the block that sets both) gave the top level in 500 of 500 readings in 2 s:
  memory 8533 Mbit/s, core 0.775 V, also with a still picture. All request registers were 0.
- **Cause:** the driver sends the `INIT` call, which holds the top level, and never the `START` call that lets go.
  Before that driver the tablet ran with 0.725 V, as the bootloader leaves it.
- **Fix:** `/sys/bus/platform/devices/1c00f000.system-controller/floor` takes `hold` (default, as today) or
  `<core 3-5> <memory 1-9>`. The core stays at 0.725 V or more. Sleep and restart go back to `hold`.
- **Highest memory level for each core level:** 6 at level 3, 7 at level 4, 9 at level 5.
- **Open:** does the hardware go above the floor by itself under load? The vendor has a driver (`cm_mgr`) that
  raises the memory clock with the CPU load. Without it, a low floor can make programs slower.

## A still picture goes out 120 times a second

- **State:** patch 0370 is ready, not installed. It passes a model of the two display links, and has not run on the tablet.
- **Cause:** the panel has no memory of its own that we use, so the overlays read 21.7 MB for each frame.
- **Fix:** `idle_hz` of `mediatek_drm` (0 = off, 60 or 30). After 100 ms without a new picture the pause between two frames gets
  longer; the next picture makes it short again. No new mode, no black gap. The vendor's driver does the same.
- **Cost:** the first new picture after a pause comes later: at most 42 ms after a 60 Hz pause and 90 ms after a
  30 Hz pause in the model.
- **Not known:** if the panel changes its brightness a little when the rate changes. Only a person can see that.

## Test after the next kernel

Copy `scripts/measure-power.sh` and `scripts/kernel-test/screen-power-test.sh` into one folder on the tablet, close all videos, then as root:

1. `screen-power-test.sh floor`: about 00:07:00. It lowers one level at a time under load and stops at the first late frame.
   `mediatek_drm.underruns` (patch 0372) counts them.
2. `screen-power-test.sh still`: about 00:11:00. A person looks at the screen: flicker, a change of brightness, faults on one half.
3. Pen, touch and scrolling with `idle_hz` 60, then 30.
4. Take back: `echo hold` into `floor` and `echo 0` into `idle_hz`. A restart does it too.

## 60 Hz while the power mode is "saver"

- **State:** ready in `scripts/saver-rate/`, not installed. 8 of 8 checks pass with simulated bus tools.
- **Seen:** the "saver" mode in the menu bar only keeps the compositor from raising the GPU clock.
- **Fix:** a user service that sets 60 Hz when the mode changes to "saver" and brings the old rate back after it. A rate that the user
  picks meanwhile stays. It waits for a signal, so it costs nothing between the changes.
- **Install:** `scripts/saver-rate/install.sh install` as the user on the tablet, no logout. Take back: `install.sh undo`.
- **Without it:** Settings, screen, 60 Hz saves the same, all the time.

## Looked at, no gain

- **GPU:** it powers off by itself after 50 ms. It was off for 80 % of the first 72 minutes. Awake it stays at 265 MHz, the lowest clock.
- **Display voltage (VMM):** already 0.6 V, the lowest level.
- **Wi-Fi power saving:** already on.
