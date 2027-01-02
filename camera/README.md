# Cameras for normal apps

`buntos-libcamera0.8`: libcamera 0.8 of Debian with our patches, in `/opt/libcamera-0.8`. PipeWire in Debian needs 0.8. The face
recognition keeps its own 0.7 (`buntos-libcamera`, `/opt/libcamera`).

| File | What |
|---|---|
| `patches/0001` to `0003` | The cameras of the tablet, the same as in `bsp/lenovo-tb375fc/libcamera` of `source` (0003 needs a fuzz) |
| `patches/0004` to `0006` | Less noise: expose 1/30 s, use at least half of the sensor, average when scaling down |
| `build.sh`, `package.sh` | Run in the chroot with `scripts/build-chroot.sh`. They expect the patched source in `~/buntos-build/camera-apps/lc08` |
| `noise.py`, `n.sh` | Noise as numbers, from two pictures of a scene that stands still. No picture stays |
| `rig/run.sh <script>` | A hidden screen with its own PipeWire and the real cameras: `list.sh` cameras, `snap.sh` GNOME Camera, `sign.sh` sign in the menu bar, `idle.sh` next to the face recognition, `browser.sh` web page, `installed.sh` all of it with the installed files |
| `mesa-share-texture.patch` | For Mesa 26.3.0-rc3, not installed: textures that GTK can share ([desktop.md](../docs/issues/desktop.md#normal-apps-do-not-see-the-cameras)) |

- **Trap:** when Debian moves to libcamera 0.9, PipeWire no longer finds our library, and apps lose the cameras. Build again for 0.9 first.
- **Trap:** the apps in the rig come unpacked from the Debian packages (`~/buntos-build/camera-apps/apps`). Without `rig/env.sh` the
  permission store in the rig is the real one of the user.
- **Trap:** do not strip `ipa_softisp.so`: its signature covers the file.
