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
