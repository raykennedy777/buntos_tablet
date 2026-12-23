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
- **Fix:** `source/kernel/tb375fc/patches/0277-*`. It clears the pointer when the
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

- **State:** open. Seen multiple times (2026-12-22 and later).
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
- **Next** (when back at the tablet):
  - Test `systemctl reboot` unplugged vs docked, waiting 20–30 s first.
  - After a forced recovery, check `buntos.lk_bootmode=` / `buntos.lk_bootreason=`
    in `/proc/cmdline` and check `/var/lib/buntos/kedump/` for a matching dump.
  - Compare `systemctl poweroff` (plus normal ~2 s press) vs `systemctl reboot`.
  - Test one unplugged reboot with `tb375fc-teei` disabled for that boot, to rule
    out secure-world SMC interaction with `PSCI_SYSTEM_RESET`.

## Wi-Fi connects late after a start

- **State:** known upstream fault, with a workaround in BuntOS. A faster one is
  `patches/to-apply/0014`, not on the tablet yet.
- **Seen:** no address for 85 seconds after the start on 2026-12-22.
- **Cause:** on ~15% of boots (upstream: 3 of 22), Wi-Fi stalls in
  `authentication timed out`. `buntos-wifi-boot-kick.service` sleeps 75 seconds,
  then reloads `mt7921soc`, `btmtkbeif` and `buntos-bluetooth.service` if
  `wlan0` has no IPv4 address.
