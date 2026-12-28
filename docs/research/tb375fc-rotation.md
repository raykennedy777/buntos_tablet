# TB375FC automatic rotation

Written on 2026-12-24. All parts are ready on the Mac. **Result on the tablet (2026-12-24, kernel `-12`):** the accelerometer works after a restart with
`accel=1` (9.86 m/s² in total, "normal" on its stand). A reload of the driver without a restart fails: "sensor hub did not answer READY: -110". Open: the four
directions with the cover off, the switch, the power use.

## How it works

| Part | Where | What it does |
|---|---|---|
| Driver | Kernel patch `0310`, `tb375fc_scp.accel=1`, off by default | Offers the accelerometer of the sensor hub as the IIO device `tb375fc-accel` |
| Service | `iio-sensor-proxy` 3.7, in the image already | Reads it every 0.7 s while a program claims it, and tells which edge is up |
| Compositor | `source/comp/src/auto_rotate.rs`, `sync_auto_rotate` in `udev.rs` | Claims the sensor, and turns the built-in screen |
| Switch | Settings › Displays, and a tile for the control center (add it with "edit") | On by default. Hidden without an accelerometer |

- **The picture follows** while the switch is on and the built-in screen shows its own picture (not off, not a mirror).
- **Keyboard cover in use:** standard orientation, and no claim. A cover that is folded back (`SW_TABLET_MODE`) does not count.
- **Switch off:** the orientation of that moment stays, also after the next login.
- **Manual rotation** in Settings is grey while the switch is on. The D-Bus method `SetOutputRotation` turns the switch off.
- **External screens never turn.** Touch and pen use the rotation of the output, so they turn with the picture.
- **D-Bus:** `GetAutoRotate` → `(on, sensor there)`, `SetAutoRotate(b)`, signal `AutoRotateChanged(bb)`.

## Power

- The sensor starts with the first read and stops 3 s after the last one (`accel_idle_ms`). The compositor releases its claim when
  the screen goes off, so no read comes then.
- The driver stops the sensor before a system sleep. The next read after the sleep starts it.
- While the picture follows, the hub sends 10 samples per second. The current that this costs is not measured.

## What is proven, and what is not

| Claim | Basis |
|---|---|
| Start, stop, sleep, a hub that does not answer, a hub without the sensor, unload | Test of the real driver with a model of the hub: `scripts/rotation-test/`, 0 failures |
| `iio-sensor-proxy` accepts the values, and all four edges come out right **if the matrix is right** | The same test, with its real code for orientation, matrix and scale |
| Rules for turning, claim and release, a restart of the service, D-Bus methods | Tests in `source/comp`, some on a real bus |
| Turning the real screen from the event loop (`sync_auto_rotate`), the look of the new switch and tile | Compiled and read. No test |
| The mount matrix `0,1,0; -1,0,0; 0,0,1` | Read from the display and touch settings of Android. No measurement |
| The hub of the tablet has sensor type 1 and sends data as in the MediaTek source | Read from code only |
| A reload of `tb375fc_scp` works while the hub runs | `0276` has code for it. Not tried |

## Risks

1. **Wrong direction.** The signs of the matrix can be wrong. Step 5 of the test shows it, and the udev rule there corrects it without a new
   kernel.
2. **No data.** Then reads give an error and the picture stays as it is. The light sensor continues.
3. **The stock driver asks for a faster SCP clock** (level 700) for the accelerometer. Ours does not. Late samples would point to that.
4. **No factory calibration goes to the hub.** Expect a small offset. It does not matter for four orientations.
5. **A turned screen can cost more GPU time:** the hardware cursor, the overlay path and the fast blur work only without rotation.
6. **A new module can crash the kernel.** Save open work before step 3.

## Test on the tablet

**The user must agree** before step 3 (driver) and step 6 (closes the session). Commands with `R` run as root:
`scripts/tablet-root.sh <<'E' … E`. Take the keyboard cover off for steps 4 to 7.

1. **Is the sensor there?** `R` Changes nothing.

   ```bash
   uname -r; dmesg | grep 'tb375fc-scp: sensor type'; cat /sys/module/tb375fc_scp/parameters/stage
   ```

   Expect `7.2.12-tb375fc-11`, a line with `sensor type 1 gain …`, and `3`. No line: the log is full, look in `journalctl -k -b`. No `type 1`
   there: stop, the hub has no accelerometer for us.

