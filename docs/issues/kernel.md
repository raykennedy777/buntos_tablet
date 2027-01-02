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

## Crash when the camera starts during a video

- **State:** fixed on 2026-12-24 with kernel `-7` (kernel patch 0284, `patches/0030-*`). `race.sh` without `vote.py`: 24 rounds, no crash, 10 of
  10 frames each time. One camera start 40 s after the last video also works. First seen on 2026-12-23 at 20:37 with kernel `-2`, repeated
  two times with `-5`.
- **The kernel now votes by itself** (`vote.py show` each second): while the camera is on, its vote is there and the gate is open. Without the
  camera, the firmware closes the gate, as before.
- **Seen:** the tablet restarts by itself. Kernel panic `Asynchronous SError Interrupt`, `scpsys_power_on` ← `camsv_runtime_resume`
  ← `camsv_start_streaming`, in the process `CameraManager`. At 20:37 that was the face service (root), with Firefox active.
- **Cause:** when a video starts, the decoder driver lets the coprocessor firmware (VCP) set up its clock scaling. The
  firmware then closes the gate of the camera clock (`CLK_CFG_21` bit 7), because nobody votes for it. The next write to the
  camera hardware has no clock. The stock driver votes (`HW_CCF_CG_26`, `MUX_IPI` in `clk-mt6897.c`). BuntOS gave this clock no gate.
- **Measured without a crash** (`watch.py`, 115000 readings per second):

  | Event | Gate of the camera clock |
  |---|---|
  | After the start of the tablet | Open |
  | A video starts, camera off | Closes, and stays closed after the video |
  | Camera starts after the video: it starts the VCP again | Opens |

- **Tests with the camera:**

  | Test | Result |
  |---|---|
  | Video ends, pause of 0 to 6 s, camera: 12 rounds | No crash |
  | Camera and video start together | Crash in the first round |
  | The same, VCP held on, no video before in that boot | Crash in the first round |
  | **Camera during a video, with our vote (`vote.py on`): 14 rounds, camera 0.4 s before to 1.8 s after the video** | **No crash, 10 of 10 frames each time, the gate stays open** |

- **Fix:** the clock gets its gate and its vote, as the video encoder clock has. The power domain of the camera already asks for
  this clock before it goes on. The changed files compile with `W=1` without a warning.
- **The text of upstream is not complete:** `source/docs/tb375fc/camera.md`, section 5.3, says that the VCP must run. It helps only
  because a new start of the VCP opens the gate.
- **Open:** a real face unlock while Firefox plays a video. Scripts: `~/buntos-build/k5/cam/` on the tablet. `race.sh` on a kernel without the
  patch crashes the tablet.
- **On a kernel before `-6`:** `sudo python3 -I ~/buntos-build/k5/cam/vote.py on` after each start, gone after a restart.
- **Seen beside it, small:** the decoder often needs 3 s to close after an abrupt end (`command 0xa001: -110`). It was as slow
  before the vote.
- **Until then:** no face unlock while a video plays. "sudo in Terminal" is off for face recognition since 20:42.

## Kernels 3 and 4 load no modules: do not install them

- **State:** cause found on 2026-12-23. Fixed in `-5`, which passes the start test in QEMU. The tablet
  runs `-5` since 21:39.
- **Seen:** the first start of `-4` stopped in the recovery menu (Korean text). The log: `failed to validate module
  [zstd_compress] BTF: -22`, then `modules: none / failed: btrfs`. Without `btrfs` there is no root, and the menu cannot
  show "previous kernel" either.
- **Cause:** a module refers to the type data (BTF) of the kernel by number. `builtin-dtb.py` adds code to `setup.c` for the
  start-up image, after the modules are built. That adds types, all later numbers move, and the kernel refuses each
  module that has BTF. `-2` has no BTF, so it is not affected. The build steps of `-3` were the same.
- **Not the cause:** the order of the threads of `pahole`, which stood here first. The images of `-4` and of the first try
  of `-5` have the same type data, byte for byte.
- **Proof:** the same five modules load on the running `-4` after their `.BTF` section gets another name.
- **Not found before the install:** `scripts/kernel-test/run.sh` runs before the start-up image is made, and loads no packaged
  module.
- **Fix:** kernel patch 0283. Each module carries a copy of the types that it uses (`.BTF.base`), and the kernel finds
  them by name. `CONFIG_MODULE_ALLOW_BTF_MISMATCH=y` is the safety net: a mismatch then costs the type data, not the module.
- **Test:** `scripts/kernel-test/package.sh` starts the images of the finished package in QEMU, from its own start-up files to a
  root on btrfs, and loads its modules. With `-4` it fails with the same messages as the tablet.
- **Way back that worked:** in the menu, open `터미널 (개발자용)` (last entry). Over USB, the Legion gets a shell on `/dev/ttyACM0`
  (`sudo setfacl -m u:ray:rw /dev/ttyACM0`). Load the five modules with `.BTF` renamed
  (`xor`, `libblake2b`, `raid6_pq`, `zstd_compress`, `btrfs`), then run
  `/usr/libexec/buntos/recovery-action prev-kernel`, close the terminal, and select `다시 시도하기` (first entry).
- **Keys:** volume moves, a short press of power selects. `이전 시스템으로 켜기` goes back to an older system, `공장 초기화`
  erases everything.
- **Good sign for the restart fix:** `-4` restarted from the menu two times and the tablet came back with
  boot reason `reboot`. A restart from the full system on `-4` is still to test.

## Long gap at restart

