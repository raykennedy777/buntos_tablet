# Tablet jobs (needs real hardware)

Ordered checklist of hardware tests, measurements, builds, and verifications to
run once back with the tablet (and Mac build VM). Update `docs/tablet-state.md`
and the matching `docs/issues/*.md` file after each change.

**What is left, in order:** [status.md](status.md). The sections below are the record of the work; an open box there can be older than that page.

---

## Speed and power work of 2026-12-25: install and test

Steps 1 and 2 are installed since 2026-12-25 16:40. `source/` branch `tablet`. Each later step needs the user's yes.

**Step 1: no restart, closes nothing** (about 00:02:00)
- [x] Pin file against packages of upstream: `docs/issues/system.md`, "An upstream release will replace our desktop and kernel".
- [x] Automatic brightness: installed, works. The user likes the smoother fade. `docs/issues/desktop.md`, "Automatic brightness". The user tests it by hand for 2 minutes.
- [x] 60 Hz in the power mode "saver": `scripts/saver-rate/install.sh install` as the user.
- [x] Installed, the user says that it is right: Start-up sound as soft as before the speakers were raised: `scripts/tablet-root.sh <scripts/login-chime.sh` on the Mac. It counts from the next start: listen then.
  Add it to `docs/tablet-state.md`. `docs/issues/desktop.md`, "The start-up sound is too loud".

**Step 2: one restart, the user is there to log in** (about 00:05:00)
- [x] Kernel `-17` (`-16` and the Wi-Fi patches 0390 to 0392) and the four desktop packages, files already on the tablet in `~/buntos-build/k17/`. As root:
  `scripts/install-17.sh install ~ray/buntos-build/k17`. It also puts the fingerprint modules and the line in `greeter-session` in place.
  Back: previous kernel in the recovery menu; desktop: `install-17.sh undo-desktop ~ray/buntos-build/debs`.
- [x] `~ray/buntos-build/k17/speed/start/install.sh install`, then `install readahead rcu`, with the desktop open.
- [x] After it: login, touch, sound, Wi-Fi, a YouTube video, sleep and wake-up are good (2026-12-25 16:50). Dock not tested. `journalctl -b -o short-monotonic | grep -E "bunt-greeter: ready|sysinit.target"`
  (before: 7.34 s and 4.7 s; first start with it: 4.98 s and 2.5 s).

**Step 3: new switches, one at a time** (all off after step 2, so the screen and the memory work as before)
- [ ] **Off for daily use: the tablet restarted at a deep sleep with it on (17:37). Since then 35 of 35 deep sleeps good with patch 0410 (22:05), one directly after the dock went out, 11 after a repair. The night is good too (2026-12-26, 7:59:51 in one piece, after a repair). Left: a day of use, then `scripts/memory-scale/install.sh install` if the user wants it. `scripts/memory-scale/` stays uninstalled until the cause is known.** Memory: measured on 2026-12-25, 57 mA less with `scale_dram=6` (`docs/issues/screen-on-power.md`). Left: a day of use with it on (video, camera, dock, sleep), then for good.
  The driver loads in the start-up image, so `/etc/modprobe.d` may not count: check. Done: first `P=/sys/module/mtk_dvfsrc/parameters; echo 1 >$P/scale; cat $P/level; echo 0 >$P/scale; dmesg | tail` with the user there, then
  `screen-power-test.sh memory` (00:12:00, also with the user away). If good: `options mtk_dvfsrc scale=2 scale_dram=<lowest good level>`.
- [x] Variable refresh rate: `docs/issues/frames.md`, "Test after the installation". **Good in one login (2026-12-25 16:56), about 170 to 185 mA less.** A sleep and music are good, on for good since 17:07. Left: the pen. A new login, and a person who looks and touches.
- [ ] Only if that fails: `idle_hz` (`docs/issues/screen-on-power.md`), `screen-power-test.sh still`.
- [ ] Wi-Fi low-power state (0390 to 0392): `docs/research/tb375fc-wifi-runtime-pm.md`, step 2 onwards, over USB. It can stop the tablet, so save all work first.
- [x] (2026-12-25, `-18`) Next kernel: take 0395 and 0396 from `source/` branch `job/wifi-stall-2` (cure for `TX stalled`). After the restart, as root: `scripts/wifi-pages.sh voice 600` (00:00:10).
  Good: group 0 stays near 0 and `Wi-Fi answers`. `docs/issues/kernel.md`, "Wi-Fi stops sending".
