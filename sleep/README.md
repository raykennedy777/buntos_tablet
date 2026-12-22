# Sleep power recorder

State and next steps: [`docs/issues/power.md`](../docs/issues/power.md).

- `sleep-log` is a systemd sleep hook. For each sleep on battery it writes one line to
  `/var/lib/sleep-log/log` (time, charge, average current, idle entries, wake-up
  interrupt) and one file `state-<time>`: the interrupts and wake-ups of that sleep, then
  the state of the power controller. It keeps the last 30 `state-*` files.
  - It ignores sleeps with a charger: the tablet then wakes each 10 s.
  - It reads the charge from the gauge itself. `charge_now` in sysfs stands still for the
    first 330 mAh after a full charge.
- `spmlog/` is a module that only reads: power controller registers, hardware voter
  and firmware counters, in `/sys/kernel/debug/spmlog/`.

Install: `sleep/build.sh`, then copy `sleep-log` to `/usr/lib/systemd/system-sleep/`
and `spmlog.ko` to `/var/lib/sleep-log/<kernel version>/`.
