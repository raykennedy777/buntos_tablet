# Remote jobs (no tablet needed)

Self-contained optimization, driver, and tooling tasks that can be implemented
and verified offline in the cloud without access to the tablet.

## Shared rules for all jobs

- **Pull `main` first** and work in a clean branch/worktree; rebase on
  `origin/main` before pushing.
- **Upstream target:** `https://github.com/blackmallangcow/buntos-TB375FC`
  (`main`, currently `aa0831c`). Do **not** push or open issues upstream.
- **Patches for `source/`** go into `patches/to-apply/` as `git format-patch`
  files with `Signed-off-by:` and headers matching upstream `CONTRIBUTING.md`.
  Check every patch with `git apply --check` on top of upstream `main` plus any
  earlier patches in `patches/to-apply/` that touch the same file.
- **Keep each job small, reversible, and tested offline** (`cargo test`,
  `gcc -Wall -Wextra`, `sh -n`, `python3 -m py_compile`, `ROOT=<tmp>` dry-runs).
  Do **not** mark anything as tested on hardware—leave a short "Tablet check"
  note instead.
- **Patch-numbering note:** Upstream PR #65 took kernel patch number `0277`
  (`0277-usb-mtu3-power-port-0-on-again-after-a-sleep-without-a-gadget.patch`),
  so new kernel patches should plan to sit after `0277` (`0278+` once `source/`
  is rebased).

## State (2026-12-23)

All 17 jobs are finished in the cloud. "On the tablet" means installed, not checked. The checks are in
the linked issue file.

| Job | Result | On the tablet | Details |
|---|---|---|---|
| 1 Sound events | `to-apply/0011` | yes, idle CPU 3.6% → 0.8% | `issues/power.md` |
| 2 Window halves | `to-apply/0019` | yes, works for the user | `issues/desktop.md` |
| 3 Kernel options, rebase | `to-apply/0012`, `0013`, `rebased/0001` to `0003` | no | `issues/kernel.md` |
| 4 Cursors drawn by apps | `to-apply/0017` | yes | `issues/desktop.md` |
| 5 Input boost and power modes | `speed/input-boost.c` | no | `issues/desktop.md` |
| 6 H.264 and HEVC | `to-apply/0015`, `0016` | no | `issues/kernel.md` |
| 7 Display DMA | No fix needed there; test plan | – | `research/mt6897-disp-ovl-iommu.md` |
| 8 Diagnosis and zram | `speed/measure/t3-diagnose.py`, `speed/zram-setup.sh` | no | `issues/desktop.md` |
| 9 Wi-Fi at the start | `to-apply/0014` | no | `issues/kernel.md` |
| 10 Files stays loaded | `speed/files-stay.service` | no | `issues/desktop.md` |
| 11 Build flags | `to-apply/0022`, `scripts/cpu-features.sh` | no | `issues/desktop.md` |
| 12 Blur | `to-apply/0018` | yes | `issues/desktop.md` |
| 13 Pen | `to-apply/0020`, `0021` | yes, moves the pointer | `issues/kernel.md` |
| 14 Keyring after a fingerprint | `fingerprint/keyring/`, do not install before its attended test | no | `issues/fingerprint.md` |
| 15 Dock before the start | `rebased/0004` | no | `issues/kernel.md`, `research/mt6375-preboot-dock.md` |
| 16 AV1 | `to-apply/0023` | no | `issues/kernel.md` |
| 17 Mount options, library read | `speed/btrfs-tune.sh`, `speed/vmtouch-pin.sh` | no | `issues/desktop.md` |

On upstream `aa0831c`, apply `to-apply/` in order but leave out `0003` and `0008`, then all of `rebased/`.
This was checked with `git am` up to `0024`. All 379 tests of the compositor pass with it.

Jobs 1, 2, 4, 12 and 13 together were also run in the real compositor and shell in a virtual machine
(software GPU, simulated pen), without `0024`. No bug was found in them:

- Cursors: on the hardware plane at scale 1, 1.25 and 2.25, with the right size and hotspot. 100 moves in
  4 s at 1.25 cost 42 to 44 CPU ticks, before 152 to 154.