- [ ] Later and alone: compressed pictures (0381).

**Step 4: a second restart, the user is there**
- [ ] `speed/start/install.sh install manager`. Login once with the password, once with a finger. Watch for a question of the keyring.
- [ ] Then `install display` alone.

## Fingerprints in Settings, "Add User", login by finger for all users (installed 2026-12-25 19:54, hand test good 20:30)

`docs/issues/fingerprint.md`, "No way to add a finger without a command line". The packages are upstream `1.0.5` with all our
patches (`up105b`), so they also bring what section 0 lists. Files: on the Mac in `~/Documents/buntos-fingerprint-gui/` (`give/` with `debs/`, `host/` and `SHA256SUMS`; pictures in `screens/`), also in the build VM in `~/buntos-build/jobs/fpgui/give/`. Source: branch `job/fingerprint-gui` in `source/`, 7 commits on `up105b`. Tests: 804 workspace, 403 compositor and 92 package tests pass (without `a_client_that_reads_late…`, `docs/build.md`); install and undo were tested in a QEMU guest with the packages of the tablet.

- [x] Ask the user. Take the lock. On the Mac: `scp -r ~/Documents/buntos-fingerprint-gui/give ray@xiaoxin-pad:buntos-build/fpgui`.
- [x] Install, on the Mac in this repository (about 00:01:00, no restart). The script comes from the Mac and compares the files with the checksum, so
  no program of the user can change what runs as root:

  ```sh
  { echo "set -- install ~ray/buntos-build/fpgui d9878311d189c2d37dfb48a6ec4bdbd758cacb66441538e5cc2c90e18fd81265"
    cat scripts/install-fingerprint-gui.sh; } | scripts/tablet-root.sh
  ```

  Then log out and log in: open apps close. Back, also with a new login:

  ```sh
  { echo "set -- undo ~ray/buntos-build/k17/debs-16 9e9ac4f6f9941f42a6ad7f2ab03ea04fad3ab3816343630bc92def375137da1c"
    cat scripts/install-fingerprint-gui.sh; } | scripts/tablet-root.sh
  ```

  The undo keeps the fingers of accounts that had one before the install. The reader forgets those of the others.
  Files of the packages that were changed by hand (login and lock screen of `scripts/install-19.sh`): the packages hold the same changes, and the
  undo puts the files of before back. The compositor that was changed by hand and `charge-sleep` stay in both directions.
- [x] (2026-12-25 20:27) **Hand test, own finger** (about 00:03:00): Settings › Users & Groups › Fingerprint › Add. Type a wrong password one time, then the right one.
  Touch the power button about 20 times without a push. Lock the screen and open it with the new finger.
- [ ] (The switch is on again since 20:30. Left: one login with the finger after that.) The switch "Open saved passwords at login" is now off: turn it on (password, two touches). Log out, log in with the finger: no keyring window comes.
- [x] (2026-12-25 20:29) **Hand test, second user** (about 00:05:00): Add User, standard. Add another finger for them, or choose "Set Up Later". Log out.
  Touch with that finger: "The first time, log in with your password". Log in with the password, log out, touch again: the name of the
  second user shows, then their desktop. Log out, touch with the own finger: the own desktop.
- [x] (2026-12-25 20:29) In the session of the second user: lock the screen, touch with the finger of the first user. It must say "not recognized".
- [x] (2026-12-25) Remove the test account: `sudo userdel -r <name>`. `sudo journalctl -u tb375fc-fp | tail -1` says `finger removed for <name>`.
- [x] Add what is installed to `docs/tablet-state.md`.

**First setup in the VM** (no tablet needed): done on 2026-12-25. Again: a QEMU guest from the image of the build VM with these packages and the
simulated reader (`fingerprint/keyring/mock_tee.py`, `python3 fingerprint/test-fpd.py`). Set up the account, and the card comes at the first login.

