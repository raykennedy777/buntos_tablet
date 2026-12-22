# Sleep power recorder

State and next steps: [`docs/issues/power.md`](../docs/issues/power.md).

- `sleep-log` is a systemd sleep hook. For each sleep it writes one line with time,
  charge and average current to `/var/lib/sleep-log/log`, and the state of the power
  controller to `state-<time>`. It stops after 20 sleeps; delete the `state-*` files
  to start again.
- `spmlog/` is a module that only reads: power controller registers, hardware voter
  and firmware counters, in `/sys/kernel/debug/spmlog/`.

Install: `sleep/build.sh`, then copy `sleep-log` to `/usr/lib/systemd/system-sleep/`
and `spmlog.ko` to `/var/lib/sleep-log/<kernel version>/`.
