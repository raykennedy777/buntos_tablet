# Wi-Fi sleep between packets on the TB375FC

Work of 2026-12-25. Patches `0390` to `0392`, branch `job/wifi-pm` of `source`. **Off by default, never run on a tablet.**

**Ownership:** either the driver or the firmware owns the chip. Only an owned chip answers on its registers. With the ownership the
firmware can turn off the clocks and the Wi-Fi part between packets.

## What it can save

Not known. Measured before the patch ([screen-on-power.md](../issues/screen-on-power.md)): radio off saves 86 ±3 mA against connected and
quiet, and 70 mA of that stay with the interface up and not connected. So about 70 mA is the upper limit, not a promise. It depends on:

- how deep the firmware sleeps. Only the test shows it.
- how often packets wake the chip. After each one it stays awake for 80 ms. Seen: 2 interrupts/s on a quiet desktop with 802.11 power
  saving, 13/s with an SSH session and Tailscale.
- `deep-sleep`. Our firmware runs with `KeepFullPwr 1`, because the init code sends the state of that switch, which is off here.

## The vendor driver (`gen4m`, chip `soc7_0`)

| Question | Answer |
|---|---|
| When does the firmware get the chip? | When it says that it is idle: event `0x07`, "sleepy" (`nic_cmd_event.c:4419`). No timer in the driver. A connection makes no difference |
| What keeps it awake? | A core dump, an open reference, a received frame not read yet, the "sleepy" state not there (`hal_pdma.c`, `halSetFWOwn`) |
| How does it get it back? | Wake-up request to conninfra, `0x3ff` to `0x18001600`, clear-own to `0x18060010`, a look each ms for up to 2 s. The first failure restarts the chip |
| Interrupt meanwhile | The handler touches no register. It masks the line in the interrupt controller and wakes a thread, which takes the ownership first (`axi.c:330`, `gl_kal.c`) |
| DMA after a sleep | The firmware restores the registers. The driver keeps the RX rings and moves only the places in the TX rings (`cmm_asic_connac2x.c:438`) |

Reachable without the ownership: the block at `0x18060000`. With a wake-up request: conninfra (`0x18001000`, `0x18011000`). Never: the
Wi-Fi part (from `0x18400000`) and the WFDMA (`0x18020000`).

## Against mt7921 on PCIe

The common code already has the frame: `ps_work` after 80 ms without work, `MT76_STATE_PM`, references for NAPI and TX, `wake_work`.
These parts do not fit this chip:

| Common code | Here |
|---|---|
| The handler reads and writes the WFDMA, which PCIe answers without the ownership | Reads nothing, line off, `wake_work` |
| Starts all rings over if the DMA registers were lost | That loses the frame that woke the chip. RX rings stay if their registers are right |
| `runtime-pm` in debugfs sends the beacon filter as a unified command | This firmware does not answer it, and the chip would restart after 3 s. Left out (`0390`) |
| Each packet cancels `mac_work`, which has our watch for stalls | A work of its own runs the watch each second |
| A wake-up that fails restarts the chip, and then it sleeps again | One restart work (up to 10 tries, as for each restart), then awake until the module loads again |

## Each path to the registers while the firmware has the chip

Two walls stand behind all of them. The register functions refuse the Wi-Fi part and the WFDMA, under a lock that also covers the change
of the state, so no access comes too late. The ring registers point at memory. `runtime_report` counts what the first wall refused: **the
number has to be 0**.

