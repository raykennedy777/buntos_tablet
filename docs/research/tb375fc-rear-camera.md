# Rear camera of the TB375FC

Written on 2026-12-24 from source code, before the first test. The results are directly below. State and next step:
`docs/issues/kernel.md`, "Rear camera has no driver".

**Fact** = two sources agree. **Inference** = one source, or my conclusion.


**Result on the tablet (2026-12-24 18:14, kernel `-12`): OV13B10 at 0x36.** Register `0x300a` = `0x560d42`. No answer at `0x11` and `0x10`. `0x50` (EEPROM) answers, `0x0c`
(focus motor, without power) does not. The rails were the same before and after, and the front camera gave 10 frames. `TB375FC_REAR_CAMERA` is 2.

**The rear camera works on kernel `-13` (18:43):** `cam -l` shows both cameras, the rear one gives frames at 30 fps (some are dropped: software ISP), and ten changes between the cameras
gave no error. Open: a first picture (user), colours, focus motor (`TB375FC_REAR_LENS`), the EEPROM at `0x50`.

## 1. Sources

| Short name | Source |
|---|---|
| A | `cust_mt6897_camera_v4l2.dtsi` in the public Lenovo source: `lenovo-mt8792-devs/android_kernel_lenovo_mt8792-modules`, branch `lineage-24.0`, commit `54af475` (GPL-2.0) |
| B | The stock device tree of the tablet, as upstream read it (`source/docs/tb375fc/camera.md`, sections 2.2 and 2.4) |
| C | The sensor and lens drivers in the same repository as A: `gc13a0_mipi_raw`, `ov13b10_mipi_raw`, `GT9772AF` |
| D | MediaTek's `seninf` driver for this SoC (OnePlus source, branch `oneplus/mt6897_b_16.0.0_oneplus_pad`) |

## 2. Hardware

| Part | Value | Sources | State |
|---|---|---|---|
| Sensor | GC13A0 at 0x11, or OV13B10 at 0x36 or 0x10 | A, B, C | Not identified |
| I2C | `i2c4` (0x11b71000), SCL GPIO145, SDA GPIO146 | A | Inference until the stock tree is read (section 6) |
| DVDD | GPIO38 high. The hardware fixes the voltage | A, B | Fact; the voltage is unknown, 1.2 V is usual |
| AVDD | GPIO36, 2.8 V, shared with the front camera | A, B | Fact; works at the front |
| DOVDD | MT6368 VSIM2, 1.8 V, shared with the front camera | A, B | Fact; works at the front |
| Reset | GPIO116, low = reset | A, B | Fact |
| Clock | `camtg2` on GPIO124, 24 MHz. Drive 4 mA (GC13A0), 6 mA (OV13B10) | A, B, C | Fact |
| Receiver | CSI port 1, four lanes, trim fuse at 0x1d8 | A, B | Fact |
| Focus motor | GT9772 at 0x0c on `i2c4`, supply VIBR at 2.8 V | A, C (supply: also B) | Type and address are an inference |
| EEPROM | 0x50, or 0x58 with the OV13B10 | A, C | Inference; not used |
| Flash light | OCP811, GPIO119 torch, GPIO120 enable | A | Inference; not used |

Chip IDs: GC13A0 register 0x03f0 = 0x13a0; OV13B10 register 0x300a = 0x560d42.

## 3. What is ready

All of it compiles without a warning, and checkpatch is clean. The bindings were not checked with `dt_binding_check`: dt-schema is not in
the build VM.

| Part | Where | Notes |
|---|---|---|
| Chip ID test | `scripts/rear-camera/` | One module, kernel `-11`, no new kernel |
| GC13A0 driver | patches 0320, 0321 | 4208×3120, 4208×2368, 2104×1560, 30 fps |
| OV13B10 driver | patches 0322, 0323 | Driver of mainline, plus device tree, 24 MHz and `get_selection` |
| CSI port 1 | patches 0324, 0325 | `seninf3`, analog part at 0x8000, clock `SENINF1`. Then the same path as the front camera |
| Focus motor | patches 0326, 0327 | Position 0 to 1023, no autofocus |
| Device tree | `source/kernel/tb375fc/test-kernel/rear-camera.dtsi` | Off by default |
| libcamera | `source/bsp/lenovo-tb375fc/libcamera/0003-…` | Gain model and black level of both sensors |

### Register tables

- GC13A0: from C, with the phase detection pixels off (0x0080, 0x00a0, 0x00c3), as in the vendor's own settings without them. The vendor has
  the table of the 2104×1560 mode, but does not use it.
- OV13B10: from mainline. For 24 MHz three PLL registers change (0x0303, 0x0305, 0x0325). C has the same values. C differs from mainline in ten
  more registers (0x0327, 0x3011, 0x3621 to 0x3623, 0x37c5, 0x37e4, 0x3823, 0x3827, 0x3f02, 0x3f03, 0x4500). Look there first if the picture has
  noise or stripes.
- GT9772: from C. The vendor also writes 0xab to register 0xed, and says that register 0x00 reads 0xf2. Closed user space sets the damping.
  Our driver does none of this.

## 4. The front camera stays safe

- The media device is complete only when each sensor is bound. A rear sensor that never binds would so take the front camera away.
- `seninf` therefore adds CSI port 1 only if the drivers of the rear sensor and its lens have probed. If not, it logs
  `no driver has the camera on CSI port 1, continuing without it`, and the front camera has the same path as before.
