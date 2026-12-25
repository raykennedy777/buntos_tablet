# Frames and refresh rate of the built-in screen

Work of 2026-12-25 on kernel `-14`. Power numbers: [screen-on-power.md](screen-on-power.md).

**State:** merged into `source/` branch `tablet` and `patches/`, in kernel `-17` and its desktop packages. Not installed. The method of 0380 is
proven on the panel with a test program; the kernel code itself has not run on the tablet. `variable-refresh` is off by default until a person has tested it.

**Two independent reviews** (2026-12-25): 9 findings, all fixed, then one rare race between `idle_hz` and the variable rate, also fixed. Verdict: both
patches fit for a first test, 0380 with `idle_hz=0`, 0381 on the built-in screen only.

## Ranked

| | What | Gain | Risk | State |
|---|---|---|---|---|
| 1 | Variable refresh rate, 30 to 120 Hz: patch 0380 and the compositor | Still picture 187 mA, like `idle_hz` 30, and the next picture comes in 8.7 ms at most (model, timer in time) instead of up to 90. Video of 50 or 60 pictures per second: 50 or 60 frames | Medium: the touch controller restarts if a frame leaves the grid | Ready, needs a kernel and `bunt-comp` |
| 2 | `idle_hz` (patch 0370) | Still picture 133 mA (60 Hz) or 187 mA (30 Hz) | Low | In `next15`. The default until 1 has run on the tablet |
| 3 | Compressed pictures for the overlays (patch 0381, `mediatek_drm.afbc`) | At most 110 mA at 120 Hz and 21 to 43 mA at 30 Hz, from a test with a small picture | Medium: a wrong picture | Off by default, never run on the tablet |
| 4 | Video on its own plane | Not measured | High | Not started: too much work, see below |

1 and 2 can be in one kernel. Only one of them writes the front porch: while 1 is on, `idle_hz` does nothing.

## What the hardware does

- **120, 60 and 30 Hz are the same mode with a longer pause** (vertical front porch: 26, 2076, 6176 lines). A change in the middle of a picture counts for the next
  pause: 360 changes, no gap, no late data, both links within 1 us. 144 Hz has another table in the panel.
- **The panel gets the whole picture 120 times a second, also when nothing changes.** It has no picture memory that we use.
- **The DSI can end a long pause early, on request** (`0x3c`). A new picture then comes after 9.4 ms (median) instead of 18.9 ms.
- **The touch controller restarts when a pause ends at any time.** `dmesg`: `controller was reset, loading the firmware again`. It sits in the same chip as
  the panel driver. It does not restart when each frame starts on the grid of 120 Hz.
- **The two links do not follow each other.** Both need each value for the same pause. If they lose step, screen off and on brings it back.
- **The length and the request need two writes.** In one write, a link at times ends its pause at once.
- **The vblank interrupt is not exact:** 0.24 ms before to 1.06 ms after the start of the pause, because it comes from the overlay. The line counter of the DSI (`0x1d4`) is exact.
- **The real rate is 119.6 Hz**, 0.35 % under the mode.

## How 0380 works

The mode stays at 120 Hz and the pause at the length of 30 Hz. A commit asks the DSI to end the pause at the next line of the 120 Hz grid. A timer in each picture reads the
line counter, tells the compositor that the old picture is free, and asks again if a commit came too late. The compositor turns it on (`[display] variable-refresh`, off by default).

**On the panel (test program, the same way as the patch, pause of 30 Hz, requests at random times):** 5191 requests in 3 minutes. No frame off the 120 Hz grid
(0.06 ms at most), links in step, no restart of the touch controller, no late data. With the length and the request in one write, 2160 requests gave at least two
wrong pauses and two restarts.

**The compositor with a kernel without 0380** (console 3, kernel `-14`): fixed 120 Hz, no error.

