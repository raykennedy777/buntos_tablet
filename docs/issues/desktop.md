# Desktop issues

Measured on the tablet on 2026-12-23, on the panel at 120 Hz. Tools: `speed/measure/`,
one comment at the top of each file. "New" is the build with
`patches/0003` to `0005` for `bunt-comp`, and `speed/input-boost.c`.
"Installed" in the tables is the build before it.

**Installed on 2026-12-23, after a yes from the user.** `input-boost` runs. The new
`bunt-comp` runs since the login at 05:59, and the guard reports that it stays up. The user:
"not perfect but a substantial improvement". Still slow for the user: the app drawer and the
first start of Files (both below). To take it back: `sudo speed/install.sh undo-boost`, or
`undo-comp` and then `restart`. `restart` closes all apps.

## Window resize is not smooth

- **State:** fixed and installed. The user confirms a large improvement of the desktop as a whole.
- **Cause:** three small delays add up, so an app misses the refresh cycle.
  1. `bunt-comp` told an app to draw its next frame only after its own draw (2–3 ms
     of a cycle of 8.3 ms). An app that needs 4–6 ms came too late, each time.
  2. The pointer was drawn in software (next entry), on the same thread.
  3. `input-boost` ended 1.5 s after the press, in the middle of a drag.
- **Fix:** patch 0004 tells apps before the draw. Patch 0003 repairs the pointer.
  `input-boost` keeps its clocks while a mouse button or a finger is down, for 15 s
  at most.
- **Measured** (Text Editor, 1.8–3.4 s after the press, median of 6 interleaved runs):

  | `bunt-comp` | `input-boost` | New sizes per second | 95% of the gaps below |
  |---|---|---|---|
  | installed | installed | 33 | 45 ms |
  | installed | new | 54 | 25 ms |
  | new | installed | 50 | 21 ms |
  | new | new | 86 | 10 ms |

  Frames per second of a test app that needs N ms per frame (`pace.py`, 6 runs), with
  patch 0004: 2 ms 82 → 118, 5 ms 60 → 118, 8 ms 58 → 60, 12 ms 40 → 60, 16 ms 39 → 40.
- **No effect:** a GPU minimum of 800 MHz or a CPU minimum above 2.2 GHz in a drag;
  a draw at once when a commit comes just after an empty frame (dropped).
- **Not explained:** one gap of about 65 ms at the start of most drags.
- **Rejected fix:** `patches/rejected/`, branch `resize-pacing`. It sent the next
  size only after the app had drawn the last one. The idea was that apps fall
  behind and draw old sizes. Measured in two VMs (3-second drag, software
  graphics, 3 runs):

  | WordCraft | Original | With the fix |
  |---|---|---|
  | Sizes sent | 795–818 | 130–135 |
  | Sizes drawn | 373–419 | 130–135 |
  | Median time between sizes | 7–8 ms | 23 ms |
  | Last size after release | 10–16 ms | 3–8 ms |

  The original has no backlog, so the fix removes smoothness and gives nothing
  back. A plain GTK app showed no difference.
- **Next:** ask the user.

## Restart and Shut Down ask in a window that looks foreign

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0138`, on top of `0120`. A real restart from it works. **Not tried:** a shutdown.
- **Seen:** in the logo menu, Restart… and Shut Down… open a small box with square buttons, next to the glass panel of Log Out…. While it is open, the menu bar shows "bunt-shell", File and Window. The logo menu has an arrow and touches the edge of the screen. "seconds." stands alone on a line of the log-out question. File › Close has an empty strip below it.
- **Cause:** the two questions were `gtk::AlertDialog`, the last one in the shell, which is an ordinary window. The logo menu never turned GTK's arrow off, as all other menus do. GTK puts each menu in a scroller, and the slider of its hidden scroll bar is 40 px high at least.
- **Fix:** both questions use the panel of the log-out question (`ask` in `shell/src/session.rs`), with a blue button for Shut Down too and no countdown. The logo menu has no arrow and starts at the left edge of its button. The log-out text is shorter in English, and its digits have one width. These panels, the power menu and Force Quit fade in within 0.2 s.
- **Tested:** 175 tests of `bunt-shell`, 185 together with the open shell patches `0021` to `0040`. The real shell in a headless `sway` with a stand-in for `logind`: Enter, Esc and both buttons of each question, a second question over the first, light and dark, touch mode, English, Korean and Chinese.
- **Trap:** a key that `wtype` sends at once after its start gets lost now and then in headless `sway`, also with the old shell. Use `wtype -s 300 -k <key> -s 300`.
- **To check on the tablet:** the blur behind the panel while it fades in, whether that is smooth, and a real finger on the buttons. A restart from the menu.

## Control Center cuts "Rotate Automatically"

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0136`, on top of `0120`.
- **Seen:** the tile shows "Rotate Automati…". In portrait the editor of Control Center is wider than the screen, so its right column of tiles is cut off. The notice at 5 % battery ends in "…" before "connect the charger".
- **Cause:** the tile leaves 67 px for its text and the word "Automatically" needs 77 px. The editor always puts four controls in a row. The text of the battery notice is longer than the two lines of its card.
- **Fix:** the control is called "Auto Rotate" now, also in System Settings › Displays; this alone makes it fit. The text of a tile gets 76 px, from smaller empty edges; tile, circle and letters keep their size. Names in Control Center have weight 500 instead of 600. So "Lock Screen" fits on one line too. The editor puts two controls in a row in portrait. The battery notice is shorter in all three languages.
- **Tested:** 178 tests of `bunt-shell` and 115 of `bunt-settings`. A new one shows the name of every control in three languages with the real style and fails when one is cut. It needs a display and the Pretendard font and skips without them. A search through the running shell, System Settings and the lock, login and first-start screens, in English, Korean and Chinese, found no other text of the system that is cut.
- **To check on the tablet:** Control Center in English and its editor in portrait. "Auto Rotate" in System Settings › Displays.

## Mouse input is late

- **State:** the largest cost is fixed and installed. The late reports are open.
- **Seen:** libinput reports `event processing lagging behind by 23–106 ms`.
- **Cause of the load:** at scale 2.25 the pointer image was made at scale 3 and made
  smaller. The hardware cursor takes only an image in its exact size. So each move
  allocated a 512×512 buffer and drew the screen again, with blur.
- **Fix:** patch 0003 makes the image in its exact size.
- **Measured** (moving pointer, empty desktop, 6 runs): 388 → 82 ms CPU time per second,
  GPU 12.3 → below 1 Mcycles per second. Still pointer: 0.1 ms per second and 1 wake-up per
  second, the same as before. With the shell, the installed build uses 484 ms per second.
- **Not proven:** that this ends the late reports. In a test with app starts and a moving
  pointer, the installed build had 0 reports in 5 runs, the new one 1 of 28 ms in 6.
- **Not checked:** how the pointer looks. A screenshot does not show the hardware
  cursor, so a person must look.
- **Pointer image that an app draws itself:** it still takes the slow path in the installed
  build. `patches/0015` makes that image in its exact size too, once for each change.
  Tested only without a hardware cursor. On the tablet: `speed/measure/pointer-cost.py` over
  T3 Code, the look of the pointer, and clicks that land at its tip.
- **After the install:** 0 late reports in the first 2 minutes of use. The old build had 13
  in 6 hours, so this proves nothing yet.
- **`mediatek-disp-ovl: swiotlb buffer is full`:** read in the source, not measured
  ([research](../research/mt6897-disp-ovl-iommu.md)). Mesa offers each new app buffer to the
  display and ignores the refusal. The compositor never puts app buffers on the display
  directly, and its own buffers do not use `swiotlb`. So the warning should cost no speed.
- **Next:** count the reports after a day of use: `journalctl -b | grep 'lagging behind'`.

## Chromium apps draw at 60 Hz

- **State:** fixed and installed. The user confirms a large improvement of the desktop as a whole. Applies to T3 Code; Helium uses the same engine but
  was not measured.
- **Cause:** Chromium learns the refresh rate only from the protocol `wp_presentation`.
  `bunt-comp` did not have it.
- **Fix:** patch 0005 adds it.
- **Measured** (T3 Code, 6 runs each): a scroll of the settings page 62 → 109 frames per
  second. A small spinner costs 332 → 239 ms CPU time per second. Idle is the same. The GPU
  cost was not measured.

## The app drawer opens slowly

- **State:** installed on 2026-12-23 as a line in the user's `gtk.css` by
  `speed/install-user.sh install`, active from the next login. `patches/0006` does the
  same in the source.
- **Cause:** the panel fades in and grows from 97% to 100%. GTK draws text, icons and
  shadows again for each new size, so one frame takes 60 ms or more.
- **Fix:** fade only.
- **Measured** (9 openings each, interleaved, with `input-boost`, in a `sway` without a
  screen, so without the blur of `bunt-comp`):

  | | Now | New |
  |---|---|---|
  | First visible frame | 92 ms | 50 ms |
  | Finished panel | 329 ms | 181 ms |
  | Frames of the fade | 5 | 10 |
  | CPU time of the shell | 250 ms | 130 ms |
  | First opening after a login (3 runs), finished | 318 ms | 216 ms |

- **No gain:** a longer life of the GTK image cache (`GSK_CACHE_TIMEOUT`).
- **Now:** `patches/0008` opens the drawer immediately on the first
  frame (dropping the 16 ms invisible-frame timer and 140 ms opacity fade) and moves `reset()`
  to idle after `hide()`. For keyboard users, `spotlight/` + `patches/0007` wires
  `⌘+Space` to Fuzzel (following Light/Dark theme) while keeping the Dock button on this drawer.
- **Installed on 2026-12-23:** `0007`, `0008` and `spotlight/`. The user: Fuzzel is "very fast". The new
  drawer was not timed.