- Blur: after 25 to 30 random partial changes, no pixel in the glass differs from a full new blur.
- Pen: see `issues/kernel.md`, also for a crash in GTK.
- Not covered: the Mali GPU, the real display planes, 120 Hz, the real pen, sleep, a console switch.

---

## Job 1 — Replace `bunt-shell`'s 3-second PipeWire poll with event monitoring

- **Why:** `shell/src/sound.rs` spawns `wpctl` and `pw-dump` every 3 seconds
  continuously, burning ~3.6% of a CPU core idle (`docs/issues/power.md`).
- **Target:** Upstream `shell/src/sound.rs` → `patches/to-apply/`.
- **What to do:**
  - Replace the 3 s `POLL_INTERVAL` timer in `Sound::start()` with an
    event-driven watcher (e.g., a long-lived `pw-mon` or `pactl subscribe` child
    process read on a background thread, debounced by ~100–200 ms, triggering
    `refresh()` only on sink/volume/default-node changes).
  - Avoid adding new Cargo dependencies so offline/locked builds keep working.
  - Handle child exit cleanly (reconnect/restart with backoff; keep an initial
    `refresh()` on start and after PipeWire restarts).
- **Offline verification:** `cargo test -p bunt-shell` (if toolchain available)
  and `git apply --check` on upstream `main`. Add unit tests for the event
  filter/debounce logic.
- **Tablet check later:** Measure idle CPU and wake-ups of `bunt-shell` over
  30 s, and confirm volume keys, menu-bar slider, and Bluetooth audio switching
  still update the UI.

## Job 2 — Add window snapping (Left Half / Right Half / Maximize / Restore) to `bunt-comp`

- **Why:** `bunt-comp` currently has no keyboard half-screen tiling or snap
  shortcuts.
- **Target:** Upstream `comp/src/shortcuts.rs`, `comp/src/windows.rs`,
  `comp/src/input.rs` (plus `settings/src/pages/keyboard/shortcuts.rs` and
  `i18n/*/bunt-settings.ftl` if exposing the shortcuts in Settings) →
  `patches/to-apply/`.
- **What to do:**
  - Add `Builtin` actions for left half, right half, and maximize/restore
    (check existing defaults in `comp/src/shortcuts.rs` to avoid key collisions,
    e.g., `<Control><Alt>Left`, `<Control><Alt>Right`, `<Control><Alt>Return`
    or `<Control><Super>Left/Right/Up`).
  - Compute target rectangles from the active output's usable work area
    (excluding menu bar and Dock, matching `comp/src/panels.rs`), and remember
    each window's pre-snap geometry so repeating the shortcut or unsnapping can
    restore it.
  - Ensure the patch applies cleanly on top of `patches/to-apply/0009`.
- **Offline verification:** Unit tests for shortcut parsing/no-conflict checks
  and snap rectangle math (`cargo test -p bunt-comp`), plus `git apply --check`
  after `0009`.
- **Tablet check later:** Test snapping GTK4, Foot, Helium, and T3 Code windows
  on both the built-in 2944×1840 panel and an external 4K@60Hz dock monitor.

## Job 3 — Kernel config optimization fragment + rebase prep

- **Why:** Enables kernel features currently missing on `7.2.12-tb375fc-2` that
  directly target burst latency, RAM efficiency, and Tailscale (`docs/issues/desktop.md`,
  `docs/issues/system.md`).
- **Target:** Upstream `kernel/tb375fc/config/tb375fc.config` →
  `patches/to-apply/`.
- **What to do:**
  - Verify exact Linux 7.2 Kconfig symbols and dependencies, then add a clean
    config patch enabling:
    - `CONFIG_UCLAMP_TASK=y` and `CONFIG_UCLAMP_TASK_GROUP=y` (big.LITTLE task
      placement for `bunt-comp`, `bunt-shell`, and T3 Code)
    - `CONFIG_SCHED_CLASS_EXT=y` (allows testing `scx_lavd`)
    - `CONFIG_ZRAM=m` and `CONFIG_ZRAM_BACKEND_ZSTD=y` (check if already set in
      the base Debian `forky` config before duplicating)
    - `CONFIG_NETFILTER_XT_CONNMARK=m` (fixes Tailscale `--nfmask` failure)
  - Also audit `CONFIG_PREEMPT` / `CONFIG_PREEMPT_LAZY` and `CONFIG_HZ` against
    upstream's base config and document findings in the commit message (don't
    change them blindly if they risk MediaTek driver regressions).
