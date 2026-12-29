# Next build on the Mac

What the Mac takes over from the tablet. Delete this file when all of it is done.

**Tried on the tablet on 2026-12-28**, on the branches in `source-backup/` (`up105b` = `4ef59f3`, `tablet` = `b8074bf`), with the 42 patches that waited then. **Tried again on 2026-12-29 with all 45** (`0001` to `0049`, some numbers are free): no conflict on `up105b`. If the
Mac has newer commits on them, or `patches/to-apply/` has more patches, a new conflict is possible.

## 1. Apply the patches

```bash
git -C source switch up105b
git -C source am -3 "$PWD"/patches/to-apply/0*.patch
```

- **`up105b`: all 45 apply without a conflict,** in the order of their numbers. The result is the source that the tablet runs, plus `0001`, the kernel patches and the video driver.
- **Build the kernel and the desktop packages from `up105b`.** Its `kernel/` folder is the same as that of `tablet` after the patches. The commands in `build.md` name `tablet`: use `up105b` in their place.
- **`tablet`: 4 patches stop,** because this older base lacks the update page and `packagekit`. The build does not need this branch, only the export to `patches/` does. In each case keep our new part and leave
  out what belongs to updates:

| Patch | File | Keep |
|---|---|---|
| `0006` | `docs/design/DESIGN-SPEC.md` | Only the new line `v0.6.51` |
| `0013` | `shell/src/main.rs` | `mod overview;`, not `mod updates;` |
| `0018` | `Cargo.toml` | Add `theme/electron-buttons` to the members, not `packagekit` |
| `0031` | `comp/src/dbus.rs`, `settings/src/pages/update.rs` | Not solved on the tablet. Compile and test after it |

- **New since then:** `0047` (selection colour in Helium) and `0048` (Mesa). `0048` needs a new `buntos-mesa` package from `bsp/lenovo-tb375fc/mesa/build.sh`. The patched 26.3.0-rc3 runs in Helium on the tablet; the package is not built yet.
- **Also new:** `0049` (location for apps: question, switch, icon). It changes the shell, the compositor and the agent, so install all four desktop packages.

## 2. Before the kernel build

- **Pull request 17** (GPU speed steps, kernel patch 0450) is open and has never run on a tablet. **It stays out of this kernel (`-22`)**, unless the user decides otherwise: this build has enough that is new.
- New kernel patches: 0430 and 0431 (GPS), 0440 (AV1), 0441 (memory during a video), 0421 (pen). On the tablet, 0441 and 0421 ran as modules. 0440 only compiled.
- The modules that are built outside the kernel need a build for the new number: `scripts/modules-vm.sh <n>`.

## 3. Build, test, install

Follow [build.md, section 5](build.md#5-rebuild-after-a-change), for the kernel and for the desktop packages.

- **Run the tests of the whole workspace.** The tablet tested its source without `0001`, so that patch is not yet compiled together with the others.
- The desktop packages replace the programs that were copied in by hand, and bring what is not installed yet: `0001` (a deleted user goes from the list), `0036` (pull request 19) and the
  login screen part of `0038` (pull request 21).
- `buntos-upower` and the video driver are already on the tablet ([tablet-state.md](tablet-state.md)). Do not put older ones over them.

**Built on 2026-12-29:** `up105b` = `334ec43` (only on the Mac), kernel `-22`, desktop packages `0.1.0+r1149.g334ec4301e29` and `buntos-mesa` 26.3.0~rc3-2, all in `~/buntos-build/k22/` on the tablet. Kernel package: `PASS` for `dev`
and `release`. Desktop: 848 + 470 workspace tests and 93 package tests good. `apt-get -s` for the kernel and the desktop packages removes nothing. `buntos-mesa` was installed apart from the rest. On `tablet`, `0008` probably needs `git apply --index -C1`, as it did on `up105b` (a comment in `series` differs).

**Installed on 2026-12-29 at 17:47** with `scripts/install-22.sh`, without `buntos-mesa`; it runs from the next restart. The user decided to skip the NPU night on `-21`. A long sleep after NPU use stays open: on `-22` it needs one normal night
first for comparison, and `mtk_apu.ko` built again for `-22`.

**After the restart (17:52), good:** `-22` runs, `apuboot: result 0`, `tb375fc-deep-sleep` says "ready" and ended with success, the compositor stays up, no failed service, the same kernel errors as on `-21`. Not tested yet: a sleep, YouTube Shorts, the pen.

## 4. After the installation

0. Location for apps: **installed, with the tile.** `/dev/gpsdl0` is there after the start and GPS has no power. Indoors an app brings `asking`, "once" starts GPS, and it goes off about 30 s after the app (35 s in all). Left: Firefox outdoors gets a
   position through the question.

1. Test a YouTube Short. AV1 is exact with kernel patch 0440, and the driver without the software way (`0007`) is installed on the tablet. If a Short looks right, revert the commit of `0007` on both branches. Keep `0032`.
2. Draw with the pen, then remove its fallback ([desktop.md](issues/desktop.md)).
3. **`buntos-mesa` 26.3.0~rc3-2 is installed** (2026-12-29 18:02). `scripts/maps-flicker/run.sh installed`: `BAD 36 of 236` before, `BAD 0` with it. Helium uses the normal driver again. Left: a new login, a look at Maps, then delete `~/.local/lib/helium-mesa`.
4. Export `patches/` again, delete the patches in `patches/to-apply/`, and make `source-backup/` again.