- **Fix in 0014:** the service watches the kernel log and reloads the driver after three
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
    H.264/HEVC/VP9/AV1, but the installed `mt6897_va.c` exposes only VP9 (tested in
    Firefox with `media.av1.enabled = false`). See
    [below](#video-decode-of-h264-and-hevc). Wiring Chromium/Helium is harder (may try
    Chromium's native V4L2 stateful path).
  - **Display overlay DMA (`swiotlb`):** see [desktop.md](desktop.md#mouse-input-is-late).

## Video decode of H.264 and HEVC

- **State:** `patches/to-apply/0015` and `0016`, never run on the tablet.
- **What they do:** VA-API gives the driver no parameter sets. The driver writes them again
  from what the application parsed. Offered: H.264 Constrained Baseline, Main and High, and
  HEVC Main, all 8-bit.
- **Refused with an error:** interlaced and 10-bit video, H.264 with POC type 1, some rare HEVC
  references.
- **Checked without the tablet:** a mock of the V4L2 device with software decoding behind it. 32
  of 34 generated streams give the same pixels; the other two are interlaced and 10-bit. HEVC
  tiles were only checked in the headers.
- **Main risk:** the firmware may hold frames back, although the headers ask for none. The
  driver then drains it after 0.5 s, and the video fails with an error, not a hang.
- **Check on the tablet:** `vainfo` shows five profiles. Then compare hardware and software:
  `MT6897_VA_DEBUG=1 ffmpeg -hwaccel vaapi -hwaccel_output_format vaapi -i X -vf hwdownload,format=nv12 -f framemd5 -`.
  "drained" before the end means that the firmware holds frames: try `MT6897_VA_REORDER=1` or `2`.
- **Also check:** Firefox and mpv with an interlaced file. `ffmpeg` loses frames when the driver
  refuses a picture in the middle of a video. Then test VP9 again.

## AV1 video is decoded on the CPU

- **State:** `patches/to-apply/0023`, never run on the tablet. Install and check 0015 and 0016 first.
- **What it does:** offers 8-bit AV1 in the same VA-API driver. 10-bit is refused.
- **Cost:** VA-API does not say which pictures are kept as a reference. The driver sometimes decodes a
  picture twice for that reason: almost never for SVT-AV1 and rav1e, about every second picture for
  libaom, if the player asks for each frame at once.
- **Expect:** 4K at 60 frames is out of reach (56 fps measured upstream at best). VP9 stays the better choice there.
- **Keep it off in Firefox** (`about:config`, `media.av1.enabled` = `false`) until the checks below pass.
  BuntOS does not set it, so a new driver makes Firefox try AV1 on it.
- **Checked without the tablet:** about 75 streams give the same frames as `libdav1d`, with a software
  decoder in place of the firmware. Damaged streams cause no memory error.
- **Check on the tablet:** `vainfo` lists `VAProfileAV1Profile0` and VP9 still plays. Then the `ffmpeg`
  command above against software decoding, for 1080p from SVT-AV1 and libaom. Then Firefox with AV1 on:
  1080p60 and 1440p60 with dropped frames, and a 10-bit video for the way back to software.

## Kernel options for memory, scheduling and Tailscale

- **State:** `patches/to-apply/0012` and `0013`, not on the tablet yet.
- **0012:** `UCLAMP_TASK` and `UCLAMP_TASK_GROUP`, zram with zstd, `NETFILTER_XT_CONNMARK`.
- **0013:** `SCHED_CLASS_EXT` for `scx_lavd`. It needs BTF, so `pahole` in the build.
- **Checked without the tablet:** `Image` 7.2.12 cross-compiles without a warning. BTF adds
  7 MB. With LZ4, as in `mkimages.sh`, it has 23 MB of the 64 MB that `boot` allows. The code
  of zram and `xt_connmark` compiles; the full set of modules was not built.
- **Not changed:** `PREEMPT=y` and `HZ=250` are already right for this use.
- **Order for zram:** this kernel, then the package `systemd-zram-generator`, then
  `sudo speed/zram-setup.sh install`.
- **Before the restart:** build the `fingerprint` and `spmlog` modules again for the new kernel.

## A dock plugged in before the start is not found

- **State:** a likely cause from the source. No log from the tablet yet.
- **Cause (inference):** the dock keeps its role as USB device over the restart. Linux starts as
  USB device too. Its answer to that, error recovery, should open the CC pins, but on this port
  it keeps its resistor (Rd) on them. So the dock sees no detach and keeps its role.
- **Do first:** restart once with the dock in, then
  `sudo sh -c 'cat /sys/kernel/debug/usb/tcpm-*/log' | grep -E 'mismatch|HARD_RESET|TOGGLING'`.
  `Data role mismatch` supports this cause.
- **Then:** a workaround without a new kernel, and a draft kernel patch that is off by default
  (`patches/rebased/0004`). Both cut the power of the dock for about a second: with an empty
  battery the tablet turns off. Both worked in a model only. Steps, risks and the other
  causes: [research](../research/mt6375-preboot-dock.md).

## The pen does nothing on the desktop

- **State:** `patches/to-apply/0020` and `0021`, installed on 2026-12-23. The pen moves the
  pointer on the tablet (the user). Drawing in an app is not checked. The button of the pen gives
  no event at the touch driver (`untested.md`).
- **Cause:** the kernel reports the pen, but `bunt-comp` ignored it.
- **Fix:** apps that know the tablet protocol (GTK 4, Chromium) get position, pressure, tilt,
  distance and buttons. For everything else the pen is the pointer: tip = left button, first
  button = right, second = middle. It uses the mapping of the touch screen, also when rotated.
  Locking the screen takes the pen from the app.
- **Limit:** at 144 Hz the pen sends nothing that user space can see, so the compositor cannot
  lower the rate by itself. Use 120 Hz, the default.
- **Checked without the tablet:** 13 tests with real Wayland clients, and the real compositor and shell
  in a virtual machine with a simulated pen: position, pressure, tilt, buttons, scale 1 to 2.25,
  rotation, Dock, menus, title bars, lock during a stroke, screen off and wake, pen device removed.
- **Risk, in GTK 4.22.4 and not in these patches:** if the pen device appears and goes away again before
  an app has answered, that app can crash. In the virtual machine `bunt-shell` did twice and was started
  again. Likely cause: GTK frees the device but keeps its scale listener. On the tablet this needs a
  reload of the touch driver or a console switch while an app hangs. Not reported upstream.
- **Check on the tablet:** `libinput list-devices` shows the Stylus. In a drawing app: position
  under the tip, pressure and tilt in all four rotations. Then: Dock, title bar, menus, text field
  with the on-screen keyboard, drag and drop; lock during a stroke, unlock with the pen; screen
  off with the power key while the pen hovers (it must stay off); palm on the glass.
