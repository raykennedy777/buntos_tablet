# The hang at a normal restart

Written on 2026-12-24 from source code, the measurements in [kernel.md](../issues/kernel.md#long-gap-at-restart)
and the boot logs of the stock system in the private backup. Nothing here was tried on the tablet.


**Result 1 (2026-12-24 18:23, kernel `-12`, `restartlog` with the watchdog on): no hang.** The log reaches "step 5 reset call", all devices shut down, and the network was back 28 s after it went away. So the running watchdog can be the difference: next, more samples, then one run with `wdt=0` while the user is near.

**Result 2 (18:42, `-12` to `-13`):** the same, no hang, network back after 28 s.

## Conclusion

1. **The cause is not proven.** The most likely one (inference, about 60 %): Linux itself blocks before it switches the
   display off. The reset call then never happens.
2. **A missing step is not the cause.** The workaround (SysRq `b`) skips all steps for the
   coprocessors, storage, display and secure world, and it works. So only an *extra* step of the normal restart can hang.
3. **Why the hang never ends (fact, from code and logs):** Linux stops the watchdog at the start of a normal restart. The
   stock system leaves it on. The firmware (BL31) sets its own time limit of 7.7 s around the reset, but this works only
   with the watchdog on.
4. **Test aid:** `scripts/reset-test/restartlog`. It names the step and the device, and it ends the hang without the power button.
5. **Safety net:** kernel patch 0330, `mtk_wdt.restart_timeout`. A hang then ends after 31 s at most. Off by default. It does
   not remove the cause.

## What a normal restart does and SysRq `b` does not

In this order. SysRq `b` goes directly to step 7.

| Step | What runs on this tablet | Can it wait without a limit? | Vendor driver |
|---|---|---|---|
| 1. Reboot notifiers | Watchdog core (stops the watchdog), `syscon-reboot-mode` (nothing without an argument), firmware loader, others | Yes, a notifier may sleep | The watchdog stays on |
| 2. `usermodehelper_disable()`, `wait_for_device_probe()` | Waits for each probe that still runs | **Yes** | Same core code |
| 3. `cpufreq_suspend()` | Stops the frequency control | Not found | Same core code |
| 4. `device_shutdown()` | For **each** device: its parent's lock, its own lock, `pm_runtime_barrier()`, then the shutdown call, if there is one | **Yes**, at each of the three waits | Same core code, other drivers |
| 5. `migrate_to_reboot_cpu()`, `syscore_shutdown()` | Moves to CPU 0. CPUs are not switched off | Not found | Same core code |
| 6. `reboot: Restarting system`, kernel log saved | | No | Same |
| 7. `machine_restart()` | Interrupts off, other CPUs stopped, PSCI (priority 129), then the watchdog (128) | No. SysRq `b` does it too | Same |

`warm` changes the PSCI call from `SYSTEM_RESET` to `SYSTEM_RESET2`. It hangs too, so the type of the reset is not the cause.

### Drivers with a shutdown call

Built in (they also ran in the good restarts from the recovery menu, where kernel `-4` had no modules):

| Driver | What ours does | Vendor |
|---|---|---|
| UFS (`ufs_device_wlun`, `sd`) | Flushes the cache, puts the storage and the link off, clocks off, VCC off (0282: VCC stays on) | `ufs_mtk_shutdown()` is empty. The comment says that power and clock off are not necessary |
| `mt6315-regulator`, `mt6368-regulator` | Few register writes | The same writes |
| `rtc-mt6685` | `disable_irq()`, then clears an alarm that is set | Clears the alarm each time |
| `gpio_keys` | The same as for a sleep: interrupts off or set as wake-up | Same core code |

Modules (absent in the recovery menu):

| Driver | What ours does | Vendor |
|---|---|---|
| `mediatek-drm` | `drm_atomic_helper_shutdown()`: takes all display locks, waits for a frame, light off, panel off, domains off | Holds the display power around the same call |
| `pwm_bl` | Light off, PWM off | Its LED driver sets the light to 0 |
| `mt6375-charger`, `nu2115_charger` | Boost off, charge control off, switches open | No shutdown call found |
| `tcpci_mt6375` | `disable_irq()`, `cancel_delayed_work_sync()`, chip reset | The same, plus `tcpm_shutdown()` |

No shutdown call and no reboot notifier in ours: SCP, SSPM, VCP, ADSP, GPU, connsys, Wi-Fi, Bluetooth, IOMMU, sound,
touchscreen, keyboard cover, our fingerprint modules. The vendor sends a stop message to SCP and VCP, and it has restart
notifiers for Wi-Fi and Bluetooth.
These are missing steps, so point 2 of the conclusion excludes them.

## Candidates

| | Candidate | Explains | Does not explain |
|---|---|---|---|
| C1, ~60 % | Linux blocks before the display is off: steps 1 to 4, or `mediatek-drm` itself | Black with the light on (an empty picture). Power alone helps: a running Linux switches off after 10 s, then the next press starts it with `PowerKey`. Empty ramoops. Fingerprint, `warm` and 0282 make no difference. Good from the recovery menu and with SysRq `b` | The one good restart with `ufshold`. The one log of 2026-12-22 that ends in `reboot: Restarting system` |
| C2, ~15 % | Linux blocks in the UFS shutdown | `ufshold`. Power alone. 0282 changes only the end of this step | The light: the display is switched off before UFS. The recovery menu has the same step |
| C3, ~15 % | The reset call hangs in BL31, or the first boot stage hangs, with the watchdog off | The log of 2026-12-22. No end without the user | The light, if the display was switched off. Power alone: it does nothing without a running Linux (measured by upstream) |
| C4, <5 % | The late Preloader or LK hangs | | The Preloader starts its own watchdog 0.1 s after its start, so this hang ends by itself |
| C5, <5 % | BL31 sees "abnormal reboot call" (bit 11 of `0x1c00a024`) and stops | | SysRq `b` makes the same call and works. The test aid prints this bit |

- The percentages are a judgement, not a measurement.
- **`Power` alone (inference):** `mtk-pmic-keys` counts to 10 s in Linux. The PMIC itself resets only on Power + Volume Up
  (`long-press-mode = <2>`). It is not recorded how long each press was, so this lead is not proof.
- **Weak facts in the old notes:** the line `reboot: Restarting system` comes from one event, with the dock plugged in and no
  boot reason noted.
  All later hangs left an empty ramoops, so nothing shows that Linux came to that line in them.
- **Leads for C1, not proven:** a probe or a work that never ends holds a device lock. A runtime PM call that never
  returns blocks `pm_runtime_barrier()`. Neither has a time limit, and neither runs with SysRq `b`.
- No wait without a limit was found in our DRM, panel, `mmsys`, VCP and touchscreen code.

## Evidence for the watchdog

- `watchdog_reboot_notifier()` calls `mtk_wdt_stop()`, which clears the enable bit. SysRq `b` does not run it.
- About 20 stock boot logs: after a restart by the kernel, the Preloader reads mode `0x25`, so the enable bit is on. After a hang in the
  Preloader the watchdog reset the tablet, so it works there too.
- BL31 (disassembly) sets the length to 7.7 s, but it keeps the enable bit that Linux left.

## The test aid

`restartlog` does nothing until a normal restart. Then:

- it writes a line at each of five steps, with the watchdog registers, to the kernel log (ramoops keeps it over a reset).
- it starts the watchdog again after the notifiers (31 s).
- after 25 s it writes the device that Linux works on, the stack of the restart task and of all blocked tasks. Then it
  makes a panic, which restarts by the good path.

It writes only to the registers `MODE`, `LENGTH` and `RST` of the watchdog, as `mtk_wdt` does. No partition, no spare register.

| Parameter | Effect |
|---|---|
| `timeout=25` | Seconds until the panic, 5 to 28. `0`: never |
| `wdt=1` | `0`: leave the watchdog off, as in a real normal restart |
| `skip=` | Devices that stay on: patterns for a device or driver name, with commas. `skip=*`: all |
| `jump=` | Restart at once at step 1 to 4 |

`scripts/reset-test/restart-test` loads it (`arm`), takes it back (`undo`) and reads the result (`read`).

## Tests

Each restart needs the yes of the user. Unplug the tablet and save open work. The numbers count from the moment
when the screen goes black.

### Step 1: load, no restart

```bash
# Mac: the module for kernel -11 (also in ~/buntos-build/modules-11/ after scripts/modules-vm.sh 11)
limactl shell --workdir /home/raykennedy.guest buntos-dev cat buntos-build/jobs/restart/restartlog-11.ko > /tmp/restartlog.ko
scp /tmp/restartlog.ko scripts/reset-test/restart-test ray@xiaoxin-pad:/tmp/
scripts/tablet-root.sh <<'R'
D=/var/lib/sleep-log/$(uname -r); mkdir -p $D
install -m 644 /tmp/restartlog.ko $D/; install -m 755 /tmp/restart-test /var/lib/sleep-log/
/var/lib/sleep-log/restart-test arm $D/restartlog.ko
R
```

Good: a line `restartlog: ready, watchdog mode … flags …`. If bit 11 (`0x800`) of `flags` is set, C5 is possible again.

### Step 2: one normal restart

`scripts/tablet-root.sh <<<'systemctl reboot'`. Watch the screen and its light, and note the seconds until the logo. Then:
`scripts/tablet-root.sh <<<'/var/lib/sleep-log/restart-test read'`.

| Logo after | Last lines | Meaning | Next |
|---|---|---|---|
| ~33 s | `still running after 25 s`, `at device N: …`, a stack | **C1 or C2.** The stack and the device name the cause | Step 3 with this driver |
| ~40 s | A `shutdown` line, no panic | Linux died in this device: a bus access without clock or power | Step 3 with this driver |
| ~16 s or more | `step 5 reset call` | **C3**, in BL31 or in the first boot stage. The 7.7 s limit of BL31 ended it | Step 3 with `skip=*` |
| ~8 s | `step 5 reset call` | No hang this time | Do step 2 again, at most two times |
| Never | (hold Power + Volume Up for 10 s, ramoops is then empty) | The reset unit or the PMIC hangs | Step 3 with `skip=*` |

### Step 3: the check of the cause

Load as in step 1, with one more argument, for example `skip=mediatek-drm` or `skip='*'`, and restart as in step 2.

- Logo after ~8 s: the cause is in the skipped devices. For `skip=*`, halve the list. First `skip=ufs_device_wlun,sd`.
- The same hang: the cause is not in them. With `skip=*` it is in the notifiers or after the devices: use `jump=2`, then `jump=4`.

### Undo

`scripts/tablet-root.sh <<<'/var/lib/sleep-log/restart-test undo'`. Any restart also removes the module, and the workaround
`restart-fix` stays installed.

## Risks

- The module changes what it measures: it turns the watchdog on. If no hang comes, a last run with `wdt=0` checks this.
  That run can need the power button.
- `skip=*` leaves the storage on at the reset, as SysRq `b` does.
- A watchdog reset or a panic can use one of the start attempts of slot B. `buntos-slot-keep.service` sets them back at each good start.
- The panic comes after the disks are read-only.
