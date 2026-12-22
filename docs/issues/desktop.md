# Desktop issues

## Window resize is not smooth

- **State:** open. The first fix was rejected.
- **Seen:** the user reports that resizing windows is janky. The app was not
  recorded.
- **Ruled out:** the GPU ran at full speed and the compositor used 20–60% of one
  core during a resize.
- **Rejected fix:** `patches/rejected/`, branch `resize-pacing`. It sent the next
  size only after the app had drawn the last one. The idea was that apps fall
  behind and draw old sizes. Measured in two VMs (3-second drag, software
  graphics, 3 runs):

  | WordCraft | Original | With the fix |
  |---|---|---|
  | Sizes sent | 795–818 | 130–135 |
  | Sizes drawn | 373–419 | 130–135 |
  | Median time between sizes | 7–8 ms | 23 ms |
  | Last size after release | 10–16 ms | 3–8 ms |

  The original has no backlog, so the fix removes smoothness and gives nothing
  back. A plain GTK app showed no difference.
- **Next:** record a resize on the tablet with `WAYLAND_DEBUG=1`, in the app that
  the user names. Ardia, the first app with this fault, is removed.

## Mouse input is late

- **State:** better since the GPU limit was removed; not solved.
- **Seen:** libinput reports `event processing lagging behind by 23–55 ms`. Still
  in the log after the change (34 ms).
- **Meaning:** the compositor's main thread was busy for that long. This is the
  best lead for the resize problem.

## Apps open slowly

- **State:** installed on 2026-12-22 (`input-boost`). The user has not said yet if
  it is fast enough.
- **Cause:** new work starts on the small cores at a low clock, and the governor
  needs time to react. This kernel has no uclamp.
- **Fix:** [`speed/input-boost.c`](../../speed/input-boost.c) raises the minimum
  clocks for 1.5 seconds after a key, a button or the start of a touch.
- **Measured** (time to the first window, median of 6, interleaved runs):

  | App | Without | 2.2 GHz (installed) | 2.8 GHz |
  |---|---|---|---|
  | Files | 1497 ms | 894 ms | 817 ms |
  | Text Editor | 1144 ms | 663 ms | 627 ms |

- **Cost:** 1.4 MB memory and no CPU time in 20 seconds idle. Its effect on the
  battery was not measured.
- **Renderers, with the boost:** `gl` 862–871 ms, `cairo` 824–836 ms, `vulkan`
  1216–1478 ms (Files). `gl` is already the default.
- **Tried:** an app that already runs opens a window in about 200 ms. Files ends
  itself after less than 40 seconds idle, so nothing was installed for this.
- **Not measured:** the settings page of T3 Code, which the user named first.
- **Next:** measure T3 Code settings, then find where the remaining 600–900 ms go.
