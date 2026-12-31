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

## Total with everything that is installed now (2026-12-25 20:58, kernel `-21`, packages `r1100`)

On battery, nobody at the tablet, automatic brightness at light 10 of 100, Helium and Settings open, variable refresh rate, memory at full speed: **379 mA** (median of 45 s, 374 to 552).
Not the same conditions as the 855 mA below (light 41, 120 Hz, a cable). With the measured steps of light and refresh rate, about 525 mA were to be expected; the rest is not explained.
Settings with an open window looks for Wi-Fi networks each 15 s: 0.6 % of one CPU, plus 0.5 % for NetworkManager. The screen never goes off by itself: no time is set.

## What costs power

User's desktop, light 41 of 100, browsers open, no video, CPUs 96 % idle. Order A-B-B-A, 25 s blocks. Total at 120 Hz: about 855 mA.

| Change | Saves | Error |
|---|---|---|
| 60 Hz instead of 120 Hz | **133 mA** | 8 |
| 30 Hz instead of 120 Hz | **187 mA** | 8 |
| Light 41 instead of 100 | **1226 mA** | 7 |
| Light 10 instead of 41 | **143 mA** | 9 |
| Wi-Fi off, against connected and quiet | **86 mA** (93 in an earlier block) | 3 (7) |
| All browsers stopped (24 processes, no video) | 16 mA | 7 |
| All helper programs stopped too: shell, Tailscale, USB watcher, sensors, file services | 4 mA: no gain | 4 |
| A paused video in a Chromium window removed | 24 mA (38 without one unsteady block) | 14 |
| Bluetooth off (nothing connected) | 4 mA: no gain | 10 |
| `input-boost` off, nobody touches the tablet | 2 mA more: no gain | 12 |

**Programs are not the cost.** With all of them stopped, about 820 mA stay: the CPUs are 99 % idle, the GPU is off, and the
screen still shows a still picture at 120 Hz.

**Where about 825 mA go** (120 Hz, light 41, browsers stopped, totals with the 119 mA of the cable added):

| Part | mA |
|---|---|
| 120 Hz instead of 30 Hz | 187 |
| Light at 41 | 176 |
| Wi-Fi chip | 86 |
| All the rest: memory and core voltage at the top level, the panel and display at 30 Hz, rails that are always on | about 375 |

**Light** (one pass upwards, 6 readings for each level, about +-30 mA; totals, with the 119 mA added):

| Level | 1 | 10 | 20 | 30 | 41 | 50 | 60 | 70 | 80 | 90 | 100 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| mA | 658 | 669 | 699 | 774 | 834 | 911 | 1036 | 1206 | 1406 | 1708 | 2073 |

The levels follow the eye, so the top costs most: from 100 to 80 saves about 670 mA, from 41 to 20 about 135 mA.

## Cuts, best first

| # | Cut | Saves | Risk | Work left | State |
|---|---|---|---|---|---|
| 1 | Less light: automatic brightness ([desktop.md](desktop.md)), or by hand | 670 mA from 100 to 80 | none | none | installed on 2026-12-25 |
| 2 | Lower rate for a still picture: 0380 (variable rate), 0370 as the second way | up to 187 mA on a still desktop | flicker or a change of brightness | none | installed, on since 2026-12-25 17:07: 170 to 185 mA less on a still desktop |
| 3 | 60 Hz while the power mode is "saver" (`scripts/saver-rate`) | 133 mA on a still desktop; not measured while things move | none seen; scrolling is less smooth | none | installed on 2026-12-25 |
| 4 | Low-power state of the Wi-Fi chip | at most about 86 mA | lost connection, slow first packet | test on the tablet | patches 0390 to 0392 are in the kernel, off |
| 5 | Memory clock and core voltage below the top (0375) | 57 mA with memory floor 6, 76 mA with floor 4 | late frames, slower programs | result of some days of use | on since 2026-12-26. 36 of 36 deep sleeps good |
| 6 | Decoder off while a video is paused | 25 to 40 mA | a short delay at "play" | none | installed on 2026-12-25 |
| 7 | Compressed pictures for the overlays (0381) | not known | faults in the picture | test on the tablet | thread "frames" |

2 and 3 do not add up on a still picture: both lower the same rate.

## Memory clock and core voltage never go down