## 0. Upstream `v1.0.5` (installed 2026-12-25 19:54 as `r1100`, with the fingerprint pages)

- [x] (2026-12-25) All 73 patches rebased on `9fc7615` without a conflict: local branch `up105` in `source/`. Builds, and
  92 package, 788 other and 400 compositor tests pass. Packages: build VM, `~/buntos-build/desktop/debs-u105`.
- [x] (2026-12-25 16:44) The same with all 78 patches of `tablet`: branch `up105b`. 92 package, 788 other and 402 compositor tests pass. Packages in `~/buntos-build/desktop/debs-u105b`.
  The work on the fingerprint pages starts from this branch.
- [ ] Ask the user. It brings a Software Update page with a daily check, a way back to an earlier state, and a desktop that
  survives a restart of the session bus.
- [x] First the pin file (installed 2026-12-25): `docs/issues/system.md`, "An upstream release will replace our desktop and kernel".

## 1. Sync upstream (`v1.0.4`) & apply local patches (Mac VM + Tablet)

- [x] (2026-12-23) Pull `buntos_tablet`, then rebase `source/` branch `tablet` onto upstream
  `origin/main` (`aa0831c`+):
  - Keep upstream PR #65's `0277-usb-mtu3-power-port-0-on-again-after-a-sleep-without-a-gadget.patch`.
  - Renumber local kernel patches (`0001` cgroup fix, `0003` HW voter, `0008`
    power-domain switch) to `0278`, `0279`, `0280` in `kernel/tb375fc/patches/series`.
- [x] (2026-12-23) Apply the waiting patches, re-export `patches/`, and refresh `~/compsrc` in the Lima VM.
- [ ] Build & install **incremental kernel** (`docs/build.md` §5) with Step 6
  sleep patches + Job 3 kernel config (`uclamp`, `sched_ext`, `zram`,
  `CONNMARK`) and Job 15 (dock). Built as `-4` on 2026-12-23, with the restart fix. The package is in
  `~/buntos-build/debs/` on the tablet. `-5` installed and started on 2026-12-23 at 21:39: all modules load, no failed
  service, fingerprint, sound and Wi-Fi work.
  - Before rebooting, install the `fingerprint` and `spmlog` modules for that kernel. They are in `~/buntos-build/modules-5/`.
    Do not use the ones in `out-3/` (`docs/issues/power.md`).
- [x] **Kernels `-3` and `-4` do not start** (`docs/issues/kernel.md`). `-5` runs instead (2026-12-23): package in `~/buntos-build/debs/`, modules in
  `~/buntos-build/modules-5/`. It passes the start test in QEMU.
- [x] Build & install **`buntos-desktop_*.deb`** (`tools/image/stage.sh` +
  `tools/package/build.sh` in Lima VM) so updated `v1.0.4` gschemas/icons/i18n
  land together with your patched `bunt-comp`, `bunt-shell`, `bunt-greeter`,
  and `bunt-lock`. Update `/var/lib/bunt-comp-patch/stock` for `compositor-guard`.
  Built on 2026-12-23 as `0.1.0+r1003.ge66d0cc93670`, in `~/buntos-build/debs/` on the tablet. All tests pass, and the
  simulated install removes nothing. Installed on 2026-12-23 at 22:19 and running since the login at 22:22: login by finger opens the
  keyring, the compositor stays up, no failed service, no crash. The user: "all seems fine".
- [ ] Copy upstream `buntos-power-profile` (`power-profile` + service) and
  `systemd-timesyncd` `10-buntos.conf` drop-in onto the tablet and enable them.

---

## 2. Deep sleep — Step 6 hardware test plan (`docs/issues/power.md`)

Use the shorter order in `docs/issues/power.md`. Before sleep 1, take back the camera vote (`vote.py off`) or restart: it can change the
baseline.

Conditions: USB cable and dock unplugged, no agent working, open work saved.
Stop and restart at the first `off failed` in `dmesg`.

- [x] (2026-12-23) **Step 6.1:** Normal sleep with no switches set; compare against 162 mA
  baseline and verify `[last]` in the newest `state-*` file.