- **Offline verification:** Verify symbols exist in Linux 7.2 Kconfig and run
  `git apply --check` against upstream `main`.
- **Tablet check later:** Build into the next Mac kernel alongside Step 6 sleep
  (after renumbering local kernel patches around upstream's `0277`).

## Job 4 — Hardware cursor scanout for app-drawn custom cursors in `bunt-comp`

- **Why:** Patch `0004` fixed compositor-named cursors (388 → 82 ms CPU/s), but
  custom app cursors (`CursorImageStatus::Surface` in Electron, Chromium, GTK)
  still fall off the hardware cursor plane at `2.25×` fractional scale and force
  full-screen GPU recomposition on every mouse move (`docs/issues/desktop.md`).
- **Target:** Upstream `comp/src/cursor.rs` and `comp/src/udev.rs` →
  `patches/to-apply/` (must apply cleanly after `0004`, `0005`, `0006`).
- **What to do:**
  - Inspect how `CursorImageStatus::Surface` is rendered in `comp/src/udev.rs`.
  - For `wl_shm` cursor buffers whose physical size differs from the scaled
    output size, resample and cache them (keyed by buffer commit/surface +
    output scale) into an `Argb8888` `CursorElement` at exact physical screen
    pixels (`scale = 1`), matching `0004`'s hardware-cursor path.
  - Keep a safe fallback to the existing `WaylandSurfaceRenderElement` for
    non-SHM / animated / oversized cursor surfaces.
- **Offline verification:** Unit tests verifying physical pixel size / hotspot
  math and cache hit/invalidation, plus `git apply --check` after `0004`–`0006`.
- **Tablet check later:** Measure pointer CPU/GPU cost with
  `speed/measure/pointer-cost.py` over a Chromium/T3 Code custom cursor and
  visually inspect pointer sharpness.

## Job 5 — Make `speed/input-boost.c` respect `scaling_max_freq` (`buntos-power-profile`)

- **Why:** Upstream PR #63 (`0b06043`) fixed `buntos-power-profile.service`
  starting at boot. In `power-saver` mode it caps `policy4`/`policy7`
  `scaling_max_freq` to 2.4 GHz, while `speed/input-boost.service` writes
  `scaling_min_freq = 2800000` (2.8 GHz).
- **Target:** `speed/input-boost.c` (in this repo).
- **What to do:**
  - Before writing `scaling_min_freq`, read each policy's current
    `scaling_max_freq` and clamp the boost frequency so it never exceeds
    `scaling_max_freq`.
  - When a policy is actively capped below `cpuinfo_max_freq` (i.e.
    `power-saver` mode), skip the level-2 GPU boost as well so `input-boost`
    doesn't fight `power-saver`.
  - Keep idle CPU time and wake-ups at zero (no extra polling timers).
- **Offline verification:** Compile cleanly with `gcc -Wall -Wextra -O2` and
  add a mock-sysfs test script verifying clamped writes and `power-saver` GPU
  skip.
- **Tablet check later:** Rebuild via `scripts/build-chroot.sh`, install via
  `sudo speed/install.sh boost`, and verify zero `pwrite` errors in `power-saver`
  and `balanced` modes.

## Job 6 — Add H.264 and HEVC decode to `buntos-tb375fc-vaapi` (`mt6897_va.c`)

- **Why:** The MT6897 kernel V4L2 decoder already supports H.264, HEVC, VP9,
  and AV1 up to 4K60, but `bsp/lenovo-tb375fc/vaapi/mt6897_va.c` currently
  exposes only VP9. Adding H.264 and HEVC unlocks hardware decode across Twitch,
  X/Twitter, embedded web video in Firefox, and `mpv --hwdec=vaapi`.
- **Target:** Upstream `bsp/lenovo-tb375fc/vaapi/mt6897_va.c` (and `Makefile` /
  tests if adding serializer tests) → `patches/to-apply/`.
- **What to do:**
  - Use the MIT-licensed `MT6895-Mainline/vaapi-mtk-vcp` implementation
    (already cited in `mt6897_va.c`'s header) as reference, keeping SPDX
    headers and attribution intact.
  - Add `VAProfileH264ConstrainedBaseline` / `Main` / `High` (SPS/PPS Annex-B
    NAL serialization from `VAPictureParameterBufferH264` + B-frame reordering
    handling without deadlocking `vaSyncSurface`).
  - Add `VAProfileHEVCMain` (VPS/SPS/PPS Annex-B NAL serialization from
    `VAPictureParameterBufferHEVC` + B-frame reordering).
  - Add standalone C unit tests verifying that synthesized SPS/PPS/VPS NAL
    bitstreams parse back identically (e.g., via `ffprobe` / reference bit
    vectors).
- **Offline verification:** Compile `mt6897_va.c` with `gcc -Wall -Wextra`
  against `libva-dev`, run the serializer unit tests, and run
  `git apply --check` on upstream `main`.
- **Tablet check later:** Build `buntos-tb375fc-vaapi`, verify with `vainfo`,
  `ffmpeg -hwaccel vaapi`, and Firefox H.264/HEVC playback.

## Job 7 — Research `mediatek-disp-ovl` IOMMU wiring (`swiotlb buffer is full`)

- **Why:** Upstream `mt6897.dtsi` attaches `disp_iommu` only to VDEC (`larb5`)
  and Camera (`larb14`)—`ovl_2l0`, `ovl_2l1`, and `ovl_2l2` have no `iommus`
  property. That forces 21 MB framebuffers above 4 GB / scattered `panthor`
  dmabufs through `swiotlb` (700+ warnings/hour) and likely blocks direct
  scanout (`docs/issues/desktop.md`).
- **Target:** New research doc `docs/research/mt6897-disp-ovl-iommu.md` (in
  this repo, styled like `docs/research/mt6897-suspend-hwv.md`).
- **What to do:**
  - Cross-reference upstream `mt6897.dtsi`, patches `0136`, `0137`, `0210`,
    `0211`, `0250`, and the public OnePlus/OPPO MT6897 GPL kernel sources (cited
    in upstream `docs/tb375fc/video-decode.md`).
  - Document the exact `disp_iommu` LARB and M4U port IDs for `ovl_2l0`,
    `ovl_2l1`, and `ovl_2l2` (plus any SMI larb nodes and clocks/power domains
    needed).
  - Analyze LK → Linux handoff risks (LK leaves dual-DSI scanning out from a
    physical framebuffer; check how `mtk_iommu` handles active display DMA at
    probe so enabling IOMMU does not black out half the screen or fault).
  - Write a step-by-step safe hardware test plan (and check whether a 35/36-bit
    DMA mask alone helps before enabling full IOMMU).
- **Offline verification:** Cite exact file paths, line numbers, and register/DT
  definitions from upstream and public GPL vendor trees.
- **Tablet check later:** Inspect sysfs `dma_mask` / `iommu_group` first, then
  follow the test plan in a separate kernel build.

## Job 8 — One-command tablet diagnostics + `zram` setup scripts

- **Why:** Gives fast, repeatable answers for the remaining T3 Code / `swiotlb`
  hypotheses when back at the tablet, plus MacBook-like compressed RAM (`zram`)
  for 8–12 GB memory headroom (`docs/issues/desktop.md`).
- **Target:** `speed/measure/t3-diagnose.py` (or `.sh`) and
  `speed/zram-setup.sh` (in this repo).
- **What to do:**
  - `speed/measure/t3-diagnose.py`:
    - Runs an interleaved A/B check of `t3-settings.py` normal vs.
      `taskset -apc 4-7` on `t3code` + `bunt-comp` (testing the A510 little-core
      hypothesis).
    - Queries `SystemInfo.getInfo` over `speed/measure/cdp.py` to print
      Chromium's GPU feature status (`gpu_compositing`, `gpu_rasterization`,
      `video_decode`, blocklist entries).
    - Splits `bunt-comp` vs. `t3code` CPU time during the spinner/scroll test
      (extending or wrapping `speed/measure/t3-frames.py`).
    - Prints `/sys/bus/platform/devices/*ovl*/{dma_mask,iommu_group}`,
      `swiotlb` counts from `dmesg`, and root `btrfs` mount options.
  - `speed/zram-setup.sh` (`install` | `undo`, supporting `ROOT=<dir>` dry-run):
    - Checks for `systemd-zram-generator` (tells the user to run
      `apt-get -s install systemd-zram-generator` if absent; never runs `apt`
      automatically).
    - Installs `/etc/systemd/zram-generator.conf` (`zstd`, `min(ram / 2, 6144)`)
      and `/etc/sysctl.d/90-buntos-zram.conf` (`vm.page-cluster = 0`,
      `vm.swappiness = 100`, `vm.watermark_boost_factor = 0`).
- **Offline verification:** `python3 -m py_compile`, `sh -n`, and a `ROOT=<tmp>`
  install/undo round-trip test.
- **Tablet check later:** Run `t3-diagnose.py` once and record results in
  `docs/issues/desktop.md`; install `zram` if desired and log in
  `docs/tablet-state.md`.

## Job 9 — Shorter, event-driven Wi-Fi cold-boot kick

- **Why:** `buntos-wifi-boot-kick.service` sleeps a blind 75 s on every boot
  before checking whether `wlan0` got stuck in `authentication timed out`
  (`docs/issues/kernel.md`).
- **Target:** Upstream `bsp/lenovo-tb375fc/mkosi.extra/usr/libexec/buntos/wifi-boot-kick`
  and `buntos-wifi-boot-kick.service` → `patches/to-apply/`.
- **What to do:**
  - Read upstream's `wifi-boot-kick`, `buntos-wifi-boot-kick.service`, and
    `buntos-slot-keep.service` to verify ordering guarantees (upstream relies on
    `buntos-slot-keep.service` not firing too early in boot).
  - Keep `buntos-slot-keep.service`'s boot-health wait intact, while checking
    `wlan0` earlier (e.g., polling up to ~20 s or kicking right away when
    repeated `authentication timed out` events appear while a known profile is
    connecting, without kicking when Wi-Fi is intentionally off or no saved
    network exists).
- **Offline verification:** `sh -n`, mock tests covering: (a) fast connect
  (no kick), (b) auth timeout (early kick), (c) Wi-Fi disabled / no saved
  network (no kick), plus `git apply --check`.
- **Tablet check later:** Test cold boot with Wi-Fi on and with Wi-Fi off.

---

## Batch 2 (additional cloud-doable jobs)

## Job 10 — Keep GNOME Files (Nautilus) resident (`speed/`)

- **Why:** `docs/issues/desktop.md` measured Files opening in ~200 ms while
  already running vs. ~411–894 ms on cold start, because Nautilus exits after
  ~40 s idle.
- **Target:** New user unit / helper script under `speed/` (plus `install-user.sh`
  integration with `undo`).
- **What to do:**
  - Investigate whether `nautilus --gapplication-service` (or a tiny GLib/D-Bus
    hold or systemd user service) keeps Nautilus resident with zero idle CPU
    and zero wake-ups while still stopping `gvfs-afc-volume-monitor.service`
    (which wakes once per second).
  - Keep it cleanly toggleable via `speed/install-user.sh` (`install` / `undo`)
    and make sure it supersedes or cleanly cooperates with `speed/files-ready.*`.
- **Offline verification:** `sh -n`, `systemd-analyze verify` (if available), and
  unit/script dry-run tests.
- **Tablet check later:** Measure warm/idle RAM, idle wake-ups over 20 s, and
  time-to-first-window after >60 s idle.

## Job 11 — Safe ARMv9 targeted build flags (`buntos-mesa`, `bunt-comp`, kernel)

- **Why:** Debian `forky` builds all packages for generic `armv8-a` (2013
  baseline), leaving ARMv9 features of the MT6897's Cortex-A715 + Cortex-A510
  cores unused on the hot rendering/compositing path (`docs/issues/desktop.md`).
- **Target:** Upstream `bsp/lenovo-tb375fc/mesa/build.sh`, `comp/` Cargo
  release profile (or build wrapper), and optional kernel Clang ThinLTO/arch
  flags → `patches/to-apply/` (or build scripts in this repo).
- **What to do:**
  - Use **`-march=armv9-a -mtune=cortex-a715`** (and Rust
    `-C target-feature=+v9a` / ThinLTO) rather than A715-only CPU targets, so
    threads scheduled onto Cortex-A510 little cores never hit `SIGILL`.
  - Check exact compiler versions in the Lima build VM / Debian `forky` for
    flag compatibility (`gcc`/`clang`/`rustc`), and keep flags easily
    toggleable via an env var for clean A/B benchmarking.
- **Offline verification:** Verify flags compile a small ARM64 test binary /
  check against GCC/Clang/Rust target feature tables, plus `git apply --check`.
- **Tablet check later:** A/B benchmark Text Editor / Files / T3 Code startup
  and frame times before and after on real hardware.

## Job 12 — Cache or downsample background blur in `bunt-comp`

- **Why:** `bunt-comp` runs real-time GPU blur behind translucent shell surfaces
  (`comp/src/blur.rs`, `comp/src/udev.rs`) at 2944×1840 @ 120 Hz. Re-blurring
  on every frame even when nothing behind the glass changed wastes GPU cycles
  and memory bandwidth.
- **Target:** Upstream `comp/src/blur.rs` and `comp/src/udev.rs` →
  `patches/to-apply/` (check overlap with Job 4 on `comp/src/udev.rs`).
- **What to do:**
  - Inspect `comp/src/blur.rs` and `comp/src/udev.rs` to see when blur passes
    run and what downsample scale/passes are used.
  - Skip recomputing the blurred backdrop texture when the damage below a
    blurred region is empty, and/or evaluate a lighter downsample factor while
    preserving visual quality.
- **Offline verification:** Unit tests for damage-intersection / cache
  invalidation (`cargo test -p bunt-comp`) and `git apply --check`.
- **Tablet check later:** Measure GPU Mcycles/s with `speed/measure/gpu-users.py`
  with the Dock, Control Center, and app drawer open at 120 Hz.

## Job 13 — Active pen (`wp_tablet_v2`) support in `bunt-comp`

- **Why:** Upstream's kernel already reads the Lenovo Tab Pen Plus (position,
  pressure, tilt, hover at 120 Hz), but `bunt-comp` does not expose
  `zwp_tablet_manager_v2` to apps yet (`docs/issues/kernel.md`).
