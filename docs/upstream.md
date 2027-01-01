# Slices for upstream

The plan to bring our work to `blackmallangcow/buntos-TB375FC`. **Nothing is sent before the user says so.** State: 2027-01-02, all work up to the Night Light switch (source commit `30d1a228`), against
upstream `main` `9fc7615a` (1.0.5).

## Rules

1. One slice solves one issue: what was seen, the cause, the fix, the test on the tablet.
2. A slice applies to upstream `main`, builds and passes the tests without our other slices.
3. Later repairs are folded into the commit that they repair.
4. If a slice cannot work without another one, the two become one, or it waits until the other one is merged.

Each commit needs the user's own sign-off (`git commit -s`), SPDX headers, and a changed design document where the design changes (upstream `CONTRIBUTING.md`). In each pull request, write what was measured
on the tablet: the maintainer asked for that in issue 64.

## How the list was tested

`scripts/upstream/slices.txt` gives each of our 179 commits to one of 64 slices. `scripts/upstream/try-slices.sh` puts each slice alone on upstream `main` (about 20 s):

- **22 apply as they are**, and 12 more when their lines are added to list files (`series`, translations, design document).
- **30 stop.** Most of them touch lines next to lines of another slice and need a small adaptation. Real needs are in the column "After".
- **Kernel patches:** each slice was also put on the 7.2.12 source with only the upstream patches. The ones that need another slice say so below.
- **Compiled alone, with their tests, not run:** 20 of the slices that apply change Rust code, and 17 of them compile. Three do not, although their text applies:
  `sharp-apps` calls a helper of `gestures` (with `self.space.element_geometry(window)` in its place it compiles), `rotation` calls `end_pen` of `pen`, and a test of `glass-blur` uses test code of `cursor`.

"Applies" says nothing about behaviour. No slice has run alone on the tablet: the tablet always had all of them together.

Signs: **A** applies, **L** applies after lines in list files, **S** small adaptation, **M** larger adaptation.

## Wave 1: small, clear, used for days

Good first pull requests. Each stands alone.

| Slice | Issue that it solves | Fit | Left before it goes |
|---|---|---|---|
| `cgroup-crash` | The kernel crashes when a cgroup goes away | A | |
| `osk-chromium` | The on-screen keyboard does not come up in Chromium and Electron apps | A | |
| `typed-app` | Enter in the app drawer opens the app before the typed one | A | |
| `battery-time` | The time left on the battery jumps by hours | A | |
| `cursor` | The cursor is drawn by the GPU at a fractional scale | A | |
| `restart-asks` | Restart and Shut Down close apps without a question | A | |
| `volume-news` | The shell reads the volume every 3 s: 3.6 % of a CPU core with no sound | A | |
| `window-buttons` | Chromium, Electron and Foot have other window buttons | A | |
| `foot-icon` | The icon of the terminal is smaller than the other app icons in the Dock | L | |
| `atspi-off` | The accessibility bus stays on after the last AI client is turned off, which slows browsers | A | |
| `app-drawer` | The app drawer opens late and keeps its old state | A | |
| `fast-login` | The login screen stays 450 ms after the password | A | |
| `speakers` | The speakers are quiet at 100 %: 18 dB below the level of the tuning file | A | |
| `maps-flicker` | Google Maps flickers in Chromium (Mesa) | A | Offer it to Mesa too |
| `sharp-apps` | Apps are blurry on the tablet next to a monitor | S | New, 2027-01-01. Replace one call, see above |
| `initramfs-fast` | The start looks for the root too slowly | A | Overlaps upstream pull request 84 |
| `frame-pacing` | Chromium and Electron draw at 60 Hz on a 120 Hz screen: a scroll goes from 62 to 109 frames per second | A | |
| `fences`, `shm-diff`, `glass-blur` | The compositor waits for the GPU, or draws too much, in each frame | `shm-diff` A, others S | One pull request each, with its own measurement. `glass-blur` after `cursor`, or with its own test code |

## Wave 2: what the maintainer asked for

The maintainer named video decode, the cover and deep sleep in issue 64.

| Slice | Issue that it solves | Fit | After | Left before it goes |
|---|---|---|---|---|
| `video-decode` | No video decode in hardware in browsers. H.264, HEVC, VP9, AV1, with the kernel fix for cut AV1 pictures | L | | `ebd304d3` and its revert `a80bb8be` cancel out: drop both. Correct `docs/tb375fc/video-decode.md` |
| `video-10bit` | HDR-type video with 10 bits plays in software | M | `video-decode` | Package text still says "8-bit" |
| `deep-sleep` | 150 to 180 mA in sleep, now 10 to 13 mA | L | | The largest kernel slice. Split it for review, see below |
| `lid` | The cover does not sleep and wake the tablet; music stops with a dark screen | S | | `5f7928a0` changes `charge-sleep`, as upstream pull request 54 does |
| `dock-monitor` | The monitor of a dock stays dark after a sleep or with a closed cover | M | `lid` for the compositor part | The kernel part stands alone. Steps 4 to 6 of the dock test |
| `restart-hang` | A restart hangs | L | `deep-sleep` for 0330 | 0282 stands alone. The cause of the hang is not known, the watchdog ends it |
| `memory-scaling` | The memory runs at full speed with the screen on, about 57 mA | S | `deep-sleep` | A day of use with a video, the camera and a monitor |
| `wifi-faults` | Wi-Fi stops sending or stays stuck | L | `deep-sleep` for 0350 to 0356 | 0395, 0396 and the driver reload stand alone: send them first |