- **State:** the workaround has a watchdog since 2026-12-25, so a hang ends by itself after about 1 minute. The cause is still open.
- **2026-12-25 06:37, `-13`: a hang with the workaround installed** (the user restarted from the shell, boot reason `PowerKey`, no log). The journal is as in a good restart up to
  `systemd-shutdown`. Likely (inference): a disk was still writable, and the old `restart-fix` then chose the normal restart, which can hang with the watchdog off.
  A repeat did not hang: not after a fresh start, not after a deep sleep.
- **Changed on 2026-12-25:** `restart-fix` never chooses the normal restart for a writable disk; it writes the disks and running processes to the log, syncs, and restarts.
  `RebootWatchdogSec=30s` (was 10 minutes) and `mtk_wdt.restart_timeout=31` (0330) end a hang. After one, read `/run/buntos/pstore/console-ramoops-0` before the next restart.

  | Test on `-13`, 2026-12-25 | Result, network back after |
  |---|---|
  | 06:41 workaround, and 06:42 after a deep sleep | Good, 27 s and 28 s |
  | 06:44 disk writable on purpose (`rw` in `/run/restart-fix-test`) | Good, 31 s |
  | 06:44 hang on purpose (`hang`) | The watchdog ends it, 85 s |
  | 06:46 normal restart, watchdog on | Good, 28 s |

- **Lead:** with the watchdog on, the normal restart was good each time (`restartlog` or 0330, `-12` and `-13`). All its hangs had the watchdog off.
- **The kernel fix 0282 is not sufficient:** with kernel `-5` a normal restart hung on 2026-12-23 at 21:41.
- **Seen:** after a restart the screen stayed black until the owner used the power button several times, with
  `buntos.lk_bootreason=PowerKey`. The shutdown itself was clean, up to `reboot: Restarting system`.
- **Suspected cause, not proven:** at a restart Linux switches off VCC, a supply of the storage (`ufshcd_wl_shutdown`). The Preloader is on this
  storage, and the tablet stays black. MediaTek's own driver leaves this step out on purpose (comment in
  `ufs_mtk_shutdown`).
- **Fix that did not help alone:** `patches/0027`, kernel patch 0282. It keeps VCC on for a restart only. The code is in the running `-5` (checked in the machine code).
- **Workaround, installed:** `scripts/restart-fix/`, a last step of the shutdown that restarts by SysRq `b` before Linux
  switches off its devices. A restart with an argument (`recovery`, `bootloader`) stays a normal one, because a
  skipped kernel step passes the argument on. For one normal restart: `sudo touch /run/normal-restart`.
- **What the VCC theory rests on:** one good restart with `ufshold`. That can be chance. If it is not, the difference
  is that `ufshold` holds VCC all the time. Without it, Linux switches VCC off and on each time the storage is idle, several times in
  10 s, and 0282 acts only in the shutdown.
- **Lead (user, 21:41):** in the hang the screen was black, but its light was on. So the backlight kept its power and its enable
  signal. Either the reset did not happen, or the first boot stage stopped before it touched them. Not known for the earlier hangs.
- **Lead:** kernel `-4` restarted two times without the hang from the recovery menu, where most drivers are not loaded.
- **Analysis (2026-12-24):** [tb375fc-restart-hang.md](../research/tb375fc-restart-hang.md). Only an *extra* step of the normal
  restart can be the cause, because SysRq `b` works. Most likely (inference): Linux blocks before the display is off. The
  hang never ends because Linux stops the watchdog first. The stock system leaves it on.
- **10 normal restarts on `-13` (2026-12-25, 08:09 to 08:22):** all good, 26 to 29 s until the network is back, boot reason `reboot`. A restart that the
  watchdog ends takes about 85 s, so none of them hung. Five came after a sleep. All were unplugged, at the login screen, without the dock
  (`scripts/restart-fix/normal-restart-test.sh`).
- **Next:** normal restarts from a session in use, and with the dock. If they stay good too, the workaround can go.
- Keep the workaround, and do not offer 0282 to upstream.

| Restart on 2026-12-23, unplugged | Result |
|---|---|
| 19:35 normal | Hangs. So the charger and the dock are not the cause |
| 19:45 normal | Hangs |
| 19:48 fingerprint secure world not loaded | Hangs |
| 19:59 `/sys/kernel/reboot/mode` = `warm` (`SYSTEM_RESET2`) | Hangs |
| 20:18 workaround | Logo by itself after about 9 s, boot reason `reboot` |
| 20:28 normal, `scripts/reset-test/ufshold` holds VCC on | Logo by itself after about 8 s, boot reason `reboot` |
| 21:01 workaround, `-2` to `-4` | No hang |
| 21:03 and 21:08 from the recovery menu, kernel `-4` with 0282 | No hang, boot reason `reboot` |
| 21:39 workaround, `-2` to `-5` | Logo by itself after about 7 s |
| 21:41 normal, kernel `-5` with 0282 | Hangs, boot reason `PowerKey`, empty ramoops as at 19:35 to 19:59 |
| 21:53 workaround, `-5`, dock plugged in | No hang, 16 s from the end of the old log to the start of the new kernel, boot reason `reboot` |

- **Not the cause of the hang:** the watchdog stop, the PMIC drivers and the light sensor hub. They were the same in the last test.
- **Why upstream does not see it (inference):** it has the same code, but Android 14 firmware. Here the firmware is of
  Android 16. The storage chip can be another one too.
- **If it hangs again:** hold Power + Volume Up for 10 s (not tried yet). The PMIC resets on these two keys
  (`long-press-mode = <2>`). The switch-off with Power alone is done by Linux, so it needs a running Linux.