- [x] (2026-12-23) **Step 6.2:** Turn off `adsp-top-dormant` then `adsp-ao` (never reverse
  order). Confirm `ADSP_TOP` clears in `spmlog` and sound still plays.
- [x] (2026-12-23) **Step 6.3:** Awake, `keep_power=0`: release `ovl1-shutdown`, screen off
  20 s, screen on, watch both halves for 2 min; repeat one by one for
  `ovl0-shutdown`, `dis1-shutdown`, `dis0-shutdown`.
- [x] (2026-12-23) **Step 6.4:** Test the same display domains across a real sleep.
- [x] (2026-12-24) **Step 6.5:** `mm-infra` off in a sleep: passes on kernel `-9`, stage 1 and stage 3.
- [ ] **Patch 0285:** runs in kernel `-7` (2026-12-24). Screen off and on good, 0 faults. Open: the dock's monitor, and sound and video with a dark screen.
- [x] (2026-12-24) **Sleep that resets the tablet:** fixed with `bunt-comp` of `r1007` in kernel `-7`. Sleeps of 77 s and 990 s with the screen on at the
  start. 120 mA, was 162 to 165 mA.
- [ ] Install `release-power` and its boot service from `scripts/display-power/` (ask the user). The sleep hook is installed.
- [ ] Prove kernel patch 0286 by itself (`docs/issues/power.md`).
- [x] (2026-12-24) Mac: build kernel `-8` with patches 0287 to 0289. The package and `modules-8/` are on the tablet.
- [x] (2026-12-24) Kernel `-8` skipped: `-9` contains it and has the watchdog. The four `-8` steps pass on `-9`.
- [x] (2026-12-24) Mac: patches 0290 to 0295 applied, kernel `-9` built, both QEMU package tests pass.
- [x] (2026-12-24) Tablet: kernel `-9` installed and its ladder run ("Results on kernel `-9`" in `docs/issues/power.md`). Fail: Bluetooth firmware own, Wi-Fi firmware own at stage 3.
  Not run: `k9-connsys-lp`.
- [x] (2026-12-24 15:57) The user checked after a sleep on `-9` with the switches on: screen halves, touch, fingerprint, keyboard cover, sound. All good. Bluetooth sound and the dock's monitor were optional in that check.
- [x] (2026-12-24) Find why the tablet does not wake when INFRA goes off ("Next steps" in `docs/issues/power.md`).
- [x] (2026-12-24) Bluetooth firmware own: solved with kernel patches 0297 and 0298 in `-10`.
- [x] (2026-12-24 15:59) Kernel `-10` installed, both QEMU package tests pass.
- [x] (2026-12-24 16:02) Kernel `-10` runs; 0296 and 0298 pass in sleeps of 15 s (`docs/issues/power.md`).
- [x] (2026-12-24) Wake-up from a stage 3 sleep: power key and dock yes, keyboard cover no (accepted).
- [x] (2026-12-24 16:18) Bluetooth loaded at stage 3 with `sleep_fw_own`: pass.
- [x] (2026-12-24 16:44) Kernel `-11`, `bunt-comp`, `charge-sleep` and the udev rule for the cover installed. Start is good.
- [x] (2026-12-24 16:50) Sleep and wake-up with the cover work in the normal sleep.
- [x] (2026-12-24 16:52) The cover wakes the tablet from a stage 3 sleep. The memory stayed on: the monitor output kept its power (`docs/issues/power.md`).
- [x] (2026-12-24 16:57) The dock's monitor in and out once with the switches on, then a stage 3 sleep with the cover: the memory went off.
- [x] (2026-12-26: a night of 8 hours) 2-hour stage 3 sleep on battery. Stop `alarm-guard` and clear the alarm before it.
- [x] (2026-12-26) A sleep of 2 hours with the best set, later one night.
- [x] (2026-12-24) Make the passing set permanent (ask the user).
- [x] (2026-12-24) **Step 6.6:** all combined, radios off, stage 3: 1798 s, 2 mA by the gauge (doubt about the exact value: `docs/issues/power.md`, "Long sleeps"). 26 MHz and VCORE counters still 0.
- [x] (2026-12-24) `univpll` hold: patch 0287 makes 0187 a switch, and `keep_univpll=0` passes.
- [ ] **Music with a closed cover** (`docs/issues/power.md`, `patches/0044-*`; ask before the installation of `bunt-comp` and `bunt-lock`):
  1. Play music in Helium, close the cover for 3 min: the music goes on. Repeat with the power key.
  2. Press the power key: the lock screen shows the title. Pause there, wait 15 s: dark, then asleep.
  3. Volume and pause keys, also of a Bluetooth headset, with a dark screen: they work and the screen stays dark.
  4. Pause, then close the cover: asleep after 2 s. Play a video in Firefox and close the cover: asleep, no reset.