| Path | Why it is safe |
|---|---|
| Interrupt | Reads nothing. The line is off during each change of the owner |
| Tasklet | Ended before the change, and checks the state |
| NAPI, TX worker, TX | Get no reference with `MT76_STATE_PM`. They start `wake_work` |
| Command | Holds `mcu.mutex`, which the way to sleep has to get. It wakes the chip itself if nobody has, and waits for a wake-up that is not complete |
| debugfs, hwmon, survey, TSF, keys, stations | Take `mt792x_mutex_acquire()`, which wakes the chip first |
| Scan, login, roaming | No sleep during a scan or a stay on a channel, and for 5 s after one, a login step or a change of the connection |
| Frame between the last check and the change | A look at the descriptors in memory after the change starts `wake_work` |
| Stall watch | Reads memory. Its ring registers go through the lock. Each 5 s it wakes the chip for the counters |
| Lost interrupt | The watch looks at the RX descriptors in memory each second and wakes the chip if a frame waits |
| Restart | Stops `ps_work`, turns the function off, takes the chip back or cuts its power |
| Remove | `removing` forbids a new sleep, then a wake-up before the first command |
| System sleep, `sleep_fw_own` 0 | The chip wakes up first and stays with the driver, as before |
| System sleep, `sleep_fw_own` 1 (`0291`, `0354`), `sleep_test` | The chip wakes up first. Then the old path runs, now also with refused registers, and with no work left over that can wake the chip |
| `mt7921_soc_start()` | Wrote one register without the lock of the common code. Now with it |

**A failed wake-up,** or a WFDMA that does not start again: the registers stay refused and the line stays off, one restart work starts,
and the function is off. The same goes for a system sleep that the chip does not come back from. 64 interrupts in a row with nothing
behind them turn the function off too, without a restart.

**A bounded delay:** a caller that waits for a wake-up while the chip restarts can wait 3 s. The common code does this on each chip.

## Bluetooth

- `btmtkbeif` has a wake-up request bit of its own (`0x180601a8`; Wi-Fi has `0x180601a4`), and an ownership of its own.
- Its interrupt, power on, power off and way to the ownership ask for the wake-up and check it. Its rings are in memory.
- **One write goes without the request:** the doorbell for each sent packet (`0x1803f00c`, `btmtkbeif_ring_write()`). It counts on the
  Bluetooth processor, which stays awake while the driver owns it, to keep conninfra awake. The vendor driver does the same on this chip
  while its Wi-Fi sleeps, and Bluetooth has worked here with Wi-Fi unloaded. So no change, but the test has to play audio.
- **Not known:** Bluetooth that starts while Wi-Fi sleeps. Before, Wi-Fi was always awake or off then.

## What was checked without a tablet

- W=1, sparse and `checkpatch --strict`: no new message.
- **Model** (`scripts/kernel-test/wifi-runtime-pm/run.sh <mt76>`, about 75 s): the real functions run against a simulated chip, with
  interrupts, NAPI, TX, commands with and without the lock, scans and system sleeps at random times. It checks that no register is read
  without the ownership, that no frame or command is left waiting, and that a dead chip, a WFDMA that does not stop and a chip that
  refuses the ownership each end in a restart and no more sleep. All 37 runs pass. 13 versions with one protection taken out fail, as
  they have to. On a busy computer it says `SLOW`, not `WRONG`: run it again without other load. The logs of such a run stay.
- **A second restart** can come directly after the first (2 of 90 runs), if a command asks for it just as the first one starts. The
  common code has this gap on each chip. It cannot loop, as the function is off by then.
- The model does not have the calls of mac80211, the real restart, or what the hardware does on its own.

## The review

One independent review by another model (2026-12-25) found nothing wrong with the function off, no deadlock, and no fault for Bluetooth.
With the function on, or with `sleep_fw_own`, it found these faults:

| Found | Now |
|---|---|
| A wake-up work can run in a system sleep and touch the rings | Stopped a second time, after NAPI is off |
| After a system sleep that fails, the registers are open (an old fault) | Refused until the restart |
| The common reset gives RX buffers back before the DMA stops | The DMA stops first. If it does not, the chip restarts |
| If the DMA does not start again, the registers are open | Refused again |
| The watch can wait behind a restart, or never start | It wakes the chip itself, and starts with each command |
| After 64 empty interrupts, nothing turned the function off | The watch does |
| The 5 s without sleep did not start at the end or stop of a scan | They do |
| A lost interrupt could cost 5 s | At most 1 s |
| A test with no sleep looked like a good one | It says "No data available" |

One more came up during the fixes, and the model confirms it: with the new watch, a command without the lock could go out while the
rings were not ready. Fixed.

**Second review** (2026-12-25, of the fixes): fit for a kernel with the function off, and fit for the first test of 2 s with it on. It found
one more fault, only with `sleep_report=1`: the report at the end of a system sleep showed two conninfra registers as 0. Fixed in a
`fixup!` commit. It also found four faults in this test plan, corrected below.