**`deep-sleep` in parts that each apply alone:** 0279 (wait for votes), 0284 (camera clock), 0285 (pictures in the IOMMU), 0286 (display domains), 0288 (VCP clocks), 0289 (SMI), 0290 (audio), 0291 to 0293
(radios). The sleep driver itself (0294 to 0298, 0340 to 0345, 0360) comes last and needs the radio part. Test switches (0280, 0287, 0295, 0341, 0345) stay here as far as the rest works without them.
**Talk first:** the contributor `jwgo` has other patches for the same problem in upstream issue 56. Show our result there before a pull request.

## Wave 3: features, smaller ones first

Ask the maintainer about each one before the work of a pull request: these are choices of design.

| Slice | What it does | Fit | After | Left before it goes |
|---|---|---|---|---|
| `fingerprint-login` | Log in and unlock with a finger | A | | The socket path `/run/tb375fc-fp/socket` is for this board only. Our reader service uses vendor files, which cannot go upstream: say so |
| `users-fingerprints` | Fingerprints and Add User in Settings | A | `fingerprint-login` to be useful | |
| `finger-first` | A finger for `sudo`, `su` and administrator windows | M | both above | Security: wants its own review |
| `auto-brightness` | Brightness that is calm and learns | L | | |
| `rotation` | The screen turns with the device | S | `pen`, or without its one call | |
| `vrr` | 30 to 120 Hz, about 170 mA less | S | | Drop 0370, adapt 0380, offer it only for the BOE panel |
| `one-flip` | The screen shows each picture one time; the black screen after off and on | M | | The test under heavy load |
| `touch-mode-cover` | A cover folded behind the screen gives touch mode | S | `rotation` | |
| `brightness-keys`, `back-key` | Keys of the keyboard cover | S, M | | |
| `special-keys` | Special keys and mute lights | M | `brightness-keys`, `volume-news`; `gestures` for the overview key | Lights after a sleep and after the cover was off. Kernel patch 0445 stands alone |
| `pen` | Pen pressure and tilt reach apps | S | | |
| `pen-pressure` | The kernel decodes the pressure of the Tab Pen Plus | L | | 0420 is partly a test switch. A test without `local-overrides.quirks` |
| `gestures` | Gestures, then workspaces, then the overview: three pull requests in sequence | M | `pen` | Upstream pull request 44 uses the same screen edges, 85 the same file |
| `agent-terminal`, `control-center-finger` | Drop-down terminal; Control Center follows the finger | M, S | `gestures` | |
| `half-screen` | Half screen by shortcut, then windows to screen edges | A, then M | `gestures` for the second part | Edges: the test by hand |
| `scroll-speed` | Own scroll speed for the trackpad | M | | |
| `app-menus` | Menus of Chromium and Electron in the menu bar | M | | |
| `night-light` | Warmer colours in the evening | M | | The change at sunset, full-screen video, the power |
| `stay-awake` | Stay Awake ends when the power is unplugged | M | | A real unplug |
| `charge-level` | The battery level shows when a charger is plugged in during a sleep | M | `lid` | Same file as upstream pull request 54 |
| `gnss-driver`, `location` | GPS; a question, a switch and a page for location | S, S | | Origin of the driver code (`473a54a7`) before the sign-off. Firefox outdoors |
| `rear-camera` | The rear camera gives frames | L | | Leave GC13A0 out (0320, 0321 and its libcamera part). Somebody must judge a picture |
| `small-ui-fixes` | Text size, round ends, tabs, cut names, quick press | S | `rotation` for one line | One pull request per fix |
| `shell-start`, `first-frame` | The shell starts and shows the desktop sooner | S | | |
| `kernel-options`, `module-btf` | Kernel options, a start 0.55 s faster; modules that fit the start-up image | S, S | | One pull request each |

## Not for upstream now

| Slice | Why |
|---|---|
| `compressed-pictures`, `wifi-packet-sleep`, `dock-data-role` | Off by default, never ran on the tablet |
| `new-account` | Start values are our taste. Offer single ones if the maintainer likes them |
| `cpu-build` | A build of Mesa and the desktop for this CPU. Measured on 2026-12-23: no clear gain, and the tablet does not use it |
| `launcher-command` | `⌘+Space` can start another program than the app drawer. Only our search window `bunt-spotlight` uses it |

## Left for all slices

- **Sign-off and author:** 13 older commits have the author `Claude` or `x`, and `473a54a7` is signed by `buntos@local`. They get the user as author and signer when the slice is written new.
- **Base:** upstream works on `review/v1.0.6`. Our work conflicts with it only in `docs/design/DESIGN-SPEC.md` and `tools/package/test.sh`. Run `try-slices.sh` again after each upstream release.
- **Source:** branch `slices`, in `source-backup/upstream-prep.bundle`: the installed desktop (`30d1a228`) and 14 cleanup commits on top. The cleanup removed little dead code, repaired two weak tests, and turned `variable-refresh` on by default. All crates that changed pass their tests (`bunt-comp` 504, `bunt-shell` 204, `bunt-settings` 120, `bunt-greeter` 81, `buntos-faced` 25, `bunt-sound` 22), and `tools/package/test.sh` passes (104). Fold each cleanup commit into the slice whose code it changes.
- **Patch 0002 in `patches/to-apply/`:** it is written for the older folder layout of branch `tablet`. On `up105b`, `browser-buttons` belongs in `greeter/data/root/usr/libexec/buntos/`, with a line in `tools/package/files.list`. `git am` puts it in
  `image/mkosi.extra/` without an error.