- [ ] **Hardware video in Chromium and Helium** (`docs/issues/kernel.md`): installed for both, tests done (2026-12-25). Left for the user, after a restart of the browsers:
     YouTube in Helium, and one video with a preview or a second player on the page. Way back: `docs/tablet-state.md`.
- [ ] **Restart hang:** one normal restart with the module `restartlog` (`docs/research/tb375fc-restart-hang.md`; ask before the module and each restart).

---

## 3. Reboot hang (`docs/issues/kernel.md`, "Long gap at restart")

- [x] Workaround installed (2026-12-23). It works in 3 of 3 restarts.
- [x] (2026-12-23) Build a kernel with the fix (`patches/0027`): `-4`.
- [x] A normal restart from `-5` hangs (2026-12-23 21:41), so the fix in `patches/0027` is not sufficient. Keep `scripts/restart-fix`.
- [ ] Find the cause: the next tests are in `docs/issues/kernel.md`.

---

## 3b. Camera crash (`docs/issues/kernel.md`, "Crash when the camera starts during a video")

- [x] (2026-12-23) Cause measured, and the vote for the camera clock tested by hand: 14 of 14 rounds good.
- [x] (2026-12-24) Mac: build a kernel with patch 0284: `-6`, then `-7`.
- [x] (2026-12-24) Tablet: install kernel `-7`, then run `race.sh` on it: 24 rounds, no crash.

---

## 4. Desktop speed, T3 Code, and Fuzzel checks (`docs/issues/desktop.md`)

- [x] **Install & test Fuzzel Spotlight (`spotlight/`)** (works, 2026-12-23; not timed):
  - `sudo apt-get -s install fuzzel` → `sudo apt-get install fuzzel`
  - `sudo spotlight/install.sh install`
  - Verify `⌘+Space` toggles Fuzzel (Light and Dark theme switching) while the
    Dock button opens the fast `0008` touch app drawer; time both.
- [x] **Run T3 Code + `swiotlb` diagnostics** (Job 8's `t3-diagnose.py`; result and next lead in
  `docs/issues/desktop.md`; the flag tests are open):
  - A/B test `t3-settings.py` normal vs. `taskset -apc 4-7` on `t3code` +
    `bunt-comp` (tests the A510 little-core trap).
  - Dump `chrome://gpu` in both **T3 Code** and **Helium** (and test Helium
    with `--enable-features=AcceleratedVideoDecodeLinuxGL --ignore-gpu-blocklist`
    to check whether `helium-bin` compiled ARM64 VA-API in).
  - Test T3 Code with `--enable-gpu-rasterization --enable-zero-copy --ignore-gpu-blocklist`
    and split `bunt-comp` vs. `t3code` CPU in `t3-frames.py`.
  - Record `/sys/bus/platform/devices/*ovl*/{dma_mask,iommu_group}`, `swiotlb`
    count, and root `btrfs` mount options.
- [ ] **Display scaling & cursor checks:**
  - Visually inspect the `0003` hardware cursor at `2.25×` scale and check
    `journalctl -b | grep 'lagging behind'` after a full day of use.
  - Test `2.0×` integer scaling (+ font scale) vs. `2.25×` fractional scaling.
- [ ] **Profile the ~65 ms drag-start stall** (`trace-cmd` / check DRAM `devfreq`
  under `/sys/class/devfreq/`).

---

## 5. Hardware-verify completed cloud jobs (from `docs/remote-jobs.md`)