- **Second opinions:** Astra and Neon both named the storage. The tests by Neon led to the cause.

## Wi-Fi stops sending (`TX stalled`)

- **State:** **fixed** in kernel `-18` (patches `0395` and `0396`), installed on 2026-12-25 17:48. Test on the tablet: 600 voice frames (`wifi-pages.sh voice 600`), Wi-Fi answers, all page counts stay 0. Before, 512 stopped it. To do: a day of normal use with 0 `TX stalled` lines.
- **Seen:** 24 times from 2026-12-22 to 2026-12-25, with kernels `-1` (2), `-13` (3), `-14` (18) and `-17` (1): `mt7921soc … TX stalled: none back in 10136 ms, 36 tokens`. The watch restarts the
  firmware, and Wi-Fi is back 4.3 to 9.9 s later.
- **Cause: a wrong page count in the DMA scheduler of the chip, from our driver** (patch 0061 has the queue map of the vendor, but the vendor has three data rings and we have one).
  Each frame of the voice class takes a page from group 0 and gives it back to group 2. Group 0 has 512 pages. After 512 voice frames nothing is sent any more. Only a new
  start of the firmware (watch, sleep, restart) sets the count back.
- **Who sends voice frames:** `sshd` on the tablet (`IPQoS ef cs0`), about 16 for each short session; calls with marked sound (50 a second: 10 s); DHCP and the key exchange, a few an
  hour. Going by the code, also **every** frame of a second interface, for example a hotspot. Not touched: video, normal traffic, SSH through Tailscale, Bluetooth.
- **Evidence:**

  | Source | Result |
  |---|---|
  | 77 register dumps of the firmware in the journal | Pages of group 0 and group 2 are always opposite: 491 and -491 at 16:30, the stall came at 16:38 |
  | Direct SSH logins between the start of the firmware and the stall, `-14` | 28 to 33, in 18 of 18. Never more than 33 |
  | Test 17:28, old map, 30 voice frames | Group 0 from 428 to 458, group 2 from -428 to -458 |
  | The same, all queues in group 0, 650 voice frames | 458 and -458, no change. Wi-Fi went on with 54 pages left |

- **Not the cause:** a scan, a change of the access point, a lost interrupt, the unload of the drivers in a sleep (that one *helps*), patch 0391. The many cases on 2026-12-25 came from our
  own scripts, which logged in every 8.4 s: 31 logins are 4.4 minutes.
- **`0396`:** a scan no longer starts the 10 s of the watch again (on 2026-12-25 17:15 it took 30 s), and the log line has the pages in use. Many pages and few tokens = pages were lost.
  The limit of 10 s stays: nobody has measured how long a healthy firmware can hold frames, and the cause is gone.
- **There is no second fault of "5 minutes".** Wi-Fi worked in that time (24 SSH logins from 10:46:32 to 10:51:36). After the restart `wpa_supplicant` ignores the first access point for 10 s and takes the
  second one. 300 s later its background search (`bgscan simple:30:-65:300`, from NetworkManager) finds the better one and changes back, in less than 1 s.
- **Look at the pages:** `scripts/wifi-pages.sh show` as root on the tablet.
- **Until a kernel with 0395 runs:** `scripts/wifi-pages.sh map one` after each start of the firmware, or `IPQoS none` in the `sshd_config` of the tablet (not tested). The option of the SSH client does not help: the
  tablet's own packets count. For scripts, one open session (`ControlMaster`) is better than many logins.
- **Test of the kernel with 0395:** `scripts/wifi-pages.sh voice 600`. Good: group 0 stays near 0, `Wi-Fi answers`, no `TX stalled` in `dmesg`. The old kernel stops in this test.

## Wi-Fi connects late after a start

- **State:** cause found and prevented (2026-12-25), `scripts/bt-after-wifi/`. `patches/0012` stays as the second line.
- **Cause (proven by tests on `-13`): Bluetooth powers on while Wi-Fi sets itself up, searches or logs in.** Then Wi-Fi hears all networks, but no login gets an answer. It stays
  so until both drivers load again. The same Wi-Fi without Bluetooth logged in each time:

  | Order after both drivers were off | Result |
  |---|---|
  | Wi-Fi, Bluetooth 4 s later (during the login) | Bad, 16 of 16 |
  | Wi-Fi, Bluetooth at once (as BuntOS does it) | Mostly good, bad in 4 of about 137 |
  | Wi-Fi alone | Good, 4 of 4 |
  | Bluetooth while Wi-Fi is on without a login, then the login | Good, 2 of 2 |
  | Bluetooth on, only a new login | Good |
  | Bad state, then the Wi-Fi switch off and on, also with a new start of Bluetooth | Stays bad |

- **Cure:** `buntos-bluetooth.service` waits until `wlan0` is up, 15 s at most (`ExecStartPre`). It counts for a start, a wake-up and each repair.
  30 of 30 loads were good (06:29 to 06:35), both radios ready after 7.5 to 8.6 s.
- **Trap:** the first repair in `deep-sleep wifi` started Bluetooth 4 s after Wi-Fi. It made the fault come back 11 times and looked like a fault that survives a power cycle.
- **Not known:** which part of the chip or firmware blocks it. The vendor calibrates Bluetooth before anything uses Wi-Fi.
- **Seen:** no address for 85 seconds after the start on 2026-12-22.
- **Cause:** on ~15% of boots (upstream: 3 of 22), Wi-Fi stalls in
  `authentication timed out`. `buntos-wifi-boot-kick.service` sleeps 75 seconds,
  then reloads `mt7921soc`, `btmtkbeif` and `buntos-bluetooth.service` if
  `wlan0` has no IPv4 address.
