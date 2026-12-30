# Next work on the Mac: kernel -23 and the video package

**State (2026-12-30): not started.** The five patches in `patches/to-apply/` (10-bit HEVC, VP9 and AV1) are tested and installed by hand on the tablet, over the files of two packages. Until they are in packages, an update brings the
old files back. Details: [kernel.md](issues/kernel.md#10-bit-video-hevc-vp9-and-av1-work).

Nothing else goes into this build. Installing and the restart come after it, on the tablet, and need the user's yes.

1. **Patches in.** `git am` the five on `source` branch `tablet`, and the same five on `up105b`. Checked on the tablet: they apply to both without a conflict (git warns about whitespace in 0001 and 0002: that is the patch file inside the patch).
   Done when both branches have 0442 and 0443 at the end of `kernel/tb375fc/patches/series`.
2. **Version of the video package.** In `bsp/lenovo-tb375fc/vaapi/build.sh`, set `package_version` from `0.5+buntos1` to `0.6+buntos1`, as a commit on both branches. The tablet has the package `0.1+buntos1` with newer files over it.
3. **Export.** Delete `patches/*.patch` and export again, delete the five in `patches/to-apply/`, make `source-backup/` again (`AGENTS.md`, "Build"). Done when `patches/to-apply/` is empty and the bundle has both branches.
4. **Kernel `-23`.** `kernel/tb375fc/build.sh all`, start-up images, package ([build.md](build.md), "Kernel" and "Start-up images"). The configuration stays the same. Keep `System.map` of `dev` and of `release`.
   Then `scripts/kernel-test/package.sh` for `dev` and `release`, one after the other. Done when both say `PASS`.
5. **Video package.** `bsp/lenovo-tb375fc/vaapi/build.sh`. Done when the driver in the package offers `VAProfileHEVCMain10` and `VAProfileVP9Profile2`, and `strings` on it does not find `built without`: then it has its software decoder.
6. **Modules for `-23`** that the kernel package does not hold (`scripts/modules-vm.sh 23`): the same ones as for `-22`.
7. **Hand over.** Copy the packages, the modules and a `SHA256SUMS` to `~/buntos-build/k23/` on the tablet. Do not install. Write the sums and the state here, commit, push, and tell the user.

**After that, on the tablet, with the user's yes:** `scripts/install-kernel.sh 23 <folder>` and the video package (simulate with `apt-get -s install` first), a restart, then `scripts/video-10bit/real-test.sh` must end with `GOOD`. Then the row
of the two hand-made files in [tablet-state.md](tablet-state.md) can go. `scripts/video-10bit/install.sh undo` must not run after the video package is installed: it would put the old driver back.

## Left after kernel -22

Two checks on the tablet:

1. **Firefox outdoors** gets a position through the location question ([gps.md](issues/gps.md)).
2. **Pen:** a test without the fallback in `local-overrides.quirks`, then remove it ([desktop.md](issues/desktop.md#fast-pen-lines-have-gaps)).

Done on 2026-12-30: the normal night on `-22` (11 mA) and the long sleep after NPU use (10 mA), both in [power.md](issues/power.md).