`speed/measure/porch/vrr-model.py <mtk_crtc.c>` runs the code of the patch against a model of the DSI: no frame off the grid, with a clock from 0.8 % fast to 2 % slow and with timers up
to 1.2 s late. Its first version said the same about late timers, but it never made one late. The review found that. Five faults put into the code on purpose now each fail a test.

- Frames per second there: still picture 30, video 50 and 60 the same, film with 30 pictures 30, film with 24 pictures 47, scrolling 119.5.
- A still picture costs 30 timer calls and 30 vblank interrupts a second. `idle_hz` has none of the two. The difference in mA is not measured.
- A very late timer makes one picture late (up to 33 ms), not a frame off the grid.
- **No picture on the DSI:** after 100 ms the rate stays fixed until the screen goes off and on, with one line in `dmesg`.
- **No command goes to the panel while the video runs,** so none meets an early end of the pause: the backlight is a PWM, and the panel driver sends its commands only before the
  start and after the end of the video.

## What an idle desktop draws

- 4 picture changes in 12 s with Chromium and Firefox open. `bunt-comp` uses 3.5 % of one core. So there are no useless redraws to remove; the cost is the 120 readings per second.
- A full desktop keeps 111 to 116 frames per second since the damage patches ([desktop.md](desktop.md#apps-scroll-at-half-the-frame-rate-on-a-full-desktop)). Not measured again.

## Video on its own plane

The overlays take only YUYV and UYVY, not the NV12 of the decoder, and cannot scale. Each overlay block has 2 layers, and the desktop and the pointer use them. It needs a driver for the
scaler of the display (MML), so it is not worth it now.

## Test after the installation

Kernel with 0380 and the `bunt-comp` of `job/frames-2`. Set `variable-refresh = true` in `[display]` of `comp.toml` and log in again. A person has to look and touch:

1. Still desktop: the `ovl` line in `/proc/interrupts` must go up by about 30 a second, not 120. If it stays at 120, the overlay does not give back the place or size of a layer as
   the driver expects (new after the review, not checked on the chip).
   Then `scripts/measure-power.sh run 30 vrr`: about 187 mA under the value with `variable-refresh = false`. Compare with `idle_hz` 30 too.
2. Touch, pen and scrolling directly after a pause of some seconds. The pen must still be seen when it comes near.
3. Look for flicker or a change of brightness when the picture starts to move, also with a dark grey picture.
4. `dmesg | grep -E "controller was reset|links are at lines"` must stay empty. One line of either kind: turn it off and report it.
5. Later and alone: `mediatek_drm.afbc=1`, with `mediatek_drm.count_underruns` on.

**Result on the tablet (2026-12-25 16:56, kernel `-17`, one login with it on):** the user saw no flicker and no delay. The still desktop draws 30 to 41 pictures a second, not 120.
No line of a fault in `dmesg`. Still desktop at light 41 %: 550 mA + 119 = about 670 mA, against 837 mA (14:00, kernel `-14`) and 855 mA (morning) at 120 Hz. This is not a direct
comparison: the switch counts only from a login, and other windows were open. It agrees with the 187 mA of the test program. A sleep, and music with a dark screen, are good too (17:07), so it is on for good. Not tested: the pen.

**Take back:** `variable-refresh = false` in `[display]` of `comp.toml`, then a new login. The kernel then works as before, and `idle_hz` counts again. Or the old kernel in the recovery menu.

## Test tools (`speed/measure/porch/`)

`porch.sh "<command>"` runs as root on console 3 and gives the registers and console 1 back. It writes to the DSI registers, so it needs the user's consent and `scripts/tablet-lock.sh`.

- `line 6176 0 60 10`: 0380's way, 60 s of requests at random times. `repair`: puts the links in step. `regs`: only shows the values.
- One command per call. A second one in the same console session finds no memory for its picture.
- The other tests (`early`, `pace`, `solo`, and `line` without the last number) make the touch controller restart, about 50 times in all on 2026-12-25. It loads its firmware
  again by itself in a moment.
- `redraws.py`: picture changes per second and the processes behind them.