- [ ] **Job 1 (`sound.rs`):** Measure `bunt-shell` idle CPU/wake-ups over 30 s
  and confirm volume keys, menu-bar slider, and Bluetooth sink switches update.
- [ ] **Job 2 (Window snapping):** works for the user (2026-12-23). Open: the 4K@60Hz
  dock monitor. On the Lenovo keyboard cover, ⌘ is the globe key.
- [ ] **Jobs 3 & 8 (`uclamp` / `scx_lavd` / `zram` / `CONNMARK`):** results in `docs/issues/kernel.md`, "Kernel options".
  - [x] (2026-12-23) Tailscale with netfilter on, also after a restart. Open: `ssh` to the tablet over Tailscale.
  - [x] (2026-12-23) `zram` with a load of 700 MB in 300 MB. It is on after a restart.
  - [x] (2026-12-23) `uclamp` on an app start: no gain on top of `input-boost`.
  - [ ] `uclamp` on T3 Code; `scx_lavd` (Debian has no package).
- [ ] **Jobs 4, 12, 13 (custom cursors, blur cache, active pen):**
  - Measure custom cursor CPU/GPU cost (`pointer-cost.py`) and blur GPU cost
    (`gpu-users.py`).
  - Test Lenovo Tab Pen Plus hover, pressure, tilt, and 144→120 Hz behavior.
- [x] **Job 5 (`input-boost` clamp):** installed and checked with and without a clock limit (2026-12-23,
  `docs/issues/desktop.md`). Check it again in power-saver mode when `buntos-power-profile.service` is there.
- [x] **Jobs 6 & 16 (`vaapi` H.264/HEVC/AV1):** verified with `vainfo`, `ffmpeg -hwaccel vaapi` and Firefox playback on
  2026-12-23 and installed (`docs/issues/kernel.md`). Do not test video decode with the built-in screen
  off or the cover closed until the upstream SSPM quirk is fixed.
- [ ] **Job 7 (`disp-ovl` IOMMU):** Follow the staged hardware test plan from
  `docs/research/mt6897-disp-ovl-iommu.md` in a separate test kernel.
- [ ] **Jobs 9, 15** (`docs/issues/kernel.md`):
  - [x] (2026-12-23) Wi-Fi boot kick: a bad start had Wi-Fi after 25 s, not 89 s. Open: one start with Wi-Fi off.
  - [x] (2026-12-23) Dock plugged in before a restart: found, 4K monitor works. Open: a cold start with the dock.
- [x] **Job 10 (Files stays loaded):** installed, works after a login, and opens fast for the user (2026-12-23). Open: its
  memory after the last window closes.
- [x] **Job 11 (CPU flags):** every core has the instructions, but Mesa and `bunt-comp` show no clear gain (2026-12-23).
- [ ] **Job 17 (`btrfs` / `vmtouch`):** both tests pass on the tablet (2026-12-23). Open: install them if the user wants
  them, and time app starts before and after.

---

## 6. Fingerprint keyring hardware checks (`docs/issues/fingerprint.md`)

- [x] With disposable data, verify KeyMint fingerprint-bound key persistence
  across reboots and invalidation after enrolling/removing a finger.
- [x] Before Job 14, look at the current PAM setup: `grep gnome_keyring /etc/pam.d/common-*`.
- [x] Once confirmed, install and test Job 14's PAM/greeter keyring unlock flow
  so T3 Code no longer prompts for the keyring password after fingerprint login.
- [ ] Check why 5 rapid non-matches occurred once at the login screen.

---

## 7. Untested hardware & hardening (`docs/issues/untested.md`)

- [x] Test 4 speakers and the built-in microphone (`docs/issues/untested.md`).
- [ ] Test headset audio.
- [x] Test Bluetooth headphones.
- [ ] Test a Bluetooth keyboard and mouse.
- [x] Test front camera and face unlock (with `sudo`; lock screen not tested).
- [ ] Test active pen hardware events (`evtest` + desktop after Job 13).
- [ ] Once kernel/sleep/boot are settled: run `buntos-bootconf init` and switch
  from the `dev` boot image (passwordless USB root shell) to `boot-release.img`.
