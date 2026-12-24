# Wi-Fi of the TB375FC: late connect and wake-ups from deep sleep

**Answered on 2026-12-25:** the late connect comes from Bluetooth that powers on while Wi-Fi logs in. Tests and cure: `docs/issues/kernel.md`, "Wi-Fi connects late".

Written on 2026-12-24 from source code. The kernel patches 0350 to 0356 compile, link and pass checkpatch.
**Nothing here was tried on the tablet.** The tests are in [Tests](#tests).


**Results on the tablet (2026-12-24, kernel `-12`):**

- **Late connect:** `loop 45 both` gave 1 bad load of 45, with an overlap in all 45. So the overlap alone is not the cause. The bad load did not recover with Bluetooth off, nor with a
  chip reset (a new Wi-Fi calibration, "alone"). It recovered when both radios were off and the driver loaded again. That points to the shared power-up of the chip (inference).
  Log: `/var/lib/wifi-test/bad-36.txt` on the tablet. `loop 45 serial` was stopped after 22 good loads: with 2% it proves nothing.
- **Deep sleep:** see `docs/issues/power.md`, "Wi-Fi in the deep sleep".

## Conclusion

1. **Late connect, most likely cause (inference): Wi-Fi and Bluetooth calibrate at the same time.** They share
   the radio chip (A-die). The vendor's driver keeps the two calibrations strictly apart. Ours starts the second one while the first one runs.
2. **Wake-up at stage 3, most likely cause (inference): the firmware does not know that the tablet sleeps.** Our driver
   leaves it at full power, with its log on, and sends no suspend command. All other variants of this driver prepare the firmware.
3. **It is not the fault that Bluetooth had (inference).** Wi-Fi has an entry of its own in SRCLKEN_RC and does not share it with PCIe.
4. **There is a fallback for the wake-ups that does not need the cause:** connsys can mask each wake-up source (`sleep_wake_mask`).
5. **Do first: test B1, then A1.** B1 runs awake for 2 minutes and shows if the firmware holds the wake-up signal.

**Fact** = read in the source or measured. **Inference** = a conclusion that no test has confirmed.

| Short name | Source |
|---|---|
| ours | kernel `-11` with the patches in `source/kernel/tb375fc/patches/`, folder `mt76/mt7921/` |
| `conninfra`, `gen4m` | MediaTek's drivers for the same SoC: `OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_mt6897`, commit `76792af3`, `vendor/mediatek/kernel_modules/connectivity/` |

## A. Late connect

### Facts

- `modprobe mt7921soc` returns when the probe ends. The calibration runs after that, in a work item (`init.c:265`), and takes seconds.
- `buntos-bluetooth.service` starts after `buntos-wifi.service`, so it loads `btmtkbeif` at that moment. Bluetooth then powers on and calibrates too.
- The vendor calibrates once, before anything can use a radio: first Bluetooth, and only when that is done Wi-Fi
  (`conninfra/conn_drv/connv2/core/conninfra_core.c`, from line 599). At a later power-on Wi-Fi can use the stored result (`HAL_PHY_ACTION_CAL_USE_BACKUP_REQ`, `gen4m/chips/common/pre_cal.c:736`).
- Our power-on order of the Wi-Fi part is the same as the vendor's.
- `wifi-boot-kick` reloads both drivers with the same possible overlap. It worked each time, but there were only about 5 reloads.
  At a fault rate of 15% that happens by chance in 44% of cases, so it does not speak against the overlap.
- On 2026-11-30 (upstream) the radio was "deaf" after a quick sleep and wake-up. A reset of the Wi-Fi chip alone cured it in 13 s.

### Causes, ranked

| # | Cause | For it | Against it |
|---|---|---|---|
| 1 | Overlap of the two calibrations | All facts above. A bad calibration also explains why only a new one helps | The overlap is possible at each start, but only 15% are bad. So a second condition, for example the exact time, must exist |
| 2 | Coexistence state (who may use the antenna) stays with Bluetooth | Both start at the same time and share 2.4 GHz | It should not stop a connection at 5 GHz. The band of the bad starts was not recorded |
| 3 | The calibration of Wi-Fi alone sometimes fails | Our driver did not look at the result | The vendor's driver also goes on after a bad result. No log of a bad start shows it. 0351 now warns |
| 4 | A setup command is lost: some have no answer, and the driver does not check them | True for the DBDC and NVRAM commands | The result is then the same at each start, unless the time matters |

### What changed

- **0350 to 0352** log for each radio `radio 3 calibrated in … ms, alone` or `overlap with another radio` (3 is Wi-Fi, 0 is Bluetooth).
- **`mtk_connsys.serial_cal=1`** (off by default): one radio at a time powers on and calibrates. The other one waits, for 10 s at most.
- Not done: the vendor's store and restore of the calibration. It needs a place for calibration data, and it is only of use if cause 1 is confirmed.

## B. Wake-up from stage 3

### Facts

- Three of three sleeps at stage 3 with `sleep_fw_own=1` ended after 0 to 4 s with `CONN2AP` (`0x20`), also with `wlan0` down and Bluetooth unloaded.
- **Stage 1 does not show that the firmware is quiet.** That sleep state does not look at `CONN2AP`. So "good at stage 1" says nothing about the signal.
- Before a suspend, the PCIe and SDIO variants of this driver allow deep sleep (`KeepFullPwr 0`, `pci.c:531`, `sdio.c:272`) and send a host suspend command.
  In our variant `ds_enable` is never set, so the firmware got `KeepFullPwr 1`, and the sleep path of 0291 sends nothing.
- `mt7921_run_firmware()` switches the firmware log to the host on (`mcu.c:684`). Nothing switches it off before a sleep. Each log line is an event for the host.
- The vendor's driver for this bus sets a suspend flag in the shared memory (`gen4m/os/linux/gl_cfg80211.c:5957`) and sends the suspend mode command `0x58` when
  the screen goes off (`gen4m/common/wlan_oid.c:13796`). It also refuses firmware own while events are pending.
- connsys has one signal for all radios and a mask with a bit for each source: `0x18001150` (`conn_cfg_on.h:44`). Wi-Fi has bits 2, 3, 12 and 17, together `0x2100c`.
  Bit 0 is the general wake-up of conninfra and shared.
- Wi-Fi has entry 8 (`wf`) in SRCLKEN_RC. Bluetooth has entry 7 (`pcie-bt`), which PCIe holds.

### Causes, ranked

| # | Cause | Test bit in `sleep_prep` |
|---|---|---|
| 1 | The firmware may not sleep deeply (`KeepFullPwr 1`) | 1 |
| 2 | Log events of the firmware | 2 |
| 3 | An event was pending when the firmware got the ownership | 16 |
| 4 | The firmware waits for the vendor's suspend flag or command | 4, 8 |
| 5 | The signal does not come from Wi-Fi, but from conninfra (bit 0) | mask `0x2100d` against `0x2100c` |
| 6 | The clock request of Wi-Fi gets no answer, as with Bluetooth | `clocks` in the report: bit 2 is the request, bit 24 the answer |

### What changed

- **0353** corrects a fault in 0291: after a failed wake-up it turned the interrupt on while the Wi-Fi registers do not answer. Only with `sleep_fw_own=1`.
- **0354** `sleep_prep`, **0355** `sleep_wake_mask` and `sleep_report`, **0356** `/sys/kernel/debug/mt7921soc/sleep_test`. All off by default.
- A mask means that Wi-Fi cannot wake the tablet. It cannot do so today either: mac80211 disconnects before a sleep, and the driver has no wake-on-WLAN.

## Second opinion (Gemini Helium)

Helium got the measurements and the code, without the theories above.

| Point | Result |
|---|---|
| A: overlap of the calibrations is the first cause (it says 40%) | Agrees |
| B: events, log and missing suspend preparation are the first cause (45%) | Agrees |
| B: pending events in second place (30%) | Agrees in part: it is `sleep_prep` 16 |
| The resume path turned the interrupt on in the error case | Correct, a real fault. Patch 0353 |
| A: `HAL_ENABLE_FWDL` is missing | Wrong for this chip: `asicEnableFWDownload = NULL` (`soc7_0.c:607`), the bootloader loads the firmware |
| B: `0x18001600 = 0x3ff` wakes the tablet | Wrong: this register holds the interrupts from the host to the firmware. To mask it would stop the wake-up of the firmware |
| A: unconfirmed setup commands (15%), coexistence (15%) | Possible, ranked lower here. Test A1 separates coexistence |

## Tests

`scripts/wifi-test.sh` does them. It ran against a pretend system only. Each result goes to `/var/lib/wifi-test/log`, without network names or addresses.

**Ask the user before each test:** they load drivers, and Wi-Fi and Bluetooth go off and on. SSH stops in that time, so use `-d`.
No other job may use the tablet. Commands for the tablet run as root in `/home/ray/Projects/buntos_tablet`.

### 1. Install the modules

They fit kernel `-11`. A kernel with 0350 to 0356 does not need this step.

1. On the Mac, in this repo:
   ```sh
   scripts/vm-job.sh wifi 'tar c -C $J/ko .' >/tmp/wifi-ko.tar
   scp /tmp/wifi-ko.tar ray@xiaoxin-pad:/tmp/
   ```
2. On the tablet:
   ```sh
   mkdir -p /tmp/wifi-ko && tar x -f /tmp/wifi-ko.tar -C /tmp/wifi-ko
   scripts/wifi-test.sh install /tmp/wifi-ko
   ```
   Expected: `installed for 7.2.12-tb375fc-11`. `modinfo -n mt7921soc` shows a path in `updates/wifi-test/`.
3. **Undo:** `scripts/wifi-test.sh uninstall`, then a restart (ask the user). If Wi-Fi does not come back, use the USB SSH server on port 2222.

### 2. B1: the wake-up signal, awake (2 minutes)

```sh
scripts/wifi-test.sh -d own        # wait 2 minutes
scripts/wifi-test.sh log
```

Expected first: `signal with driver own: 1`. Then one line for each setting, for example `own prep 1 mask 0: signal 000000, ok`. `1` = the radios ask for the system.

| Result | Meaning |
|---|---|
| `prep 0` gives `1`, a single bit gives `000000` | That bit is the cause. Continue with step 3 and that bit |
| Only `31` gives `000000` | More than one is needed. Try `own 3:0 19:0 7:0` |
| Only the mask `0x2100c` gives `000000` | The source is Wi-Fi, but no preparation helps. Use the mask |
| Only `0x2100d` gives `000000` | The source is conninfra |
| `prep 0` already gives `000000` | The firmware is quiet awake. The signal comes with the sleep itself. Go to step 3 with `0 0` and read the wake-up lines |
| `failed` | Firmware own did not work. Read `dmesg` |

The `WF:` lines in the log have the sleep counters. `wf slept` must grow between `asleep` and `end`.

### 3. B2: sleep at stage 3 (needs the battery, 15 s each)

1. Ask the user to take off the charger. If the deep sleep service is on: `mv /run/deep-sleep/ready /run/deep-sleep/ready.off`, and move it back at the end. Stop `arm-deep` if it runs.
2. Run the best setting of step 2, for example:
   ```sh
   scripts/wifi-test.sh -d sleep 1 0
   ```
   Expected: `sleep at stage 3, prep 1 mask 0, 15 s: pass`. `FAIL` = it woke before the alarm, or `dmesg` has a fault.
3. As a control: `sleep 0 0` must fail, and `sleep 0 0x2100c` shows if the mask alone is enough.
4. Repeat the good setting 5 times, then `sleep <prep> <mask> 1800` for the current.

The script sets all switches back at the end. The watchdog of `auto-test.sh` restarts the tablet if a short sleep does not come back.

### 4. A1: many loads without a restart (15 minutes each)

```sh
scripts/wifi-test.sh -d loop 45 both      # as at a start
scripts/wifi-test.sh -d loop 45 serial    # serial_cal=1
scripts/wifi-test.sh -d loop 20 nobt      # only if "both" had bad ones
```

- Wait until one ends before you start the next. The tablet must stay awake, with the charger on.
- Expected if cause 1 is right: `both` has about 7 bad of 45 and `overlap` in almost all, `serial` has 0 bad and 0 overlap.
- With 45 each, a real difference of 15% against 0% shows in 83% of cases (Fisher, one-sided, 5%). With 30 each only in 48%.
- **`both` has 0 bad of 45:** the loop does not reproduce the fault (0.07% chance at 15%). Only step 5 can then give an answer.
- `repaired by` separates the causes of a bad load: `Bluetooth off` = coexistence, `chip reset` = calibration or state of Wi-Fi, `reload` = the shared power or A-die.

### 5. A2: real starts

1. Turn the switch on: `scripts/wifi-test.sh boot-serial on`. Off again: `boot-serial off`.
2. Restart the tablet for each test (ask the user). At the end: `scripts/wifi-test.sh boots`.
3. **19 good starts in a row** give 95% confidence that the rate is below 15% (0.85^19 = 4.6%). **29 in a row** give 99%.
4. A quick answer is possible: **one** bad start with `alone` for both radios shows that the overlap is not the only cause.

Normal starts count too, so 0350 to 0352 can stay installed and collect the data over some weeks.

## Risks

- `serial_cal`: Bluetooth is ready some seconds later after a start. If one radio never ends its calibration, the other one waits 10 s and then goes on.
- `sleep_prep` 4 writes to a place in the shared memory, or to a register, that the firmware names. Without that report it writes nothing.
- `sleep_wake_mask` hides a wake-up; the reason for it stays. If the firmware then still asks for the clock, the current of the sleep is higher. Measure it (step 3.4).
- `sleep_test` with a firmware that does not come back ends in the normal reset of the driver, or needs a reload of both drivers.