2. **Copy the module** (Mac, in this repository). For another kernel, build it again: the version must match `uname -r`.

   ```bash
   scripts/vm-job.sh rotation 'cat $J/tb375fc_scp.ko' </dev/null | ssh ray@xiaoxin-pad 'cat >tb375fc_scp.ko; sha256sum tb375fc_scp.ko'
   scp scripts/rotation-test/follow.sh ray@xiaoxin-pad:
   ```

   Expect `8868dd8f96441876cb664c77f928db1329fd8a67dd76bb77cc7eba3ad23311c1`.

3. **Load it.** `R`, after a yes from the user. The light sensor is away for some seconds.

   ```bash
   systemctl stop iio-sensor-proxy; rmmod tb375fc_scp && insmod /home/ray/tb375fc_scp.ko stage=3 accel=1
   sleep 3; dmesg | tail -20; grep . /sys/bus/iio/devices/*/name; systemctl is-active iio-sensor-proxy
   ```

   Expect `tb375fc-als`, `tb375fc-accel` and `active`. If the hub does not answer after the reload, put the file
   `options tb375fc_scp stage=3 accel=1` in `/etc/modprobe.d/tb375fc-accel.conf`, put the module in
   `/lib/modules/$(uname -r)/updates/`, run `depmod`, and restart the tablet (ask the user).

4. **Values.** `R` Four times: held upright, left edge up, upside down, right edge up.

   ```bash
   cd "$(dirname "$(grep -l tb375fc-accel /sys/bus/iio/devices/*/name)")"
   cat in_accel_scale in_accel_mount_matrix; for i in 1 2 3; do cat in_accel_{x,y,z}_raw | xargs; sleep 1; done
   ```

   Expect about ±9.8 for raw × scale on x or y, the other axis after a quarter turn, and about 0 on the rest.

5. **The picture turns, with the installed compositor.** `R`, screen on and unlocked. Turn the tablet to each edge during the 60 s.

   ```bash
   bash /home/ray/follow.sh 60 ray DSI-1
   ```

   Expect `left-up -> 90` when the left edge is up, and a picture that stands upright. Check touch in each orientation.
   **Wrong direction:** write a rule, and repeat this step. If the picture is upside down each time, negate the first two rows:

   ```bash
   echo 'SUBSYSTEM=="iio", ATTR{name}=="tb375fc-accel", ENV{ACCEL_MOUNT_MATRIX}="0,-1,0;1,0,0;0,0,1"' >/etc/udev/rules.d/61-tb375fc-accel.rules
   udevadm control --reload; udevadm trigger -s iio; systemctl restart iio-sensor-proxy
   ```

   **Current:** compare the battery current before, during and 10 s after `follow.sh`, screen on, brightness fixed. Before and after must be equal.

6. **The desktop part.** After a yes from the user: build and install the desktop packages from `source/` with these commits
   ([build.md](../build.md), "Desktop packages"). Log out and in. All apps close. Then, as `ray` in the session:

   ```bash
   busctl --user call org.buntos.Compositor /org/buntos/Compositor org.buntos.Compositor1 GetAutoRotate
   ```

   Expect `bb true true`. Then check, one after the other: the picture follows; Settings › Displays has "Auto Rotate" ("Rotate Automatically" before patch 0040); off keeps
   the orientation; the cover brings back the standard orientation; the cover folded back lets it follow again; an external screen does
   not turn; a pen line follows the tip in each orientation.

7. **Sleep.** After a yes from the user: one sleep of 5 minutes with the power key. Expect the usual current, a wake-up as before, and a
   picture that follows again.

**Undo:** `R` `systemctl stop iio-sensor-proxy; rmmod tb375fc_scp; modprobe tb375fc_scp; rm -f /etc/udev/rules.d/61-tb375fc-accel.rules`, or
restart the tablet: the installed module loads again. For the desktop, install the packages from before again.

**When all steps pass:** set `options tb375fc_scp stage=3 accel=1` in
`source/bsp/lenovo-tb375fc/mkosi.extra/usr/lib/modprobe.d/tb375fc-scp.conf`, put a corrected matrix into the driver, and correct the line about
auto-rotation in `source/README.md`.

## Build traps

- **`cargo test` with `-p bunt-comp` together with other packages hangs** in `a_client_that_reads_late_is_kept_through_a_burst_of_events`, also
  without these commits (seen 5 of 5 times; the unchanged source 1 of 1). Test `bunt-comp` alone.
- **`cargo fmt` changes `shell/src/launcher.rs`,** which upstream did not format. Take that change back.
