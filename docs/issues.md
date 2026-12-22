# Open problems

## Kernel crash, then a full freeze

- **Seen:** 2026-12-22. Kernel Oops at 19:57:27, full freeze at 20:07:48 when
  Resources was opened.
- **Trace:** NULL pointer at `0x130`, `task_h_load+0x7c` ←
  `select_task_rq_fair` ← `try_to_wake_up` ← `eventfd_write`, process `gdbus`.
- **Cause:** matches a known scheduler bug: `h_load_next` still points to a
  cgroup that was removed ([patch discussion](https://lkml.org/lkml/2025/10/24/371)).
  In our source, `unregister_fair_sched_group()` in `kernel/sched/fair.c` never
  clears the parent's `h_load_next`.
- **Possible trigger:** an SSH root login less than 1 second before the Oops.
  Not proven.
- **Fix:** not written. Get the upstream patch text, add it to
  `source/kernel/tb375fc/patches/`, rebuild the start-up image with the same
  version string so that the modules match, start it in a VM, then write it to
  `boot_b`.
- **Logs on the tablet:** `/var/lib/systemd/pstore/`.

## Window resize is not smooth

- **Cause (likely):** the compositor sends a new size for each mouse event and
  does not wait for the app to draw. Slow apps then draw old sizes after the
  drag ends. The GPU was at full speed and the compositor used 20–60% of one
  core, so neither is the limit.
- **Fix:** `patches/0001-*`. Sends the next size only after the app draws the
  last one, or after 250 ms. All 335 compositor tests pass.
- **Not done:** test in a real session. `scripts/resize-test/` has a slow test
  app and a mouse script for a VM. The fix is not on the tablet.
- **Install:** keep `/usr/bin/bunt-comp` as a backup first. A BuntOS update can
  overwrite the fix.

## Ardia ignores touch

Its Linux window code reads only the pointer and the keyboard. An option is a
compositor change that sends touch as mouse events to apps without touch
support. The user has not chosen it.
