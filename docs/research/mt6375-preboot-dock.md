# A USB-C dock plugged in before the start is not found

Written on 2026-12-23 from source code, plus a test with a model of the chip and the dock
([section 4](#4-test-with-a-model)). Nothing here was tried on the tablet.

## Conclusion

1. **Likely cause (inference): the dock keeps its USB role over the restart, and Linux cannot clear it.**
   The dock gives power and is the USB *device*. The new kernel starts as the USB device too.
   Its first PD answer then shows the same role on both ends, and TCPM starts "error recovery".
2. **Error recovery does nothing here.** It should open the CC pins, so that the dock sees a
   detach. On a port without `self-powered` it keeps Rd. The dock sees no change and
   keeps its role. TCPM drops the partner, asks for 0 mA, and tries again or waits for good.
   Power still arrives, at the 500 mA default. This is the reported symptom.
3. **This explains why only the dock fails.** A charger and a computer stay the USB *host*, which is
   what TCPM expects. A Mac plugged in before the start works.
4. **Boot timing is not the main cause.** The driver already looks at the pins again 2 s after its start.
5. **Do first: [step 1](#step-1-read-only-with-the-dock-not-found).** Two reads tell this cause from the others.
   The line to look for is `Data role mismatch, initiating error recovery`.
6. **Workaround without a new kernel:** switch `port_type` to `source` for 0.25 s and back to `dual`
   ([section 6](#6-workaround-without-a-new-kernel)). It worked in the model.
7. **Draft patch 0281** answers the mismatch with a PD hard reset. It is off by default, because a hard
   reset takes the dock's power away for about a second. With an empty battery the tablet turns off.

## How to read this

**Fact** = read in the source, or a measurement that upstream wrote down. **Model** = seen in the
test of section 4. **Inference** = my conclusion, not tested.

| Short name | Source |
|---|---|
| K | BuntOS kernel: Linux 7.2.12 with `kernel/tb375fc/patches` of upstream commit `aa0831c` |
| T | K `drivers/usb/typec/tcpm/tcpm.c` |
| C | K `drivers/usb/typec/tcpm/tcpci.c` |
| G | K `drivers/usb/typec/tcpm/tcpci_mt6375.c` (patches 0096, 0151, 0170, 0171) |
| U | `blackmallangcow/buntos-tb375fc`, commit `aa0831c` |
| V | `OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_mt6897`, branch `oneplus/mt6897_b_16.0.0_oneplus_pad`, commit `76792af3e1fe`, folder `kernel/kernel_device_modules-6.1/drivers/misc/mediatek/typec/tcpc/` |

V is the MediaTek driver for the same chip in another tablet. The stock Lenovo module was not checked.

Words: **Rd** on the CC pins says "I take power", **Rp** says "I give power". **VBUS** is the
power wire. A **contract** is the agreed voltage and current.

## 1. What upstream reports

**Fact.**

- Starting with the dock in: no USB-C partner until a replug, "power does come in"
  (U `docs/tb375fc/bringup-checklist.md:516`, also `README.ko.md:86`). There is no log of it.
- The dock has its own power supply. It gives 9 V 2 A, and the tablet becomes the USB host by itself (same line).
- A Mac with a USB-C cable that is in before the start works, at USB 3 speed (line 515).
- The port has both power roles and prefers to take power
  (U `kernel/tb375fc/test-kernel/test-stage.dtsi:225–233`). There is no `self-powered`.

## 2. From the restart to the stuck port

### What the old kernel leaves behind

**Fact.**

- On the way down the driver resets the port chip and puts Rd back at once (G:434–438, 540–550).
  The reset takes 1–2 ms (G:136–147).
- So the dock hardly sees an open pin. Nothing tells it that the tablet restarted.
- The MediaTek driver does the opposite. It **opens the pins** (V `tcpc_mt6375.c:1830–1843`, on by
  `inc/tcpci_config.h:73`), so the partner starts from zero. The comment at G:429–433 names only the
  reset, which is the other branch of that `#if`.

**Inference.** The dock keeps the 9 V contract and its role as USB device. A fixed contract needs no
regular messages. Not known: whether the preloader or LK opens the pins or talks PD.

**A "cold" start is a restart too (fact).** The tablet starts by itself when power is plugged in. It
shows the charging screen, and that mode loads the same driver through `buntos-charge`. Holding the
power key then runs `systemctl reboot` (U `docs/tb375fc/offmode-charging.md`, sections 3 and 4). So
Linux had a contract with the dock before the normal start.

### The new kernel

**Fact** for the code, **inference** for the answers of the dock. Times count from the driver's
start, which is late: `charge-up` loads it after the charger, the pump limits and a 3 s wait.

| Time | State | What happens | Source |
|---|---|---|---|
| 0 | init | Chip reset, Rd on both pins, alerts cleared. VBUS is read directly, so `vbus_never_low` is set | G:158–237, C:651–716, T:7536–7551 |
| 0 | `PORT_RESET` | Always, "for a clean disconnect". Without `self-powered` it keeps Rd | T:7576–7580, 6296–6305 |
| 0.1 s | `PORT_RESET_WAIT_OFF` | 920 ms, as VBUS is there. CC and VBUS changes are ignored | T:6306–6310, 6580–6586 |
| 1.0 s | `TOGGLING` | The chip looks for a partner by itself | T:5456–5468, C:181–226 |
| 2.0 s | `SNK_ATTACH_WAIT` | The driver's own second look finds Rp | G:387–400, 524, T:6401–6407 |
| 2.2 s | `SNK_WAIT_CAPABILITIES` | Role: takes power, USB device. Waits 310 ms for an offer | T:4993–5021, 5624–5648 |
| 2.5 s | `SOFT_RESET_SEND` | Asks for a new start, as VBUS was never low | T:5636–5638, 5992–6014 |
| 2.5 s | `ERROR_RECOVERY` | The dock answers as USB device. **Same role on both ends** | T:3997–4005 |
| 2.5 s | `PORT_RESET` | Partner dropped, 0 mA, **pins stay on Rd** | T:4928–4970, 6298–6302 |
| 3.5 s | `TOGGLING` | From here on: section 3 | |

The charger driver sees no contract and uses its 500 mA default (K
`drivers/power/supply/mt6375-charger.c:1227–1249`). A replug gives the dock a real detach, and it
starts again as USB host. Then the role swap to USB device works as normal.

If the dock follows the PD standard strictly, it opens its own pins when it gets the soft reset with its
own role in it. Then all is well (**model**). So the failure needs a dock that only answers.

## 3. A second gap: waiting for good

**Fact.**

- After a port reset with the plug in, the pins look as before. The driver knows that this may give no
  alert (comment at G:387–393). It looks again only once after the start, and when VBUS comes back (G:368–381).
- The MediaTek driver sets `EN_LOOK4CONNECTION_ALERT`: an alert when the search ends, also with unchanged
  pins (V `tcpc_mt6375.c:1534–1539`). BuntOS does not set it. Setting it once in the init is not enough:
  each port reset overwrites that register (C:308–310).
- The comments at G:371–372 and 389–390 say that this port does not toggle. That was right before
  the port got both roles.

**Not known:** whether this chip alerts without that bit. In the model both ways fail: without an alert
TCPM waits in `TOGGLING` for good, with one it repeats the mismatch every 1.6 s.

**Inference.** This gap decides how the port looks when it fails. Closing it alone does not find the dock.

## 4. Test with a model

The real `tcpm.c`, `tcpci.c` and `tcpci_mt6375.c` of K ran in User Mode Linux. The chip registers and the
power source were a model that I wrote. **It shows what TCPM does with an assumed dock. It does not show
what the real dock or chip does.** DisplayPort, sleep, the charger and giving power were not in the model.

| Source at the start | Now | With 0281 on | With `self-powered` |
|---|---|---|---|
| Dock, contract, USB device, answers | **No partner** | Found, 1 hard reset | Found |
| Same, chip alerts after each search | **No partner**, repeats | Found, 1 hard reset | Found |
| Same, dock strict with roles | Found, dock cuts VBUS itself | Same as now | Found |
| Same, dock keeps its role over a hard reset | **No partner** | **No partner**, 2 hard resets, then as now | Found |
| Dock, contract, still USB host | Found | Same as now | Found, VBUS cut |
| Dock, no contract, still sends offers | Found | Same as now | Found, VBUS cut |
| Dock, no contract, stopped sending | Found, 1 hard reset | Same as now | Found, VBUS cut |
| Charger, contract | Found, VBUS stays | Same as now | Found, VBUS cut |
| Charger, no contract, stopped sending | Found, 1 hard reset | Same as now | Found, VBUS cut |
| Nothing, then the dock | Found | Same as now | Found |

With 0281 built in and off, the first row fails as before. The workaround of section 6 found the dock in the
first two rows. A replug did so in the first row.

## 5. Causes, ranked

| # | Cause | For | Against | How to tell |
|---|---|---|---|---|
| 1 | Same data role, error recovery without effect | Only the dock swaps roles. Fits the power, the missing partner and the replug. Seen in the model | No log yet. Needs a dock that answers, and pins that stay on Rd through LK | Log has `Data role mismatch` |
| 2 | No alert after a later search (section 3) | Known to the driver authors for the start | The second look at 2 s covers the first try. Mac works | Log ends in `TOGGLING`, no mismatch, `0x1d` shows Rp |
| 3 | The search does not start. MediaTek waits 30 µs before the command (V `tcpc_mt6375.c:1757–1763`), C:221–225 does not | Real difference | Would also hit replugs and the Mac at random | `0x1a` = `0x4a` and `0x1d` stays `0x20` with the dock in |
| 4 | Dock gave up on PD | Up to 30 s without an answer | TCPM sends a hard reset then (T:6009–6010). Found in the model | Log has `HARD_RESET_SEND` and then `SNK_READY` or `SNK_UNATTACHED` |
| 5 | 9 V from the old contract opens the input switch (pump limit 6.5 V after a reset) | `charge-up` warns of it | Power would not arrive, and `charge-up` writes the limit first | `0x1e` bit 2 is 0, charger `online` 0 |
| 6 | Driver not loaded, or waits for the USB/DP selector | Would give no partner | A replug would not help | No `/sys/class/typec/port0` |

## 6. Workaround without a new kernel

`port_type` starts a port reset with the pins of the new type (T:7583–7608, 6301–6302). As `source` the
tablet shows Rp. The dock then sees no Rd, which is a detach. Back on `dual` it attaches fresh.

Run as root, only when step 1 shows the failure:

```sh
P=/sys/class/typec/port0
if [ ! -e /sys/class/typec/port0-partner ] && grep -q '\[dual\]' $P/port_type &&
   [ "$(cat /sys/class/power_supply/mt6375-charger/online)" = 1 ] &&
   [ "$(cat /sys/class/power_supply/mm8013/capacity)" -ge 20 ]; then
	trap 'echo dual > $P/port_type' EXIT
	echo source > $P/port_type
	sleep 0.25
fi
```

Paste it into a script or a subshell: the `trap` puts `dual` back when that ends.

**Risks.**

- **VBUS goes away for 1–2 s.** With an empty battery the tablet turns off. Hence the 20% check.
- **Do not wait longer than 0.25 s.** As `source` the tablet gives 5 V to a partner that shows Rd for
  200 ms, after a 100 ms reset.
- **Not in the charging screen.** It turns the tablet off after two checks, one second apart, without power
  (U `bsp/lenovo-tb375fc/mkosi.extra/usr/libexec/buntos/charging-screen:333–341`).

If it works, a small unit can run it once per normal boot, about 15 s after `buntos-charge`. Do not make
that unit before step 1 has shown the cause.

**Do not reload the driver instead.** Upstream saw a kernel error in `tcpm_unregister_port`. The model
gives one there on each unbind, with and without a partner: the driver unregisters the port from a devres
action (G:424–427, 502–503). `devres_release_all()` has taken the memory off its list by then, and
`devm_kfree()` in T:7750 warns (K `drivers/base/devres.c:1184`). The model went on after it. I cannot say
that this is the error that upstream saw. Unregistering in `remove()` would avoid this one.

## 7. Fixes

| | Fix | Good | Bad |
|---|---|---|---|
| **A** | **0281: hard reset on a role mismatch** | Acts only where the port is dead today. Chargers and computers never get there | VBUS away about 1 s, once per start. A dock that keeps its role still fails |
| B | Open the pins on the way down, as MediaTek does | Partner starts clean. Tested by the vendor | Cuts VBUS at each restart, for all sources. No help after a crash or the 10 s power key |
| C | `self-powered` in the connector node | One line, true for a tablet, many phones have it | Cuts VBUS at **each start** for a charger or PC. The driver avoids this on purpose (G:187, 274–278). Changes the power data sent to chargers (T:7945–7950) |
| D | Alert or second look after each search | Closes section 3 | Does not find the dock |
| E | Take over the role of the dock without a reset | VBUS stays | A larger change in TCPM, and DisplayPort mode is in an unknown state |

**Recommended:** step 1, then A as a test. If A works with your dock, add D. Think about B if starts after a
clean restart should not need a hard reset.

### Draft patch 0281

`patches/rebased/0004-kernel-add-a-hard-reset-for-a-dock-that-kept-the-oth.patch`, for a source tree with 0278 to 0280.

- Parameter `tcpm.role_mismatch_hard_reset`, **off by default**. On: a file in `/etc/modprobe.d/` with
  `options tcpm role_mismatch_hard_reset=1`.
- Acts only when this port takes power, is not `self-powered`, and has sent fewer than two hard resets in a row.
- Applies after 0280. `tcpm.o` and `tcpci_mt6375.o` compile for arm64 without warnings. Not linked into a full
  kernel, **not tested on the tablet**.

### Risk check (inference)

| Use | Effect of 0281 when on |
|---|---|
| Empty battery on a dock | **Can turn the tablet off once.** The dock then starts fresh, and the tablet starts by itself |
| PPS direct charging (0176, 0177) | None: a charger is the USB host, so there is no mismatch |
| Charging in sleep (0204, 0205) | None for chargers. With a dock, only if a mismatch comes up during sleep |
| Charging screen with a dock | Possible: the power gap looks like a pulled plug, and the tablet turns off and on again once |
| Plain charger, USB-A cable to a PC | None: no PD messages |
| PC with USB-C, gadget network, root shell | None: the PC is the USB host |
| DisplayPort (0258–0270) | A hard reset ends DP mode. TCPM then starts it as after a replug |

## 8. Test plan

Ask the user before each restart. Save open work. Battery above 50%. Keep Wi-Fi SSH open: the USB network does
not work while the dock is in. Stop at the first result that is not listed.

### Step 0: Read only, dock plugged in after the start

```sh
cat /sys/class/typec/port0/{data_role,power_role,port_type,power_operation_mode}
ls -d /sys/class/typec/port0-partner
sudo cat /sys/kernel/debug/usb/tcpm-*/log | grep -E 'DR_SWAP|mismatch|usb-role'
```

- **Expected:** `[host]`, `[sink]`, `[dual]`, `usb_power_delivery`, a partner, and `DR_SWAP_ACCEPT` in the log.
- **If there is no role swap:** the dock is not the USB device by a swap. Cause 1 is then unlikely.
- **Way back:** not needed.

### Step 1: Read only, with the dock not found

Restart once with the dock in. Wait one minute after the desktop is there.

```sh
uptime -s; cat /proc/cmdline | grep -o 'buntos.lk_boot[a-z]*=[^ ]*'
ls -d /sys/class/typec/port0 /sys/class/typec/port0-partner
cat /sys/class/typec/port0/power_operation_mode
grep . /sys/class/power_supply/{mt6375-charger,tcpm-source-psy-*}/online
sudo sh -c 'cat /sys/kernel/debug/usb/tcpm-*/log' > ~/tcpm-dock.txt
grep -nE 'mismatch|RECOVERY|HARD_RESET|SOFT_RESET|TOGGLING|CC1|VBUS' ~/tcpm-dock.txt
for r in 0x19 0x1a 0x1d 0x1e; do sudo i2cget -f -y 5 0x4e $r; done
```

These four registers (control, role, CC status, power status) are only read. Do not dump the whole chip. If
`i2cget` is missing, skip this line: the log is enough for cause 1.

| Result | Meaning | Next |
|---|---|---|
| `Data role mismatch`, then `TOGGLING` or a repeat | **Cause 1** | Step 2 |
| No mismatch, last state `TOGGLING`, `0x1d` between `0x11` and `0x1c` | Cause 2 | Fix D |
| No mismatch, `0x1a` = `0x4a`, `0x1d` = `0x20` each time | Cause 3 | Add the 30 µs wait |
| `HARD_RESET_SEND`, no `SNK_READY` | Cause 4 | Keep the log, look at the dock's answers |
| `0x1e` bit 2 is 0 (last hex digit is `0`–`3` or `8`–`b`) | Cause 5 | Read the pump limits |
| No `port0` | Cause 6 | `journalctl -b -u buntos-charge` |
| Partner is there | Not reproduced | Try the charging-screen way and the other plug side |

- **Stop:** the tablet gets hot at the plug, or charging starts and stops.
- **Way back:** replug the dock.

### Step 2: The workaround

Run the script of section 6 once, by Wi-Fi SSH.

- **Expected:** power away for 1–2 s, then a partner within 5 s, `[host]`, USB devices and the monitor.
- **Stop:** no partner after 10 s, or `port_type` does not show `[dual]`. Do not repeat it more than twice.
- **Way back:** `echo dual > /sys/class/typec/port0/port_type`, then a replug. A restart also gives `dual`.

This step supports cause 1 but does not prove it: a detach helps against causes 2 and 3 too.

### Step 3: The test kernel with 0281

Build and install as in `docs/build.md`, slot B only. First start **without** the option: all must be as
before. Then add the option and check `cat /sys/module/tcpm/parameters/role_mismatch_hard_reset` = `Y`.

| Start with | Expected | Hard resets in the log |
|---|---|---|
| Nothing, then plug in the dock, both plug sides | As today, with monitor | 0 |
| Dock, `systemctl reboot` | Partner, USB, monitor. Log: `initiating hard reset`, then `SNK_READY` | 1 |
| Dock on a tablet that is off, then hold the power key in the charging screen | Same. The charging screen may turn off and on once | 0–1 |
| Dock, 10 s power key | Same as `systemctl reboot` | 0–1 |
| PPS charger, then direct charging | About 8 A into the battery as before, no break in VBUS | as without the option |
| PD charger without PPS, 9 V | 9 V contract | as without the option |
| Plain 5 V charger | Charges at its rate | as without the option |
| PC with a USB-A cable | Gadget network and root shell as before | as without the option |
| PC or Mac with USB-C | USB device, charges | as without the option |
| Monitor that takes power from the tablet | 5 V out, partner | 0 |
| Charger in sleep for 30 min | Charges, checks go on | 0 |
| Dock in sleep for 10 min, then wake | Dock and monitor back as today | 0 |

- **Stop:** more than two hard resets in one start, a tablet that turns off with more than 20% battery, or
  any change with a charger or PC.
- **Way back:** remove the option and restart. If the kernel does not start, use the old boot image in slot B
  (`docs/build.md`). Slot A stays as it is.

### Step 4: Battery below 10%, only if the option should become the default

With the user at the tablet: restart with the dock in. Expected: found, or the tablet turns off once and starts
again by itself. **Stop** if it turns off twice. **Way back:** a normal charger instead of the dock.

## 9. Not known

- What the preloader and LK do with the CC pins and with PD.
- How this dock, and the owner's dock, answer a message with the wrong role.
- Whether the chip alerts when a search ends on unchanged pins.
- Whether the stock Lenovo driver opens the pins at a restart as the OnePlus source does.
