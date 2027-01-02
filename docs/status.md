# State on 2026-12-28

Start here after a break. Details are in the linked files.

## What runs on the tablet

- **Kernel** `7.2.12-tb375fc-24` since 2026-12-31, **desktop packages** `0.1.0+r1151` (upstream 1.0.5 with our patches) since 2026-12-29. All changes with their undo: [tablet-state.md](tablet-state.md).
- **Source:** branch `up105b` in `source/` is the installed desktop, branch `tablet` is the one that `patches/` exports. `source/` is not pushed. A copy of all its branches is in
  [`source-backup/`](../source-backup/README.md).

| Part | State |
|---|---|
| Deep sleep on battery | Works. The longest one: 13:09:54 in one piece, 12 to 13 mA. A night after GPS runs took about 6 mA (2026-12-29). On `-22`: 11 mA in a normal night, 10 mA after NPU use (2026-12-30). Radios go off in it: no messages ([power.md](issues/power.md)) |
| Sleep at the dock | Works, a light sleep. The monitor comes back at its resolution, also when the dock is plugged in with a closed cover (kernel `-24`) |
| Cover, power key, music with a dark screen | Work |
| Battery level on the screen for 5 s when a charger is plugged in during a sleep | Works, since 2026-12-27 ([power.md](issues/power.md#battery-level-on-the-screen-when-a-charger-is-plugged-in)) |
| Wi-Fi, Bluetooth, speakers, microphone, touch, rotation | Work. Wi-Fi no longer stops (`-18`) |
| Fingerprints, also for several users, and face unlock with the front camera | Work |
| A finger first for `sudo`, `su` and administrator windows, the password as the fallback | Work since 2027-01-01: terminal, agent, `pkexec`, login, lock screen, first login of a new account ([fingerprint.md](issues/fingerprint.md#a-finger-first-the-password-as-the-fallback)) |
| Video decode in Firefox, Chromium and Helium | Works in hardware, since kernel `-22` also AV1 as in YouTube Shorts ([kernel.md](issues/kernel.md#av1-pictures-are-cut-into-shifted-bands-at-some-widths)) |
| Settings › Location, and the menu of the location icon with each app and Firefox tab | Work, since 2026-12-29, confirmed by the user. Helium and Chromium get no location ([location-service.md](research/location-service.md#browsers)) |
| Automatic brightness, variable refresh rate (30 to 120 Hz) | On |
| Slower memory while little happens (`mtk_dvfsrc.scale`), about 57 mA less with the screen on | **On since 2026-12-26 06:17, as a test over a holiday.** 36 of 36 deep sleeps with it are good. Left: a day of use with a video, the camera and a monitor. It starts after the first deep sleep of each start (2026-12-28). After a restart by itself it stays off: `systemctl status tb375fc-memory-scale` says so. Read `buntos.lk_bootreason` in `/proc/cmdline` before the next restart ([screen-on-power.md](issues/screen-on-power.md)) |
| Slower memory during a video too, up to 2560x1600: 54 to 118 mA less | Installed on 2026-12-28 as two modules ([screen-on-power.md](issues/screen-on-power.md#a-video-holds-the-memory-at-its-top-level)). 4K as before |
| On-screen keyboard in T3 Code, Helium and Chromium | Works, since 2026-12-26 ([desktop.md](issues/desktop.md)) |
| Brightness keys, and the Back key as Escape (switch in Settings › Keyboard, off at first) | Work, since 2026-12-26 ([desktop.md](issues/desktop.md)) |
| Gestures, workspaces, overview of all windows, agent terminal | Work, installed on 2026-12-27. A quick swipe on the trackpad fails now and then if one finger lands late ([desktop.md](issues/desktop.md#overview-of-all-windows)) |
| Control Center follows the finger, menus of Helium and T3 Code in the menu bar, touch mode with a folded cover, Restart asks apps first, and eight smaller repairs | Installed on 2026-12-28 from 12 pull requests, the user is content ([tablet-state.md](tablet-state.md)) |
| Trackpad scroll speed with a slider, coloured window buttons in Helium, T3 Code and Foot | Installed on 2026-12-27, the user is content ([desktop.md](issues/desktop.md#some-apps-have-grey-window-buttons)) |
| Pen | Works. The pressure is random, so the line width jumps in apps that use it ([desktop.md](issues/desktop.md)) |
| Rear camera | Gives frames, very noisy. A version with 6 times less noise is installed for apps since 2027-01-02, the user has not seen it yet ([kernel.md](issues/kernel.md#rear-camera-has-no-driver)). No autofocus and no colour tuning |

## Ready, but off or not installed

Each one needs the user's yes.

1. **Wi-Fi chip sleeps between packets** (`mt7921soc.runtime_pm`): 70 mA at most. Never ran on the tablet, a fault can stop it. [Test plan](research/tb375fc-wifi-runtime-pm.md)
2. **Compressed pictures** (`mediatek_drm.afbc`): gain not known, never ran on the tablet. [frames.md](issues/frames.md)
3. **AV1 in YouTube Shorts:** the kernel fix (0440) and a VA-API driver without the software way are installed (2026-12-29), the frames are exact. The user confirms, and `source/` no longer has the software way. [kernel.md](issues/kernel.md#av1-pictures-are-cut-into-shifted-bands-at-some-widths)

## Open

- **Upstream:** the work is cut into slices, nothing is sent yet: [upstream.md](upstream.md).
- **Pull requests:** only 17 is open. The tablet builds them together in `~/buntos-build/pr-batches/src`. 19 and the login screen of 21 are installed with r1149 (2026-12-29). 12 is not needed on this tablet: the installed `input-boost` runs as root and watched a new virtual keyboard 5 of 5 times. 15 (video driver): the fault is real at 480, 720 and 1440 lines. The fix is installed, 10 of 10 runs with the real decoder give the pictures of a software decoder, and a video in the browser looks right to the user. Merged. 13 (fingerprint) is closed: no gain that a user can notice. 7, 16 and 18 (speed) are measured, installed and merged ([desktop.md](issues/desktop.md#the-compositor-waits-for-the-gpu-in-each-frame)). 17 was left out of kernel `-22`, because it has never run on a tablet; it waits for the next kernel build. 5 and 6 are closed (2026-12-30): a mature project should replace the on-screen keyboard. That is parked, Stevia is the first candidate ([research](research/on-screen-keyboard.md)).
- **Black screen after off and on, and blurry apps next to a monitor:** both causes found on 2027-01-01, the fixes are installed since 11:32 (`patches/0158`, `0159`), and the user confirms them. Left: a test of the black screen under heavy load ([desktop.md](issues/desktop.md#the-screen-stays-black-after-it-goes-off-and-on)).
- **Next build on the Mac:** pull request 17, and the patches in `patches/to-apply/` (the Foot icon, already installed by hand; the start values of a new account; windows at the screen edges; the keys and lights of the keyboard cover, with kernel patch 0445). Two checks are left after `-22`: [next-mac-build.md](next-mac-build.md).
- **Release start-up image.** The `dev` image gives a root shell over USB without a password. See "Security" in [untested.md](issues/untested.md).
- **10-bit video:** HEVC, VP9 and AV1 decode in hardware in `mpv`, Helium and Firefox (2026-12-30). Installed as packages with `-23`, 20 of 20 test streams are exact. An update no longer brings old files back ([kernel.md](issues/kernel.md#10-bit-video-hevc-vp9-and-av1-work)).
- **Pen pressure:** decoded in kernel `-22` (kernel patch 0421), "seems fine" to the user (2026-12-29). Left: a test without the fallback in `local-overrides.quirks` ([desktop.md](issues/desktop.md#fast-pen-lines-have-gaps)).
- **Memory scaling:** the test goes on. Left: a day of use with a video, the camera and a monitor (table above). On 2026-12-28 at 07:15 the tablet hung with a black screen at a wake-up, with the scaling on; the user held the power key. Most likely cause: a faulty test program of ours had filled the memory. Not proven, so if the tablet hangs again without a heavy load, look at the scaling first. On again since 07:36 the same day.
- **Video, power:** YouTube at 1080p in fullscreen (light 37 %): 800 mA at 24 fps, 1029 mA at 60 fps with the new decoder modules.
- **4K AV1 at 60 fps drops 1.6 to 1.8 % of its frames** with the power settings of the new decoder modules. A rule keeps 4K at the old settings until the cause is known ([kernel.md](issues/kernel.md#4k-av1-at-60-fps-drops-frames-when-the-decoder-saves-power)).
- **Only the first sleep after a start was deep, later ones took 110 mA:** solved on 2026-12-28 by a later start of memory scaling, two sleeps good. Left: one long sleep, and the fix in the kernel ([power.md](issues/power.md#only-the-first-sleep-after-a-start-is-deep)).
- **A sleep with a video open takes about 60 mA, not 12:** cause found on 2026-12-28, a fix is installed and not tested yet (`patches/0123`). Without it the display hardware stays on for the whole sleep. Until the test is good, close pages with a video before the power key ([power.md](issues/power.md#a-sleep-with-a-video-open-keeps-the-display-hardware-on)).
- **GPS:** all clear since 2026-12-29: 42 satellites outdoors, a fix after 201 s (450 s in a second run). **Location is off by default, because a GPS lock is extremely slow;** GPS is the only source for now. Also good: clean power-off, deep sleep after it. The driver is in kernel `-22`, and the question, the switch and the icon are installed ([design](research/location-service.md)). Left: Firefox outdoors through the question, and a check with a Bluetooth device ([gps.md](issues/gps.md)).
- **Helium, selected text and Google Maps:** both fixed on 2026-12-29, the user confirms. The fix for Maps is in the graphics driver; since 18:02 in `buntos-mesa` for all apps ([desktop.md](issues/desktop.md#google-maps-flickers-in-helium-while-the-map-is-dragged)). Left: the Dock keeps an old start command until the next login.
- **Windows go to the screen edge that they are dragged to** (half, maximized, minimized, with a blue pane): installed on 2027-01-01, runs from the next login. Left: the test by hand. [desktop.md](issues/desktop.md#dragging-a-window-to-a-screen-edge-does-nothing)
- **Special keys and mute lights of the keyboard cover:** work since 2027-01-01, confirmed by the user. Left: the lights after a sleep and after the cover was off. The external display key is parked ([desktop.md](issues/desktop.md#the-special-keys-and-the-mute-lights-of-the-keyboard-cover-do-nothing)).
- **Night Light** (by hand, at set times, or from sunset to sunrise, on all displays): in use since 2027-01-01 (`patches/to-apply/0017`, `0019`, `0020`). The corrected switch runs from the next login. Left: a test of it by the user, the change at sunset, full-screen video and the power ([desktop.md](issues/desktop.md#night-light-warmer-colours-in-the-evening)).
- **Cameras in normal apps (GNOME Camera, browsers):** installed on 2027-01-02, counts from the next login. Left: a look at the picture, a call, face unlock ([desktop.md](issues/desktop.md#normal-apps-do-not-see-the-cameras)).
- **Signs for the microphone and the camera in the menu bar:** in use since 2027-01-02 (`patches/to-apply/0021`), the user saw both signs ([desktop.md](issues/desktop.md#apps-that-use-the-microphone-or-a-camera-show-no-sign)).
- **Stay Awake turns off when the power is unplugged**, on by default: installed on 2027-01-01 together with Night Light (`patches/to-apply/0018`). Left: a real unplug ([power.md](issues/power.md#stay-awake-stays-on-after-the-charger-is-unplugged)).
- **A new account gets the same finished desktop:** installed on 2027-01-01, in use since 12:54. For everybody, the workspace dots hide while only the first one is in use: in use since 13:43 (`patches/to-apply/0013`), confirmed by the user. The list with a decision for each point: [new-account.md](issues/new-account.md). Left: a look at the real screen, best with a new account.
- **Standby over 1 to 2 days:** the gauge corrects itself in jumps, so one night gives no exact value.
- **By hand:** a login with the finger that shows no keyring window; steps 4 to 6 of the dock test; the compositor fix for a monitor that comes on by itself at a closed cover (installed 2026-12-26 22:27), with a dock; a look at the new size of the agent terminal (762 × 545); headset; Bluetooth keyboard; a picture of the rear camera.
- **NPU (AI processor) for models:** all clear since 2026-12-30. Models run with a driver that is loaded only for tests: right results, less than half of the extra current of the CPU, and sleeps after it take 10 mA. Not used: the stock model `tcut` (wrong results at times, cause not proven). Left: a service and a real use, step 7 ([npu.md](issues/npu.md)).
- **Small checks, no hurry:**
  - Start: one with Wi-Fi off, one cold with the dock connected ([kernel.md](issues/kernel.md)).
  - Desktop: half-screen windows on the 4K monitor, the gap of 65 ms at the start of a drag, the count of `lagging behind` after a day, scale 2.0 against 2.25, the memory of Files after its last window closes ([desktop.md](issues/desktop.md)).
  - Ready, not installed, gain not measured: `speed/btrfs-tune.sh`, `speed/vmtouch-pin.sh` ([desktop.md](issues/desktop.md)). `scx_lavd` has no Debian package.
  - Kernel patch 0286 is not proven by itself ([power.md](issues/power.md)). Five failed fingerprint touches in a row, seen once ([fingerprint.md](issues/fingerprint.md)).
- **Dock keys do not wake the tablet**, and the cause of the hang at a restart is not known. A watchdog ends that hang after about 1 minute.

## What we learned (2026-12-23 to 2026-12-26)

**About the chip**

- **Nothing that the stock firmware does by itself is done by Linux for free.** The memory clock, the Wi-Fi chip, the AI processor and the display domains stayed fully on until a driver let them go.
- **Deep sleep needs each holder gone.** The last one was the AI processor: started one time, it lets INFRA go. Without that, INFRA off resets the tablet.
- **The memory changes its register bank with each level change.** From a wrong bank, most probably, a deep sleep can cut the power. Patch 0410 repairs the bank first.
- **A deep sleep changes 8 voltage commands for 0.5 s after the wake-up.** That is normal.
- **Do not start the video decoder in the dark.** Its power-on can stop the SSPM, and the tablet resets.

**About the work**

- **One good run says little about a rare fault.** The restart came once in 45 starts. Make the bad state happen often, then test: with memory floor 4 the repair ran before 8 of 10 sleeps, with floor 6 before none.
- **Test the mechanism awake first.** `scale_test` found two faults in patch 0410 without one sleep.
- **Read the state before a rule stops on it.** A check that read directly after the wake-up raised a false alarm, because the older one had read some seconds later.
- **Simulate the tablet for each script that can restart it.** `sleep/deep/test-scale.sh` runs 23 cases in 35 s.
- **The gauge does not see a small current** and corrects itself in jumps of up to 40 mAh. Use hours, not minutes.
- **Change one thing at a time, and write the undo** before the change.