- **Fix in 0012:** the service watches the kernel log and reloads the driver after three
  `authentication timed out`. It does nothing while Wi-Fi is off or no network is saved. It
  still ends after 75 s, so `buntos-slot-keep.service` waits as long as before.
- **Measured on two bad starts:** the old service reloaded at 80 s, address at 89 s. The new one reloaded at 15 s, address at
  25 s. A good start has its address after 11 to 12 s.
- **The limit of three fits here:** the last 13 good starts had no timeout at all, the two bad ones had 7 and 4. A weak network can
  also cause timeouts.
- **Checked without the tablet:** 24 checks with a pretend log and `nmcli`.
- **Still to check:** a start with Wi-Fi off, then
  `journalctl -b -u buntos-wifi-boot-kick`.
- **Cause, 2026-12-24 (inference, not tested):** Wi-Fi and Bluetooth calibrate at the same time after a start. The vendor's driver keeps them
  apart. Kernel patches 0350 to 0352 log an overlap, and `mtk_connsys.serial_cal=1` prevents it (off by default). They compile, but did not run on
  the tablet.
- **No longer needed for the cause:** `scripts/wifi-test.sh`, tests A1 and A2 in the [research](../research/mt6897-wifi.md#tests). 19 good starts in a row prove something at a rate of 15%.

## Missing drivers and hardware limits (upstream + board)

Checked against upstream `buntos-TB375FC` and `mt6897-lenovo-tb375fc.dts` on
2026-12-23, brought up to date on 2026-12-26:

- **Not working yet:**
  - MicroSD card slot (`vmc`/`vmch`, `MSDC 1/2`) and vibration motor (`vibr`),
    both omitted from DT.
  - USB-C headphones and external monitor touchscreens: not tested.
- **Working with quirks:**
  - **USB-C dock:** a **4K@60Hz** external monitor worked with no issues on the
    owner's dock (upstream only held 1440p@60Hz on their dock). Remaining
    upstream limits: a dock plugged in before boot needs replugging (not seen here)
    ([below](#a-dock-plugged-in-before-the-start-is-not-found)), and `mtu3` has a hardware USB
    endpoint cap (mostly relevant with DisplayLink, not needed with DP Alt Mode).
  - **Hardware video decode (`vaapi`):** the V4L2 kernel driver supports
    H.264/HEVC/VP9/AV1, but the packaged `mt6897_va.c` exposes only VP9 (tested in
    Firefox with `media.av1.enabled = false`). Since 2026-12-23 the installed driver offers all four: see
    [below](#video-decode-of-h264-and-hevc). Chromium and Helium:
    [below](#video-decode-in-chromium-and-helium).
  - **Display overlay DMA (`swiotlb`):** see [desktop.md](desktop.md#mouse-input-is-late).

## Rear camera has no driver

- **State:** works since kernel `-13` (2026-12-24 18:43): OV13B10 at `0x36`, frames at 30 fps, ten changes between the two cameras without an error. Nobody has judged a picture.
- **Picture (2027-01-02):** the user calls it extremely noisy and unusable. Cause: for 1280 × 720 the sensor ran at 120 pictures/s, so 8 ms of light at the full gain of 15.5, and the software picture processing read one spot for each output pixel. `camera/patches/0004` to `0006` change both:

  | 1280 × 720, same scene, 2 runs each | Exposure | Mean | Mean / noise |
  |---|---|---|---|
  | 0.7, installed | 8 ms | 31 and 32 | 2.6 and 2.7 |
  | 0.8 with patches | 33 ms | 83 and 83 | 15.9 and 15.7 |

  Only numbers: nobody has looked at the new picture. The graphics chip needs 18 ms for a picture, before 9 ms.
- **Next step:** the user judges the new picture, then the focus motor (`TB375FC_REAR_LENS`) and the colours.
- **In the code:** kernel patches 0320 to 0327 and libcamera patch 0003, on branch `job/camera` of `source`.
- **Front camera:** `seninf` leaves the rear camera out if its driver did not probe, so the front camera and face unlock work without it.
- **Missing:** autofocus, a tuning file for the colours, the flash light.
- **Details, all test steps and open points:** `docs/research/tb375fc-rear-camera.md`.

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

## Video decode in Chromium and Helium

- **State (2026-12-25 10:11):** installed for Chromium 156, and the code is in `tablet` of `source/`. Helium 0.23.4.1 is installed too.
  The user played YouTube and changed the quality: good. Music with a dark screen passes (`scripts/music-power/chromium-dark.sh`): the next track starts by itself, its
  hardware decode begins in the dark, no reset.
- **`HW busy now` is fixed (2026-12-25 11:35, commit 85a422e, installed).** Cause, reproduced with `vaapi/session-test.py`: the decoder has one session, and a paused or ended
  video that stays on the page kept it. A new player that opens before the old one closes was not the cause. Now a video at rest for 0.5 s gives its session away, and the driver
  reads its stream since the last key frame once more when it goes on (0.2 to 0.6 s in 4K). If another video plays then, the driver decodes in software up to the next key
  frame that finds the decoder free.
  - Tested: 149 mock cases; on the tablet all pairs of codecs, 4K pairs, a size change while another video plays, seeks and quality changes, in Chromium, Helium and Firefox.
  - **Since 13:12 (commit 95a7327):** after 10 s without a picture a video gives the decoder back by itself. A paused video cost 25 to 40 mA and kept other programs
    from the decoder; now the decoder is `suspended` 10 s after the pause. The driver also looks at the built-in screen before each start: if it is off, the video plays in
    software, because a decoder that gets power then can reset the tablet. That covers a video on an external screen with a closed cover (tested only with a file that says "off").
  - Limit: with more than 400 pictures or 64 MB since the last key frame, a paused video keeps its session.
  - Trap: `dlopen` with `RTLD_DEEPBIND` in a driver crashes Chromium, because Chromium brings its own `malloc()`.
- **Test of the driver with the review fixes, on the tablet, before the install:** all four codecs in hardware up to 2160p, with seeks, at most 1 dropped frame at 2160p.
  Quality changes 720p to 2160p and back: 20 of 20 seeks good. Stills against software: VP9 69 dB, AV1 71 dB, H.264 differs only in colour. Firefox: all four.
- **Trap, test in Firefox:** its sandbox cannot read a driver in a home folder. It then says `va_openDriver() returns -1` and decodes in software. Put a test driver into a
  folder in `/usr/lib/aarch64-linux-gnu/`.
- **Trap, Chromium over SSH:** without `XDG_SESSION_TYPE=wayland` it looks for X11 and ends. Take the variables from the environment of `bunt-shell`.
- **Left as it is:** a stream that mixes imported surfaces of different layouts ends in an error, and the browser goes on in software.
- **Result:** Debian's Chromium 156 and Helium 0.23.4.1 (engine 159) use `VaapiVideoDecoder` for H.264, HEVC, VP9 and AV1, 480p to 2160p. The
  decoder writes into the memory of the browser, without a copy (854×480 H.264 is copied).
- **What it needs:** the changed `mt6897_va.c`, and the option `--render-node-override=/dev/dri/renderD128`, because Chromium looks only at PCI GPUs.
- **What was changed in the driver:** Chromium exports a surface before the first picture and never waits for a frame. Such a surface now owns its
  memory (a buffer of the GPU), and `vaEndPicture()` waits for the frame. AV1 data may come before its parameters. Exported memory can come back as
  a new surface.
- **CPU time of all browser processes in 1 s of play, Chromium, videos with 60 frames/s:**

  | Video | Hardware | Software |
  |---|---|---|
  | VP9 1080p | 511 ms, 8 of 509 dropped | 1631 ms, 8 of 444 |
  | AV1 1080p | 524 ms, 3 of 506 | 1338 ms, 3 of 445 |
  | H.264 1080p | 525 ms, 7 of 441 | 1402 ms, 4 of 447 |
  | VP9 2160p | 503 ms, 2 of 507 | 2491 ms, 4 of 447 |
  | AV1 2160p | 516 ms, 2 of 500 | 1727 ms, 3 of 444 |
  | H.264 2160p | 501 ms, 2 of 443 | not measured |
  | HEVC 2160p | 495 ms, 2 of 502 | does not play: Chromium has no software decoder for HEVC |

  One run each, synthetic video of 9 to 35 Mbit/s, on battery. Power use was not measured.
- **Seek and change of quality:** a local page with Media Source, as video sites use it, goes 720p, 1080p, 1440p, 2160p, 720p while it plays, then seeks
  5 times. All four codecs pass in Chromium, VP9 and AV1 in Helium.
- **Pictures:** stills of hardware and software decoding are the same for VP9 and AV1 (69 to 73 dB). H.264 differs only in colour, see the next point.
  HEVC was looked at only.
- **Known fault, small colour shift:** the browser converts normal HD video (BT.709) with the BT.601 matrix. Pure red `ff0000` becomes `e70006`. The
  value is fixed in Chromium (`native_pixmap_egl_binding.cc`, also in 159) and applies to each Linux computer that decodes this way. No option
  changes it.
- **Falls back to software and plays:** 10-bit AV1 and H.264, interlaced H.264. 10-bit HEVC does not play.
- **One video at a time:** the decoder takes one session. A second video, also one in another browser, is decoded in software. HEVC then fails.
- **Sandbox:** Chromium starts its GPU process without a sandbox when Mesa already has threads. That is so on this tablet, with or without video. So the
  browser can open `/dev/video0`, and needs no rule for it. If a later version turns the sandbox on, hardware decode stops.
- **YouTube: not tested.** It asks a new profile to sign in ("confirm you're not a bot").
- **Before daily use:** `bunt-comp` must know the browsers: `DECODES_LATER` in `comp/src/media.rs` gets `"chromium"` (installed; 398 of 398
  unit tests pass). Both browsers have the MPRIS name `chromium.instance<pid>`. Electron apps have it too, so T3 Code with a video keeps the display hardware on.
- **Repeat the test:** `browser-test.py` in `source/bsp/lenovo-tb375fc/vaapi` names the decoder for each video, always with `--need-panel` on the tablet.
  `mock/test.sh` there compares all codecs with a software decoder, without the tablet (55 of 55 pass).

## 4K AV1 at 60 fps drops frames when the decoder saves power

- **State:** **open** (2026-12-28). It does not happen with the installed modules. The decoder modules that save power
  ([screen-on-power.md](screen-on-power.md#a-video-holds-the-memory-at-its-top-level)) avoid it with a rule: a picture above 2560x1600 pixels keeps the
  old settings, so 4K saves nothing.
- **Seen:** Helium in fullscreen, 3840x2160, 60 fps, 50 Mbit/s, a synthetic video of 2 s in a loop, stages of 15 s:

  | Modules and settings | Dropped frames |
  |---|---|
  | Installed modules | 1 of about 5090 (6 stages) |
  | Memory below its top level, CPUs in deep idle states | 15 of 826, later 13 of 836 |
  | The same modules with the rule | 11 of about 5100 (6 stages, at most 0.8 %) |

- **Only AV1:** H.264 and HEVC at the same size and rate dropped at most 1 of about 900 with the power settings.
- **The frames are right:** each one is the same as with software decoding, also with three CPUs that copy memory. Only the time is late.
- **Cause:** not known. The mean speed is enough: 112 to 115 frames/s with the power settings, 121 to 125 without. Two suspects, not separated yet:
  the slower memory (`hold_memory`), and the late answers of CPUs in deep idle (`cpu_latency_us`). The restart of the 2 s loop can matter too.
- **Next:** load the test modules (`~/buntos-build/video-power/load2.sh new`, needs the user's yes) and set `big_picture` to 99999999. Then:
  1. `hold_memory` 1 alone, then `cpu_latency_us` 100 alone. The one that ends the drops is the cause.
  2. The same with a video of 30 s or more, and with a real 4K AV1 video.
  3. Keep only that setting for large AV1 pictures, so 4K saves power again.

## AV1 pictures are cut into shifted bands at some widths

- **State (2026-12-29):** the kernel fix is in the running kernel `-22` and is right. **The VA-API driver without `0007` (and with `0032`) is installed since 17:58,** from `~/buntos-build/av1-k22/`:
  48 of 48 frames are the same as in software at 360×640, 480×854, 608×1080, 720×1280, 854×480, and at 1080×1920, 1280×720 and 1920×1080 (`test.sh`), with no software way and no kernel message. Back: `sudo ~/buntos-build/av1-k22/install.sh undo`, also before a return to `-21`. The user confirms Shorts, and `patches/0146` takes the software way out of `source/` again.
  1. **VA-API driver** (`patches/0107`, taken back by `0146`): decodes AV1 of these widths in software. No longer installed (md5 `cdb62f7e`).
     Way back: `sudo ~/buntos-build/vaapi-av1/install.sh undo`, then close and open the browsers.
  2. **Kernel** (`patches/0108`, kernel patch 0440): the real fix. In kernel `-22`, tested on the tablet.
- **What it looks like:** bands of 32 lines, each one moved further to the left, and green at the bottom.
- **Cause:** for AV1 the firmware writes its 16×32 blocks with a width rounded up to 16 pixels, but reports a buffer width rounded up to 64. `vdec_detile()` in
  `mt6897-vdec.c` (kernel patch 0222) uses the reported width. At 720×1280 it reads 768 pixels for each row of blocks where the memory holds 720.
- **Which videos:** AV1 whose width gives another number when rounded up to 64 than to 16. Upright videos mostly, and 854×480. Widths of 1280, 1920, 2560, 3840 and 1080 are right.
- **Measured** (`ffmpeg` with VA-API against software, `testsrc2`, 12 or 24 frames). The last column reads the first wrong frame again with the width rounded up to 16:

  | AV1 size | Reported width | Real width | Hardware frames | Blocks right after the correction |
  |---|---|---|---|---|
  | 360×640 | 384 | 368 | wrong | 1612 of 1612 |
  | 480×854 | 512 | 480 | wrong | 3012 of 3012 |
  | 608×1080 | 640 | 608 | wrong | 4876 of 4876 |
  | 720×1280 | 768 | 720 | wrong | 6756 of 6756 |
  | 854×480 | 896 | 864 | wrong | 3016 of 3016 |
  | 1080×1920 and 1280×720 | 1088 and 1280 | the same | exact | not needed |

  VP9, HEVC and H.264 are exact at 720×1280 and 1080×1920. So the browser and the VA-API driver are not the cause.
- **Kernel fix:** `vdec_detile()` reads the rows of blocks with the crop width rounded up to 16, and writes lines of the reported width as before. The crop
  rectangle holds the exact frame width for AV1 (checked at 360, 608, 720, 854 and 1080). On three real wrong frames of 720×1280 the formula gives each comparable
  block back, luma and chroma.
- **After the kernel is installed:** revert the commit of `0007`, build the VA-API driver and install it. Otherwise these videos stay in software. Then test AV1 at 360×640,
  480×854, 608×1080, 720×1280 and 854×480 with `ffmpeg` against software: each frame must be the same.
- **Tests of the VA-API driver:** `ffmpeg`, 12 or 24 frames each: AV1 at the five wrong sizes, AV1 1080×1920 and 1280×720, and VP9, H.264 and HEVC at 720×1280 are all exact.
  Helium with an empty profile, AV1:

  | Video | Installed driver | New driver |
  |---|---|---|
  | 720×1280 | Shifted bands, 1008 ms CPU per second | Right, 1310 ms |
  | 1080×1920 | 522 ms | 477 ms |
  | Media Source, 1080×1920 and 720×1280 in turns of 2 s | 528 ms | 731 ms, plays through |

  Seeks work at both sizes. YouTube Shorts in Helium: good, checked by the user. Not tested: Firefox.
- **Trap:** do not just refuse the context. At the start of a video Chromium then uses its own decoder, but at a change to such a size it stops with
  `PIPELINE_ERROR_DECODE`. Chromium opens the driver anew for each size, so the driver does not know that a video was playing (`d->ended` is lost).
- **Not explained:** short test files sometimes lose their last 1 or 2 frames with `Failed to sync surface: invalid VASurfaceID`, with VP9 too. The frames that come out are right.
- **Not possible in hardware:** 1440×2560, because the driver allows 2176 lines at most.

## 10-bit video: HEVC, VP9 and AV1 work

- **State (2026-12-30):** **fixed and installed** (module and VA-API driver, `scripts/video-10bit/install.sh`, undo there). `mpv`, Helium and Firefox play 10-bit HEVC, VP9 and AV1 in hardware. **Open:** the
  patches must go into the next kernel package and the package `buntos-tb375fc-vaapi`.
- **Seen:** `mpv --hwdec=v4l2m2m-copy` with a 10-bit HEVC file (Main 10, 1080p50) shows no picture and has to be killed. 8-bit H.264 plays in hardware. Without `--hwdec`, `mpv` decodes on the CPU
  and plays both.
- **Kernel log:**

  ```
  mt6897-vdec: picture 1920x1080 in 1920x1088, 10 bits, layout 0, format MT2T, sizes 2611200 1305600: not handled
  mt6897-vdec: command 0xa001: -110
  ```

- **Why it is refused:** the firmware reads the headers and offers frames in `MT2T`, the 10-bit block format of MediaTek. The driver takes only 8-bit `MM21`. So the gap is in our driver.
- **Why it hangs:** only the buffer with the headers comes back as faulty. The next one goes to the firmware, which waits for frame buffers and does not answer. After 3 s the session is dead,
  `vdec_job_ready()` says no for ever, and `poll()` never returns.

**What the five commits do**

1. **0442, a clean refusal:** a stream that the driver cannot do (HEVC with 4:2:2, 4:4:4 or 12 bits, H.264 with 10 bits) puts both queues into the error state: `poll()` gives `EPOLLERR`, `QBUF` gives `EIO`. The same handle can start again.
2. **0443, 10 bits in the kernel:** takes `MT2T` and writes `P010`, with NEON. The same code outside of the kernel is exact against the text of the format, and a 4K frame takes 2.0 ms on a fast core and 5.2 ms
   on a small one (the copy of 8 bits: 1.3 and 2.8 ms). At 1440p and more, 10-bit video counts as a large picture: the memory stays at its top level.
3. **VA-API:** HEVC Main 10 with `P010`. The Mesa driver takes `P010`, `R16` and `GR32` as a dma-buf.
4. **VA-API, VP9 and AV1:** VP9 profile 2, and `P010` for AV1 Main. The bit depth goes into the AV1 sequence header that the driver writes.
5. **VA-API, the last frames:** a program that closes its context while another thread waits for a frame got `invalid VASurfaceID`, although the frame was ready. `ffmpeg` lost the last two AV1 frames in 14 of 20
   runs under load, now in 0 of 20. 8-bit streams had it too.

- **`mpv` needs `--hwdec=vaapi` for 10-bit:** the `v4l2m2m` wrapper of FFmpeg 9.1 does not know `P010`.
- **Software, on purpose:** VP9 and HEVC with 12 bits, H.264 with 10 bits, everything that is not 4:2:0.
- **Tests without the decoder** (`mock/test.sh`): all ways give the frames of a software decoder. `dark` says FAIL for 10 of the 12 streams with 8 bits, with the installed driver too: the frames are right and no
  session begins in the dark, but those streams end before a second session begins, and the script asks for one.

**Measured on the tablet (2026-12-30, kernel `-22`)**

| Test | Result |
| --- | --- |
| Four HEVC Main 10 streams, 720p to 2160p, against software | 402 of 402 frames the same |
| Nine VP9 and AV1 streams with 10 bits, 360p to 2160p | 580 of 580 frames the same |
| Seven streams with 8 bits: HEVC, H.264, VP9, AV1 | 340 of 340 frames the same |
| 2160p VP9 and AV1, 60 frames | 0.58 s and 0.54 s, 0.1 s of CPU time |
| 2160p, 120 frames | 0.69 s and 0.23 s of CPU time; software 1.58 s and 8.5 s |
| `mpv --hwdec=vaapi` in a window, 1080p50 for 7 s with a seek | `p010`, 0 dropped frames, a screenshot is the same as with software |
| 10-bit VP9 and AV1, 1080p, through GStreamer (`v4l2vp9dec`, `v4l2av1dec`) | 60 of 60 frames the same, each |
| Helium, 10-bit HEVC | 1080p50: 1 of 305 frames dropped. 2160p60: 16 of 356 |
| Helium, 10-bit VP9 and AV1, 1080p50 and 2160p50 | no dropped frame of about 300, each |
| Firefox, the same four | VP9 18 and 1, AV1 3 and 7 of about 300 dropped |
| Firefox, 10-bit HEVC | 1080p50: 27 of 300 dropped straight after its start, then 5 to 9 of 300 (8 bits: 0). 2160p60: 13 of 359 |
| HEVC 4:2:2 | `poll()` and `QBUF` give an error at once, then H.264 works on the same handle |

- **The first version of 0442 did not refuse 4:2:2:** the firmware sets `VDEC_HW_NOT_SUPPORT` (`0x4`) and fails the command as well, and the driver looked at the flag only without an error.
- **`mpv --hwdec=v4l2m2m-copy` still hangs** with 10 bits (FFmpeg takes the frames and calls them invalid), and now and then at the end of an 8-bit file, with the installed module too. Use `--hwdec=vaapi`.
- **Not refused:** H.264 with 4:2:2. The firmware only asks for headers (`0x8`), as for a stream that starts in the middle.
- **Interlaced H.264** goes to software in `mpv` with `hwdec=vaapi`, and its deinterlacer works.
- **Film grain of AV1:** the hardware leaves out the noise that such a stream asks for, with 8 bits too. The picture under it is exact.

**Repeat the test** (screen on: hold it with `SetStayAwake`, because it goes off after 2 minutes; no video open in a browser). Files in `~/buntos-build/vdec-refuse/`:

1. `sudo scripts/video-10bit/load.sh new`. It changes the decoder module only and installs nothing: `load.sh back` or a restart goes back.
2. `scripts/video-10bit/real-test.sh` must end with `GOOD` (about 00:00:30).
3. `LIBVA_DRIVERS_PATH=~/buntos-build/vdec-refuse/dri mpv --hwdec=vaapi <10-bit file>`.

**The two files belong together:** with the new VA-API driver and the old module, 10-bit HEVC hangs or fails in a browser. Kernel `-23` and the package `buntos-tb375fc-vaapi` 0.6 have both (installed 2026-12-30).
Test the installed driver with `DRI=/usr/lib/aarch64-linux-gnu/dri scripts/video-10bit/real-test.sh`; steps 1 and 3 above are only for a driver that is not installed.

Build the module again: `scripts/build-chroot.sh 'T=c10 bash $HOME/vdec-refuse/mk22.sh'` (about 00:00:10, the kernel tree for `-22` is in `kbuild/tb375fc/out-22`).

## The kernel start has 0.6 s of tests

- **State:** fixed, both options are in the running kernel (`-21`, checked on 2026-12-26).
- **Cause:** btrfs brings the RAID6 code, which times 8 routines for 68 ms each before the root is mounted (0.42 to 1.03 s in each start).
- **Fix:** `RAID6_PQ_BENCHMARK` off. The kernel then takes the last NEON routine. btrfs has one disk here and never uses it.
- **Same commit: multi-gen LRU on.** It helps when memory is short. It is not now, so expect no gain that you can feel. Not measured.

## Kernel options for memory, scheduling and Tailscale

- **State:** `patches/0010` and `0011` run on the tablet since 2026-12-23, in kernel `7.2.12-tb375fc-5`.
- **zram, on:** `zstd`, 3.86 GB, priority 100. The swap file stays behind it at priority -1. Test: a program with 700 MB of
  program files and a limit of 300 MB. 525 MB fitted in 300 MB, 0 wrong blocks in two passes, and the swap file stayed at 0.
- **uclamp, works, not used:** a burst of work after a pause takes 37 ms without it, 15 ms with a minimum of 512 and 8.5 ms
  with 1024. An app start gains nothing on top of `input-boost`: [desktop.md](desktop.md#apps-open-slowly).
- **connmark, works:** Tailscale sets its own firewall rules: [system.md](system.md#tailscale-cannot-set-its-firewall-rules).
- **sched_ext, not tested:** the option is on, but Debian has no package with `scx_lavd`.
- **0010:** `UCLAMP_TASK` and `UCLAMP_TASK_GROUP`, zram with zstd, `NETFILTER_XT_CONNMARK`.
- **0011:** `SCHED_CLASS_EXT` for `scx_lavd`. It needs BTF, so `pahole` in the build.
- **Checked without the tablet:** `Image` 7.2.12 cross-compiles without a warning. BTF adds
  7 MB. With LZ4, as in `mkimages.sh`, it has 23 MB of the 64 MB that `boot` allows. The code
  of zram and `xt_connmark` compiles.
- **Checked in the builds of `-3` and `-4`:** all options are set, all 1684 modules build, and `scripts/kernel-test/` finds
  0 dangling pointers and no Oops.
- **Not changed:** `PREEMPT=y` and `HZ=250` are already right for this use.
- **Order for zram:** this kernel, then the package `systemd-zram-generator`, then
  `sudo speed/zram-setup.sh install`.
- **Before a restart with a new kernel:** build the `fingerprint` and `spmlog` modules again, with the new configuration. The builds
  in `out-3/` on the tablet have the old one: [power.md](power.md#step-6-the-test-kernel).

## A dock plugged in before the start is not found

- **State:** not seen on this tablet. On 2026-12-23 (kernel `-5`, restart with the workaround) the dock was found without a new plug-in:
  4K monitor and USB devices. The workaround `0026` stays off. Not tested: a cold start, and a restart without the
  workaround.
- **Log of that start:** the port toggles at 9.4 s, sends a hard reset at 9.9 s, and the dock asks for a data role swap at
  11.1 s. The tablet accepts it and is then USB host. No `Data role mismatch`.
- **Cause (inference):** the dock keeps its role as USB device over the restart. Linux starts as
  USB device too. Its answer to that, error recovery, should open the CC pins, but on this port
  it keeps its resistor (Rd) on them. So the dock sees no detach and keeps its role.
- **If it occurs:** read the log one time only (a read empties it), before you unplug the dock:
  `sudo sh -c 'cat /sys/kernel/debug/usb/tcpm-*/log' | grep -E 'mismatch|HARD_RESET|TOGGLING'`.
  `Data role mismatch` supports this cause.
- **Then:** a workaround without a new kernel, and a draft kernel patch that is off by default
  (`patches/0026`). Both cut the power of the dock for about a second: with an empty
  battery the tablet turns off. Both worked in a model only. Steps, risks and the other
  causes: [research](../research/mt6375-preboot-dock.md).

## The pen does nothing on the desktop

- **State:** `patches/0018` and `0019`, installed on 2026-12-23. The user draws with the pen (2026-12-25). Its pressure is random: [desktop.md](desktop.md#fast-pen-lines-have-gaps).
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