## Enter in the app drawer opens the wrong app

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0124`, on top of `0120`.
- **Seen:** type "vlc" quickly and press Enter: Calculator starts, the first app of the list. The clipboard panel has the same fault and pastes the wrong entry.
- **Cause:** the search entry of GTK reports a change 150 ms after the last letter. Enter within that time used the old list.
- **Fix:** both entries report each letter at once, and Enter reads the text again before it chooses.
- **Tested:** 175 tests of `bunt-shell`, and before and after in a headless session with a virtual keyboard. The clipboard panel has the same change, but was not tried by hand.
- **To check on the tablet:** the app drawer and the clipboard panel with the keyboard of the cover. Fuzzel (`⌘Space`) is another program and is not affected.

## The first start of Files is slow

- **State:** `speed/files-ready.timer` installed on 2026-12-23 by
  `speed/install-user.sh install`, active from the next login. The better version below replaced it on the
  same day, active from the next login.
- **Cause:** at its first start in a session, Files starts five helper services of gvfs
  (disks, MTP, cameras, online accounts, Apple devices), one after the other, and waits.
  In the user's own start on 2026-12-23 at 05:59:41 that took 380 ms. Reading its files from
  the disk takes the most of the rest. Later starts need about 300 ms.
- **Fix:** 8 seconds after a login, D-Bus loads Files once without a window. It ends by
  itself; the helpers stay, as they do after each use of Files.
- **Measured** (time to the first picture, 6 runs each, cold cache, new session bus, same
  test place): 598 → 411 ms.
- **Cost:** the helpers use about 50 MB from the login on instead of from the first use. No CPU
  time and no wake-ups idle, but the Apple helper wakes once a second, so the unit stops it.
- **New version:** Files stays loaded after its first use. It ends 12 s after its
  last window, or 10 s after a D-Bus start without one, unless `NAUTILUS_PERSIST=1` is set.
  `speed/files-stay.service` is a D-Bus service file for the user that sets it for Files only.
- **Correction:** the ping alone does not start the helpers in Files 50; only a window does. So the
  new `files-ready.service` starts them itself.
- **Measured on a busy PC, compare only with each other:** a later window 607 → 144 ms, the first
  one after a login about 760 → 350 ms. Files takes about 45 MB. Idle for 60 s: no CPU time and
  4 context switches.
- **Cost:** after an update of Files, windows come from the old program until `nautilus -q` or a
  logout. After a crash, the next use loads it again.
- **Checked on the tablet (2026-12-23)** in a temporary home, with its own session bus and a hidden test screen: a
  copy of the live part of `files-resident-test.sh` passes. Files stays without a window and after the last one, a new
  window opens in the same process, `nautilus -q` ends it, and after a crash the next use loads it again. After three
  windows it takes 85 MB (`Pss`; 53 MB of it private), more than the 45 MB on the PC and below the limit of 100 MB.
  Idle for 30 s: 10 ms of CPU time.
- **Trap:** the live part needs `xvfb`, which the tablet does not have. The test used headless `sway` for it.
- **After the login on 2026-12-23** Files was loaded, and it opened fast for the user. With one window open it takes 140 MB.
- **Still to check:** log out for 10 s and in again, wait 15 s.
  `pgrep -af nautilus` shows `--gapplication-service`. Open and close a window, wait 60 s: same
  process. Read `Pss` in `/proc/PID/smaps_rollup`; above 100 MB, take `files-stay` out again. Time
  the first window, and one after more than 60 s.

## Apps open slowly

- **State:** `input-boost` is installed since 2026-12-22, the version that respects clock limits since 2026-12-23.
- **Cause:** new work starts on the small cores at a low clock, and the governor
  needs time to react. The GPU has the same fault: it
  looks at its load each 50 ms and goes up in steps, from 265 MHz.
- **Fix:** [`speed/input-boost.c`](../../speed/input-boost.c) raises the minimum
  clocks for 1.5 seconds after a key, a button or the start of a touch. The new version
  also sets a GPU minimum of 800 MHz and 2.8 GHz on the big cores. A letter key gets
  only the old CPU values, so typing costs no more than now.
- **Measured** (time to the first window, median of 6 interleaved runs or more):

  | | No boost | Installed | New |
  |---|---|---|---|
  | Files (2026-12-22) | 1497 ms | 894 ms | |
  | Files | | 937 ms | 792 ms |
  | Text Editor | 421 ms | 367 ms | 326 ms |
  | Text Editor, pointer moved before | | 377 ms | 340 ms |
  | T3 Code settings, second visit, click to picture, user's desktop (8 runs) | | 244 ms | 140 ms |
  | The same on an empty desktop | | 168 ms | 136 ms |
  | Dropped frames there (of 60 per second) | | 6 | 3 |

- **Cost:** 1.4 MB memory, no CPU time and no wake-ups in 20 s idle. The same GPU work costs
  about 1.6 times the energy at 800 MHz (from the voltages, not measured).
- **T3 Code settings page:** all of the time is CPU work in T3 Code itself. About 200 ms
  is the page script, 100–190 ms the draw commands. No disk, no network. The
  first visit after a start needs about 390 ms until its last change.
- **Text Editor at full clocks, 350 ms:** 46 ms linking, 167 ms GTK start, 38 ms OpenGL
  start, 81 ms first frame, 19 ms to the screen. One thread is busy all the time and waits for
  nothing. The work is spread: Mesa 49 ms, kernel 26, GTK 23, linker 23, libc 20.
- **The compositor adds nothing:** 357 ms on the installed build, 349 ms on the new one.
- **Animations:** `bunt-comp` shows a new window at once. Omarchy moves it for 410 ms (from
  87% of its size, fast at first) and fades it in for 173 ms. So there is no time to save.
  An open animation could make it look smoother, but not faster.
- **No gain:** a fixed core; Mesa 26.3.2 instead of the packaged version (365 and 362 ms);
  the `cairo` renderer (323 ms, but slow later); GPU above 800 MHz.
- **Slow by design:** the first start of an app after a Mesa update takes about 1290 ms,
  because the shader cache is empty.
- **Renderers, with the boost:** `gl` 862–871 ms, `cairo` 824–836 ms, `vulkan`
  1216–1478 ms (Files). `gl` is already the default.
- **Tried:** an app that already runs opens a window in about 200 ms. For Files, see
  [above](#the-first-start-of-files-is-slow).
- **Not measured:** the first start of other apps than Files after a restart of the tablet.
- **Changed:** `input-boost` now reads `scaling_max_freq` before a boost. A
  CPU value never goes above it. While any core group is limited, there is no GPU boost.
  That is so in power-saver mode, and also when the kernel limits the clock because of heat.
  `speed/test/input-boost-test.sh` tests it with fake files.
  - The old version caused no write errors in power-saver mode: kernel 7.2 accepts a minimum
    above the maximum and lowers it itself. The gain is the GPU, which stayed at 800 MHz.
  - **Checked on the tablet** (2026-12-23): the test passes with the compiler of the build chroot. In balanced mode
    and at rest, `scaling_max_freq` equals `cpuinfo_max_freq` for policy 0, 4 and 7 (2.2, 3.2 and 3.35 GHz), 30 of
    30 samples in 15 s.
  - **Limit under load:** the kernel lowers `scaling_max_freq` also in balanced mode. During a build on 6 cores, at
    least one core group was below its maximum in more than 80 of 90 samples (45 s), at times down to 0.5 GHz. In
    a video test of 45 s it was about 1 sample in 6. So the new version gives no GPU boost while a build runs.
    A start of Files also causes it for a moment (4 to 6% of the samples over 24 starts), a start of Text Editor does not.
    The key comes before that load, so the boost of the first start stays.
  - **Installed on 2026-12-23** and checked with a test key (`key.py`), 0.3 s after the press. Balanced: 1.8 GHz, 2.8 GHz and
    2.8 GHz, GPU 800 MHz. With a limit of 2.4 GHz on the big cores: 1.8, 2.4 and 2.4 GHz, and the GPU stays at 265 MHz.
    After 2.5 s all values are back. No write error in the log.
  - **Power-saver mode changes nothing here yet:** the profile sets no clock limit, because `buntos-power-profile.service`
    comes with a newer BuntOS. The limit in the test was set by hand.
- **Next:** nothing until that service is there.

- **App priority (uclamp) adds nothing here (2026-12-23, kernel `-5`):** start of the text editor, median of 6 interleaved
  runs. `start.py` has the condition `uN` for it. Not installed. It can still help work without an input, more than
  1.5 seconds after the last key.

  | uclamp minimum | No boost | With `input-boost` |
  |---|---|---|
  | 0 | 520 ms | 312 ms |
  | 512 | 505 ms | 327 ms |
  | 1024 | 380 ms | 311 ms |

- **First start against later starts (2026-12-25),** first picture, `speed/measure/headless/cold.py` with the clocks of `input-boost`:

  | | Files in memory | Not in memory |
  |---|---|---|
  | Text Editor | 290 ms | 494 ms (89 MB read) |
  | Files | 294 ms | 460 ms |
  | Firefox (own bus, 2 runs) | 647 ms | 859 ms |
  | Chromium (own bus, 2 runs) | 706 ms | 913 ms |

  Reading ahead at the click gives back about 50 ms. Reading the libraries once after a login (`speed/vmtouch-pin.sh`) gives back all of it.
- **Mesa without LLVM: 15 to 35 ms less for each start** (`speed/mesa-nollvm.sh`, same version, median of 7): Text Editor 289 → 265 ms,
  Files 292 → 265, shell 236 → 221, T3 Code 816 → 781 (5 runs), Chromium no change that is above the noise. Each program also saves 2.4 MB.
  The cost: if the GPU driver fails, drawing with the CPU is much slower. Not installed.
- **No gain:** GTK without Vulkan or `dmabuf`, without accessibility, without the portal while it runs already; large pages only on request
  (`madvise`): 281–293 ms against 284–295 ms.

## The shell wakes up 20 times a second for nothing

- **State:** fixed, installed on 2026-12-28 15:38, the user is content. Patch `patches/0142`, on top of `0141`: it needs the menus of `0137`.
- **Seen:** the shell looks at its window list every 50 ms, and at the text input state every 20 to 50 ms in touch mode. That is up to 50 ms late, and it wakes the processor while nothing happens.
- **Cause:** GTK reads the Wayland socket, but does not say when events wait for another client of its connection.
- **Fix:** a GLib source (`keyboard/src/events.rs`) looks at the shared event queue each time the main loop wakes anyway. A look every 5 s stays as a safety net.
- **Tested:** 175 tests of `bunt-shell` and 42 of `bunt-keyboard`. Measured in a headless session in touch mode: 235 → 37 wake-ups of the main thread in 10 s without input. Over 15 window changes the app name in the menu bar follows after 29 → 2 ms on average, 50 → 8 ms at most. **Not run:** the on-screen keyboard path, because it needs `bunt-comp`.
- **Measured on the tablet at rest** (main thread, 6 to 8 s each): hidden sway session 37 and 23 -> 3 and 3 wake-ups a second, 6.7 and 3.3 -> 0.8 and 0.7 ms of CPU time a second. On the desktop of the user 27 to 30 -> 6 to 7. That is under 1 % of a core, so do not expect a longer battery life that shows.
- **Trap:** a shell that a test compositor starts from `startup` gets no window list, so it has no timer to measure. Use `shell` in the config, or sway.

## The compositor waits for the GPU in each frame

- **State:** fixed, installed on 2026-12-28 15:38, the user is content. Patches `patches/0130` (fence) and `0131` (comparison of CPU pictures).
- **Cause of 0033:** smithay gives the kernel the fence of a frame only if the display driver has `SYNCOBJ`. `mediatek` has `IN_FENCE_FD` on all planes, but `SYNCOBJ` = 0 (read with ioctls), so `bunt-comp` waited on its only thread. The kernel waits for the fence itself, in `commit_tail`, before it writes the planes.
- **Measured** on console 3 with the shell, one build with a switch for each change, 2 runs each. The waiting time of `bunt-comp` per frame:

  | | Waits | Waits with 0033 |
  |---|---|---|
  | Window that draws each frame | 2.0 and 2.1 ms | under 0.001 ms |
  | Terminal with new text all the time | 3.0 and 3.2 ms | under 0.001 ms |

  CPU time is the same. Frames per second of the window: 112 and 117 with it, 92 to 117 without it. That varies too much for a result.
- **0035:** `shmdiff` compares a CPU picture with the one before only if the app reports 90 % of the window or more as new. Foot in a 1100x620 window reports 88 %, so it never ran there. In larger windows it does. The code alone, timed on the tablet: 3 to 9 ms for a picture of 2225x1247, 7 to 12 ms for 2944x1840. Not measured: what the GPU does more without it.
- **Tools:** `~/buntos-build/pr-batches/ab/rig.sh` and the switches in `~/buntos-build/pr-batches/measure-switches.diff`.

## The desktop stutters while Rust compiles

- **State:** `scripts/cargo-gentle.sh`, for each Rust build on the tablet (2026-12-27).
- **Cause:** a build with 6 jobs competes with the apps as an equal. On 2026-12-26 two threads also built at the same time, each
  with its own copy of all libraries: 11 to 13 minutes for a test build.
- **Fix:** the build gets only idle CPU time, 4 jobs and 3 GB before it gives memory back. A second build waits. Compiled libraries are shared.
- **Trap, repaired on 2026-12-27:** Cargo gives the crates of all source trees the same name and compares only dates. After a build in another tree it took `bunt-settings` of that tree as finished. `cargo-gentle.sh` now sets a new date on each crate when the tree changes, so it compiles them again.
- **Measured** with a test program that works for about 3 ms in each frame of 120 Hz, during the first 45 s of a build of `bunt-comp` from zero, one run each:

  | | Late frames | 99% done within |
  |---|---|---|
  | No build | 0.5% | 6.9 ms |
  | Before, 6 jobs | 21.9% | 19.7 ms |
  | Idle CPU time, 6 jobs | 5.1% | 13.0 ms |
  | Idle CPU time, 4 jobs | 0.1% | 6.8 ms |

  Later in the full build, also while `bunt-comp` itself compiles: 0.0 to 0.1%. The full build takes 00:04:44, and at least 2.4 GB stay free.
- **Not measured:** the real compositor and apps, and two builds with the old settings.

## No keys to put windows side by side

- **State:** `patches/0017`, installed on 2026-12-23. Works for the user on the built-in screen. On the
  Lenovo keyboard cover, ⌘ is the globe key.
- **Keys:** `⌃⌘←` and `⌃⌘→` put the window on the left or right half, the same key again puts
  it back. `⌃⌘↑` maximizes it or puts it back. All three are listed in System Settings and can be changed.
  `Ctrl+Alt+arrow` was not used, because apps use it.
- **Behaviour:** the half leaves out the menu bar and the Dock. A window that cannot be that small keeps to
  its side and overlaps. Fixed-size and full screen windows ignore the keys.
- **Tested:** the real compositor in a virtual machine at 1280×800, at 2944×1840 with scale 2.25, and with
  a second screen.
- **Still to check:** the 4K dock monitor, then unplug it; drag a half window away by touch; open the on-screen
  keyboard over one.

## Alt+Tab does nothing

- **State:** closed on 2026-12-23, no change: `⌘⇥` is good for the user. The patch is in
  `patches/rejected/0001-comp-switch-apps-with-Alt-Tab-too.patch`. It is not in the desktop packages.
- **Cause:** BuntOS switches apps with `⌘⇥` (`⇧⌘⇥` goes back). There is no `Alt+Tab`. A new key in System Settings is
  not sufficient, because the switch ends at the first key release without ⌘.
- **Fix:** `Alt+Tab` and `Shift+Alt+Tab` do the same as `⌘⇥` and `⇧⌘⇥`. The switch stays open until the key
  that started it is released.

## The speakers are not loud enough

- **State:** solved on 2026-12-23. The file is changed on the tablet, and the patch for `source` is
  `patches/0029-tb375fc-run-the-speakers-at-the-level-of-the-tuning-.patch`.
- **Cause:** `/usr/share/alsa/ucm2/conf.d/TB375FC/HiFi.conf` set each of the four amplifiers to `144`, which is
  -18 dB. Upstream chose it by ear. The volume slider works below that limit.
- **Fix:** `0` (0 dB), the level of Lenovo's tuning file and the maximum. The protection of the speakers stays on.
- **Test (user, music, slider at 100%):** `96`, `72` and `48` were clean but too quiet, `0` is clean and loud enough. After
  `alsaucm -c hw:0 set _verb HiFi`, all four amplifiers have the value of the file.
- **Side effect:** the same slider position is 18 dB louder. The start-up sound (slider 55%) is louder too: see the next section.
- **Still to check:** the level after a restart, long playback at 100%, and the limit on a low battery.

## The start-up sound is too loud

- **State:** installed on 2026-12-25 17:48 by `scripts/login-chime.sh`. The user says that the volume is right. In `source` on `tablet` and `up105b`.
- **Cause:** the amplifiers were raised by 18 dB, and the volume of the login screen stayed at 55%.
- **Fix:** 18 dB less for the built-in speakers, only for the user of the login screen (`_greetd`):

  | | Amplifiers | Slider | Linear value | Total |
  |---|---|---|---|---|
  | Before the speakers were raised | -18 dB | 55% | 0.166375 (-15.6 dB) | -33.6 dB |
  | Now | 0 dB | 55% | 0.166375 (-15.6 dB) | -15.6 dB |
  | With the fix | 0 dB | 27.6% | 0.020945 (-33.6 dB) | -33.6 dB |

- **How:** one file, `/usr/lib/tmpfiles.d/buntos-tb375fc-startup-sound.conf`. At each start it writes a WirePlumber setting into the
  configuration of `_greetd`: a default volume for the card `alsa_card.platform-sound`. No change of a program, no package.
- **What else uses that volume:** nothing. The login screen has no screen reader, no key sounds and no alarm, and the volume keys do nothing there.
  The saved state of its WirePlumber has only the start-up sound, and no volume of the card, so the default counts at each start.
- **Not changed:** USB, Bluetooth and the screen of a dock (other cards, 55%), and the volume after the login: each user has an own
  PipeWire and an own saved volume. A new user still starts at 55%.
- **Test (virtual machine, Debian forky, WirePlumber 0.5.21, a built-in and a USB card, two starts of the login user):** `_greetd` 0.28 and 0.55,
  a normal user 0.55 and 0.55. The script and its undo work in a container.
- **Still to check:** by ear at the next start of the tablet.
- **Install, from the Mac (no restart, closes nothing):** `scripts/tablet-root.sh <scripts/login-chime.sh`
- **Way back:** `{ echo 'set -- undo'; cat scripts/login-chime.sh; } | scripts/tablet-root.sh`

## Automatic brightness

- **State:** installed on 2026-12-25 16:38. The user turned it on and tested by hand: it works, but the steps of the fade were visible.
  Changed at 17:00: one smooth movement (`patches/0079-*`), 60 writes a second of 1 or 2 levels of 400. Up about 3 s, down 7 to 12 s. The user confirms that it looks much better.
- **Cause:** upstream has the function: a service of the user (`/usr/libexec/buntos/auto-brightness`), a switch in Settings › Displays, and a tile
  that only the editor of the control center adds. The switch was never on, so the service never ran. It also had faults, see below.
- **Sensor:** `tb375fc-als`, whole lux, one new value each second. `iio-sensor-proxy` offers it (`HasAmbientLight` is true, unit lux), but the
  service reads the kernel file itself: no claim, no polkit. The driver stops the sensor before a sleep and starts it after. While the tablet is
  awake, the sensor hub measures all the time, also with the switch off. That was so before.
- **Not there:** the compositor has no dimming before the screen goes off, so there is nothing to respect.

**Faults of the upstream service, and the fix** (`source` branch `job/auto-brightness`, 4 commits)

| Fault | Fix | Needs |
|---|---|---|
| The driver fetches the light every 5 s, the service read it each second: a short shadow counted as lasting | `poll_ms=1000` | service |
| 0 to 1 lux, one digit of the sensor, moved the screen from 5 to 12 % | A scale that is flat near 0 | service |
| The slider moved the whole curve, and the switch forgot it when off | The curve bends near that light, kept in `~/.config/buntos/auto-brightness-curve` | service |
| It ran on while the panel was off, and could use light from under the cover after a wake-up | It looks at `bl_power`, and waits for new light | service |
| A write in a fade could light the dark screen for music again | The service looks just before each write; the compositor looks again after 100 ms | service, compositor |
| The tile was not in the control center | In the standard layout, together with the rotation | shell, or one setting |
| 100 levels: one step at 5 % changes the light by 17 % | 400 levels, as fine as the PWM (12 bit) at the dark end | kernel |

**How it works.** Curve: 0 lux 5 %, 3 lux 18 %, 30 lux 41 %, 300 lux 66 %, 3000 lux 90 %, from 10000 lux 100 %. It follows a change of 1.7x after 2 readings and
at up to 25 % per second when the light rises, and of 1.8x after 5 readings and at up to 8 % per second when it falls. Light that goes on changing bends the same fade. A level that the user sets, and that holds
still for 1 s, is a point of the curve from then on; the effect ends at 1.5 decades of light from there. It does nothing in a dark or switched-off screen, and
while another session is in front. The lock screen belongs to the session, so it works there. The login screen keeps the last level. External
monitors have no backlight here and stay as they are.

**Measured on the tablet (2026-12-25, kernel `-14`, 23 to 25 lux in the room).** Tools: `scripts/auto-brightness/`.

| Test | Result |
|---|---|
| Light of the screen itself, at 1, 41 and 100 % | 24, 24 and 25 lux: it cannot drive itself |
| Simulated light, real backlight, up | 28 to 1000 lux: 41 to 78 %, done after 1.7 s. 30 to 3000 lux: 41 to 90 %, done after 2.8 s. At most 3 % in one step |
| The same, down | 78 to 5 %: starts after 5.2 s, ends after 8.9 s, all 73 changes by 1 % |
| Slider to 30 % at 100 lux, then 5 lux, then 100 lux | 30 % again |
| Real sensor for 25 s | No change of the screen. 1.2 ms CPU time per second, 15 MB |
| Screen off (test compositor, console 3) | `bl_power` 4, the brightness still says 41. The service on console 1 wrote nothing |
| Back to console 1, simulated 3000 lux | 90 % after 2 s |
| Brightness 0 in the middle of a fade, without the compositor fix | In 1 of 8 fades the last write lit the screen again |
| The same with the compositor fix (another program writes 20 at 0) | 0 again after about 40 ms, and it stayed 0 |

`bsp/lenovo-tb375fc/auto-brightness/test.py` in `source/`: 22 tests with simulated light (noise, a shadow, a lamp that goes on and off, slider, cover, files).
All 398 tests of `bunt-comp` and 160 of `bunt-shell` pass. The device tree compiles with 401 levels.

**Not proven:** the real sensor in changing light, the look of the fades to an eye, the tile on the screen, the kernel part, and the battery current: the
service itself is too small to see, the sensor hub runs anyway.

**Until the compositor part is installed,** a screen that gets dark for music exactly during a fade can stay lit. Press the power key two times then.

**Install** (root on the tablet, nothing closes). The files are ready there. It also puts the two tiles in the control center, if the user did not change
the layout. The compositor, shell and kernel parts come with their next versions:

```bash
cd /home/ray/buntos-build/auto-brightness/ready && ./install.sh install mkosi.extra
```

**Way back:** the switch off, or `./install.sh undo` in the same folder. Forget the learned curve: delete `~/.config/buntos/auto-brightness-curve`.

**Kernel part:** `systemd` keeps the last level as a number. With 400 levels the old number counts for a quarter, so the first login screen is darker.
Move the slider one time, or let the automatic do it.

**Test for the user** (2 minutes, unlocked, no cover):

1. Settings › Displays › "Automatic Brightness" on. The screen may move one time.
2. Cover the area around the front camera with a hand (the exact place of the sensor is not known) for 2 s: nothing happens. For 10 s: the screen gets darker slowly.
3. Take the hand away: it gets brighter within about 3 s, without steps or flicker.
4. Move the slider to a level that is clearly different, and wait 3 s. Cover for 10 s, and take the hand away: your level comes back.
5. Go to a bright window or shine a lamp on it, and then to a dark room. Say if the dark end shows steps, and if a level is wrong for you.
6. Switch off and on: your level of step 4 comes back.

## The brightness keys did nothing

- **State:** installed on 2026-12-26 at 22:25 with `scripts/install-keys.sh`, in use since the logout at 22:27. The user tested by hand and says that all seems to work. Tests before that: 165 of `bunt-shell`, 406 of `bunt-comp`. Patch `patches/0104`.
- **Cause:** nothing in the desktop took the keys, with automatic brightness on or off.
- **Decision of the user:** the keys work as the slider, as in KDE. Automatic brightness stays on, and a level that holds still for 1 s becomes a point of its curve.
- **Fix:** `BrightnessKey` in `comp/src/shortcuts.rs` tells the shell, as for the volume keys. `Bar` in `shell/src/backlight.rs` moves the screen in 16 steps, not below 1 %,
  and shows the bar in the panel of the volume keys. The service is not changed. The keys do nothing while the built-in screen is off or dark, and on the login screen.
- **Press during a fade:** a late write of the service can cover the key. The shell looks after 60 ms and writes again.
- **Simulated with the installed service:** 30 lux, 41 %, two presses down: 31 %. Then 3000 lux: 90 %. Back at 30 lux: 31 %.
- **On the tablet:** the real keys send the normal codes. `~/.config/buntos/auto-brightness-curve` did not exist before and was written at 22:27, so the service learned a level.
- **Not proven:** the check after 60 ms on a real fade.

## The volume and brightness bars do not line up

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0139`, on top of `0120`.
- **Seen:** the brightness bar in the panel of the keys starts 20 px further left than the volume bar (10 px in pointer mode) and is longer. It jumps when one follows the other.
- **Cause:** the volume icon is a button of 36 px (26 px in pointer mode), the brightness icon a plain image of 16 px.
- **Fix:** the image takes the same room as the button. The two bars in Control Center also stay in place when the input mode changes, and the volume bar in the sound menu keeps the distance to the edge that its title has.
- **Tested:** 175 tests of `bunt-shell`, and before and after in touch mode in a headless session.
- **To check on the tablet:** the panel of both keys, in touch and pointer mode; both bars in Control Center.

