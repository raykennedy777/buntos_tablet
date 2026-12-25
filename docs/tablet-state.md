# Changes made to the tablet

BuntOS starts from slot B, with the dev start-up image and kernel
`7.2.12-tb375fc-13`. Kernel `-12` is the previous kernel in the recovery menu. Slot A is Android 16; its data is erased and it has not been
started since the install.

| Change | Undo |
|---|---|
| `/etc/modprobe.d/zz-gpu-full-speed.conf`: `soft_max_mhz=0` removes the 542 MHz GPU limit | Delete the file, restart |
| `/etc/ssh/sshd_config.d/10-keys-only.conf`: key login only | Delete the file, restart `ssh` |
| `/etc/systemd/system/buntos-usb-sshd.service.d/10-port.conf`: USB SSH on port 2222 | Delete the file, `systemctl daemon-reload`, restart the service |
| Temporary install key in root's `authorized_keys` | Remove the line; ends root access through the Legion |
| Mac key in `/home/ray/.ssh/authorized_keys` | Remove the line |
| `systemd-timesyncd` 262-1 (clock sync) | `apt remove` |
| Dropbox in `~/.dropbox-dist`, user service `dropbox.service`, CLI `~/.local/bin/dropbox` | Disable the service, delete the files |
| `wordcraft`, `deckcraft`, `gridcraft`, `mesa-vulkan-drivers`, `fonts-liberation`, `xdg-utils` | `apt remove` |
| Package `buntos-tb375fc-kernel-2`: kernel with the freeze fix | Recovery menu, previous kernel |
| Package `buntos-tb375fc-kernel-4` and its modules in `/var/lib/tb375fc-fp/modules/` and `/var/lib/sleep-log/` (2026-12-23 20:57). It does not start | After the next good kernel: `apt-get remove`, and delete the two folders |
| Package files of kernels `-3`, `-4` and `-5` in `~/buntos-build/debs/`, modules in `~/buntos-build/modules-4/` and `modules-5/` (2026-12-23). Use only `-5` | Delete the files |
| Package `buntos-tb375fc-kernel-5` and its modules in `/var/lib/tb375fc-fp/modules/` and `/var/lib/sleep-log/` (2026-12-23 21:39). It runs since 21:39. The previous kernel in the recovery menu is `-2`. Do not install `-3` or `-4` again (`docs/issues/kernel.md`) | Recovery menu, previous kernel |
| Compressed memory (2026-12-23): package `systemd-zram-generator`, `/etc/systemd/zram-generator.conf`, `/etc/sysctl.d/90-buntos-zram.conf` | `sudo speed/zram-setup.sh undo`, then `apt-get remove systemd-zram-generator` |
| `tailscale` from its own apt source, machine name `xiaoxin-pad`, `netfilter-mode=on` since 2026-12-23 (kernel `-2` needs `off`), user `ray` is operator | `tailscale logout`, `apt remove`, delete `/etc/apt/sources.list.d/tailscale.list` |
| Faster Wi-Fi reload after a start, from `patches/0012` (2026-12-23): `/usr/lib/systemd/system/buntos-wifi-boot-kick.service` and `/usr/libexec/buntos/wifi-boot-kick`. No package owns them | Copy the two files back from `/var/lib/bunt-wifi-old/`, `systemctl daemon-reload` |
| `~/buntos-build/camfix` (2026-12-23): source worktree on branch `camera-clock`. `~/buntos-build/k5/cam`: scripts for the camera crash | `git -C ~/buntos-build/repo worktree remove --force ~/buntos-build/camfix/src`, delete the folders |
| Package file of kernel `-6` (0284 and 0285) in `~/buntos-build/debs/`, modules in `~/buntos-build/modules-6/` (2026-12-24 00:35). Not installed. Both QEMU package tests passed | Delete the files |
| Package `buntos-tb375fc-kernel-7`, its modules in `/var/lib/tb375fc-fp/modules/` and `/var/lib/sleep-log/`, and the desktop packages `0.1.0+r1007` (2026-12-24 06:52). Runs from the next start. The previous kernel in the recovery menu is `-5`. The packages replace `greeter-session`: the line `export GSK_RENDERER=gl` was put back, with a copy in `/var/lib/bunt-comp-patch/`. Package files in `~/buntos-build/debs/`, modules in `~/buntos-build/modules-7/` | Kernel: recovery menu, previous kernel. Desktop: install the four `r1003` files from `~/buntos-build/debs/` with `--allow-downgrades`, then put the line back |
| Package file of kernel `-8` (0287 to 0289, not 0290) in `~/buntos-build/debs/`, modules in `~/buntos-build/modules-8/` (2026-12-24 08:20). Not installed. Both QEMU package tests passed | Delete the files |
| Package `buntos-tb375fc-kernel-9` (2026-12-24 14:05), its fingerprint modules in `/var/lib/tb375fc-fp/modules/`, `spmlog.ko`, `clkoff.ko` and `lpmset.ko` in `/var/lib/sleep-log/7.2.12-tb375fc-9/`, package file and `~/buntos-build/modules-9/`. All sleep switches are off after a restart. `apt-guard` made the snapshot `apt-20261224-140526` and deleted its oldest one, `apt-20261223-221939` | Recovery menu, previous kernel |
| Package `buntos-tb375fc-kernel-10` (2026-12-24 15:59), its fingerprint modules in `/var/lib/tb375fc-fp/modules/`, `spmlog.ko`, `clkoff.ko` and `lpmset.ko` in `/var/lib/sleep-log/7.2.12-tb375fc-10/`, package file and `~/buntos-build/modules-10/`. Ran from 16:01 to 16:43. `apt-guard` made the snapshot `apt-20261224-155914` and deleted `apt-20261223-232251` | Recovery menu, previous kernel |
| Package `buntos-tb375fc-kernel-11` (2026-12-24, runs since 16:44), its modules in `/var/lib/tb375fc-fp/modules/` and `/var/lib/sleep-log/7.2.12-tb375fc-11/`, package file and `~/buntos-build/modules-11/` | Recovery menu, previous kernel (`-10`) |
| Package `buntos-tb375fc-kernel-12` (2026-12-24, ran from 18:13 to 18:42), its modules in `/var/lib/tb375fc-fp/modules/` and `/var/lib/sleep-log/7.2.12-tb375fc-12/`, package file and `~/buntos-build/modules-12/` | Recovery menu, previous kernel (`-11`) |
| Package `buntos-tb375fc-kernel-13` (2026-12-24, ran until 2026-12-25 09:46): `-12` with the rear camera on (OV13B10). Its modules in `/var/lib/tb375fc-fp/modules/` and `/var/lib/sleep-log/7.2.12-tb375fc-13/`, package file and `~/buntos-build/modules-13/` | Recovery menu, previous kernel (`-12`) |
| Package `buntos-tb375fc-kernel-14` (2026-12-25, runs since 09:46): `-13` with the sleep modules inside (patch 0360). Fingerprint modules in `/var/lib/tb375fc-fp/modules/`, `lpmset.ko` and `restartlog.ko` in `/var/lib/sleep-log/7.2.12-tb375fc-14/`, package and modules in `~/buntos-build/k14/`. `apt-guard` made the snapshot `apt-20261225-094603` and deleted `apt-20261224-163832` | Recovery menu, previous kernel (`-13`) |
| New `/usr/local/libexec/tb375fc-deep-sleep` (2026-12-25 09:46): a restart soon after a start no longer turns the deepest part off | Copy `/var/lib/deep-sleep/deep-sleep-23c9c05` over it |
| `buntos-libcamera` `0.7.2-1+buntos2` (2026-12-24): knows the rear camera | Install `buntos1` again from the package cache or the image |
| Test files only (2026-12-25): `/var/lib/music-power/`, `~/buntos-build/drmtest/`, `~/buntos-build/music-fix/` | Delete them |
| `/usr/bin/bunt-comp` with `patches/0051-*` (2026-12-25 07:01, `scripts/comp-swap.sh`): the power key keeps Firefox playing, with a dark screen. The other desktop programs stay at r1030 | Copy `/var/lib/comp-old/bunt-comp-r1030` over it, then log out |
| `/usr/bin/bunt-comp` with `patches/0053-*` (2026-12-25 09:46, `scripts/comp-swap.sh`): the dark screen runs at 30 Hz. `/var/lib/bunt-comp-patch/stock` is still r1030 | Copy `/var/lib/comp-old/bunt-comp-music` over it, then log out |
| `/usr/bin/bunt-comp` with "chromium" in `DECODES_LATER` (2026-12-25 09:56), on top of the 30 Hz version | Copy `/var/lib/comp-old/bunt-comp-30hz` over it, then log out |
| VA-API driver with the Chromium support, over `mt6897_vdec_drv_video.so` (2026-12-25 10:10) | Copy `/var/lib/vaapi-old/before-chromium.so` over it, restart the browsers |
| VA-API driver that shares the decoder between videos (md5 `ab666e43`), over `mt6897_vdec_drv_video.so` (2026-12-25 11:35) | Copy `/var/lib/vaapi-old/before-turns.so` over it, restart the browsers |
| VA-API driver that gives the decoder back after 10 s and starts none in the dark (md5 `cd635e31`), over the same file (2026-12-25 13:10) | Copy `/var/lib/vaapi-old/before-idle.so` over it, restart the browsers |
| `helium-bin` 0.23.4.1 from the local file, and `~/.local/share/applications/helium.desktop` with `--render-node-override=/dev/dri/renderD128` (2026-12-25). Its apt source is not there, so it gets no updates | `apt remove helium-bin`, delete the file |
| Debian package `chromium` 156 with 14 dependencies, and `/etc/chromium.d/buntos-video` (2026-12-25 10:10). `apt-guard` made the snapshot `apt-20261225-101025` and deleted `apt-20261224-181207` | `apt remove chromium`, delete the file. Delete only the file for software decode |
| Test files only (2026-12-25): `~/buntos-build/chromium/` (1.5 GB) | Delete it |
| Test files only (2026-12-25): `~/buntos-build/auto-brightness/`, with the new auto-brightness service in `ready/`, not installed. `poll_ms` of `tb375fc_scp` was 1000 for the test and is 5000 again | Delete it |
| Desktop packages `0.1.0+r1030` (2026-12-24 18:12): music with a closed cover, automatic rotation. The line `export GSK_RENDERER=gl` was put back in `greeter-session`. Old `bunt-comp` files in `/var/lib/comp-old/`; `/var/lib/bunt-comp-patch/stock` is the one of r1030 since 2026-12-25 | Install the four `r1007` files from `~/buntos-build/debs/` with `--allow-downgrades`, put the line back, copy `/var/lib/comp-old/bunt-comp-0043` to `/usr/bin/bunt-comp`, restart |
| `/etc/modprobe.d/tb375fc-accel.conf` (2026-12-24): turns the motion sensor on for the rotation | Delete the file, restart |
| `/var/lib/sleep-log/restart-test`, `/var/lib/wifi-test/` (2026-12-24): test helper and test logs | Delete them |
| `/var/lib/sleep-log/` (2026-12-24): `gauge-series.sh`, `gauge-series`, `apu-ack.py`, `apu-rpc.py`, `bt3.log`, `infra/`, `wifi/`, `usb/`, `wifi-hunt.sh`, `btloop.sh`, `usb-test.sh`, `wsnap.sh`, `regsnap.py`, `night.sh`, `one.sh`, and in `7.2.12-tb375fc-13/` `apuwake.ko`, `apuboot.ko` and `usbback.ko`. Also `/home/ray/infra-log.txt`. The permanent deep sleep loads the last two at each start | Delete them |
| Tests on `-13` (2026-12-24 18:42 to 23:05): 10 restarts, resets by the watchdog included. Then restarts at 23:14 and 23:43 for the USB repair. All test switches are gone | None |
| **Permanent deep sleep** (2026-12-24 23:06, from `sleep/deep/`): `/usr/local/libexec/tb375fc-deep-sleep`, `tb375fc-release-power`, the service and the sleep hook `tb375fc-deep-sleep`, data in `/var/lib/deep-sleep/` (the file `infra` turns the deepest part on). It moved the test hook `radio-off-test` there. Test helpers `night.sh` and `one.sh` in `/var/lib/sleep-log/` | `sleep/deep/install.sh undo`, restart |
| **Bluetooth starts after the Wi-Fi login** (2026-12-25 06:29, from `scripts/bt-after-wifi/`): `/usr/local/libexec/tb375fc-bt-after-wifi`, `/etc/systemd/system/buntos-bluetooth.service.d/after-wifi.conf` | `sudo scripts/bt-after-wifi/install.sh undo` |
| Sleep and wake-up with the cover (2026-12-24 16:43): `bunt-comp` with `patches/0043-*`, `/usr/libexec/buntos/charge-sleep` and `/usr/lib/udev/rules.d/70-buntos-tb375fc-wakeup.rules`. Old files in `/var/lib/lid-old/`. `/var/lib/bunt-comp-patch/stock` is now the `bunt-comp` of `r1007`; the one before is in `/var/lib/lid-old/bunt-comp-stock-before`. New files also in `~/buntos-build/lid/` | `speed/install.sh undo-comp`, copy the two files back from `/var/lib/lid-old/`, restart |
| Until the next restart (2026-12-24 16:51): the switches of `sleep/prep.sh`, and the units `arm-deep` (each battery sleep is stage 3, radios unloaded) and `alarm-guard` (wake-up after 150 s) | Restart |
| Sleep tests on `-9` (2026-12-24): five watchdog resets (14:17, 14:22, 14:26, 14:28, 15:10). Restarted to a clean state at 15:15. All switches are off again since the restart at 16:44. They pushed the two older crash dumps out of `/var/lib/buntos/kedump/`; the dump of 00:31 has a partial copy in `~/buntos-build/k5/power/crash5` | None |
| Four desktop packages `0.1.0+r1003` in `~/buntos-build/debs/` (2026-12-23), not installed | Delete the files |
| `t3code` nightly desktop app; open to the network on port 3773; environment name `xiaoxin-pad`; the Mac is linked with full access | T3 Code: Settings → Sharing & access; `apt remove` |
| `git` from Debian; `gh` from GitHub's own apt source, because Debian `forky` has no `gh` | `apt remove`, delete `/etc/apt/sources.list.d/github-cli.list` |
| `gh` signed in as `raykennedy777`; Git uses it for GitHub; this repo in `~/Projects/buntos_tablet` | `gh auth logout`, delete the folder |
| `apt upgrade` of 342 packages, by the user | `apt-guard rollback` |
| `ardia` and all its data removed. The Recovery Kit and sync folder stay in Dropbox | Install the package again |
| Claude Code, Codex and Antigravity CLIs in `~/.local/bin` | Delete the files, `~/.local/share/claude` and `~/.codex/packages` |
| AI settings from the Mac: `~/.claude/settings.json`, output style, 26 skills in `~/.agents/skills`, `~/.codex/config.toml`, `~/.codex/AGENTS.md` | Delete the files |
| Sign-ins: Claude and Codex have their own. Antigravity's token file is a copy of the Mac's | Sign out in T3 Code: Settings → Providers |
| T3 Code providers, favourites and default model from the Mac | `~/.t3/userdata/settings.json.before-ai`, with T3 Code closed |
| Fingerprint reader: services `tb375fc-teei` and `tb375fc-fp`, user `tb375fc-fp`, `/var/lib/tb375fc-fp` (stock files, modules, fingers), `/etc/pam.d/greetd`, patched `bunt-lock` and `bunt-greeter`, sleep hook `tb375fc-fp` | `sudo /usr/local/libexec/tb375fc-fp/uninstall`, restart |
| Secure world counters written to the RPMB of the storage, by the fingerprint service | None |
| KeyMint trial (2026-12-23): earlier Gatekeeper tests reported four RPMB writes per token, none observed from KeyMint itself | Counter changes cannot be undone |
| Offline fingerprint test in `~/buntos-build/out/keyring` with private Android dependencies in `extra/`. No login, service or driver changes | Delete just `~/buntos-build/out/keyring` |
| Attended Goodix and KeyMint test on 2026-12-23 with random data. Updated the local probe binary in `out/keyring` and its staging copy. Paused and restored `tb375fc-fp`, left `tb375fc-teei` running. No installed file changes | Private mounts gone. Any RPMB writes were not measured and cannot be undone |
| Two attended keyring checks (2026-12-23 19:33 to 19:39), both passed. `/var/lib/tb375fc-fp/keyring-check.json` holds only the results. New build in `out/keyring`; the previous `extra` is `extra-2026-12-23`, with the same content | Delete the file and `extra-2026-12-23` |
| Workaround for the restart hang (2026-12-23): `/usr/lib/systemd/system-shutdown/restart-fix` | `sudo scripts/restart-fix/install.sh undo` |
| New version of `restart-fix`, and `/etc/systemd/system.conf.d/10-tb375fc-reboot-watchdog.conf` (2026-12-25 06:44): a hang at a restart ends after about 1 minute. 5 test restarts, 06:41 to 06:46 | `sudo scripts/restart-fix/install.sh undo` |
| Finger 2 (2026-12-23). The user keeps it | `sudo tb375fc-fp remove 2` |
| Keyring link of the fingerprint login (2026-12-23 19:39): `tb375fc-keyring.service`, `fpkeyd`, `fpkey`, `pam_tb375fc_keyring.so`, new `fpd` and `tb375fc-fp`, the stock KeyMint in the fingerprint chroot, `/etc/pam.d/greetd` | `sudo tb375fc-fp keyring disable` forgets the password. `sudo /usr/local/libexec/tb375fc-fp/keyring-uninstall` removes all, then `systemctl restart tb375fc-fp` |
| Patched `/usr/bin/bunt-comp`: asks for sleep again after a refusal; since 2026-12-23 also the speed patches 0003 to 0005 | Only the speed patches: `sudo speed/install.sh undo-comp`. All: copy `/var/lib/bunt-comp-patch/stock` over it. Then log out |
| `input-boost.service` and `/usr/local/sbin/input-boost`: higher CPU and GPU clocks for 1.5 s after a key or touch, and while a button or finger is down. Since 2026-12-23 the version that respects clock limits and reacts to the mouse wheel | Without the wheel: copy `~/buntos-build/hw-tests/input-boost` over it, restart the service. First version: `sudo speed/install.sh undo-boost`. None: `systemctl disable --now input-boost`, delete both files and `/var/lib/input-boost-old` |
| `/usr/lib/aarch64-linux-gnu/dri/mt6897_vdec_drv_video.so` with patches 0013, 0014 and 0021: H.264, HEVC and AV1 decode (2026-12-23). An update of `buntos-tb375fc-vaapi` replaces it | Copy `/var/lib/vaapi-old/mt6897_vdec_drv_video.so` over it, restart Firefox |
| `bunt-comp` with patch 0022 (2026-12-23), active since 19:18. The guard is on | `sudo speed/install.sh undo-comp`, then log out |
| `~/.config/systemd/user/files-ready.*` and `~/.local/share/dbus-1/services/org.gnome.Nautilus.service`: Files is loaded 8 s after a login and stays loaded (2026-12-23) | `speed/install-user.sh undo`, then log out |
| Corrected `gf_tee.ko` in `/var/lib/tb375fc-fp/modules/7.2.12-tb375fc-2`: no false wake-up event (2026-12-23 06:57). Active since the restart at 07:32 | Copy `~/buntos-build/fp/gf/gf_tee.ko` over it, restart |
| Test hook `/usr/lib/systemd/system-sleep/radio-off-test` (2026-12-23, newer version 2026-12-24 for `mt6897_sleep`): does nothing unless `/run/radio-off-test` exists | Delete the file |
| Sleep recorder `/usr/lib/systemd/system-sleep/sleep-log`, data in `/var/lib/sleep-log`; only sleeps on battery | Delete the file and the folder |
| `~/buntos-build/speed` (3.2 GB): compositor worktree on branch `speed`, builds, unpacked `perf` and `strace` | `git -C ~/buntos-build/repo worktree remove --force ~/buntos-build/speed/comp`, delete the folder |
| `fuzzel` 1.15.0 from Debian; `/usr/local/bin/bunt-spotlight` and `/usr/local/share/bunt-spotlight` (2026-12-23). `⌘+Space` starts it, see the next row | `sudo spotlight/install.sh undo`, `apt remove fuzzel` |
| `bunt-comp`, `bunt-shell`, `bunt-settings` with patches 0007 to 0009 and 0015 to 0019, `/etc/buntos/comp.toml`, and the pen in `/usr/lib/udev/rules.d/70-buntos-tb375fc-internal-input.rules` (2026-12-23, `scripts/desktop-install.sh`). `comp.toml` hides later changes of the built-in defaults, so compare it after an update | `sudo scripts/desktop-install.sh undo`, then log out |
| `~/buntos-build/hands-on`: source worktree on branch `hands-on`, build of the desktop patches | `git -C ~/buntos-build/repo worktree remove --force ~/buntos-build/hands-on/src`, delete the folder |
| `~/buntos-build/hw-tests` (2026-12-23): source worktree on branch `hw-tests`, the new video driver in `drv-av1/`, test videos, two Mesa builds and two `bunt-comp` builds with and without CPU flags | `git -C ~/buntos-build/repo worktree remove --force ~/buntos-build/hw-tests/src`, delete the folder |
| `~/buntos-build/k16` (2026-12-25, 140 MB): kernel `-16`, its modules, the desktop packages and the scripts for them. Nothing of it is installed | Delete the folder |
| `~/buntos-build/frames` (2026-12-25, 12 MB): the test program for the front porch and a `bunt-comp` of `job/frames`, not installed ([frames.md](issues/frames.md)) | Delete the folder |
| Speaker level: the four `Amp` values in `/usr/share/alsa/ucm2/conf.d/TB375FC/HiFi.conf` are 0, not 144 (2026-12-23, `docs/issues/desktop.md`). No package owns the file | `sudo cp /var/lib/bunt-sound-old/HiFi.conf /usr/share/alsa/ucm2/conf.d/TB375FC/`, then restart |
| `~/buntos-build/alt-tab` (2026-12-23): source worktree on branch `alt-tab` (Alt+Tab and the speaker level), and a `bunt-comp` build in `ready/`, not installed | `git -C ~/buntos-build/repo worktree remove --force ~/buntos-build/alt-tab/src`, delete the folder |
| More packages in the build chroot only (2026-12-23): `ffmpeg`, `vainfo`, video encoders, `btrfs-progs`, `vmtouch`, `systemd`, build tools of Mesa with LLVM 21 | None needed; gone with the build folder |
| Face unlock, set up by the user on 2026-12-23. BuntOS also lets it approve `sudo`; the user switched that off on 2026-12-23 (`docs/issues/kernel.md`, camera crash) | Settings; `/etc/pam.d/sudo` for `sudo` only |
| Desktop packages `buntos-{agent,desktop,face,foot}` r1003 with our patches, and 14 packages for Chinese input (2026-12-23 22:19). They replace the hand-installed `bunt-comp`, `bunt-shell`, `bunt-settings`, `bunt-greeter` and `bunt-lock`. One changed line in `/usr/libexec/buntos/greeter-session` (`docs/build.md`, "Desktop packages"). In use since 22:22. The guard passed and removed itself. `/var/lib/bunt-comp-patch/stock` is now the packaged `bunt-comp` | `sudo /var/lib/bunt-desktop-r931/undo`, then log out. Do not use the older undo commands of `bunt-comp` and the shell any more: they mix versions. `dpkg` still shows r1003 after it |
| Sleep hook `/usr/lib/systemd/system-sleep/tb375fc-display-power`, from `scripts/display-power/sleep-hook` (2026-12-24): holds the display domains on in a sleep that starts with the screen on. It does nothing while the domains are held on | Delete the file |
| Test module `idmap.ko` loaded by hand: the picture memory is mapped in the media IOMMUs (2026-12-23 23:08, `docs/issues/power.md`) | Restart |
| `/var/lib/power-test` (2026-12-25): `measure-power.sh`, test blocks and their logs. Nothing in it starts by itself | Delete the folder |
| Build folder `~/buntos-build` (12 GB): Debian chroot, kernel tree, stock vendor files | `scripts/build-chroot-umount.sh`, then delete the folder |

Not done: `buntos-bootconf init`; tests of a wired headset and the pen in the desktop; change
to the release start-up image.

The original partitions are in `~/xiaoxin-tablet-system-backup` on the Mac. That
folder holds private device data and stays out of this repo.