- **State:** patch 0375 of `job/kernel-tuning` (parameter `mtk_dvfsrc.scale`) is the fix, with 0410 for the sleep. In the kernel since `-17`, on since 2026-12-26. **Measured on 2026-12-25: 76 mA less (error 3), and 57 mA with the floor at memory level 6.** My own patch
  0371 for the same is gone.
- **Seen:** the level register of DVFSRC (the block that sets both) gave the top level in 500 of 500 readings in 2 s:
  memory 8533 Mbit/s, core 0.775 V, also with a still picture.
- **Cause:** the driver sends the `INIT` call, which holds the top level, and never the `START` call that lets go.
- **Lowest core step is 4.** At step 3 the stock clock table allows 624 MHz for the display clocks, and ours run at 687.5 MHz.

## A still picture goes out 120 times a second

- **State:** patch 0370 is in kernel `-17`, off. It passes a model of the two display links, and has not run on the tablet.
- **Cause:** the panel has no memory of its own that we use, so the overlays read 21.7 MB for each frame.
- **Fix:** `idle_hz` of `mediatek_drm` (0 = off, 60 or 30). After 100 ms without a new picture the pause between two frames gets
  longer; the next picture makes it short again. No new mode, no black gap. The vendor's driver does the same.
- **Cost:** the first new picture after a pause comes later: at most 42 ms after a 60 Hz pause and 90 ms after a
  30 Hz pause in the model.
- **Default:** the variable refresh rate of the thread "frames" (patch 0380) does the same and starts a new frame at once. While it
  is on, `idle_hz` does nothing. 0370 is the way for a compositor without it, and stays off by default.
- **A client that waits for vblanks without a commit** gets only 60 or 30 of them in a second while the rate is low.
- **Not known:** if the panel changes its brightness a little when the rate changes. Only a person can see that.

## Test after the next kernel

Copy `scripts/measure-power.sh` and `scripts/kernel-test/screen-power-test.sh` into one folder on the tablet, close all videos, then as root:

