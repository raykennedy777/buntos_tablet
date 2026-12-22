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
- `stocksleep/` is a test module: system sleep in the way of the stock kernel, in 3 stages.
  See the comment at the top of the source. It has no unload; a restart removes it.
- `clkoff/` is a test module: it switches off clocks and PLLs that no driver uses. `insmod` then says
  "No such device", which is correct: nothing stays loaded. The result is in `dmesg`.
- `spm-requests.py` shows who asks the power controller for clocks and voltages, from a
  `state-*` file.
- `hooks/radio-off-test` is a test hook for one sleep: Wi-Fi and Bluetooth off, stage 3 of
  `stocksleep`. See the comment at its top.

The two test modules change the running system. Ask the user before you load one, and
follow the test plan in `docs/issues/power.md`.

For another kernel build `<n>`: `scripts/module-tree.sh <n>`, then `N=<n> sleep/build.sh`.

Install the recorder: `sleep/build.sh`, then copy `sleep-log` to
`/usr/lib/systemd/system-sleep/` and `~/buntos-build/out/spmlog/spmlog.ko` to `/var/lib/sleep-log/<kernel version>/`.