- **Target:** Upstream `comp/src/` (Smithay tablet input + `state.rs` +
  `input.rs` + `udev.rs`) → `patches/to-apply/` (check overlap with Jobs 2/4/12).
- **What to do:**
  - Read upstream `docs/tb375fc/pen-investigation.md` first.
  - Wire Smithay's `TabletManagerState` (`zwp_tablet_manager_v2`) into
    `BuntState` and forward libinput `TabletTool*` events (proximity, axis,
    pressure, tilt, tip, button) to focused Wayland surfaces.
  - Add a clean hook (or note) for dropping the panel from 144 Hz to 120 Hz on
    pen proximity if the user selects 144 Hz (hardware limit: pen stops
    reporting at 144 Hz).
- **Offline verification:** `cargo test -p bunt-comp` with unit tests for
  coordinate mapping/scaling at `2.25×` and `git apply --check`.
- **Tablet check later:** Test pen hover, pressure, tilt, and drawing in a
  Wayland drawing/note app on the tablet.

## Job 14 — Fingerprint keyring auto-unlock PAM/greeter helper (`fingerprint/keyring/`)

- **Why:** The Goodix + KeyMint hardware probe already passed
  (`docs/issues/fingerprint.md`), decrypting test bytes gated by a fresh finger
  match and rejecting replays with `-26`. The login/keyring glue still needs to
  be written.