1. `screen-power-test.sh memory`: about 00:12:00. It first starves the screen on purpose for 6 s: faults on the screen are right then.
   `mediatek_drm.underruns` (patch 0372, on with `count_underruns`) must go up, or the test stops, because nobody has seen this
   counter work on the chip. Then it lowers one memory level at a time under load, stops at the first late frame, and measures
   what level 7 and the lowest good level save.
   **Result (2026-12-25 17:08, kernel `-17`):** the counter stayed at 0, also at memory level 0 with eight programs that write memory. So nobody knows if it works, and the
   test stopped by itself. Nothing hung. Then by hand, still desktop, variable refresh, light 41 %:

   | Setting | Still level | Power | Read delay, small core / mid core | Copy, small / mid | Program start (mean of 3) |
   |---|---|---|---|---|---|
   | `scale=0` | core 5, memory 8 | 499 mA + 119 | 163 / 107 ns | 13.1 / 10.0 GB/s | 88.8 ms |
   | `scale=2` | core 4, memory 4 | 76 ± 3 mA less | 229 / 155 ns | 9.8 / 11.4 GB/s | 89.5 ms |
   | `scale=2 scale_dram=6` | core 4, memory 6 | 57 mA less (19 ± 3 more than memory 4) | 166 / 118 ns | 11.5 / 12.6 GB/s | 88.8 ms |

   Program starts spread by 3 %, so they show no difference. **Choice: floor 6,** far from the level where the screen could suffer, and with almost the normal delay.
   **Do not turn it on without patch 0410 (kernel `-21`): the tablet restarted by itself at the start of a deep sleep (2026-12-25 17:37:38, kernel `-17`, `scale=2 scale_dram=6`).** The dock was out, so this was the
   first sleep in stage 3 on battery with `-17`. The journal ends at `PM: suspend entry`. The boot loader says `buntos.lk_bootreason=ocp` (over-current protection of a supply),
   the only one in 45 starts. Suspect, not proven: the `START` call of DVFSRC (0375) leaves the firmware in a state that the deepest sleep does not expect, also after the way back
   to the top level. Not excluded: kernel `-17` itself. Done: a fresh start of `-17`,
   `scale` never used, no dock, on battery (17:43:27 to 17:44:20): good, 53 s in stage 3 on all 8 cores, 0 refused. Then the same order as before
   the restart (monitor on, power key, failed sleep of 0.5 s, dock out, power key), again without `scale`: good, 57 s in stage 3 (17:46:00 to 17:46:57). So the slower memory is the
   probable cause; the way in which it does that is not known.
   **Study of 2026-12-25:** [mt6897-memory-scale-sleep.md](../research/mt6897-memory-scale-sleep.md). `ocp` also stands for a supply that is too low. The `START` call itself is not the
   cause. Measured awake: an uneven number of level changes leaves the memory on its second bank, and no sleep without `scale` starts from it. That this is the cause is not proven.
   Patch 0410 repairs the bank before each sleep, and allows a deep sleep after use only with `mtk_dvfsrc.scale_deep=1`. Its first version, in kernel `-19`, failed the awake test
   (2026-12-25 18:54, 40 of 40 rounds): it never changed the bank. `-20` repairs the bank (20 of 20), but two notes of the power controller stayed different in 6 of 20 rounds under load.
   `-21` corrects them too: **40 of 40 rounds good** (19:54). **24 of 24 deep sleeps with it on were good** (2026-12-25 21:09 to 21:29, 3 of them after a repair of the bank).
   The order of the restart with the dock is good too (21:57, step 5 there).
   Ten more sleeps at 22:00, 8 of them after a repair: all good, so 35 of 35. A night of 8 hours in one piece is good too (2026-12-26).
   **On at each start since 2026-12-26 06:17** (`scripts/memory-scale/`, the user's decision), since 2026-12-28 only after the first deep sleep of the start
   ([power.md](power.md#only-the-first-sleep-after-a-start-is-deep)). **Next:** the result of some days of use.
   On `-19` and `-20`, no sleep with `scale`.
   Tool: `speed/measure/memory/memspeed.c`. Set `scale` to 0 before a change of `scale_dram`. Not tested yet: a video, the camera, the dock and a sleep with it on.
2. `screen-power-test.sh still`: about 00:11:00. A person looks at the screen: flicker, a change of brightness, faults on one half.
3. Pen, touch and scrolling with `idle_hz` 60, then 30.
4. Take back: `echo 0` into `scale` and into `idle_hz`. A restart does it too.

## 60 Hz while the power mode is "saver"

- **State:** installed on 2026-12-25 16:38 from `scripts/saver-rate/`. 8 of 8 checks pass with simulated bus tools. Run by hand on the tablet
  (2026-12-25 12:55): 120 Hz, then 60 Hz 4 s after the change to "saver", then 120 Hz again after it.
- **Seen:** the "saver" mode in the menu bar only keeps the compositor from raising the GPU clock.
- **Fix:** a user service that sets 60 Hz when the mode changes to "saver" and brings the old rate back after it. A rate that the user
  picks meanwhile stays. It waits for a signal, so it costs nothing between the changes.
- **Install:** for all accounts since 2027-01-01, by `scripts/all-accounts/install.sh` ([new-account.md](new-account.md)). `scripts/saver-rate/install.sh` is the older one for a single user.
- **Without it:** Settings, screen, 60 Hz saves the same, all the time.

## A paused video keeps the decoder on

- **State:** solved on 2026-12-25 at 13:10 with the video driver `cd635e31…`: after 10 s without a picture it gives the decoder back. Checked in
  Chromium: the decoder is `suspended` during the pause, and the video goes on in hardware.
- **It counts from the next start of each browser.** A browser that was open before still uses the old driver.
- **Before:** a paused video cost 25 to 40 mA, and would have held the memory of patch 0375 at the top level.

## A video holds the memory at its top level

- **State:** **installed** on 2026-12-28 as two modules of kernel `-21`, by `scripts/video-power/install.sh install` (`undo` goes back). For the next kernel: patch 0441
  (`patches/0122`). Left: some days of use.
- **Seen:** with `mtk_dvfsrc.scale` on, the level stays at core 5, memory 8 during each video.
- **Cause:** `mt6897_vcp_start()` takes `mtk_dvfsrc_hold()` for the decoder and the camera (0375). The decoder also asks for a CPU wake-up time of
  100 us at most, so all CPUs stay in the lightest idle state (82 % of the time in WFI).
- **Fix:** the decoder starts the coprocessor without the hold, and asks for no wake-up time. The camera keeps its hold, also during a video. A picture above
  2560x1600 pixels keeps the old settings, because 4K AV1 drops frames without them
  ([kernel.md](kernel.md#4k-av1-at-60-fps-drops-frames-when-the-decoder-saves-power)).
- **Measured:** Helium in fullscreen, on battery, order old, new, new, old (light 139 of 400, stages of 15 to 20 s):

  | Video | Old | New | Less |
  |---|---|---|---|
  | AV1 1080p, 30 fps | 763 mA | 671 mA | 92 mA |
  | AV1 1080p, 60 fps | 905 mA | 849 mA | 56 mA, with one high reading |
  | AV1 1440p, 60 fps | 966 mA | 888 mA | 78 mA |
  | YouTube 1080p AV1, 60 fps (3 stages of 20 s each) | 1135 mA | 1029 mA | 106 mA |
  | YouTube 1080p AV1, 24 fps (light 147, 4 of 6 stages: before that the light changed) | 918 mA | 800 mA | 118 mA |

  YouTube ran in an empty Helium profile, without sound, with the same part of the video in each stage. At most 0.7 % dropped frames, as with the old settings.
  A second run at 30 fps gave 55 mA, also with one high reading. The memory alone gives 47 mA at 30 fps and 88 mA at 60 fps. The wake-up time alone gives nothing.
- **No gain:** a lower clock of the decoder (`op_rate` 60 and not 480). It stays at 480.
- **Checked:** 870 frames in H.264, HEVC, AV1 and VP9 are the same as with software decoding, 1080p and 4K, also with memory load. At most 0.5 % dropped frames up to 1440p.
  Front and rear camera during a video: memory at the top level, 120 of 120 frames each. The modules load and unload without a restart.
- **Deep sleep after a video:** good, one sleep of 50 s on battery (2026-12-28 09:17): `released 0x1f`, 0 repairs of the memory bank. After it 420 of 420 frames are right, both cameras
  give 30 of 30 frames, Wi-Fi is back. One sleep does not exclude a rare fault.
- **Not checked:** Firefox, a sleep while a video still plays, a monitor.
- **Files:** `~/buntos-build/video-power` on the tablet: `change.diff`, `load2.sh` (load and way back), `heavy.sh` (frames), `ab.py` (power), `yt.py` (YouTube), `cam.sh`, `results/`.
- **Trap for tests:** a screenshot over the debug port of the browser ends its wake lock, and the screen goes dark 120 s later. `dpms` stays `On` in the dark while the
  decoder runs: read the backlight.

## The Wi-Fi chip never goes to its low-power state

- **State:** patches `0390` to `0392` are in the kernel since `-17`, off by default (`mt7921soc.runtime_pm`). Reviewed, and
  they pass a model of the chip. Never run on a tablet: a fault can stop it until a long press of the power button.
- **Next:** ask the user, then the test plan in [tb375fc-wifi-runtime-pm.md](../research/tb375fc-wifi-runtime-pm.md). Its step 1 needs no
  new kernel. The saving is not known, and 70 mA is the upper limit.
- **Seen:** only the power saving of 802.11 is on. In `/sys/kernel/debug/ieee80211/phy*/mt76`, `runtime-pm` and `deep-sleep` are 0, the
  doze time is 0 and there were 0 low-power wake-ups.
- **Split** (2026-12-25, browsers stopped, no SSH): radio off saves 86 +-3 mA against connected and quiet. Interface up but not connected
  saves 16 +-9 mA. So about 70 mA go to a chip that is only awake.
- **The power saving of 802.11 makes no useful difference:** off, it took 12 +-6 mA less, and one unsteady block makes half of that. The chip
  sends 2 interrupts/s with it and 28 without it.
- **Cause:** `mt7921_soc_fw_own()` (patch 0060) returns without an action, so the driver cannot hand the chip to its firmware.
  `runtime-pm` = 1 therefore changes nothing in the chip.

## Looked at, no gain

- **Deep sleep of the Wi-Fi firmware alone** (`echo 1` into `deep-sleep` of the mt76 debugfs, kernel `-14`, 2026-12-25 14:00): 9 mA less, error 11. The chip needs the
  driver patch (0390 to 0392) to give up the ownership.
- **GPU:** it powers off by itself after 50 ms. It was off for 80 % of the first 72 minutes. Awake it stays at 265 MHz, the lowest clock.
- **Display voltage (VMM):** already 0.6 V, the lowest level.
