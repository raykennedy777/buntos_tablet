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

- **State:** open. Seen once.
- **Seen:** on 2026-12-22 BuntOS finished its shutdown at 22:22:42, and the next
  kernel started at 22:25:31.
- **Known:** the shutdown itself was clean and took a few seconds. The last line
  is `reboot: Restarting system`, so the delay is after Linux.
- **Not known:** if the bootloader was slow, or if the tablet stayed off until a
  key was pressed. The dock was connected.

## Wi-Fi connects late after a start

- **State:** known upstream fault, with a workaround in BuntOS.
- **Seen:** no address for 85 seconds after the start on 2026-12-22.
- **Cause:** the Wi-Fi chip does not answer the first connection attempts.
  `buntos-wifi-boot-kick.service` waits 75 seconds, then reloads the driver.
- **Option:** a shorter wait. Not tried.