- **Target:** `fingerprint/keyring/` and `fingerprint/host/` (in this repo).
- **What to do:**
  - Design and implement the clean sealing/unsealing helper and PAM/greeter
    integration (following the constraints in `docs/issues/fingerprint.md` and
    `fingerprint/keyring/README.md`: never commit keys/templates, keep password
    fallback intact, handle missing/invalidated KeyMint blob cleanly).
  - Write thorough automated tests against the simulated sensor / mock KeyMint
    covering: enrol + seal, fresh match + unseal, replay rejection (`-26`),
    and clean fallback to password prompt when enrolment changes.
- **Offline verification:** Build cleanly with `gcc -Wall -Wextra` and pass all
  simulated tests.
- **Tablet check later:** Verify KeyMint key persistence across reboots and
  enrolment invalidation with disposable data (owner consent required), before
  wiring to the real login password.

## Job 15 — Research pre-boot USB-C dock detection (`tcpci_mt6375`)

- **Why:** A USB-C dock plugged in before boot is not detected until unplugged
  and replugged (`docs/issues/kernel.md`).
- **Target:** New research doc `docs/research/mt6375-preboot-dock.md` (and
  optional draft patch if clean and low-risk) in this repo.
- **What to do:**
  - Inspect upstream patches `0096`, `0151`, `0170`, `0171`, `0258`, `0259`,
    `0263`, `0266` and Linux 7.2 `drivers/usb/typec/tcpm/tcpci.c` +
    `tcpci_mt6375.c`.
  - Identify why an already-attached dock at LK→Linux handoff fails to trigger
    CC/VBUS/PD role & DP Alt Mode bring-up on probe.
  - Propose a minimal, safe probe-time re-evaluation fix and test matrix that
    will not regress PPS direct charging (`0176`/`0177`) or suspend charging
    (`0204`/`0205`).
