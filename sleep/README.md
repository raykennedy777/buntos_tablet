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
  and firmware counters, in `/sys/kernel/debug/spmlog/`. Pass `extra=1` (or write `1` to
  `/sys/module/spmlog/parameters/extra`) to also read `SRCLKEN_RC` (`0x1c00d114..0x148`,
  including UFS sub-ID 13) and `DVFSRC` (`+0x18`, `+0x80`, `+0x5f0`).
- `dvfsstate/` is a module that only reads: what a change of the memory level leaves behind (DVFSRC, power controller, with `dram=1` also the
  memory PLL). Write to `/sys/kernel/debug/dvfsstate/save`, then read `diff`. Plan: [`mt6897-memory-scale-sleep.md`](../docs/research/mt6897-memory-scale-sleep.md).
- `stocksleep/` is a test module: system sleep in the way of the stock kernel, in 3 stages.
  See the comment at the top of the source. It has no unload; a restart removes it.
  (Superseded on kernel `-9`+ by the built-in `mt6897_sleep` driver, patch `0294`.)
- `clkoff/` is a test module: it switches off clocks and PLLs that no driver uses. `insmod` then says
  "No such device", which is correct: nothing stays loaded. The result is in `dmesg`.
  Groups 0–8 match `mask=511`; groups 9 (`peri_ao_disp_pwm1`, bit 9) and 10 (`peri_ao_spi0_bclk`,
  bit 10) are opt-in for the two unused HWV-voted peripheral gates, 11 (`tvdpll`) and 12 (`imgpll`) for the two
  PLLs that the bootloader leaves on.
- `lpmset/` is a test module: it releases the resources that UART3 holds, one at a time, and traces the CPUs into the
  crash log. See the comment at the top. **Danger:** with INFRA released the tablet does not wake, unless
  `apuboot.ko` was loaded before.
- `apuwake/` has two modules. `apuboot` is the cure for INFRA: it starts the AI processor one time, so that it answers the power controller. Load it one time after a start. `apuwake` was the first
  test. **Danger:** never use its `steps=4`, the tablet restarts.
- `usbback/` sets the USB controller and its PHY up again after a sleep with INFRA off. It uses private structures of `mtu3`, so build it from the source of the running kernel.
- `apu-ack.py` shows if the AI processor answers the power controller.
- `infra-step.sh` does one sleep with INFRA off. Always give it a `wake_timer`.
- `prep.sh` sets every switch that passed, after a restart.
- `gauge-series.sh [sleeps] [seconds]`: deep sleeps in a row with the raw charge before and after each. It shows if the gauge counts late.
- `deep/` is the permanent version of `prep.sh`: `deep-sleep` (boot service and sleep hook, only on battery, off after 2 failures in a row),
  `install.sh [undo]`, and `test.sh` with a simulated `/sys`. It needs `spmlog.ko` and `clkoff.ko`, and for INFRA `apuboot.ko` and `usbback.ko`, in `/var/lib/sleep-log/<release>/`.
- `spm-requests.py` shows who asks the power controller for clocks and voltages, plus
  `0x978`/`0x97c` sleep milestones and aborts, `R13`, HWV votes, suspend counter deltas, and
  optional `SRCLKEN_RC`/`DVFSRC` lines, from a `state-*` file. Pass `-` instead of `spm_reg.h`
  to inspect milestones/HWV/stats without the stock header.
- `hooks/radio-off-test` is a test hook for one sleep: Wi-Fi and Bluetooth off, stage 3 of
  `mt6897_sleep` (kernel `-9`+) or `stocksleep.ko`. See the comment at its top.
- `auto-test.sh` is an unattended `rtcwake` + `systemctl suspend` test runner designed to be
  launched detached over SSH (`--detach`) while the tablet is unplugged on battery. It enforces
  USB/battery/inhibitor guards, arms `mtk_wdt` one-shot `sleep_timeout=31` (patch `0295`) only
  for short `<= 20 s` pass/fail sleeps (never for long `soak` runs), aborts on `dmesg` faults,
  and logs `sleep-log` + `spm-requests.py` summaries to `/var/lib/sleep-log/auto-latest/report.log`.
  See `docs/issues/power.md`, "Unattended remote sleep testing".

The two test modules change the running system. Ask the user before you load one, and
follow the test plan in `docs/issues/power.md`.

For another kernel build `<n>`: `scripts/module-tree.sh <n>`, then `N=<n> sleep/build.sh`.

Install the recorder: `sleep/build.sh`, then copy `sleep-log` to
`/usr/lib/systemd/system-sleep/` and `~/buntos-build/out/spmlog/spmlog.ko` to `/var/lib/sleep-log/<kernel version>/`.