**Open, old, not part of this:** `sleep_report=1` and `sleep_wake_mask` touch conninfra (`0x18001344`, `0x18001150`) without a wake-up
request. Both are off by default. Do not use them with the function on.

## Not proven, only a tablet can show it

1. Whether the interrupt comes at all while the firmware has the chip. If not, frames wait until the tablet sends something.
2. Whether something else holds the line up then. That gives interrupts for nothing, and the counter ends it after 64.
3. Whether the firmware restores the DMA registers. If not, `runtime_report` shows "started over" for each wake-up, and frames get lost.
4. How long a wake-up takes. At least 1.2 ms. It adds to the first packet after a pause.
5. Whether an access without the ownership hangs the bus. The patch treats it so.
6. Bluetooth audio and a start of Bluetooth while Wi-Fi sleeps.
7. How much it saves.

**Worst case:** the bus hangs and the tablet stops until a long press of the power button. No file system or partition is written.

## Test plan

Ask the user first: step 2 needs a kernel with the patches, and steps 3 to 9 can stop the tablet. Take the lock on the Mac before each
step (`scripts/tablet-lock.sh take wifi 45`; a second `take` with the same name starts the 45 minutes again). All commands run as root on
the tablet unless a line says "Mac". Use the USB connection (`172.16.42.1:2222` from the Legion), because Wi-Fi is what can stop. The Mac
pings `192.168.31.202`.

Paste this into each new root shell. `on` and `off` look for the folder themselves, as its number can change with each load of the driver:

```bash
D=/sys/kernel/debug/mt7921soc P=/sys/module/mt7921soc/parameters/runtime_pm
w='W=$(echo /sys/kernel/debug/ieee80211/phy*/mt76)'
on="$w; echo Y >$P; echo 1 >\$W/deep-sleep; echo 1 >\$W/runtime-pm"
off="$w; echo 0 >\$W/runtime-pm; echo 0 >\$W/deep-sleep; echo N >$P"
# guard <minutes>: runs "off" by itself after that time, also if this connection is gone. Before EACH "on"
guard() { systemctl stop wifi-off.timer 2>/dev/null; systemd-run --collect --expand-environment=no --unit=wifi-off --on-active="$1min" bash -c "$off"; }
# done_: "off" now, and no timer left
done_() { eval "$off"; systemctl stop wifi-off.timer; cat $P; }
```

**1. Without the patch: `KeepFullPwr 0` alone** (kernel `-14` to `-16`, about 00:04:00). The firmware can save by itself. This command was
already sent in the test of `0356`, with no harm.

```bash
measure-power.sh ab 25 2 "firmware deep sleep" "$w; echo 1 >\$W/deep-sleep" "$w; echo 0 >\$W/deep-sleep"
```

**Result of step 1** (2026-12-25 14:00, kernel `-14`): no gain, 9 mA less with an error of 11. No fault, Wi-Fi stayed connected.

**2. The kernel with the patches,** `runtime_pm` off. Wi-Fi connects, `cat $D/runtime_report` says "off" and 0 sleeps, `cat $P` says `N`.

**3. First sleep, ends by itself.** Close all work, then:

```bash
sync; echo 2 >$D/runtime_test; echo "result $?"; cat $D/runtime_report; journalctl -k -n 20
```

Good: result 0, more than 0 sleeps, 0 failed, **0 registers refused**, few wakes "for nothing". Then `echo 10`, then `echo 60`. Stop and
keep the report if a number is wrong. "Resource temporarily unavailable" means that Wi-Fi is off. "No data available" means that the chip
never slept: wait 5 s after the last scan and try again. The test puts back the settings from before it. A few frames "without an
interrupt" are normal, as the watch can come during a wake-up. Many of them mean that point 1 above is true.

**4. Ping, throughput, loss,** first without, then with the function (Mac, each round about 00:03:00):

