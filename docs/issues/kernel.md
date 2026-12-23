# Kernel issues

## Crash when a session or app closes, then a full freeze

- **State:** installed on 2026-12-22 (kernel `7.2.12-tb375fc-2`).
- **Seen:** kernel Oops at 19:57:27, full freeze at 20:07:48 when Resources was
  opened.
- **Trace:** NULL pointer at `0x130`, `task_h_load+0x7c` ←
  `select_task_rq_fair` ← `try_to_wake_up` ← `eventfd_write`.
- **Cause:** the scheduler keeps a pointer (`h_load_next`) to the last group that
  it walked through. When that group is removed, the pointer stays. A later
  wake-up on another CPU can follow it into freed memory. `0x130` is the offset
  of `h_load_next`, read through a group pointer that was NULL.
- **Fix:** `source/kernel/tb375fc/patches/0278-*` (0277 in kernel `-2`). It clears the pointer when the
  group is removed. This is our own patch. The same bug was
  [reported upstream](https://lkml.org/lkml/2025/10/24/371) in 2025-10, but the
  upstream patch text could not be read, so the two were not compared.
- **Proof:** `scripts/kernel-test/run.sh`. The old kernel keeps 5 or 6 dangling
  pointers at every check; the fixed kernel keeps 0. The crash itself did not
  occur in the test on either kernel.
- **Possible trigger:** an SSH root login less than 1 second before the Oops. Not
  proven.
- **Still affected:** `7.2.12-tb375fc`, the kernel of the root image. The tablet
  does not start it, but the test VMs do.

## Long gap at restart

- **State:** narrowed down on 2026-12-23. The hang comes from a switch-off step of Linux at a restart. No kernel fix yet.
- **Works (2026-12-23 20:18, unplugged):** a restart with a hook that restarts by SysRq `b` as the last step
  of the shutdown (now `scripts/restart-fix/restart-fix`). The logo came by itself after
  about 9 s, the next kernel started 14 s after the end of the log, `buntos.lk_bootreason=reboot` for the first time here,
  `reset-test:` is the last own line in `console-ramoops`, and btrfs reports no error.
- **What this proves:** the same firmware call works. So the cause is a step that the hook skips: the reboot notifiers
  (they stop the watchdog too) or the `shutdown` function of a driver. The hook leaves the SCP on as well, so the SCP is
  not the cause.
- **Workaround, installed on 2026-12-23:** `scripts/restart-fix/`. It is this hook without the test flag. A restart with an
  argument (`recovery`, `bootloader`) stays a normal one, because a kernel step that the hook skips passes the
  argument on. For one normal restart: `sudo touch /run/normal-restart`.
- **Best suspect (from the source, not tested):** at a restart `ufshcd_wl_shutdown` calls `ufshcd_suspend`, which stops the
  clocks of the storage and switches off its supply VCC (`mt6363_vemc`). VCCQ stays on (`always_on` in `ufs-mediatek.c`).
  The stock driver leaves this part out on purpose (comment in `ufs_mtk_shutdown`). The Preloader is read from this
  storage, so without VCC it can hang after the reset. Upstream restarts normally with the same code, on Android 14
  firmware; here the firmware is of Android 16, or the storage chip is another one (inference).
- **Test:** `scripts/reset-test/ufshold`. It holds VCC on. Load it, `touch /run/normal-restart`, restart. It does not test
  the clocks, the link, the device reset or the UFS SRAM. Neon reviewed it (2026-12-23) and found it safe.
- **If it works, the fix (draft by Neon):** at the end of `ufs_mtk_suspend()`, for `UFS_SHUTDOWN_PM` and
  `system_state == SYSTEM_RESTART`, set `hba->vreg_info.vcc->always_on = true`. Power off and sleep stay as they are.
- **If it hangs:** a reboot notifier that switches the watchdog on again (`WDT_MODE` 0x7d) after the core stopped it.
- **Suspects, drivers here with a `shutdown` function:** `ufs_device_wlun` (switches off the storage and its supply, both
  second opinions name it), `mt6368-regulator` and `mt6315-regulator` (tell the PMICs to switch off), `rtc-mt6685`,
  `mt6375-charger`, `mt6375-tcpc`, `nu2115`, `mediatek-drm`, `pwm-backlight`, `gpio-keys`, `sd`.
- **Seen:** on 2026-12-22 BuntOS finished its shutdown at 22:22:42, and the next
  kernel started at 22:25:31. The owner also reports that `reboot` does not
  power back on by itself and takes two long presses (~15 s) to get back up
  (likely both plugged in and unplugged; not re-checked yet).
- **Known:** the shutdown itself was clean and took a few seconds. The last line
  is `reboot: Restarting system`, so the hang is after Linux (in `psci_sys_reset`
  / TF-A, `TOPRGU`, or Preloader/LK). Needing two long presses confirms the
  tablet is wedged powered-on with a black screen: the first ~10–15 s hold
  triggers the PMIC forced power-off, and the second press turns it back on.
- **Note:** upstream `offmode-charging.md` notes a normal reboot stays on a
  black screen for ~8 s during Preloader before the Lenovo logo (~30 s total).
- **Tested fully unplugged (2026-12-23, kernel 7.2.12-2):** the same hang. The shutdown was
  clean at 19:35:06, the next kernel started at 19:36:27 after the owner used the button,
  `buntos.lk_bootreason=PowerKey`, no new dump in `kedump/`. So the charger and the dock are not the cause.
- **Tested without the fingerprint secure world (2026-12-23, unplugged):** `tb375fc-teei`, `tb375fc-fp` and their
  modules were not loaded from 19:47 on. The restart at 19:48 hangs too, again `PowerKey`. So they are not the cause.
- **Tested with the warm reset (2026-12-23 19:59, unplugged):** `/sys/kernel/reboot/mode` was `warm`, so Linux calls
  `SYSTEM_RESET2`. It hangs too, `PowerKey` again, and the next kernel started at 20:02:10.
- **Why nothing ends the hang (from the source):** `mtk_wdt` asks for `watchdog_stop_on_reboot`, so the watchdog is
  off when Linux calls the firmware.
- **Way out, as the owner sees it:** at least two long presses do nothing visible, then the third or fourth press
  starts the tablet after about 2 s. After the warm reset the second press did it, after about 15 s.
- **Next** (when back at the tablet):
  - After a forced recovery, check `buntos.lk_bootmode=` / `buntos.lk_bootreason=`
    in `/proc/cmdline` and check `/var/lib/buntos/kedump/` for a matching dump.
  - Compare `systemctl poweroff` (plus normal ~2 s press) vs `systemctl reboot`.
  - Test `ufshold`. If it still hangs, the other suspects one by one. `CONFIG_KPROBES` is off, so each needs its own module.
- **Second opinions (Astra and Neon, 2026-12-23):** both say hung with the power on, not off, with low confidence.
  - *Watchdog and firmware (Neon):* the crash on 2026-12-22 at 20:09:49 came back in 47 s. That fits 31 s of watchdog
    and a normal start, so a watchdog reset probably works. A normal restart switches the watchdog off first.
  - *Light sensor hub (Astra):* the vendor driver sends `AP_SHUTDOWN` to the SCP before a restart. `tb375fc_scp` does
    not, and leaves the SCP on. The driver is of 2026-12-13, after the normal restarts of upstream on 2026-12-04.
  - *UFS (both):* mainline switches off the storage and its supply at a restart, the vendor driver does nothing there.
  - *Two keys (checked in the device tree):* the PMIC resets on Power + Volume Up, `long-press-mode = <2>`. The switch-off
    after 10 s with Power alone is done by Linux, so it does not work when Linux is gone.

## Wi-Fi connects late after a start

- **State:** known upstream fault, with a workaround in BuntOS. A faster one is
  `patches/0012`, not on the tablet yet.
- **Seen:** no address for 85 seconds after the start on 2026-12-22.
- **Cause:** on ~15% of boots (upstream: 3 of 22), Wi-Fi stalls in
  `authentication timed out`. `buntos-wifi-boot-kick.service` sleeps 75 seconds,
  then reloads `mt7921soc`, `btmtkbeif` and `buntos-bluetooth.service` if
  `wlan0` has no IPv4 address.
- **Fix in 0012:** the service watches the kernel log and reloads the driver after three
  `authentication timed out`. It does nothing while Wi-Fi is off or no network is saved. It
  still ends after 75 s, so `buntos-slot-keep.service` waits as long as before. Three is an
  estimate: a weak network can also cause timeouts.
- **Checked without the tablet:** 24 checks with a pretend log and `nmcli`.
- **Check on the tablet:** a cold start with Wi-Fi on and one with Wi-Fi off, then
  `journalctl -b -u buntos-wifi-boot-kick`.

## Missing drivers and hardware limits (upstream + board)

Checked against upstream `buntos-TB375FC` and `mt6897-lenovo-tb375fc.dts` on
2026-12-23:

- **Not working yet:**
  - Deep sleep (tracked in [power.md](power.md)).
  - Auto-rotation (accelerometer/gyro behind the SCP sensor hub; manual rotation
    works in Settings). Note: upstream added patch `0276` for the SCP ambient
    light sensor.
  - Rear camera (held in reset in DT; only front camera `SC820CS` is enabled).
  - Active pen in `bunt-comp`: [below](#the-pen-does-nothing-on-the-desktop).
  - MicroSD card slot (`vmc`/`vmch`, `MSDC 1/2`) and vibration motor (`vibr`),
    both omitted from DT.
  - USB-C headphones, external monitor touchscreens, and idle screen-off.
- **Working with quirks:**
  - **USB-C dock:** a **4K@60Hz** external monitor worked with no issues on the
    owner's dock (upstream only held 1440p@60Hz on their dock). Remaining
    upstream limits: a dock plugged in before boot needs replugging
    ([below](#a-dock-plugged-in-before-the-start-is-not-found)), and `mtu3` has a hardware USB
    endpoint cap (mostly relevant with DisplayLink, not needed with DP Alt Mode).
  - **Hardware video decode (`vaapi`):** the V4L2 kernel driver supports
    H.264/HEVC/VP9/AV1, but the packaged `mt6897_va.c` exposes only VP9 (tested in
    Firefox with `media.av1.enabled = false`). Since 2026-12-23 the installed driver offers all four: see
    [below](#video-decode-of-h264-and-hevc). Wiring Chromium/Helium is harder (may try
    Chromium's native V4L2 stateful path).
  - **Display overlay DMA (`swiotlb`):** see [desktop.md](desktop.md#mouse-input-is-late).

## Video decode of H.264 and HEVC

- **State:** `patches/0013` and `0014` are installed (2026-12-23) and work.
- **What they do:** VA-API gives the driver no parameter sets. The driver writes them again
  from what the application parsed. Offered: H.264 Constrained Baseline, Main and High, and
  HEVC Main, all 8-bit.
- **Refused with an error:** interlaced and 10-bit video, H.264 with POC type 1, some rare HEVC
  references.
- **Measured on the tablet** (`ffmpeg` from the build chroot, `framemd5` against software decoding,
  synthetic streams of 60 to 90 frames). Each frame is the same, nothing was drained, no kernel message:

  | Codec | Streams |
  |---|---|
  | H.264 | 720p Baseline, 720p Main and 1080p High with B-frames, 854×480, 720p with weighted prediction, scaling lists and 4 slices, 2160p |
  | HEVC | 720p and 1080p with B-frames, 720p with open GOP and 2 slices, 2160p |
  | VP9, stock and new driver | 720p |
  | AV1 (0021) | 720p, 1080p and 2160p from SVT-AV1, 1080p from libaom with 4 tiles |

- **Speed** (decode only, 300 frames, order hardware, software, software, hardware):

  | Stream | Hardware | Software |
  |---|---|---|
  | H.264 2160p | 162 and 161 frames/s, 2 ms CPU time per frame | 239 and 217 frames/s, 21–22 ms |
  | HEVC 2160p | 179 and 180, 2 ms | 130 and 127, 42 ms |
  | AV1 2160p | 129 and 131, 1 ms | 128 and 124, 24–26 ms |
  | H.264 1080p | 383 and 386, 1 ms | 351 and 339, 15 ms |

  The streams have a low bit rate. Real 4K video can be slower.
- **The risk is gone:** the firmware holds no frames back, so `MT6897_VA_REORDER` is not needed.
- **Refusal seen on the tablet:** 10-bit H.264 and HEVC are refused before the decode starts. Interlaced
  H.264 is refused for each picture, and `ffmpeg` then stops with an error.
- **Firefox works too**, with its sandbox on (2026-12-23, 153.8 ESR, empty profile, hidden test screen, the new driver in the
  place of the installed one for this process only). H.264, HEVC, AV1 at 1080p60 and 1440p60, and VP9 play in hardware.
  10-bit AV1 goes back to software and plays. CPU time of Firefox per second and dropped frames of 360, order installed,
  new, new, installed:

  | Video | Installed driver | New driver |
  |---|---|---|
  | H.264 1080p60 | 1734 and 1601 ms, 4 and 3 dropped | 832 and 824 ms, 5 and 4 dropped |
  | HEVC 1080p60 | 1908 and 1805 ms, 1 and 0 | 828 and 789 ms, 2 and 1 |
  | AV1 1080p60 | 2085 and 2071 ms, 10 and 5 | 1627 and 1626 ms, 7 and 6 |
  | AV1 1440p60 | 2355 and 2216 ms, 27 and 19 | 1551 and 1491 ms, 24 and 19 |
  | VP9 1080p60 (first video, with the start of Firefox) | 1597 and 1591 ms, 27 and 30 | 1616 and 1589 ms, 24 and 24 |

- **Open:** in 2 of about 25 runs of the VP9 video, playback stopped for 15 s and then went on: once with each driver. A
  build ran at that time. In the logged case the decoder was idle and Firefox asked for no frame. The cause is not known.
- **Repeat the test:** build with `make` in `bsp/lenovo-tb375fc/vaapi`, copy the driver to an own folder as
  `panthor_drv_video.so`, and set `LIBVA_DRIVERS_PATH` to that folder.
- **Installed** as `/usr/lib/aarch64-linux-gnu/dri/mt6897_vdec_drv_video.so`, over the file of the package
  `buntos-tb375fc-vaapi`. An update of that package puts the VP9 driver back. Firefox plays all four with it.
- **Checked by the user (2026-12-23):** YouTube in Firefox is smooth, AV1 4K at 30 frames per second too, and so is seeking.

## AV1 video is decoded on the CPU

- **State:** `patches/0021` works on the tablet with `ffmpeg` (2026-12-23, results
  [above](#video-decode-of-h264-and-hevc)) and in Firefox. Installed.
- **What it does:** offers 8-bit AV1 in the same VA-API driver. 10-bit is refused.
- **Cost:** VA-API does not say which pictures are kept as a reference. The driver sometimes decodes a
  picture twice for that reason. In the test this was 1 of 94 pictures for libaom and none for SVT-AV1. A player
  that asks for each frame at once can cause it for about every second picture of libaom.
- **Speed:** a 4K stream of low bit rate decoded at 130 frames/s. Upstream measured 56 at best with real video, so
  VP9 can still be the better choice there.
- **In Firefox:** BuntOS does not set `media.av1.enabled`, so a new driver makes Firefox try AV1 on it.
- **Checked without the tablet:** about 75 streams give the same frames as `libdav1d`, with a software
  decoder in place of the firmware. Damaged streams cause no memory error.
- **Still to check:** real videos with 60 frames per second at 1440p and 4K.

## Kernel options for memory, scheduling and Tailscale

- **State:** `patches/0010` and `0011` are in kernel `7.2.12-tb375fc-3`, built on 2026-12-23. Not installed.
- **0010:** `UCLAMP_TASK` and `UCLAMP_TASK_GROUP`, zram with zstd, `NETFILTER_XT_CONNMARK`.
- **0011:** `SCHED_CLASS_EXT` for `scx_lavd`. It needs BTF, so `pahole` in the build.
- **Checked without the tablet:** `Image` 7.2.12 cross-compiles without a warning. BTF adds
  7 MB. With LZ4, as in `mkimages.sh`, it has 23 MB of the 64 MB that `boot` allows. The code
  of zram and `xt_connmark` compiles.
- **Checked in the build of `-3`:** all options are set, all 1684 modules build, and `scripts/kernel-test/` finds
  0 dangling pointers and no Oops.
- **Not changed:** `PREEMPT=y` and `HZ=250` are already right for this use.
- **Order for zram:** this kernel, then the package `systemd-zram-generator`, then
  `sudo speed/zram-setup.sh install`.
- **Before the restart:** build the `fingerprint` and `spmlog` modules again, with the new configuration. The builds
  in `out-3/` on the tablet have the old one: [power.md](power.md#step-6-the-test-kernel).

## A dock plugged in before the start is not found

- **State:** a likely cause from the source. No log from the tablet yet.
- **Cause (inference):** the dock keeps its role as USB device over the restart. Linux starts as
  USB device too. Its answer to that, error recovery, should open the CC pins, but on this port
  it keeps its resistor (Rd) on them. So the dock sees no detach and keeps its role.
- **Do first:** restart once with the dock in, then
  `sudo sh -c 'cat /sys/kernel/debug/usb/tcpm-*/log' | grep -E 'mismatch|HARD_RESET|TOGGLING'`.
  `Data role mismatch` supports this cause.
- **Then:** a workaround without a new kernel, and a draft kernel patch that is off by default
  (`patches/0026`). Both cut the power of the dock for about a second: with an empty
  battery the tablet turns off. Both worked in a model only. Steps, risks and the other
  causes: [research](../research/mt6375-preboot-dock.md).

## The pen does nothing on the desktop

- **State:** `patches/0018` and `0019`, installed on 2026-12-23. Not checked by hand yet.
  The button of the pen gives no event at the touch driver (`untested.md`).
- **Cause:** the kernel reports the pen, but `bunt-comp` ignored it.
- **Fix:** apps that know the tablet protocol (GTK 4, Chromium) get position, pressure, tilt,
  distance and buttons. For everything else the pen is the pointer: tip = left button, first
  button = right, second = middle. It uses the mapping of the touch screen, also when rotated.
  Locking the screen takes the pen from the app.
- **Limit:** at 144 Hz the pen sends nothing that user space can see, so the compositor cannot
  lower the rate by itself. Use 120 Hz, the default.
- **Checked without the tablet:** 13 tests with real Wayland clients on a small test server. The
  part that joins it to the real compositor is only compiled.
- **Check on the tablet:** `libinput list-devices` shows the Stylus. In a drawing app: position
  under the tip, pressure and tilt in all four rotations. Then: Dock, title bar, menus, text field
  with the on-screen keyboard, drag and drop; lock during a stroke, unlock with the pen; screen
  off with the power key while the pen hovers (it must stay off); palm on the glass.
