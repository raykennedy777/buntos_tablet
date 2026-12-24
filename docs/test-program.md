# Test program for the evening of 2026-12-24

Starts when the user writes "done" after 19:06. The agent runs the commands. The user answers the question at the start of each part.
The commands and the expected values are in the linked files, not here. Write each result in the matching `docs/issues/` file, and tick it here.

**Ready:** kernel `-12` (`source` branch `next`, `4a35665`: `tablet` and the five `job/*` branches), both start tests in QEMU pass.
Desktop packages `r1030.g4a35665a2dba` (music rule, rotation): 396 compositor tests, 755 others and 82 package tests pass.
In the VM: `~/buntos-build/tb375fc/kernel-deb/`, `~/buntos-build/desktop/debs-new/`, and all test modules in `~/buntos-build/modules-12/`.

**Rules**

- On battery, without cable and dock, open work saved. Keep the charge above 40%; charge between parts.
- One change at a time. Stop at the first `off failed`, `Oops` or missing radio, read the log, and restart before the next part.
- If the tablet hangs: hold power and volume up for 10 s. If `-12` does not start: recovery menu, previous kernel (`-11`).

## Order without a user

Only after "go afk" from the user. The cover stays open, the tablet is on battery near the router. The agent works from the Mac.
Order: 1, 3, 4 (only the camera chip and the sensor values), 5, 6, 2 (with `restartlog.ko` for `-12`), 7. Part 2 moves to the end, because only
a complete hang needs a hand on the power key. The rest of part 4 needs a login, so it waits for the user.

- **Limits:** 12 restarts in total, with those of the watchdog. Stop at 30% charge. No sleep above 20 s with an INFRA switch.
- **After each start,** wait for SSH for 5 minutes. No answer: stop, and tell the user what the last step was.
- **Awake for the tests:** hold a sleep inhibitor between the sleeps, and release it before each one, because `auto-test.sh` waits for it.
- **Part 6** uses `sleep/infra-step.sh -d <label> …`. It saves the marks after a reset, runs `prep.sh`, and starts each step from the defaults.
  Its log is `/var/lib/sleep-log/infra/log`. Wake-up by the SPM timer shows as "woke 12s before the alarm": that is the pass.
- **Part 7** starts with `systemctl suspend` over SSH, with the cover open, if part 1 is good and the user is not back.

## Order with the user

| Part | Time | Restarts | User |
|---|---|---|---|
| 1. Result of the 2-hour sleep | 5 min | 0 | Opens the cover |
| 2. Restart hang, on `-11` | 10 to 20 min | 1 to 3 | Watches the screen, counts seconds |
| 3. Install `-12` and the desktop packages | 20 min | 1 | Logs in, short check |
| 4. Music, rotation, camera chip | 30 min | 0 | Has the tablet in hand |
| 5. Wi-Fi | 10 min, then 30 min | 0 | Not needed |
| 6. Deeper sleep (INFRA) | 45 to 60 min | Up to 1 for each failed step | Near the tablet |
| 7. Night with the permanent deep sleep | Night | 1 | Closes the cover |

The times are estimates, except the Wi-Fi loops and the sleeps.

## 1. Result of the 2-hour sleep

- [ ] Raw charge before and after, `978`, number of wakes, radios, `off failed`, failed units. Target: about 2 mA (the soak on `-9`).
- [ ] Stop `arm-deep` and clear the RTC alarm.

**Decision:** above 5 mA or more than one unknown wake, look for the cause before part 7. The other parts do not depend on it.

## 2. Restart hang ([steps](research/tb375fc-restart-hang.md))

- [ ] Load `restartlog` for `-11`, one normal restart, `restart-test read`.
- [ ] No hang: repeat, three restarts at most in total. A device named: one restart with `skip=<device>`.

It comes before `-12`, so that a new kernel and a restart test are not mixed.

## 3. Install

- [ ] Kernel `-12`, its fingerprint modules and the test modules (`build.md`, section 5). Simulate `apt-get` first. Restart.
- [ ] Check: Wi-Fi, Bluetooth, sound, fingerprint, face unlock with the front camera, no failed unit, no new error in `dmesg`.
- [ ] One normal cover sleep of 1 minute.
- [ ] Desktop packages, then log out and in. The desktop stays up, the cover locks and wakes.

**Decision:** if the check fails, go back to `-11`. Parts 4 (rotation, camera chip) and 5 also work there, with the modules built for `-11`.

## 4. With the tablet in hand

- [ ] **Music** ([steps](tablet-jobs.md)): cover closed 3 min; pause on the lock screen, then asleep; volume and headset keys in the dark;
  Firefox video sleeps.
- [ ] **Rotation** ([steps](research/tb375fc-rotation.md)): load with `accel=1`, read the values at four edges, then turn the tablet. Then the switch, the
  cover on and folded back, touch and pen.
- [ ] **Rear camera chip** ([steps](research/tb375fc-rear-camera.md)): look at the bus in the stock device tree, `id-test.sh`, then start the front camera once.
  With a match, the agent builds `-13` with this sensor during part 5. Its installation is for another day.

## 5. Wi-Fi ([steps](research/mt6897-wifi.md))

- [ ] `own`, 2 min awake: which setting stops the wake-up signal.
- [ ] Sleeps of 15 s at stage 3: control `0 0`, the best setting, the mask alone.
- [ ] `loop 45 both`, then `loop 45 serial`, 15 min each. SSH stops during the loops; read the log after.

The modules are in `-12`, so "install" in the steps is not necessary. `arm-deep` and the deep sleep hook must be off.

## 6. Deeper sleep ([ladder](research/mt6897-infra-off.md))

Sleeps of 15 to 20 s. The watchdog restarts a tablet that does not wake after 31 s.

- [ ] Steps 6 to 8: defaults, marks, SPM timer. All must pass, or part 6 ends here.
- [ ] Step 2 (MCUPM on), step 9 (INFRA off with the timer), step 10 (time base).
- [ ] Only if these name no cause: step 11, one flag for each sleep.
- [ ] Only after a pass with INFRA off: step 14 (26 MHz and VCORE).

**End:** 60 minutes or 6 resets, whichever is first. Not today: the long sleep without watchdog (step 15).

## 7. Night

- [ ] `sleep/deep/install.sh`, restart, one cover sleep of 1 minute, then the cover stays closed until the morning. No INFRA switch.
- [ ] In the morning: open the cover, read the charge, the wakes and the log.

This part needs a good result in part 1. It does not use the Wi-Fi settings of part 5.