- `seninf` looks once, when it loads. A sensor driver that loads later counts only after the next start.
- With `TB375FC_REAR_CAMERA` 0, the compiled device tree gains only the trim fuse, the second clock and an empty port 2.
- One camera runs at a time. libcamera switches the media links. Both links on gives `EBUSY`.
- Face unlock takes the camera with the location "front" (`face-engine.cpp`, `preferred()`).

## 5. Open points

- **Voltage of DVDD.** GPIO38 only switches it. The stock kernel switches the same pin, so the voltage is the one that the module expects.
- **The focus motor can hold the bus low** while VIBR is off. The ID test then says `a line stays low`.
- **The lens keeps its power.** libcamera opens the lens device for as long as a program has a camera manager, and PipeWire always has one.
  VIBR would stay on while the tablet is awake. Keep `TB375FC_REAR_LENS` at 0 until libcamera has autofocus for this pipeline.
- **No autofocus:** the software ISP of libcamera 0.7.2 has none. Without the lens the picture is sharp at one distance only.
- **No tuning file.** libcamera then uses `uncalibrated.yaml`, as for the front camera. A real one needs pictures of a colour chart.
- **OV13B10 supplies** come on together (`regulator_bulk_enable`), not in the order of the vendor.
- **Direction of the picture:** the mounting angle is unknown. If the picture is turned, add `rotation` to the sensor node.

## 6. Tests on the tablet

Do them in this order. Stop at the first that fails.

### Step 0: the stock device tree (read only)

```sh
cd ~/buntos-build/img/vb
grep -n -A60 'i2c@11b71000 {' stock.dts | grep -nE 'i2c@|clock-frequency|pinctrl|sensor|camera|@c |@11|@36|@10|reg = |compatible|status'
grep -n -A6 'csi-data1@1d8\|seninf-csi-port-1' stock.dts
grep -n 'gt9772\|dw97\|ak73\|camera_af\|camera-af' stock.dts
```

Expected: the sensor nodes and the lens are under `i2c@11b71000`. If they are under another bus, do not run step 1: the pins are then wrong.

### Step 1: chip ID (kernel `-11`, no restart)

1. Mac: `scripts/rear-camera/build.sh`, then copy the folder:
   `scp -r scripts/rear-camera ray@xiaoxin-pad:/tmp/`. For a kernel other than `-11`, build again first.
2. Ask the user. Close each camera program.
3. Tablet, as root: `bash /tmp/rear-camera/id-test.sh`

Expected, for a GC13A0:

```text
rear-camera-id: DOVDD is set to … uV, AVDD to 2800000 uV
rear-camera-id: power on, MCLK 24000000 Hz, reset …, DVDD switch …
rear-camera-id: idle bus: SCL 1, SDA 1
rear-camera-id: 0x11 (GC13A0): register 0x03f0 = 0x13a0, MATCH
rear-camera-id: power off, reset …, DVDD switch …
rear-camera-id: end (0)
```

The rails before and after must be the same. Undo: nothing, the module does not stay loaded. Then start the front camera once.

| Result | Meaning |
|---|---|
| `MATCH` | Go to step 2 with that sensor |
| `the front camera is on` | Close the camera and wait 5 s |
| `a line stays low` | No pull-up, or the focus motor holds the bus. Stop |
| No match, but the scan finds an address | Another sensor. Stop |

### Step 2: kernel with the rear camera (restart, ask the user)

1. Mac, in `source/kernel/tb375fc/test-kernel/test-stage.dtsi`: set `TB375FC_REAR_CAMERA` to 1 (GC13A0), 2 (OV13B10 at 0x36) or 3 (OV13B10 at
   0x10). Leave `TB375FC_REAR_LENS` at 0.
2. Build and install the kernel (`docs/build.md`, section 5) and libcamera (`source/bsp/lenovo-tb375fc/libcamera/build.sh`).
3. After the start: `sudo dmesg | grep -E 'gc13a0|ov13b10|seninf|camsv'`

Expected: the chip ID (GC13A0 only; the OV13B10 driver reports only errors), and `CSI port 0, 4 lanes` and `CSI port 1, 4 lanes` from `seninf`.
Undo: start the kernel before it.

### Step 3: the front camera still works

`/opt/libcamera/bin/cam -l` shows two cameras. Then, with the ID of the front camera: `/opt/libcamera/bin/cam -c '<ID>' -C10`. Expected: 10
frames. Then try face unlock.

### Step 4: frames from the rear camera, nothing saved

`/opt/libcamera/bin/cam -c '<rear ID>' -C10`. Expected: 10 frames, `bytesused` more than 0, about 30 fps.

If no frame comes, start it again with `-C` in place of `-C10`, and read this while it runs:
`sudo sh -c 'cat /sys/kernel/debug/*seninf*/status'`. `CSI port 1` must be there.

| `status` | Meaning |
|---|---|
| Packets 0 | The sensor sends nothing, or the analog part of port 1 is wrong |
| Packets count, CRC or ECC errors | Settle or trail time (`SENINF_DPHY_*_NS`) |
| Packets good, mux size 0 | Path from `seninf3` to mux1 |

### Step 5: change between the cameras

Five times front, then rear, 10 frames each. Expected: no error, and nothing new in `dmesg`.

### Step 6: first picture (ask the user: a picture can show people)

Point the tablet at an object 1 m to 3 m away and open the camera app. Do not put the picture in git or in an outside service.
