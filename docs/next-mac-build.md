# Next work on the Mac: kernel -23 and the video package

**State (2026-12-30): steps 1 to 6 are done, step 7 (copy to the tablet) is open.** Nothing is installed. Until the packages are installed, an update brings the old video files back. Details: [kernel.md](issues/kernel.md#10-bit-video-hevc-vp9-and-av1-work).

1. **Patches in:** done, on `tablet` and `up105b`. `series` ends with 0442 and 0443.
2. **Version of the video package:** `0.6+buntos1`, `patches/0153`. The tablet has the package `0.1+buntos1` with newer files over it.
3. **Export:** done, 0148 to 0153 are new. The bundle has both branches (`tablet` `adde9e5b`, `up105b` `fc004275`).
4. **Kernel `-23`:** built from `up105b`, `PASS` for `dev` and `release`. Its `mt6897-vdec.ko` has the 10-bit code.
5. **Video package:** the driver in it offers `VAProfileHEVCMain10` and `VAProfileVP9Profile2` and has its software decoder.
   `mock/test.sh` with this driver: the frames are right in all 233 runs. 17 runs say `FAIL`, all in the way `dark`: 10 of 12 streams with 8 bits, as before, and all 7 with 10 bits.
   The description of the package still says "8-bit". Correct it with the next version.
6. **Modules for `-23`:** the same 13 as for `-22`.
7. **Hand over:** open. The folder is ready as `~/buntos-build/k23/` in the build VM: both packages, `modules-23/` and `SHA256SUMS`. Copy it to `~/buntos-build/k23/` on the tablet, and check it there with `sha256sum -c SHA256SUMS`. Do not install.

| File | sha256 |
|---|---|
| `buntos-tb375fc-kernel-23_7.2.12-23_arm64.deb` | `dddeb50e2da6161eb230ce4fa9ef97c1e191e1f317fd99cfd40460d11ccf75d2` |
| `buntos-tb375fc-vaapi_0.6+buntos1_arm64.deb` | `8f4f5e58e006a692ff2d1e9fd37b8afac06cba255dd6299a6f96b09c6dbde826` |
| `SHA256SUMS` (these two and the 13 modules) | `3c1315c42327779d3f3396e6cfc66468e059edabcda9c35007bbe0cacdb63915` |

**After that, on the tablet, with the user's yes:** `scripts/install-kernel.sh 23 <folder>` and the video package (simulate with `apt-get -s install` first), a restart, then `scripts/video-10bit/real-test.sh` must end with `GOOD`. Then the row
of the two hand-made files in [tablet-state.md](tablet-state.md) can go. `scripts/video-10bit/install.sh undo` must not run after the video package is installed: it would put the old driver back.

## Left after kernel -22

Two checks on the tablet:

1. **Firefox outdoors** gets a position through the location question ([gps.md](issues/gps.md)).
2. **Pen:** a test without the fallback in `local-overrides.quirks`, then remove it ([desktop.md](issues/desktop.md#fast-pen-lines-have-gaps)).

Done on 2026-12-30: the normal night on `-22` (11 mA) and the long sleep after NPU use (10 mA), both in [power.md](issues/power.md).