- **Offline verification:** Cite exact patch/driver lines and state-machine
  transitions.
- **Tablet check later:** Test cold boot with dock already connected, plus
  PPS charger and unplugged boots.

## Job 16 — Add AV1 decode to `buntos-tb375fc-vaapi` (`mt6897_va.c`)

- **Why:** Completes all four 8-bit hardware codecs supported by the MT6897
  V4L2 decoder so Firefox can use YouTube AV1 in hardware without setting
  `media.av1.enabled = false`.
- **Depends on:** Job 6 (H.264/HEVC refactor of `mt6897_va.c`).
- **Target:** Upstream `bsp/lenovo-tb375fc/vaapi/mt6897_va.c` →
  `patches/to-apply/`.
- **What to do:**
  - Advertise `VAProfileAV1Profile0` and synthesize valid Sequence Header +
    Frame Header OBUs from `VADecPictureParameterBufferAV1` around the
    `VASliceDataBufferType` tile data for the stateful V4L2 decoder.
  - Handle `show_existing_frame` (analogous to the VP9 handling already in
    `mt6897_va.c`).
  - Add standalone C unit tests verifying synthesized OBUs decode cleanly with
    `ffprobe` / `dav1d`.
- **Offline verification:** Compile with `gcc -Wall -Wextra` against `libva-dev`
  and pass OBU serializer tests; `git apply --check` after Job 6.