## The on-screen keyboard does not come up in Chromium and Electron apps

- **State:** installed on 2026-12-26 at 22:34 and confirmed by the user in T3 Code and Helium. Patch `patches/0105`.
- **Seen by the user:** T3 Code, with the keyboard case off: a tap on a text field brings no keyboard.
- **Cause:** the compositor learns of a tapped field from what the app sends after the tap (`comp/src/osk.rs`). Chromium gives it too little:
  - The field has the focus already (T3 Code gives it to its message field): Chromium sends nothing at all.
  - The tap turns the field on: Chromium sends no text cursor, and the compositor waited for one near the finger. Only Firefox did not need it.
- **Measured** with Electron 44 (the program of T3 Code) and Chromium 156, on an invisible `sway`: a tapped field turns on 8 to 23 ms after the release. A tap beside it turns it
  off after 5 to 16 ms.
- **Fix:** for a program with `chrome_100_percent.pak` beside it, a field counts as tapped if it turns on within 80 ms, or is still on 100 ms after the release.
- **Limits:** a button that leaves the focus in the field also brings the keyboard up. If a busy app turns the field on later than 80 ms, a second tap is necessary.
- **Upstream:** the main branch of Chromium (after 156) sends a request at each tap, as GTK does.
- **Tested:** the 411 tests of `bunt-comp`. Two of them fail now and then, also without this patch: the recording test and `the_thread_follows_a_proxy_on_a_bus`.
- **Go back:** `sudo sh speed/install.sh undo-comp`, then log out. The Back key and the brightness keys stay.

## The app switcher shows late

- **State:** closed on 2026-12-23, nothing changed. The user finds it about as fast as on a Mac now.
- **Seen:** the user finds that the window of `⌘⇥` sometimes appears slowly. A compositor build ran at about that time.
- **Cause:** `shell/src/switcher.rs` waits 120 ms on purpose (`SHOW_DELAY`), so that a short press switches without a
  window. It loads the icons before that wait and makes a new window after it, so both add to the wait.
- **If it comes back:** measure the time from the key to the first frame. Then try a shorter wait (50 ms) and keep the
  icons in memory.

## Buttons show nothing when a finger presses them

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0125`, on top of `0120`.
- **Seen:** Dock icons, Control Center tiles, menu rows and the chips in the app drawer do not change when a finger presses them.
- **Cause:** they had a color for the pointer above them, but none for a press.
- **Fix:** they change their color at once when pressed and fade back. Only the color changes, not the size: a new size makes GTK draw icons and shadows again (see "The app drawer opens slowly").
- **Tested:** 175 tests of `bunt-shell`, and before and after in a headless session.
- **To check on the tablet:** whether the color is strong enough with a real finger, on the Dock and in Control Center, light and dark.

## Apps scroll at half the frame rate on a full desktop

- **State:** cause found, `patches/0022` fixes it. Installed and active since 2026-12-23 19:18. The build is
  `~/buntos-build/hands-on/cost/fence/bunt-comp` on the tablet.
- **Cause:** smithay makes a GPU fence for each texture that it draws and waits for the fence before. The kernel gets
  the work in small pieces, so each window, bar and shadow costs CPU time. In the scroll on the desktop of the user
  39% of the CPU time of `bunt-comp` was in `update_read`, and 19% in the blur.
- **Fix:** no fences while there is only one EGL context. Its commands run in order. All 373 tests of the compositor pass.
- **Measured** on 2026-12-23, T3 Code settings page, window 1100×684 at 2.25 (`speed/measure/t3-compare.sh`):

  | Desktop | Without 0022 | With 0022 |
  |---|---|---|
  | Console 3, shell and 3 windows (4 and 5 runs) | 53–90 frames/s, 3.5–5.3 ms each | 111–116 frames/s, 1.7–2.0 ms each |
  | The same, blur off (1 run each) | 71 frames/s, 4.5 ms | 111 frames/s, 2.0 ms |
  | Console 3, empty (1 run each) | 108 frames/s, 2.0 ms | 112 frames/s, 1.6 ms |
  | Desktop of the user, Helium and T3 Code open | 57–61 frames/s, 5.4 ms | not measured |

  "ms" is the CPU time of `bunt-comp` per frame. A cycle at 120 Hz has 8.3 ms.
- **Not the cause:** the build of 2026-12-23 and the update of T3 Code (before 104–105, after 108 on the empty desktop).
- **Traps:** the first T3 Code with a new profile draws no frames, so the script throws the first run away. A `sudo` in
  a script hung once after its command ended. `kill -9` ends it.
- **On the desktop of the user, after the login (2026-12-23):** touch scroll is perfectly smooth for the user, the mouse
  wheel dropped a few frames.
- **Cause for the wheel:** `input-boost` reacted to a finger and to keys, but not to the wheel. Measured with `wheel.py`,
  Helium and T3 Code open, 4 s each, clocks set by hand:

  | Input and clocks | Frames per second | Late frames (more than 12.5 ms) |
  |---|---|---|
  | Wheel, no boost (3 runs) | 109, 109, 109 | 32, 28, 30 |
  | Wheel, CPU at 1.8 and 2.2 GHz (2 runs) | 110, 111 | 20, 21 |
  | Wheel, the same and GPU at 800 MHz (2 runs) | 119, 119 | 0, 0 |
  | Touch, no boost (1 run) | 91 | 106 |
  | Touch, CPU at 1.8 and 2.2 GHz (1 run) | 111 | 29 |

- **Fix:** a wheel step now gives these CPU clocks and the GPU clock for 1.5 s. Installed on 2026-12-23. Checked with a
  virtual mouse: 125 pointer moves cause no wake-up, a wheel step gives 1.8, 2.2 and 2.2 GHz and 800 MHz, and all is back
  2 s later. The table was measured before the fix.
- **Open lead:** under a finger the GPU clock ends after 1.5 s. The user sees no fault there.
- **Checked by the user (2026-12-23):** the wheel scrolls smoothly.

## Next speed leads (not yet tested)

Measured on 2026-12-23 with `t3-diagnose.py` (remote branch), new desktop build, T3 Code 6656, Chrome 152,
the user's desktop. It clicks without `input-boost`:

- **Big cores only (`taskset` 4-7) gives nothing:** settings page 320 and 320 ms, scroll 61 and 60 frames per
  second. So the small cores are not the cause.
- **Chromium draws with the GPU:** `gpu_compositing` and `rasterization` are enabled. It lists no hardware decoders.
- **Overlays:** none of the three `ovl` devices has an IOMMU. `swiotlb` was full 126 times in 10 hours, and 0 times
  in this test.
- **More windows on the desktop halve the frame rate.** See [above](#apps-scroll-at-half-the-frame-rate-on-a-full-desktop).
- **Not the GPU clock or load:** in the scroll T3 Code uses 34% and the compositor about 12% of the GPU at 800 MHz.
  `gpu-users.py` shows the compositor as `fcitx5`, probably because that inherits its open device.

Notes from 2026-12-23 on where the largest remaining speed gains sit once
hardware bring-up and sleep are done:

- **Distro / kernel version:** switching to Arch/Omarchy would not give a newer
  kernel (already on `7.2.12-tb375fc-2` + Debian `forky`, and MT6897 still needs
  the `tb375fc` patchset). Perceived speed on Omarchy comes mainly from the
  compositor, lightweight apps and animations, not kernel version.
- **Display overlay and IOMMU:** closed as a speed lead. A wider DMA mask alone can show the
  wrong memory, and a device tree change alone cannot work. See the
  [research](../research/mt6897-disp-ovl-iommu.md).
- **T3 Code latency (slower than MacBook and Intel L380 Yoga):** start with
  `speed/measure/t3-diagnose.py`, which runs the tests below in one go.
  1. *big.LITTLE placement:* EAS wakes idle Electron V8 bursts
     on the in-order Cortex-A510 cores (`policy0`), and `input-boost` only raises
     clocks rather than migrating threads to Cortex-A715 (`policy4`/`policy7`).
     Test: `taskset -apc 4-7` on `t3code` + `bunt-comp` with `t3-settings.py`.
  2. *Chromium GPU blocklist on Mali `panthor`:* `100–190 ms` CPU draw commands
     and `239 ms/s` CPU for a 16×16 spinner suggest CPU rasterization or heavy
     compositor work (`buntOS` has no XWayland, so T3 Code is already native
     Wayland). Test: run `gpu-users.py` while scrolling T3 Code, inspect
     `chrome://gpu`, split `bunt-comp` vs `t3code` CPU in `t3-frames.py`, and
     test `--enable-gpu-rasterization --enable-zero-copy --ignore-gpu-blocklist`.
  3. *Pixel rate:* `2944×1840 @ 120 Hz` is 5.2× the pixel throughput of 1080p60.