```bash
ping -c 60 -i 1 192.168.31.202 | tail -3
ping -c 300 -i 0.2 192.168.31.202 | tail -3
time dd if=/dev/zero bs=1m count=300 | ssh ray@192.168.31.202 'cat >/dev/null'
time ssh ray@192.168.31.202 'dd if=/dev/zero bs=1M count=300 2>/dev/null' >/dev/null
```

On the tablet before the second round: `guard 15; eval "$on"`. After it: `cat $D/runtime_report; done_`. Good: no more loss than without, the
average delay less than 20 ms longer, and the same throughput within 10 %.

**5. Quiet hour.** The lock lasts 45 minutes at most, so the Mac takes it again during the hour. Start this on the Mac and leave it open:

```bash
scripts/tablet-lock.sh take wifi 45 && sleep 2100 && scripts/tablet-lock.sh take wifi 45
```

On the tablet: `guard 75; eval "$on"; cat $D/runtime_report`. Leave it awake for 01:00:00. Then, before the timer of 75 minutes ends:

```bash
eval "$w"; cat $D/runtime_report; cat $W/runtime_pm_stats; journalctl -k --since -70min | grep -iE 'WF:|mt7921|btmtk|stall'; done_
```

Good: 0 failed, 0 registers refused, no restart, still connected. A user has to look if messages came in time.

**6. Bluetooth** (a person listens): `guard 20; eval "$on"`, then 00:05:00 of audio with a quiet Wi-Fi. Then `bluetoothctl power off`, 10 s,
`bluetoothctl power on`, and connect again. Then Wi-Fi off and on during the audio. At the end `cat $D/runtime_report; done_`.

**7. System sleep.** Two different tests, because the sleep hook unloads the radio drivers on battery only. Ask the user before each.

- **7a, on battery: the driver goes and comes back.** `guard 15; eval "$on"`, sleep 00:01:00, wake up. The driver is a new one then, so
  **`cat $P` says `N`, and the report says "off" and 0 sleeps. That is right, not a fault.** Good: Wi-Fi connects, Bluetooth is back, and
  `journalctl -k -n 80` shows no fault at the unload or the load. Then `guard 15; eval "$on"`: the count of sleeps goes up. This does not test
  the suspend code of the driver.
- **7b, with a charger: the suspend code of the driver.** The hook does nothing with a charger, and the drivers stay loaded.
  `guard 15; eval "$on"; cat $D/runtime_report`, sleep 00:01:00 (the tablet wakes each 10 s for a moment), wake up. Good: `cat $P` still
  says `Y`, Wi-Fi connects, the count of sleeps goes on from the old number, 0 failed, 0 registers refused.

At the end `done_`.

**8. The power** (about 00:11:00):

```bash
guard 20; measure-power.sh ab 25 3 "Wi-Fi sleeps between packets" "$on" "$off"; done_
```

A shorter idle time can save more: `eval "$w"; echo 30 >$W/idle-timeout` (ms, 80 is the default, and a new load sets it back), then step 4
and 8 again.

**9. One load with the function on from the start,** as the permanent setting does it. Until here the function came on later, with the chip
already running. **Only over USB,** because Wi-Fi goes away:

```bash
sync; systemctl stop buntos-bluetooth.service; modprobe -r btmtkbeif mt7921soc
modprobe mt7921soc runtime_pm=1; guard 15; systemctl restart --no-block buntos-bluetooth.service
sleep 60; cat $P $D/runtime_report; nmcli -t -f DEVICE,STATE dev; journalctl -k --since -2min | grep -iE 'WF:|mt7921|btmtk'
```

Good: `Y`, "state: on", more than 0 sleeps, 0 failed, 0 registers refused, `wlan0` connected, Bluetooth back. Then the same with a plain
`modprobe mt7921soc`: `N`, "off", 0 sleeps.

**Take back:** `done_`, or a restart of the tablet.

**For good,** only after all steps and with the word of the user: `options mt7921soc runtime_pm=1` in `/etc/modprobe.d/`. **Each sleep on
battery loads the driver again and so forgets that the function has failed.** A chip that fails each time would then restart once per sleep.
So look after some days, and take the line out if this finds something:

```bash
journalctl -k --since -7days | grep -E 'no more sleeps between packets|runtime power management is off'
```