- **Tablet check later:** Test `vainfo`, `ffmpeg -hwaccel vaapi`, and Firefox
  YouTube AV1 1440p60/4K60 playback.

## Job 17 — `btrfs` mount tuning & optional `vmtouch` library-pinning scripts (`speed/`)

- **Why:** On fast UFS flash + 8 ARMv9 cores, `compress=zstd:1,noatime,discard=async`
  reduces I/O and flash wear, and pinning hot shared libraries (`libgtk-4`,
  `libgallium`, fontconfig cache) avoids cold-start page faults after login.
- **Target:** `speed/btrfs-tune.sh` and `speed/vmtouch-pin.sh` (or user unit)
  in this repo.
- **What to do:**
  - `speed/btrfs-tune.sh` (`check` | `install` | `undo`, supporting `ROOT=`):
    inspects current mount options, safely updates `/etc/fstab` for root btrfs
    (with backup), and cleanly undoes.
  - `speed/vmtouch-pin.sh` / user unit: optional low-memory pin of the top hot
    shared libs/caches after login (checking `vmtouch` availability first,
    never auto-installing via `apt`, with a clear RAM budget cap).
- **Offline verification:** `sh -n` and `ROOT=<tmp>` round-trip tests.
- **Tablet check later:** Check current btrfs mount options first, then test
  cold-start app open times before and after.