- **zram:** on since 2026-12-23, tested ([kernel options](kernel.md#kernel-options-for-memory-scheduling-and-tailscale)).
- **Kernel config & scheduler:** open: `scx_lavd` (no Debian package), `HZ=1000`, and DRAM/EMI `devfreq`
  (`mtk-dvfsrc`) as a candidate for the unexplained ~65 ms stall at drag start.
- **Compositor, scaling & blur:**
  - *Blur:* it was already kept while nothing below the glass changed. But a text caret
    under a panel blurred the whole panel again. `patches/0016` blurs only the
    changed part (caret under a 820×1500 panel: 60.5 → 0.28 million pixels in 30 frames, in
    software GL). Scrolling under glass costs the same as before. Not on the tablet yet:
    run `BUNT_TEST_GPU=1 cargo test -p bunt-comp blur::` there, then `gpu-users.py`.
  - Test integer `2.0×` scaling (+ font scale) vs `2.25×` fractional scaling to
    avoid 3× oversampling and help direct scanout.
  - Option to test alternative Wayland compositors (`niri`, `sway`/`labwc`,
    `hyprland`) on the existing rootfs via `second-console.sh` on VT3 without
    changing distros.
- **Apps, daemonization & targeted rebuilds:**
  - Biggest app-open gain is bypassing GTK4/gvfs cold start: `fuzzel`/`walker`
    for launcher, `foot --server` + `footclient` for terminal, a lighter
    file manager (`pcmanfm-qt` / `Thunar` / `yazi`).
  - Build flags for this CPU (Mesa and the desktop programs): `patches/0020`, off by default,
    not on the tablet.
    - Do not use plain `-march=armv9-a`: it turns on SVE2, which is no wider than NEON here, and the Mesa
      build should then stop in the VM on the Mac. `-mcpu=cortex-a715` also allows MTE, which our command line turns off.
    - **Correction (tablet, 2026-12-23):** the kernel does not hide BF16. It offers `bf16` and `svebf16`, and `bfdot`
      runs on all 8 cores. The comment in `tools/image/cpu-flags.sh` (patch 0020) says otherwise.
    - The kernel needs no flags: it picks newer instructions at boot.
    - **Checked on the tablet:** `scripts/cpu-features.sh` says "every core has it".
    - **Measured on the tablet (2026-12-23): no clear gain, so keep the normal build.** Both builds from the same source,
      Mesa 26.3.0-rc3 with GCC in the build chroot, hidden test screen, `input-boost` without a key press, order normal, new,
      new, normal, 11 runs each per row. Time to the first picture, median (lowest to highest):

      | App | Normal build | `BUNTOS_CPU=mt6897` |
      |---|---|---|
      | Text Editor | 498 ms (394–539) | 478 ms (429–551) |
      | Text Editor, again | 469 ms (350–527) | 391 ms (347–536) |
      | Files | 550 ms (318–625) | 530 ms (322–622) |
      | Files, again | 509 ms (321–638) | 524 ms (316–680) |

      The two rows of one build differ as much as the two builds. A gain of a few percent would not show here.
    - **`bunt-comp`** with the flags has 23 700 atomic instructions in place of 31, and 1% less code, but no clear gain either.
      Scroll of T3 Code on console 3 with the shell and 3 windows, order normal, new, new, normal: 113, 113, 112 and 110
      frames/s, 1.89, 1.54, 1.96 and 1.97 ms of CPU time per frame.
    - **To build it:** copy the old
      Mesa package first, because the build deletes it. Then `BUNTOS_CPU=mt6897 bsp/lenovo-tb375fc/mesa/build.sh`.
      Compare frame times and app start, one part at a time, and keep the old build without a clear gain
  - *Mount options:* `speed/btrfs-tune.sh check` shows them, `install` adds `noatime` and
    `compress=zstd:1` with a boot service (BuntOS has no `/etc/fstab`). It is about space
    and flash writes; expect little speed. Ask the user first. `discard=async` is already on.
    **Checked on the tablet (2026-12-23):** `check` finds both options missing on `/` and `/home`, and no `/etc/fstab`.
    `btrfs-tune-test.sh` passes with the tablet's kernel, with the mount part, on a small loop image. Not installed.
  - *Hot libraries:* `speed/vmtouch-pin.sh list`, then `install` without sudo reads them once
    after each login. The lock (`--lock`) is only for when `status` shows that they leave RAM.
    **Checked on the tablet (2026-12-23):** the test passes, with a real `vmtouch` too. With Helium and T3 Code
    open and Files closed, `list` takes 255 files, 200 MB, and leaves out `libLLVM` (137 MB). Not installed. Open the
    usual apps before `install`.
  - Optional: an A/B second btrfs subvolume sharing the same kernel/modules/firmware if
    testing another userspace.

## A deleted user stays in Settings › Users & Groups

- **State:** fixed, installed on 2026-12-29 with the desktop packages r1149. Patch `patches/0101`.
- **Cause:** the page read `/etc/passwd` only when it was made. After `userdel`, the user stayed in the list until Settings started again.
- **Fix:** the page watches the file and fills the list again 1 s after a change (`settings/src/pages/users.rs`).
- **Tested** on 2026-12-26: the 98 tests of `bunt-settings` pass. One is new and replaces a file two times by a rename, as `userdel` does it.
- **Not tested:** the page itself on the tablet.
- **Without the fix:** quit Settings and open it again.

## The chosen tab is a white box in dark mode

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0141`, on top of `0120`.
- **Seen:** in dark mode the name of the chosen tab (Settings › Trackpad, and the same control in Sound) cannot be read: white text on white.
- **Cause:** the chosen part had the color of the switch knob, which is white in both themes.
- **Fix:** a color of its own, `--segment-on`: white in light mode, gray in dark mode.
- **Tested:** 115 tests of `bunt-settings`, and before and after in dark mode in a headless session.
- **To check on the tablet:** Settings › Trackpad and Sound, dark and light.

## Gestures on the trackpad and the touch screen

- **State:** installed on 2026-12-27 at 09:15, after a yes from the user; in use since the login after that. The user: "works reasonably well". Patch `patches/0106`.
- **Cause:** `bunt-comp` dropped each gesture that libinput reported, so a pinch on the trackpad reached no app. The trackpad reports up to 4 fingers. On the touch screen the apps already got their fingers, so a pinch worked there.
- **Pinch:** `bunt-comp` offers the protocol `zwp_pointer_gestures_v1`. Firefox, Chromium, Helium, T3 Code and GTK 4 contain the client side.
- **Swipes with three fingers**, on both: left or right switches apps, up shows all apps, down minimizes the window. Settings › Trackpad › More Gestures has a menu for each, and a switch for the touch screen. Three fingers only, because the trackpad is small (`comp/src/gestures.rs`, `comp/src/touch.rs`).
- **Swipe down from the menu bar**, one finger on the touch screen: the agent terminal in the middle third, Control Center in the right third, nothing at the left (`shell/src/bar_swipe.rs`).
- **Values:** `[gestures]` in `~/.config/buntos/comp-state.toml`, over D-Bus `GetGestures` and `SetGestures`; `menu-bar-swipe-middle` and `menu-bar-swipe-right` in the GSettings schema `org.buntos.shell`. The new programs need the new schema, so the install script puts both in.
- **Tested:** all 418 tests of `bunt-comp`, 113 of `bunt-settings`, 168 of `bunt-shell`. Both Settings pages opened on a screenless Weston. **Not tested:** real fingers, so the distances are a guess: `TRACKPAD` and `TOUCH_SCREEN` in `gestures.rs`, `DISTANCE` in `bar_swipe.rs`. libinput does not know the size of this trackpad.
- **Install and undo:** `sudo scripts/install-gestures.sh install ~/buntos-build/gestures/ready`, then `restart` (logs out); `undo` puts back the desktop of 2026-12-26. Install and undo were tested in a copy.
- **Left half of the menu bar:** a swipe there mostly opened an app menu. GTK opens the menus of a `GtkPopoverMenuBar` on press, the buttons at the right on release. The user wants no left swipe, so it is gone since 2026-12-27.
- **Reference:** the touch MacBook Pro opens Control Center from the upper-right corner, Notification Center from the right edge, Spotlight from the Dynamic Island, and has no swipe for the left ([Apple](https://support.apple.com/guide/macbook-pro-proled-xdr/wv2xzgrweunx/mac)).
- **Overview** of all windows for the swipe up: [below](#overview-of-all-windows).

## Workspaces

- **State:** done. Installed on 2026-12-27 13:58, in use; the user says that all works as expected. Patch `patches/0112`, on top of 0111, so the programs in `~/buntos-build/gestures/ready-step3` contain the trackpad scroll speed too.
- **What it is:** a fixed number (Settings 1 to 3), one set for all screens (`comp/src/workspaces.rs`, `shell/src/workspaces.rs`). The windows of the other workspaces are in the list of hidden windows, as minimized ones are. The slide is only a picture: the other workspace counts at once.
- **Start values:** three workspaces, and the swipe with three fingers changes them, but the menu bar shows dots only when another one than the first is in use ([new-account.md](new-account.md#workspaces-that-a-beginner-does-not-notice), decision of the user on 2027-01-01; before it was one workspace). The number, the look and "Always Show in Menu Bar" are in Settings › Desktop & Dock, the swipe in Settings › Trackpad › More Gestures, the shortcuts in Settings › Keyboard (off at first). With one workspace the fingers and keys go to the app.
- **Three at most:** Super+Shift+4 and 5 take a screenshot, so more workspaces would clash.
- **Script:** `~/buntos-build/gestures/for-user.sh` sets the choices of the user; `for-user.sh back` takes them away.
- **Choices of the user:** 3 workspaces; dots at the right side of the menu bar; Super+1, 2, 3 go there; Super+Shift+1, 2, 3 move the window and go with it, as in Omarchy. The picture of the whole screen moves from Super+Shift+3 to Super+Alt+Shift+4. One shared set for all screens "to begin with"; Omarchy has one for each.
- **Values:** `workspaces` in `comp-state.toml`, over D-Bus `GetWorkspaces`, `SetWorkspaceCount`, `SwitchWorkspace`, `MoveWindowToWorkspace` and the signal `WorkspacesChanged`; `menu-bar-workspaces` in the GSettings schema `org.buntos.shell`.
- **Tested:** 433 tests of `bunt-comp`, 172 of `bunt-shell`, 114 of `bunt-settings`. `the_thread_follows_a_proxy_on_a_bus` fails now and then, as before. The real shell and Settings in a screenless `sway` with a stand-in for the compositor (`headless/rig/run.sh`, `run-settings.sh`): look, a click on a dot, the menu, the Settings page.
- **Not checked one by one:** dialogs on another workspace and a second screen. The click on "Move to Workspace n" cannot be tested in `sway`: it takes the focus from the app at the press, and the old menu items fail there too.
- **If it goes wrong:** `sudo scripts/install-gestures.sh install ~/buntos-build/gestures/ready-step2`, then log out.

## Workspaces jump when the fingers lift

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0126`, on top of `0121`.
- **Seen:** after a slow swipe the windows jump when the fingers lift.
- **Cause:** a fixed movement of 280 ms (300 ms for the overview) took over, and it always starts at its top speed. The speed of the fingers only decided which way to go.
- **Fix:** a spring (`comp/src/spring.rs`) starts at the speed that the fingers had and gets slower without a swing.
- **Tested:** 461 tests of `bunt-comp` on top of `0023`, with 4 new ones.
- **To check on the tablet:** slow and fast swipes on the trackpad and on the screen, the overview, and `⌘1` to `⌘3`. **To decide:** a change by a key now starts softly and takes 240 ms for 95% of the way (177 ms before). `STRENGTH` in `spring.rs` sets it; a higher value is faster.

## Trackpad scrolls too fast

- **State:** done. Installed on 2026-12-27 13:58 together with the workspaces, in use at 0.5; the user says that it works as expected. The programs are in `~/buntos-build/gestures/ready`. Patch `patches/0111`, on top of 0110. Each later build of `bunt-comp` or `bunt-settings` must contain it.
- **Cause:** the trackpad used the scroll speed of the mouse wheel (1.0, Settings › Mouse). It had no value of its own.
- **Fix:** its own value from 0.1 to 1.0, default 0.5. 1.0 is the old speed, and the user wants that as the fastest one. The mouse wheel does not change.
- **Setting:** Settings › Trackpad › Scroll & Zoom › Scrolling speed. The value is `scroll_speed` in `[touchpad]` of `comp-state.toml`, over D-Bus `GetTouchpadScrollSpeed` and `SetTouchpadScrollSpeed`.
- **Tested:** all 425 tests of `bunt-comp` and 113 of `bunt-settings`. The Settings page with the slider opened on a screenless Weston. Real fingers: by the user.
- `~/buntos-build/scroll-speed/ready` has no workspaces: do not install it.

## Switches have pointed ends in touch mode

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0140`, on top of `0120`.
- **Seen:** in touch mode the ends of switches, of the category chips in the app drawer, of slider grooves and of Clear in the notification center are pointed.
- **Cause:** touch mode gives them a transparent border so that a finger finds them. Where it is wider at the top than at the side, GTK mixes up the two axes when it works out the round corner (`gtk_css_boxes_shrink_corners`, seen in GTK 4.22).
- **Fix:** switches have the same border on all sides, which avoids the fault. The others have a radius written for it. The areas that take a touch keep their size.
- **Tested:** 175 tests of `bunt-shell` and 115 of `bunt-settings`, and before and after in a headless session with GTK 4.22.
- **To check on the tablet:** **the ends themselves, because the tablet has another GTK version (4.24).** If GTK has repaired the fault there, the chips and slider grooves need the two values of their radius swapped (comment in `shell/data/style.css`). The switches are right in both cases.

## Agent terminal

- **State:** installed on 2026-12-27 at 12:33, after a yes from the user; in use since the login after that. The user: "all good", "looks great". Patch `patches/0110`, on top of 0106.
- **What it is:** `foot` with the agent of the user, in a window that `bunt-comp` drops from the top (`comp/src/agent_terminal.rs`). The user wants it as in Omarchy (`default/hypr/qconsole.lua`), so no program of its own.
- **Open:** a swipe down from the middle third of the menu bar, or the choice "Show or Hide Agent Terminal" for three fingers up or down (Settings › Trackpad). **Hide:** a tap outside, a swipe up from the handle, ⌘M, ⌘H, or another window that gets the keyboard. Escape stays free for the agent.
- **The swipe for the overview hides the terminal first** (asked by the user on 2027-01-01): before, one swipe closed the terminal and opened the overview. Now the next swipe opens the overview. Patch `patches/to-apply/0014-…`, branch `terminal-first` in `~/buntos-build/window-edges/src`, on top of `hide-105`. Built, 482 of 482 tests of `bunt-comp` good. Installed on 2027-01-01 at 13:58, runs from the login after that; left: a try by hand. `sudo sh speed/install.sh comp ~/buntos-build/window-edges/ready-terminal/bunt-comp`, undo `undo-comp`, each from the next login.
- **New size: installed on 2026-12-27 at 16:15**, counts from the login after that. 762 × 545 logical px in landscape and portrait and on a monitor, shorter only when the on-screen keyboard needs the room. That is 117 columns × 38 rows, or 31 rows in landscape with the keyboard; before it was 152 × 27. Patch `patches/0119`, on top of 0118, branch `window-buttons` in `~/buntos-build/window-buttons/src`. All 447 tests of `bunt-comp` pass. Nobody has seen it on the screen yet. Undo: `sudo scripts/install-gestures.sh install ~/buntos-build/gestures/ready-step6`, then log out.
- **Open, not decided: which screen.** The terminal always opens on the main display (`agent_terminal_place` takes the first output), also after a swipe on the tablet while a monitor is the main display (read in the code, not tested). The user leans to "always the main display", but finds it odd that a swipe on one screen opens it on the other. The other way: open it on the screen of the swipe.
- **Start:** at the first opening after the login, then it stays in memory. An agent that ends closes the window. A command that fails within 5 s leaves a shell.
- **Values:** command (none at first, so a plain shell; `claude` until 2027-01-01) and folder (the home folder at first; `~/Projects` until then) in `[agent_terminal]` of `comp-state.toml`, over D-Bus `GetAgentTerminal` and `SetAgentTerminal`; Settings › Menu Bar. `ShowAgentTerminal` opens it. The GSettings key `menu-bar-swipe-left` is gone, `menu-bar-swipe-middle` is new.
- **Tested:** all 425 tests of `bunt-comp`, 113 of `bunt-settings`, 169 of `bunt-shell`. The real `foot` with the same command line on a screenless Weston: a good command, a wrong command and an end. The user tried the swipes, the slide and the handle by hand, and the on-screen keyboard with the cover off (next section).
- **Install and undo:** `sudo scripts/install-gestures.sh install ~/buntos-build/gestures/ready`. Back to the first gestures: the same with `ready-step1`. `undo` goes back to the desktop of 2026-12-26.

## No on-screen keyboard after the cover is off, while the pen is paired

- **State:** fixed. Rule installed on 2026-12-27 at 12:37, counts at once. The user tried it with the cover off: the on-screen keyboard comes up.
- **Seen by the user:** the cover came off at 12:35:16 and no on-screen keyboard came up in the agent terminal. It affects each app.
- **Cause:** the pen reports a mouse over Bluetooth (`Lenovo Tab Pen Plus Mouse`, `17ef:617f`). `bunt-comp` goes to touch mode only without a keyboard and without a pointer device (`comp/src/input_mode.rs`), and the shell shows its keyboard only in touch mode. `GetInputMode` said `pointer`; without the pen the log has `input mode: touch` at each removal.
- **Fix:** `scripts/pen-test/71-tb375fc-pen-mouse.rules` in `/etc/udev/rules.d/` lets libinput ignore this one device. The stylus on the screen and the pen's Consumer Control stay.
- **Loss:** if a button of the pen can move the pointer from a distance, that is off. A rule in `input_mode.rs` for pens could keep it, but needs a new compositor.

## The keyboard cover has no Escape

- **State:** installed on 2026-12-26 at 22:25 together with the brightness keys, in use since the logout at 22:27. The user says that all seems to work. Patch `patches/0103`.
- **Cause:** the key in the Escape position sends `KEY_BACK` (158), one press and one release. The keyboard has no Fn key, and no other Escape is known.
- **Fix:** Settings › Keyboard has the switch "Use Back Key as Escape", off at first. The compositor changes the code before the keyboard state
  (`comp/src/keyboard_kind.rs`), as it does for the globe key. It counts for the Back key of each keyboard, from the next press on.
  The value is `back_is_escape` in `~/.config/buntos/comp-state.toml`, over D-Bus `GetBackIsEscape` and `SetBackIsEscape`.
- **Lock screen:** follows the setting (same compositor). **Login screen:** does not. Its compositor runs as `_greetd` and does not read the settings of an account.
- **Tested:** all 407 tests of `bunt-comp` and 112 of `bunt-settings` (the random recording test alone). New ones: the change of the key, a key that is
  held while the switch changes, the saved value, the D-Bus calls.
- **By hand:** the user had a list with Settings, a menu, the lock screen and the brightness keys, and reports no fault. The value is saved; a login after that is not seen yet.
- **Install and undo:** `scripts/install-keys.sh`. The programs are `up105b` with patches 0003 and 0004. This `bunt-comp` also has the fix for a monitor at a
  closed cover ([power.md](power.md)). The patch for deleted users (above) is not in this `bunt-settings`.

## No touch mode with the cover folded behind the screen

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0127`, on top of `0120`. The log shows touch mode for the folded cover and no change for a closed lid.
- **Seen:** with the cover folded back its keys are off, but the shell stays in pointer mode: small targets and no on-screen keyboard.
- **Cause:** only the automatic rotation read the switch of the cover. The input mode counted the keyboard and the trackpad, because they stay attached.
- **Fix:** the keyboard and trackpad of the cover do not count while it is behind the screen. A Bluetooth keyboard or a mouse still does. Touch mode comes after 0.7 s, because the switch also goes on about 0.5 s before the lid closes. Back in front, pointer mode comes at once.
- **Tested:** 455 tests of `bunt-comp`, with 4 new ones for the fold, the lid, and a keyboard and a mouse of their own.
- **To check on the tablet:** fold the cover back and forth. Close and open the lid, also with a sleep in between: `journalctl` must show no `input mode:` line for it. Fold right after a wake-up. The same with a Bluetooth mouse. A lid that takes longer than 0.7 s to close gives touch mode for a moment.

## Fast pen lines have gaps

- **State (2026-12-29):** kernel `-22` decodes the pressure (`novatek_nvt_spi.pen_decode` = Y), and the pen "seems fine" to the user. The fallback `AttrPressureRange=1:0` is still installed. Left: a test without it, then its removal.
- **Before `-22`:** the gaps were gone with the fallback. The pressure was random: the pen sends it in a format that the touch firmware does not know.
  The RAM scan is done (2026-12-27) and gives no answer; a paired pen changes nothing. The next step is a way to read the second chip. Patch 0420 is in the kernel since `-20`. There is no flicker with the variable refresh rate.
- **Seen by the user:** jumps in fast lines. Recorded at 18:37: 18 real strokes in 30 s, and the browser got 119 contacts.
- **Cause of the gaps:** the pressure is random over the whole range (3441, 27, 3117), with a new value every 8.3 ms. libinput ignores `BTN_TOUCH`: a pressure of 1 % or
  less is "pen up", 5 % or more is "pen down". The recording with exactly these limits gives 119 contacts. It is as random in slow lines; there a
  gap of one or two reports is too short to see.
- **Where the pressure comes from** (read from the code of our Tianma firmware, not proven on the tablet): the pen sends words of 24 bits by radio. The low 12 bits
  are the pressure, the top 3 a checksum. If the checksum is wrong, the firmware leaves out buttons and pen ID, but **it still takes the pressure**. Either
  the words arrive wrong while the pen touches, or the pen sends something else in these bits. Our pen is not paired over Bluetooth.
- **`0x7b` (`/proc/support_pen`) is a weak lead:** the vendor driver names 0 no pen, 1 pen, 2 pairing, 3 end of pairing. Android sends 1 and then 3 when a Lenovo pen
  connects over Bluetooth, else 0. In this firmware 0 does nothing; 1 stores the next byte (0 or 1), which neither driver writes; no code was found that
  treats 0 and 1 in two ways. Our driver sends only `0x7b 0x01`, not `0x03` (that was wrong here before).
- **Not the cause:** the place of the bytes in the report (the same in all vendor drivers), the refresh rate (the same with a steady 120 Hz: 46 false pairs, 54 without), lost
  reports (61 of 5578, mostly one report), the browser.
- **Patch 0420** (`source`, branch `job/pen-pressure-2`): `pen_mode` in `/sys/bus/spi/drivers/novatek-nvt-spi/spi*/` changes the start command without a restart,
  `pen_log` gives the radio words, and `novatek_nvt_spi.pen_fixed_pressure` reports one fixed pressure. All off by default.
  They work on `-21`.
- **Test of the modes (about 00:01:30, needs 0420):** on the tablet, `scripts/pen-test/run.sh default none on-1 fixed` in a terminal, sudo password once, then follow the page.
  It says `REAL` or `RANDOM` for each mode. Result: `~/pen-test/results/<time>/summary.txt`. The files there hold parts of the ID of the pen: not for git.
- **Fallback, no kernel needed:** `scripts/pen-test/tb375fc-pen.quirks` (`AttrPressureRange=1:0`): each pressure above 0 is contact. The recording gives 18 contacts with it, one for each
  stroke. Calculated with the rule of libinput 1.33.1, and its parser takes the file; not tried on the tablet. Install, then log out and in (ask the user, open apps close):
  `sudo install -Dm644 scripts/pen-test/tb375fc-pen.quirks /etc/libinput/local-overrides.quirks`. Undo: delete that file.
  - Loss: the line width still jumps at random in an app that uses pressure. With `pen_fixed_pressure=2048` too, the width is steady, but no app gets a pressure.
- **The user with the fallback, kernel `-21` (2026-12-25 20:10):** "fast lines look better now". By eye, not recorded. Left: the pressure itself is still
  random, so the line width jumps in apps that use it.
- **Four rounds on `-21` (2026-12-25 20:15, pen not paired):** `RANDOM` in `default`, `none` and `on-1`, so the start command is not the cause. In hover the
  pressure is 0 in each report, as it should be. Strokes of `BTN_TOUCH` = contacts with the fallback in each of the 12 tasks; the default limits give up to 38 for 1.
  `fixed` gives one steady value and no gap.
- **After a charge of the pen (`-21`, 2026-12-27 07:22, pen not paired):** still `RANDOM` in all three drawing tasks, median step 1229 to 1322. So a low charge is not the cause.
  Hover, position and contact are good. Run without root and without a change of the driver: `python3 -I scripts/pen-test/rec.py --dev /nonexistent --open`.
- **Why the first probe saw nothing** (read from the code, confidence about 75 %): the tablet loads the same file that was read, and the base register and the load address
  are right. But the controller is two chips, and the driver most probably reads only the first one. The second chip decodes the pen. It sends the first chip its pen structure
  (`0x117b94`, 176 bytes) and the finished report, but not the raw radio words at `0x120200` nor the counters at `0x11640a`.
  - Still possible: the driver does not see the memory of the processor at these addresses at all. `0x116410` to `0x116417` held values that the code never writes there. The scan below decides.
  - The structure is enough: `+0x58` (`0x117bec`) takes each pressure, `+0x5a` and `+0x9e` only a pressure with a good checksum, as `(new + 3 * old) / 4`.
- **The values are not a pressure in another coding** (5262 values of the four rounds, without the fade; confidence about 85 %):
  - Bits 9 to 6 are not random. In every second word they stay the same in 59 % (chance: 14 %), and even and odd words have different values. 72 % are `0000`, `0101`, `1010`
    or `1111`. Bits 11, 10 and 5 to 0 are new in each word.
  - These four bits follow the speed of the pen, not the force: they stay in 72 to 88 % while the pen moves slowly, also when the force rises, and in 29 to 37 % in fast circles.
  - So it is not a wrong bit order or a shifted word: there the highest bits of a slow pressure would be the steady ones. It is not a strong encryption: that has no steady bits.
  - What fits best (about 60 %): each 6 bits are the best match of the receiver in a list of 64 patterns, for a signal that has no pressure in a form that the firmware knows.
  - No filter in the driver can get a pressure from these values.
- **Next: the RAM scan, one test of about 00:01:30** (no new kernel; tried only with a simulated controller): `scripts/pen-test/run.sh` on the tablet, then draw slow circles for
  00:01:12 without a stop. It reads 5824 windows of 32 bytes, one with each report, and finds each place that holds the pressure of the report. Then it follows the
  checksum in the pen structure. It does not read `0x123000` to `0x1257ff` (hardware registers). The last line of `summary.txt`:
  - `the checksum is good`: the pen sends these values. Pair the pen over Bluetooth, and run the test again.
  - `the checksum is bad`: the words arrive wrong, or the format is unknown to this firmware. Look at the reception: pen scan, frequency, panel timing. Pairing is then a weak hope.
  - `part of the words is good`: the driver can use `+0x9e` in place of the pressure of the report. That is a real repair.
  - `no answer`, control found: the pen structure is not in the RAM of the first chip. Look at the offset of the firmware parts in the summary, then at a way to read the second chip.
  - Control `NOT found`: the scan is wrong, not the pen. Do not use the result.
- **Result of the RAM scan (`-21`, 2026-12-27 07:23): `no answer`, control found.** All 5824 windows are read, 14926 reports. The pressure is `RANDOM` again.
  - The pen structure is not live in the RAM that the driver reads: `0x117bec` is 0 in each record while the pen touches with a pressure.
  - The pressure is at `0x117a32`, `0x115d2a` and `0x115d7a`, always next to the position: finished reports, already with the random value. So the fault is before this point.
  - The first `summary.txt` says `the checksum is bad`. That is wrong: the script took `0x117a32` for the pen structure. `scan.py` now says `no answer` for this data.
  - Parts of the firmware file are at offset 0, so the load address is right. This agrees with the second chip as the place of the pen structure.
- **With the pen paired and connected over Bluetooth (2026-12-27 07:27 to 07:30, battery of the pen 100 %): still `RANDOM`** in `default`, `pair` and `pair-end`,
  in all 7 drawing tasks that were recorded. So pairing and the two commands of Android do not repair it. Next: a way to read the second chip, or `pen_fixed_pressure`.
- **The controller runs the BOE firmware, not the Tianma one** (found by [Neon](../research/nt36532-pen-pressure-neon.md), checked 2026-12-27): of 8086 bytes that differ between the two files, the RAM
  equals `novatek_ts_fw_boe.bin` in 7904 and `novatek_ts_fw_tm.bin` in 4. So each address from the Tianma file in this section is `0x48` too high in the RAM from about `0x115d00`; `scan.py` has the BOE ones since 2026-12-27.
  The start marker `a5 ff` is at its BOE address too. The pen structure of BOE (`0x117ba4`) is 0 as well, so the scan still gives `no answer`.
  - **It is the right firmware: this tablet has a BOE panel** (`panel-check.sh`, 2026-12-27 08:12). The bootloader log names `boe_lcm_drv` 34 times, and each Tianma driver one time (most probably a list
    of all panels). GPIO184 itself was busy, but the driver read 0 there, which is BOE. So experiments 1 and 2 of the report are out: do not load the Tianma firmware.
  - **The pen was good in Android on this tablet** (the user, 2026-12-27), so the fault is most probably on the Linux side. Which Android version that was is not known.
  - Upstream's `pen-investigation.md` says that the pressure is right in Linux on Tianma, but only from the range (0 to 4088). It also has 7 contacts that became about 60 in libinput, the same as ours. So it
    can be random there too. Its raw recordings are not public any more.
  - The commands, modes and timings of the BOE panel in our driver are the same as in the vendor source.
- **A newer touch firmware is not the repair (2026-12-27 08:24).** Ours is version `0x09`, from ZUI 16.0.20.091. The LineageOS vendor files (`etnperlong/android_vendor_lenovo_TB375FC` on GitHub) have `0x0b`.
  Loaded with `scripts/pen-test/fw-test.sh`, `0b f4` read from the RAM while the pen drew: still `RANDOM` in all 3 drawing tasks. The installed `0x09` stays.
- **The charger is not the cause (2026-12-27 08:25).** On battery, cable out: still `RANDOM` in all 3 drawing tasks.
- **Second opinion by [Astra](../research/nt36532-pen-pressure-astra.md) (2026-12-27):** the second chip most probably decodes the pen (87 %), as Neon says. But no to the driver of experiment 3 (96 %): the directions
  and registers of the copy are right, but it is not proven that a halt keeps the RAM and the link, no free buffer is known, and one snapshot says little. The user decides what comes next.
  - **Simpler, no new driver: a test firmware with one changed instruction.** At 0x19bcc (file 0x19dcc) `02 00 00 2c` loads the pressure for the report. `3c 03 ff b7` loads the counter of rejected words (`0x1163ce`)
    in its place, `02 00 00 4f` the pressure that is only taken from accepted words (`+0x9e`). The value then arrives in the pressure field, from the chip that decodes.
    `scripts/pen-test/fw-values.sh` (about 00:01:30, no restart, sudo password) makes seven such images with `fw-patch.py` and loads one after the other: a control number, the counter, the accepted
    pressure, and both halves of the raw words `0x120200` and `0x120204`. The images stay in `~/pen-test` on the tablet, not in git.
  - Checked: the bytes are there. The checksum of the file at 0x18 (ILM) and 0x1c (DLM) is CRC-32 with the polynomial 0x04c11db7, start 0xffffffff, no reflection, no final XOR, over 32-bit words, highest byte
    first. It gives the values in the header for both parts, so a changed file can get a right one. Each header (0xfc, 0x1fc) has one too, over its first 252 bytes.
  - **Result (2026-12-27 08:35): the pen sends a format that this firmware does not know.** The control number came in 99 % of the reports in contact, so the values are from the chip that decodes.
    - 64 of 588 words were accepted, 11 %. By chance it is 1 of 8. So the checksum does not fit these words, and the "accepted" pressure is chance too.
    - The words are not damaged: bits 18 to 12 of word 1 (`0x120200`) are 0 in each one, bits 13 and 12 of word 2 (`0x120204`) are always 0 and 1. Both words come 60 times a second, one after the other.
    - **The pressure is in word 1.** Bits 5 to 0 are its low bits, plain: in a slow stroke they run smoothly (29.08 29.16 29.18 29.17), and at full force the word stays at `000000 111111`. Bits 11 to 6
      are the high part in a code that is not known yet. A fit over all recordings finds one pattern for many of the levels (95 to 99 %) and the same order from several starts, but not one whole table.
    - Word 2 has coarse information about the force: bits 9 to 6 are only `0000`, `0101`, `1010` or `1111`, each for a block of levels.
    - This corrects the older lines here that call the values "not a pressure" and "nothing a filter can repair", and it confirms Neon about the low bits.
  - **Solved in recordings (2026-12-27 08:47): six slow presses gave the table.** Between two words the pressure changes by less than 32 there, so the low bits count through the levels.
    - The table has levels 6 to 63 (384 to 4095). Several levels share a code. At more force than the pen can measure, the word stays at 4095.
    - Word 2 says which block of levels it is (bits 9 to 6), and bits 3 to 0 follow the low bits of the pressure. Its other bits look random. A report does not say which word it holds; the order of the words shows it.
    - The decoder follows both orders and all levels and takes the cheapest path. In C, over all recordings, steps of more than 300 between two reports go from 55 % to 0.3 % (slow strokes) and from 42 % to 1.3 % (fast).
      With a recording kept out of the fit of the costs, the result is the same, but the order of the levels came by eye from the 08:47 recording.
    - **Limit:** the pen sends 60 values a second. In fast strokes 72 % of the values are not certain, and the output then moves by at most 120 per word for up to 6 words. It is smooth there, not exact.
    - The driver patch, the fit and the tests are in `scripts/pen-test/decoder/`. The module for `-21` is `~/buntos-build/pen/mod/novatek-nvt-spi.ko`. The same build without the patch gives the code of the installed module.
    - **How exact:** against the best estimate that also uses the later words, 3 % of the values in slow strokes are off by more than 250, and about half of them in fast strokes. The few jumps in fast strokes above show only that
      the output is smooth. A finer table (code by quarter of a level) and other limits for jumps give no gain.
  - **On the pen (2026-12-27 08:59):** `load-driver.sh` changed the driver without a restart, touch and pen came back. First recorded slow stroke: `REAL`, median step 17, one contact with the default limits of libinput too. One stretch
    of 0.35 s was wrong (2520, 1800 around it). The recording is short, because the page of an earlier run was still open and ended it; the recorder now refuses such a page.
  - **Second test (09:03), complete:** all strokes `REAL` (median step 17 slow, 25 press, 96 fast), no pressure in hover, no extra breaks in libinput with its default limits. One break at full force: 4080, contact lost for 17 ms, then 416.
    - **Cause:** when the firmware misses a word, it reports 7/8 of the last value, then 7/8 of that, then a hover. This was there before the decoder too: 26 breaks under 50 ms in the older recordings.
    - **Repair in the second version of the driver:** the 7/8 values are not words; the pressure fades for 5 reports (21 ms) before a contact ends; a contact after less than 50 ms goes on from the state before. In the recordings
      7 of the 26 breaks are left, and 3.1 % instead of 3.4 % of the slow values are wrong. Each stroke now ends about 21 ms later, with a thin end. Module: `~/buntos-build/pen/mod2/novatek-nvt-spi.ko`.
  - **Third test (09:09), second version, by hand on `scripts/pen-test/draw.html`:** the user says that it seems better, and wants it in the next kernel. Handwriting is readable. The page counted 11 short breaks, most at the start of a
    new stroke (probably quick lifts, which look 21 ms shorter now), none inside a long, hard line. Two at the light ends of a zigzag can be real.
    - **Left:** in one stroke the pressure fell from about 80 % to 30 % and came back, both in one step: a wrong level for a moment. No proven repair. A recording with the raw words (`pen_decode` = 0) of such strokes can help the table.
  - **Installed on 2026-12-29:** kernel `-22` with patch 0421 (`patches/0109`), "seems fine" to the user. **Next:** test without the fallback in `local-overrides.quirks`.
  - The counter goes back to 0 at each accepted word. Always 0 or low: the words are accepted. It climbs without a stop: they are rejected.
  - The words come in two alternating streams. In some steady lines one of them changes little (mean step 4 to 5 of 64 in bits 11 to 6, chance 16), so the values are not pure noise. In most
    tasks both streams are near chance. (Too coarse: it mixes the two words. In word 1 the low 6 bits are clean, see the end of this section.)
- **Pairing over Bluetooth is not the cause** (tested, above). Before that, read from the Android code for this tablet and for sister models:
  - On this tablet Android only writes `/proc/support_pen`, 1 and then 3. The firmware does not treat that in a new way. The touch driver only sends the address of the pen to Android.
  - Sister models send the pen data of the touch panel (`TOUCH_INFORMATION`), screen on or off, sleep, and gesture switches. No command for the pressure, a key or a
    frequency was found. The touch driver of this tablet has no `TOUCH_INFORMATION`.
- **Data:** `~/buntos-pen-0/` on the Mac (`test-2015/` is the four rounds), not in git.

## Text in menus and notifications is larger than elsewhere

- **State:** fixed, installed on 2026-12-28 in the shell, System Settings and the package manager, the user is content. The login screen (`bunt-greeter`, `bunt-lock`, `buntd-setup`) has it since 2026-12-29, with the desktop packages r1149. Patch `patches/0134`, on top of `0120`.
- **Seen:** text in menus, in the lists of System Settings, in notifications, in the calendar and in the screenshot toolbar is 14.7 px, next to 13 px everywhere else. Titles of the same kind are 600 in one program and 700 in another.
- **Cause:** the GTK theme resets the font of every popover (`font: initial`), so they fall back to the default of GTK, 11pt. Some windows of the shell set no size at all.
- **Fix:** the font and the base size are set in one place, `theme/tokens.css`, for all windows and popovers. Titles of the package manager and of the clipboard message are 700, names in the list of the package manager 400. The clock and the battery percentage have digits of one width, so the items beside them do not move. The line about weights in the design spec is now a table.
- **Tested:** 398 tests of the shell, System Settings, the package manager and the greeter. The font that GTK resolves for each label was read out before and after, in English, Korean and Chinese: no visible label is at 14.7 px any more, and no text is cut that was not cut before. Dark mode was not looked at (no color changes).
- **To check on the tablet:** whether 13 px is comfortable to read in menus and notifications, the window names in the overview, and the Restart dialog.

## Overview of all windows

- **State:** done. Installed on 2026-12-27 14:29, after a yes from the user; in use. The user: "works, but it's not always the easiest to trigger from the trackpad", see [below](#quick-swipes-on-the-trackpad-fail). Patch `patches/0113`, on top of 0112. Programs in `~/buntos-build/gestures/ready-step4`, the ones before them in `ready-step3`.
- **What it is:** a new choice "Overview" for the swipes up and down (Settings › Trackpad › More Gestures). The windows of the workspace come next to each other and follow the fingers; a row at the top shows the workspaces, from two on. A tap opens a window or a workspace. A window dragged onto a workspace goes there and the overview stays open, as the user chose. Escape, a swipe up or down, or an empty place close it. The rules are in `docs/design/DESIGN-SPEC.md`, section 11, of the source.
- **Default:** the swipe up shows the apps, as before. `~/buntos-build/gestures/for-user-overview.sh` sets it to Overview for this user, `back` undoes that.
- **How it works:** the windows keep their places, only the picture is smaller (`comp/src/overview.rs`, `overview_scene.rs`). The shell writes the names in a click-through window under them (`shell/src/overview.rs`), at the places that the D-Bus signal `OverviewChanged` gives.
- **Trap: an older compositor drops all its saved settings** (scale, screens, shortcuts) if `~/.config/buntos/comp-state.toml` holds a value that it does not know, such as `overview` or `workspaces`. Run `for-user-overview.sh back` before an older one goes in. The script keeps a copy of the file, `comp-state-before-overview.toml`.
- **Tested:** 444 tests of `bunt-comp` (one draws a real client window with the GPU code), 175 of `bunt-shell`, 114 of `bunt-settings`. In a screenless `sway` with a stand-in for the compositor: the names, and the choice in Settings (`headless/rig/run-overview.sh`, `run-trackpad.sh`).
- **Not checked one by one:** the pen, a second screen, the Dock and the menu bar while it is open. The distance on the touch screen is a guess (`TOUCH_LIFT` in `comp/src/gestures.rs`).
- **Swipe up closes it too** (wish of the user, 2026-12-27): installed on 2026-12-27 14:52 after a yes from the user, in use. The user: "all working perfect". Before it, only the swipe opposite to the opening one closed it. Patch `patches/0115`, on top of 0114; `bunt-comp` in `~/buntos-build/gestures/ready`.
- **Limits:** a window cannot move to another screen in it. Minimized windows stay in the Dock.

## Control Center pops up instead of coming down with the finger

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0135`, on top of `0120`. Speed not measured.
- **Seen:** a swipe down from the right of the menu bar makes Control Center pop up at its place once the finger is 44 px down. A short pull cannot take it back, and a push up does nothing.
- **Cause:** the swipe only opened the panel, as a tap does. Nothing moved it.
- **Fix:** the panel follows the finger from 16 px on. When the finger lifts, it goes on at the speed of the finger: open after 88 px (about 2 cm) or a quick flick, back up otherwise. A finger that pushes up on the open panel, or from just below it, closes it the same way, and a finger that lands on it while it moves catches it. Sliders and lists that scroll keep their finger. Notification Center does the same if the settings give it a part of the menu bar. With animations off the panel jumps to its end.
- **Tested:** 182 tests of `bunt-shell`, 7 of them new, and the real shell in a headless session with a test touch screen: slow, short and quick pulls, pushes from a control, from the lower end and from below, a catch, a slider, a list, portrait, a low screen and animations off.
- **To check on the tablet:** (1) pull down slowly, stop, go back up: does the blur stay with each control? (2) a quick flick, also the first one after a login; (3) push up from the lower end, from a button and from just below; (4) touch the panel while it moves; (5) the two sliders; (6) over a maximized app, in full screen and in portrait; (7) whether 88 px and 300 px/s feel right (`FAR` and `FLICK` in `shell/src/pull.rs`).

## Quick swipes on the trackpad fail

- **State:** fixed, tested with recorded swipes, and installed on 2026-12-27 14:42 after a yes from the user; in use. The user: "generally very good (still not getting 100% of swipes but it's pretty close)". Patch `patches/0114`, on top of 0113. Only `bunt-comp` changed; it is in `~/buntos-build/gestures/ready-step5`.
- **Measured** (12 quick swipes up of the user): the fingers are good each time, three of them, 14 to 35 mm in 0.1 to 0.3 s. By calculation the version before the fix misses 5 of them; the user counted about 3.
- **Cause 1 (3 of 5):** the trackpad reports each 17 ms, and libinput needs up to 110 ms to call it a swipe. One or two reports are left. With one report the speed was 0, and the way was too short to count.
- **Cause 2 (2 of 5):** a finger lands about 50 ms after the others. libinput takes the first ones for resting fingers (40 ms) and waits 100 ms more for a new number of fingers. Not fixed: libinput has no public switch for it. Way out: put the three fingers down together.
- **Fix:** the speed counts from the start of the swipe, also for the workspaces; the swipe counts after 30 units, not 60; 200 units open the overview, not 300. With it 10 of the 12 open. The recorded swipes are a test in `comp/src/overview.rs`.
- **The trackpad does not tell its size** (105 × 63 mm, measured by the user). libinput assumes 69 × 50 mm, so the pointer moves 1.2 times as far for the same way up as sideways, and all is slower than the units say. `AttrSizeHint=105x63` in `/etc/libinput/local-overrides.quirks` would correct that, but the pointer and the scrolling get 1.3 to 1.5 times as fast. It does not save more swipes. Not done; the user can choose it.
- **Scripts:** `scripts/trackpad/record.sh`, `replay.sh` and `sim.py` record the trackpad, play it on a virtual one that the desktop does not see, and calculate which swipes count.

## Helium and T3 Code show only File and Window in the menu bar

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0137`, on top of `0121`.
- **Cause:** these apps export their whole menu over D-Bus, but only if the desktop asks for it. Chromium, Helium and Electron look for the Wayland protocol `org_kde_kwin_appmenu_manager` and for an owner of the D-Bus name `com.canonical.AppMenu.Registrar`. buntOS had neither, so the shell showed its simple menu: File › Close and Window.
- **Fix:** `bunt-comp` offers the protocol and tells the shell the menu and the process of each window (`comp/src/appmenu.rs`, private protocol `bunt_appmenu_v1`, only for the shell). `bunt-shell` owns the D-Bus name (`shell/src/menu_registrar.rs`) and shows the menu (`shell/src/dbus_menu.rs`, `shell/src/appmenu.rs`). Helium gives an address for each window. T3 Code gives it with its process only, so the process leads to the window.
- **The menu bar then:** the menu with the name of the app stays ours (Quit). File, Edit, View and the others come from the app. Zoom, Full Screen and the workspaces are below the items of the app in its Window menu, or in our own Window menu before Help. All other apps keep the menu that they have now.
- **Tested,** on a PC without a screen: the real `bunt-comp` (with a virtual screen in place of the display driver) and the real `bunt-shell`, with Chromium 159, the engine of Helium, and Electron 44.13.3, the version of T3 Code, with a small app that has the same kind of menu. Menus open, New tab, New window, an Electron item, a check item and Zoom work, the app has the keyboard back when it gets the click, a menu that changes while it is open stays open, and the menus come back after a restart of the shell. 459 tests of `bunt-comp`, 185 of `bunt-shell`.
- **Not tested:** the tablet, Helium and T3 Code themselves, a Flatpak app, a Qt app, a second screen, touch.
- **Before the installation:** T3 Code needs the package `libdbusmenu-glib4`; look with `dpkg -s libdbusmenu-glib4`, and simulate its installation first. Without it T3 Code keeps the simple menu. Helium does not need it.
- **Install and undo:** build on top of `0021`, then `sudo scripts/install-gestures.sh install <folder>`, with `bunt-settings` and the schema of the same build. `undo` of that script goes back to the desktop before the gestures, so keep a copy of the present `bunt-comp`, `bunt-shell` and `bunt-settings` first. Counts from the next login.
- **To check on the tablet:** Helium › File › New tab, History after some pages, Edit › Copy with text selected; T3 Code › File › Settings and View; an app from GNOME looks as before.
- **Limits:** the menus show no shortcuts. A check item of an Electron app can show an old check mark: Electron does not send the new state. Firefox, Foot and GTK 4 apps do not export a menu, so nothing changes there.

## Restart does not ask about unsaved work

- **State:** fixed, installed on 2026-12-28, the user is content. Patch `patches/0128`, on top of `0120`. A restart asked all windows and went on after the last one closed. **Not seen yet:** the notice after 10 s for an app that stays open, and the restart in Software Update.
- **Seen:** Restart and Shut Down in the logo menu and the power menu, and the restart in Software Update, end everything at once. Log Out asks the apps first.
- **Cause:** they called `logind` directly.
- **Fix:** the compositor has a D-Bus method `EndSession`, which goes the way of Log Out: ask every window to close, wait up to 10 s, and stop with a notice that names the window which stays open. If the method fails (older compositor, locked screen), the callers ask `logind` as before.
- **Tested:** 453 tests of `bunt-comp`, 115 of `bunt-settings`, 175 of `bunt-shell`. In a headless session with a mocked `logind`: an editor with unsaved text stops the restart, a restart without open documents goes through, and an older compositor falls back.
- **To check on the tablet:** Restart and Shut Down from both menus, with and without an unsaved document. The restart in Software Update.

## Some apps have grey window buttons

- **State:** Helium: done. CSS installed for the user on 2026-12-27, "Use GTK" is on; the user: "working nicely". T3 Code and Foot: installed on 2026-12-27 at 15:32, after a yes from the user. The user on the result: "heaps better, that's perfect". Patches in `patches/`: `0116` Helium, `0117` Foot, `0118` Electron, each on top of the one before, `0116` on `0115`.
- **Cause:** buntOS colours the buttons only through the user CSS of GTK 3 and 4. The compositor draws no buttons (no `xdg-decoration`). Chromium, Electron and foot draw their own.
- **Helium and Chromium:** Settings › Appearance › "Use GTK" (`extensions.theme.system_theme: 1`) takes the buttons from GTK. Plain, it gives circles of 20 px and a beige frame. Rules for the class `.chromium`, which only Chromium puts on its nodes, make them 14 px and neutral. They replace the colour theme chosen in Helium.
- **T3 Code and other Electron apps:** `titleBarOverlay` has one symbol colour, `#1f2937` in light mode, and the nightly sidebar has a dark sky below it. Since Electron 44 (pull request 52461) the symbols come from the icon theme through GTK 3: `window-close-symbolic` and three more, 16 px. A PNG with that name is not recoloured, an SVG is.
- **Way:** a GTK 3 module (`GTK_MODULES`) gives the icon theme `buntOS-buttons` to a program with `resources/app.asar` next to it. GTK 4 apps and Firefox keep their icons: some use the same name for tabs. Firefox loads the module; its top bar is the same picture with and without it.
- **Install and undo:** `sudo scripts/window-buttons/install.sh install ~/buntos-build/window-buttons/ready`, or `undo`. An update of `buntos-desktop` writes the session script again and one of `buntos-foot` the old Foot: install again after it.
- **For each user of buntOS:** patch `0018` puts it in `buntos-desktop`: the module in Rust (`theme/electron-buttons`), the icons (`tools/window-buttons/generate.py`), the line in the session script and the package list. An update from packages with `0016` to `0018` replaces the installed files; `install.sh` is then not needed. The tablet has the same module in C, an earlier build, until then.
- **Tested for `0018`:** the Rust module in a copy of T3 Code, light and dark, and in Firefox; icons with the same pixels as the installed ones; unit tests; `tools/package/test.sh` in the build chroot (93 passed, 0 failed; run it with `bwrap --unshare-user --uid 0 --gid 0`, else `dpkg` cannot set owners and the install checks fail). Not tested: `clippy`, the real `cargo-about` step and a full package build, because the tablet does not have them. Do these on the Mac.
- **Limits:** no symbol on a pointed-at button, colours stay in a background window, a faint ring in dark mode. Not for Electron before 44, Flatpak apps, or apps that draw buttons in their page.
- **Helium for each user:** patch `0016` has the CSS. "Use GTK" is on for each account, see ["Use GTK" as the default in Helium](#use-gtk-as-the-default-in-helium).
- **Firefox** draws its own buttons, so the user CSS does not count. A style sheet for all accounts colours them: `gps/service/files/usr/lib/firefox-esr/tb375fc-window-buttons.css`, loaded by `tb375fc-location.cfg` as a `USER_SHEET`. Trap: `resource://gre/` points into `omni.ja`; take the folder from `Services.dirsvc.get("GreD")`. Tested in light and dark with an empty profile.
- **Foot:** draws its own title bar with the buttons fixed on the right; no setting for the side. Patch `patches/0117` (two patches in `image/foot/`): left, circles, the symbol on pointing, grey in the background. It is the built-in default, because `foot.ini` comes only with an image and not with a package. Built with the profile-guided optimisation (`foot/build-pgo.sh`); a text test took 4.3 to 4.8 s, the version before it 4.5 to 4.8 s.
- **Not chosen for T3 Code:** CSS in a T3 theme. It works for one user only and replaces the sky with a text pill.
- **Not chosen:** buttons drawn by the compositor. It does not know where an app has its own ones, so an app would show two sets, or circles at a wrong place after an update of the app.
- **Tested:** Helium 0.23.4.1 and T3 Code nightly 20261227 with empty profiles on a sway without a screen; Helium in light and dark, normal, pointed at and in the background. Not tested: a pressed button, a window that fills the screen. Foot: clicks on the three places with minimise and maximise forced on, because sway does not offer them; not yet on `bunt-comp`.

## The Foot icon is too small in the Dock

- **State:** fixed and installed on 2027-01-01: the original picture, only larger. A new drawing in the style of buntOS was installed for some minutes before it. The user: "it should be the original foot icon, just resized". The user on the result: "perfect, looks great".
- **Cause:** the picture itself. The shell asks for the same size for each icon. The tile of the stock icon fills 80 % of its box and has almost square corners. The tiles of buntOS (Apps, System Settings, Package Manager) fill 87 % and have round ones.
- **Measured** at 48 px and scale 2.25, share of the box that is filled (width x height):

  | Icon | Share |
  |---|---|
  | Foot before | 80 x 80 % |
  | Foot now, Apps, System Settings, Package Manager | 87 x 87 % |
  | Files, Text Editor, Calculator | 63 to 78 x 87 to 88 % |
  | Resources, Software | 94 x 79 %, 89 x 84 % |
  | Helium, T3 Code | 96 x 96 %, 100 x 100 % |

  No other icon has the fault of Foot, so there is no rule in the shell.
- **Fix:** `patches/to-apply/0001-feat-foot-…`: `foot.svg` with a `viewBox` that takes the empty edge away (the only change), in `buntos-foot`, with a diversion of Debian's `foot.svg` as for `/usr/bin/foot`. Debian's `48x48/apps/foot.png` goes aside too: at a scale of 100 % GTK takes it before the SVG.
- **Tested:** `tools/package/test.sh` on `tablet` (94) and `up105b` (104), with an update of Debian's foot, an upgrade that stops, and the installed state. The real shell on a sway without a screen shows it in the Dock, Apps and the overview, in light and dark. The menu bar shows the name of an app, no icon.
- **Foot Client and Foot Server** do not show in Apps: `/usr/local/share/applications` hides them.
- **Limit:** a running shell can show the old icon in the Dock until the next login.

## Dragging a window to a screen edge does nothing

- **State:** installed on 2027-01-01 at 09:46 with the defaults for a new account, runs from the next login. Not yet tried on a real screen. Undo: [tablet-state.md](../tablet-state.md). `patches/to-apply/0006-feat-comp-dragging-a-window-…`. The user approved the mockup ("blue look").
- **Behaviour:** left and right edge: that half. Top: maximized. Bottom: minimized into an empty slot that the Dock opens. A blue pane shows it before the person lets go. Escape or away from the edge: nothing. The full rules are in section 11 of `docs/design/DESIGN-SPEC.md` in `source/`.
- **Code:** `comp/src/window_edges.rs`. It uses the halves, the maximized place, the slots of the minimize effect and the spring of the workspaces, so it adds no second way to place a window.
- **Switch:** Settings › Desktop & Dock › "Drag windows to screen edges", on at first.
- **Trap:** smithay calls a grab with the lock of the pointer held. What changes the window waits for `insert_idle`.
- **Left out on purpose:** quarters in the corners, and a choice of the window for the other half.
- **Limit:** after a drag that began on a maximized window, Escape gives the window its normal size and place, not the maximized one.
- **Check by hand after the login:** each edge with the mouse, the finger and the pen; Escape while the pane shows; portrait; the edge between the monitor and the tablet (wait 0.3 s there); the Dock while it is hidden; a drag that starts from a maximized window; a terminal, because its size goes in steps.

## "Use GTK" as the default in Helium

- **State:** installed on 2027-01-01, see [new-account.md](new-account.md). The session turns it on one time for each account (`/usr/libexec/buntos/browser-buttons`), so that the CSS of patch `0016` colours the buttons.
- **Rules:** only while nobody chose a look: an own colour, a theme or "Classic" stays. Only while the browser does not run. The mark `~/.local/state/buntos/browser-buttons-<program>` says that it is done, so a person who turns it off later keeps that.
- **Not chosen:** `/opt/helium/initial_preferences` with `{"extensions":{"theme":{"system_theme":1}}}`. It works (tested with an empty profile), but only for new profiles, and the folder belongs to `helium-bin`.
- **Debian Chromium** gets the same step.
- **Tested:** 6 unit tests (`tests/unit/browser-buttons-test.py`), and Helium with an empty home, with an older profile and with a profile that has its own colour.

## Selected text has no colour in Helium

- **State:** fixed and installed on 2026-12-29, confirmed by the user. Patch `patches/0143`.
- **Seen:** no blue behind selected text in pages, fields and the address bar. Other apps are good.
- **Cause:** our CSS for "Use GTK" (patch `0016`). Chromium puts the class `chromium` on each node that it asks GTK about, also on `selection`. So the white of the window background became the colour of a selection.
- **Fix:** `.chromium:not(selection)`, above the rules of the frame because `:not()` raises its rank.
- **Check:** `chrome://theme/colors.css?sets=ui,chrome` lists all interface colours. Before and after, only the selection colours and one link colour differ.

## Google Maps flickers in Helium while the map is dragged

- **State (2026-12-29, evening):** fixed for all apps with `buntos-mesa` 26.3.0~rc3-2, installed at 18:02: 0 of 240 bad, 36 of 236 before, and 43 to 45 map pictures per second, as with the private driver (42 to 45). Helium uses it again; its own driver is deleted. The user confirms after a new login: the desktop and Maps look good.
- **Before that:** fixed for Helium only, with a driver of its own in `~/.local/lib/helium-mesa`. The user confirms: no flicker and fast, with the second driver (2026-12-29, 08:40). The first one was very slow. For all apps: `patches/0144`, in `buntos-mesa` 26.3.0~rc3-2. Upstream Mesa has the fault in its main branch; not reported there.
- **Seen:** single pictures have no water and no roads, 10 to 20 % of them.
- **Cause:** the Mesa driver `panfrost`. Maps draws with stencil tests and calls `invalidateFramebuffer` at the end of a frame. `panfrost_invalidate_resource()` then marks the stencil as constant at once. If the frame was split into two batches
  and the second one is not submitted yet, its submit clears the stencil. All later stencil tests fail.
- **Fix:** mark it only if no waiting batch uses the buffer.
- **Measured** with `scripts/maps-flicker/run.sh` (6 s of dragging on a hidden screen), bad pictures:

  | Driver | Bad |
  |---|---|
  | Installed 26.3.0-rc3, 2 runs | 24 of 224, 51 of 239 |
  | 26.3.2 without the fix, 2 runs | 22 of 227, 26 of 223 |
  | 26.3.2 with the fix, 3 runs | 0 of 672 |

- **No help:** `PAN_MESA_DEBUG` = `sync`, `noafbc`, `nocrc`, `noidvs`; the tiler heap settings `pan_csf_*`; the Helium option `--disable_discard_framebuffer`.
- **Hardware video** with the new driver: H.264 2160p and AV1 1080p decode in hardware, pictures right. Not tested: other WebGL pages, a long use.
- **Second driver, 26.3.0-rc3 as installed plus the fix:** 0 of 935 bad in 4 runs, the same build without the fix 28 of 227. Speed with `scripts/maps-flicker/speed.sh`, map pictures per second while dragging:

  | Driver | Speed |
  |---|---|
  | Installed (`/opt/mesa`) | 43 to 52, one run 56 to 60 at a higher GPU clock |
  | With the fix, final | 43 to 51 |
  | Any of our builds without its `gbm` folder | 5 to 9 |

- **Trap, a Mesa build must have its final path as `--prefix` and `--libdir`:** `libgbm` holds the path of `gbm/dri_gbm.so` from the build. The first driver looked in `~/buntos-build/mesa-maps/out`, which was deleted after the tests. It then copied each picture through the CPU:
  no error, only 5 to 9 pictures per second. With a file of another version there, the GPU process crashed. So test with the build folder moved away, and measure the speed too. Check: `grep -ao "/home[^[:cntrl:]]*gbm" libgbm.so.1`.
- **Build:** `-Dgallium-drivers=panfrost,llvmpipe -Dvulkan-drivers= -Dplatforms=wayland -Dglx=disabled -Dllvm=enabled -Dmesa-clc=auto --prefix=$HOME/.local/lib --libdir=helium-mesa`, in the build chroot with `bwrap`, about 00:06:00.
- **Trap, the Dock keeps the old start command (2026-12-29):** `bunt-shell` reads the `Exec` line of a pinned app only when it builds the Dock (`rebuild_pins()` in `shell/src/dock.rs`), not when the file changes. So the user's first test ran the old driver and still flickered.
  Start Helium from Apps, or log in again. Check: `grep gallium /proc/<GPU process of Helium>/maps` must show `helium-mesa`. Open: let the Dock watch the files, as Apps does.
- **After `buntos-mesa` 26.3.0~rc3-2 or newer:** remove the Helium driver ([tablet-state.md](../tablet-state.md)).

## The screen stays black after it goes off and on

- **State:** fix installed on 2027-01-01 11:32 (`patches/0158`). The user confirms: "that's all working fine". Not tested under heavy load.
- **Seen (2027-01-01):** the user switched the screen off and on, and it stayed black from 10:47 to 10:50. The tablet ran: the face unlock worked at 10:48:16. Each further press of the power key then
  counted as "sleep", and the radios go off in a sleep, so SSH failed too. The same happened from 09:53 to 09:59, with nobody looking.
- **In the log:** `DRM_IOCTL_MODE_CREATE_DUMB failed: Cannot allocate memory`, then `failed to render frame: PrepareFrame(Allocator(…))`.
- **Cause, memory:** a screen buffer is 21 MB in one piece and comes only from the reserved area of 256 MB (CMA). Other programs borrow that area, and the kernel must move their pages out first.
  `cma_alloc_fail` in `/proc/vmstat` was 2536, exactly the number of failures in the log.
- **Cause, compositor:** it needed a new buffer though it had free ones. At a lock `reset_buffer_ages()` dropped the buffer on the screen, and `acquire()` took the first free slot, also an empty one next to a
  free buffer. The failures of 09:53 began in the second of the lock.
- **Load at the time:** the fingerprint thread ran 5 to 6 test containers at once (tmpfs up to 1 GB each, overlayfs, gcc). Probably that made the pages hard to move. Not proven.
- **Fix:** the swapchain keeps its buffers and allocates only if none is free. After a failed allocation the compositor tries again every 250 ms.
- **Proof:** a test with an allocator that is full after two buffers. The old code fails at frame 3, the new code runs 600 frames.
- **Not fixed:** a monitor that is plugged in needs new buffers, and that can still fail while the memory is busy. It now tries again by itself.
- **If the screen stays black again:** press the power key, wait 5 s, and press it again.
- **On the tablet, 11:32 to 14:51:** the screen went off and on many times, with and without the monitor. `cma_alloc_fail` stayed at 2536, and the log has no `CREATE_DUMB failed`.
- **Left to check:** the same under heavy load.

## Apps on the tablet are blurry while a monitor is connected

- **State:** fix installed on 2027-01-01 11:32 (`patches/0159`). The user confirms: "that's all working fine".
- **Seen (2027-01-01 10:54):** dock with a 3440x1440 monitor at scale 1. The built-in screen looked like a lower resolution. Its mode was right: 2944x1840, scale 2.25.
- **Cause:** `preferred_scale()` gave all windows, bars and menus the scale of the first screen. With the monitor as the main screen, apps on the tablet drew at scale 1 and the compositor stretched them to 2.25.
- **Fix:** each window gets the scale of the screen that shows the most of it, also when it moves to another one. Bars and the lock screen get the scale of their own screen.
- **Limit:** a window across two screens is sharp on one of them only.

## The special keys and the mute lights of the keyboard cover do nothing

- **State:** driver installed and in use on 2027-01-01, desktop part in use since the login after that. The user confirms: "all looks to be working". Patches `to-apply/0015` (kernel patch 0445) and `0016`. Undo: [tablet-state.md](../tablet-state.md).
- **Cause:** the driver had no lights for the two mute keys, the compositor did not know most keys, and four keys of this cover send the code of another key.
- **Keys, from left to right, with the code of Linux:**

| Key | Code | What it does |
|---|---|---|
| Mute, volume down, volume up | 113, 114, 115 | As before. The light of the mute key follows the speaker |
| Microphone | 248 | Mutes the microphone, with its light and a note on the screen |
| Brightness down, up | 224, 225 | As before |
| Touchpad | 530 | Nothing, on purpose: after a press by accident a person does not find the way back |
| Snipping tool | 99 | As ⇧⌘4 |
| Full screen | 372 | As Maximize (⌃⌘↑) |
| Side by side | 634 | As ⌃⌘↓: the nearer half, left from the middle or from maximized. If only one half is free, that one. From a half to the other half |
| External display | 148 | Parked. The compositor already gets it as `XF86Display` |
| Lock | 152 | Locks the screen |
| APP 1, APP 2 | 149, 202 | The default browser and the terminal. Settings › Keyboard › App Keys changes it. A running app comes to the front |

- **For other keyboards:** keys with the right code work everywhere (`special_key()` in `comp/src/shortcuts.rs`). A cover with wrong codes needs one line in its udev rule: `BUNTOS_KEYBOARD_KEYS="634:side-by-side 149:app-1"`. The names are in `KeyMap` in `comp/src/keyboard_kind.rs`. The lights work on each keyboard whose driver names them `<device>::mute` and `<device>::micmute` (`shell/src/key_leds.rs`).
- **Lights:** the keyboard takes them as parameters 0x28 (mute) and 0x29 (microphone), next to 0x27 (Caps Lock). `logind` writes them for the session, without root.
- **Tested:** 485 tests of `bunt-comp`, 204 of `bunt-shell`, 119 of `bunt-settings`, 22 of `bunt-sound`. `frames_read_from_the_scene_…` failed once and then passed twice, as `build.md` says. The real shell and Settings in a screenless `sway` with a stand-in for the sound: the note of the microphone key, both real lights on and off, also when another program mutes, both app keys, a removed app (`~/buntos-build/folio-keys/rig/run.sh`).
- **Trap:** the Back key of the cover is Escape in T3 Code and stops the agent. Record keys with a logger in `systemd-run --user`.
- **Left to check:** both lights after a sleep and after the cover was off and on again; the side-by-side key with two windows and on the monitor.

## Night Light: warmer colours in the evening

- **State:** installed on 2027-01-01 19:39, together with Stay Awake (`to-apply/0018`). In use since the login at 19:40. The user confirms the colour, the switch and the slider: "working properly now". Patch `to-apply/0017`. Undo: [tablet-state.md](../tablet-state.md).
- **Where:** Settings › Displays (switch, schedule, colour) and a control in the Control Center. It applies to all displays.
- **Switch and schedule (since `to-apply/0020`):** the switch says if Night Light is in use. The schedule says when the screens are warm: Manual (as long as the switch is on), sunset to sunrise, or two times. Outside of the hours the switch changes nothing on the screens, and the slider only shows a preview. Settings then says "Starts at 8:52 PM", the Control Center "Scheduled". The sun changes the colour in 30 min, set times in 1 min, the switch in 0.5 s.
- **The first version was wrong for the user:** the switch made the screens warm at once, also outside of the hours, until the schedule changed the next time ("On until 8:52 PM").
- **Place of the sun:** the place of the time zone in `zone.tab`. It asks for no location. A zone without a place (UTC) gets 18:00 to 06:00.
- **Why not `wlsunset` or `gammastep`:** they need the colour table of the display driver. Ours has none: both CRTCs offer only `VRR_ENABLED`, no `GAMMA_LUT` and no `CTM`. So `bunt-comp` multiplies the finished picture by the colour, and colours the pointer itself.
- **Borrowed:** the formulas for the sun and for the colour, from `wlsunset` 0.3.0 (MIT). Two faults in them are repaired: the hour angle of the sun, and a division of whole numbers between 2500 and 4000 K.
- **Not coloured:** screenshots, recordings, shared screens and the login screen.
- **Cost:** while it is on, a full-screen video goes through the GPU and not straight to the screen. Not measured.
- **Tested:** 504 tests of `bunt-comp`, 204 of `bunt-shell`, 120 of `bunt-settings`. One of them compares each pixel of 400 random scene changes. The real shell and Settings in a screenless `sway` with a stand-in for the compositor: both switches, and the rows of each schedule (`~/buntos-build/night-light/rig/run.sh shell` or `settings`).
- **Trap, a test session takes the accessibility bus away:** GTK programs in a second session bus start their own one at `$XDG_RUNTIME_DIR/at-spi/bus`, over the socket of the real session. New programs then have no accessibility. A new login does not repair it (seen on 2027-01-01), a restart of the tablet should. Give a test rig its own `XDG_RUNTIME_DIR`, as `run.sh` there does.
- **A stored layout of the Control Center does not get the new control:** add it with Edit Controls.
- **Seen once (2027-01-01 19:45):** the user turned it off in Settings and the screens stayed warm. The log of `bunt-comp` had no `night light: off`, so the "off" never arrived. Not repeated since: seven presses in the test window and the user's own test were right. If it comes back, compare `journalctl --user -b | grep "night light"` with the presses.
- **The slider looked as if it set the screens at all times:** while Night Light was off, its preview stayed for 3 s. Since `to-apply/0019` the preview ends when the slider is let go (a tap shows 1 s), and a line under "Color" says that it is a preview. Installed on 2027-01-01, runs from the next login. Tested with a real drag, a hold of 4 s and a tap in the test window.
- **Left to check on the tablet:** the pointer, the change at sunset, video in full screen, and the power.

## Apps that use the microphone or a camera show no sign

- **State:** installed on 2027-01-02 13:15, in use since the restart at 13:32. The user saw the green sign with the front camera. Patch `to-apply/0021`, source `~/buntos-build/capture-signs/src`, branch `capture-signs`, 3d808b76 (on top of the installed `night-light-hours`). Install folder: `~/buntos-build/capture-signs/ready/`.
- **What it does:** an orange sign in the menu bar while an app records. Its menu names the app. The green sign of the camera was only for the face recognition, now it also shows for apps. Both stay for 2 s after the use, and nobody can hide them.
- **Microphone:** from the `pw-dump --monitor` that the shell runs already (`sound/src/capture.rs`). A running stream with a link from a source counts. What a speaker plays, a shared screen and the inside of a filter do not.
- **Camera:** inotify on `/dev/video*` (`shell/src/camera_devices.rs`). An open device is not a picture, so the power state of the device must say that it runs: the driver of the built-in cameras wakes it only while pictures flow. The video decoder is no camera: udev gives it no `capture`.
- **Limits:** a program that reads a sound card past PipeWire has no sign. With two screens the signs are only on the main one.
- **Tested:** 211 tests of `bunt-shell`, 27 of `bunt-sound`, 11 of `bunt-location`, 9 of `bunt-i18n`, 15 times each. The real shell in a screenless `sway` with its own PipeWire and a made-up microphone (`scripts/capture-signs/run.sh`): 8 cases, among them a use of 0.4 s and a stop of PipeWire.
- **Left to check:** a Flatpak app, and a camera on a cable. The user saw the microphone sign with `pw-record`.
- **See a camera:** `scripts/camera-view.sh front` or `rear`. The window of `cam --sdl` also works, but it is small and has no title bar.
- **Normal apps:** [below](#normal-apps-do-not-see-the-cameras).
- **Trap, a copy of the desktop on the real screen (2027-01-02 10:49):** a search for the newest `bunt_shell-*` in `cargo-build` finds the finished program after a release build, not the tests. It started on the real screen: three menu bars and Docks. It also removed the socket of the accessibility bus (`$XDG_RUNTIME_DIR/at-spi/bus`), so programs that start later have no accessibility until a restart of the tablet. Run tests only with `cargo-gentle.sh test`, which has no screen.

## Normal apps do not see the cameras

- **State:** installed on 2027-01-02 15:31, in use from the next login. Package `~/buntos-build/camera-apps/debs-out/buntos-libcamera0.8_0.8.0-4+buntos1_arm64.deb` ([camera/](../../camera/README.md)), menu bar `370a774ba9a6` (patch `to-apply/0022`, ab9c4107).
- **Cause:** PipeWire offered only the raw device. Its part for libcamera (`libspa-0.2-libcamera`) was not installed and needs libcamera 0.8; ours was 0.7.
- **Fix:** libcamera 0.8 with our patches, next to 0.7. The face recognition is not touched. A WirePlumber rule hides the raw device and the video decoder.
- **Tested on the hidden screen with the real cameras:** PipeWire offers the front and the back camera, 30 pictures/s each. GNOME Camera 51 asks for permission and shows the front camera. Firefox (`media.webrtc.camera.allow-pipewire`) and Helium 0.23.4 (`chrome://flags/#enable-webrtc-pipewire-camera`) give a page 1280 × 720 and name both cameras. Without the flag Helium finds no camera.
- **Next to the face recognition:** its library gets the camera while PipeWire is idle, and the camera is off then. While an app shows a picture it gets "busy".
- **The menu bar** polled every second once PipeWire held the cameras open. Fixed in 0022.
- **Checked after the install, only installed files, `camera/rig/installed.sh`:** GNOME Camera takes photos with both cameras and a video (1920 × 1080, 29 pictures/s, 11 to 19% of a core for the live picture), the gallery plays it. Firefox and Helium: OK, both cameras.
- **GNOME Camera crashed at the second photo.** The player of its shutter sound calls `eglTerminate` on the graphics connection of the window when it ends. GTK then gets `EGL_BAD_DISPLAY` and crashes. Fix: no shutter sound, `90_buntos-camera.gschema.override`. Turned on again in its settings, the crash comes back. Wrong tracks: `GDK_DISABLE=dmabuf` breaks the live picture, `GSK_RENDERER=cairo` works but needs 140% of a core.
- **Mesa says `drmPrimeHandleToFD() failed` there.** Harmless: GTK takes a slower way. `camera/mesa-share-texture.patch` makes it go away (tested, not installed).
- **Helium, a page that asks within 0.1 s after the start of the browser** can get "NotFoundError" (1 of 16 requests). The next request works.
- **Trap:** remove `90_buntos-camera.gschema.override` together with GNOME Camera, else `install.sh programs` stops at its strict check.
- **Trap, the rig has no microphone:** GNOME Camera then stops a video with an empty file, and a dummy source hangs it. Turn `enable-audio-recording` off in the rig. The real microphone gives sound through `pipewiresrc` and `voaacenc`.
- **Left to check:** the cameras after the next login, a video with sound, a real call, power with PipeWire idle, face unlock, the look of the rear picture.
