> **Report by Gemini Neon, 2026-12-27, read only. Not a result.** Paths are on the tablet. What the main thread checked is in
> [desktop.md](../issues/desktop.md#fast-pen-lines-have-gaps). Confirmed: the BOE firmware runs. **Wrong: that this tablet has a Tianma panel.** Its bootloader log says BOE,
> so the main cause named here and experiments 1 and 2 are out. Confirmed later, for the first of two words: bits 5 to 0 are the clean low bits of the pressure.

# Active Pen Random-Pressure Investigation (Lenovo TB375FC / NT36532)

## Most Probable Cause (65% confidence)

**This Tianma-panel tablet is running the BOE touch firmware (`novatek_ts_fw_boe.bin`) instead of the Tianma firmware (`novatek_ts_fw_tm.bin`) — and if GPIO 184 reads 0 at probe, `panel-novatek-nt36532` likely also ran the BOE DDIC init sequence.** The BOE and Tianma touch firmwares share the same WGP decoder code, but differ heavily in the hardware AFE/correlator tables (`0x105c00..0x105cf7` -> loaded to `0x123600`/`0x127210`), scan/slot timing tables (`0x102070`, `0x113df0..0x113ffa`), and panel TCON sync byte (`0x7e` vs `0x80`).

Crucially, **the recorded pressure is NOT random noise**: separating the 8.38 ms reports into the two alternating 60 Hz radio words (`W1`/`W2`) reveals that **Stream A `bits[5:0]` (`s0`) is the clean, uncorrupted low 6 bits of real pressure `P[5:0]` (0..63)**, saturating rock-solid at `63` (`111111`) for 74 consecutive frames at full force, while `bits[11:6]` (`s1`) follows a deterministic, noise-free, **many-to-one** mapping ending at `000000` (`0x03F` at max force), and **Stream B** collapses to `xx0000_xx0000`. That noise-free, slot-dependent, non-injective collapse is the signature of a fixed correlator/slot-timing mismatch.

**Why confidence is 65% (evidence does not yet decide the cause alone):** We have not yet tested `novatek_ts_fw_tm.bin` on this tablet (read-only session), nor confirmed why GPIO 184 produced index 0. A **30% alternative** remains: a pen-side encoding/timing mismatch (or pen hardware fault) that persists even with Tianma touch firmware + Tianma panel init.

---

## Key Proof: BOE Firmware Was Running on This Tianma Tablet

- **FACT** (`/home/ray/buntos-build/repo/docs/hw/lenovo-tb375fc.md:263,332,349`; `lsblk -o NAME,PARTLABEL,START`): This exact physical tablet (`userdata` start `22429696 = 2803712*8`, `buntos` start `81590272 = 10198784*8`) has a **Tianma panel** (`atag,videolfb = nt36532_dsi_vdo_144hz_tianma_lcm_drv`; early bring-up measured `GPIO184 == 1`).
- **FACT** (disassembly of `novatek_ts_fw_boe.bin` vs `novatek_ts_fw_tm.bin`, ILM at file offset `0x200`):
  - `novatek_ts_fw_boe.bin`: `$gp = 0x116460` (`ILM 0x00354`), `ITB = 0x1b444`, DLM size `0x14178`. `report_struct` pressure = **`0x117a32`** (`ILM 0x19bd4: shi.gp $r0, [0x117a32]`); report ring buffers `+0x46` = **`0x115d2a`** & **`0x115d7a`** (`0x115ce4`/`0x115d34`); `a5 ff` init = **`0x1163d0`** (`ILM 0x0758a`); `pen_struct` = **`0x117b4c`** (`+0x58 = 0x117ba4`); `0x116410[]` array is filled with **`0x0b`** (`ILM 0x158b0..0x158d8`).
  - `novatek_ts_fw_tm.bin`: `$gp = 0x116480` (`ILM 0x00354`), `ITB = 0x1b840`, DLM size `0x141b8`. All the above sit **`+0x48` higher**: `report_struct` pressure = **`0x117a7a`** (`ILM 0x19fc8`), ring buffers `+0x46` = **`0x115d72`** & **`0x115dc2`** (`0x115d2a` is a 1-byte boolean flag), `a5 ff` init = **`0x116418`**, `pen_struct` = **`0x117b94`** (`+0x58 = 0x117bec`).
- **FACT** (`~/pen-test/results/2026-12-27_072329/summary.txt` & `2026-12-25_201529/summary.txt`):
  - Live RAM scan found pressure at **`0x117a32` (LE)**, **`0x115d2a` (BE)**, **`0x115d7a` (BE)** (9/9 records each) — exact **BOE** addresses!
  - `0x116418` held **`0b 0b`** (2026-12-27) and `0x116416` held **`00 0b` = 2816 LE** (2026-12-25) — exact **BOE** `0x116410[]` array!
  - `constants below 0x112000 equal to novatek_ts_fw_tm.bin: 59 %` because `scan.py:5` compared live BOE RAM against `novatek_ts_fw_tm.bin` (BOE vs TM DLM match 85% statically below `0x112000`, minus ~26% runtime-modified RAM).
- **FACT** (BOE vs TM DLM diff, `0x22000` -> RAM `0x100000`):
  - `0x105c00..0x105cf7` (mirrored `0x10f000..0x10f0f7`) differs completely (`BOE: c8220811... / c00bbc0d... / 0x29..2a` vs `TM: 28174617... / 00000000...8013e0f4... / 0x2e`). Code copies `0x105700..0x105f20` into ICM **`0x123600`/`0x123a00`** (`TM 0x0a8aa..0x0a8fa`) and DMAs `0x105b10` (0x400 B) to ICS **`0x127210`** (`TM 0x03420..0x0344e`) — the same `0x123600/0x123e00/0x124e00` hardware demodulator block read by `0x12f08`.
  - Timing/sync tables differ: `0x100012`/`0x104412`/`0x1132f2` (`0x7e` vs `0x80`), `0x102070` every `0x84` B (`0x0bfc` vs `0x0c0e`), `0x113df0..0x113ffa` (`500/480` vs `510/490`, read at `TM 0x0d02a`), plus AFE/baseline pages `0x107800..0x108bff` (45% same) and `0x111000..0x111fff` (22% same).

---

## Answers to the 5 Questions

### Q1. Stock Driver (`nt36532.ko`) & Android vs Our Driver (`novatek-nvt-spi.c`)

- **FACT** (`llvm-objdump`/`llvm-strings` on `/home/ray/buntos-build/android/vendor_dlkm/lib/modules/nt36532.ko` vs `/home/ray/buntos-build/ref/lmod/drivers/input/touchscreen/NT36532/`): Stock `nt36532.ko` (`6.1.112-android14-11`) was built from the exact same codebase (`Boot_Update_Firmware` lines 920/923, `nvt_restore_cmd_func` 2279/2297/2299, `nvt_support_pen_set` sending `0x7b, 0..3`).
- **FACT** (Panel ID selection difference):
  - Stock reads `gpio_184 = gpio_get_value(DISP_ID0_DET)` once in `nvt_driver_init()` (`nt36xxx.c:3955`) **before** touching `reset_gpio` (GPIO 60), while the display is on from LK; `gpio_184 == 0` -> BOE, else Tianma (`nt36xxx_fw_update.c:919-925`).
  - Our driver (`novatek-nvt-spi.c:1188-1197`, confirmed in live `/lib/modules/7.2.12-tb375fc-21/.../novatek-nvt-spi.ko` disassembly `0x1d3c..0x1e54`) calls `devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH)` (asserting TP_RST GPIO 60 LOW) **before** `nvt_spi_get_fw_name()` (`gpiod_get_array_optional(dev, "novatek,panel-id", GPIOD_IN)`), and shares GPIO 184 with `panel0` (`mt6897-lenovo-tb375fc.dts:438,1060`) through `gpiolib_shared.proxy.{7,29}`. `ts->fw_name` is cached at probe and reused on every `pen_mode` reload.
  - **GUESS:** Either asserting TP_RST / probing while `panel0` was off pulled GPIO 184 low, or `gpiod_get_array_optional` / `gpiolib_shared` returned 0/NULL (silent fallback to `names[0] = novatek_ts_fw_boe.bin`). If GPIO 184 reads 0, `panel-novatek-nt36532.c:768-776` also skips `tb375fc_tianma_init_sequence` (which writes extra DDIC pages `0x24`, `0x25`, `0x2a`, `panel-novatek-nt36532.c:516-560`).
- **FACT** (Other init/resume differences — none add a missing pen protocol command):
  1. `0x7b` timing: Stock sends `0x7b 0x00` once at probe (`nt36xxx_fw_update.c:931`); resume restores `ts->pen_state` (default 0) plus `edge_reject` (`0xBA..0xBD`), `edge_grid_zone` (`0x7F`), `game_mode` (`0x79`) (`nt36xxx.c:2279-2299`). Firmware `0x04f76` treats `0x7b 0x00` as a no-op.
  2. Charger notify: Stock polls USB power supply every 1500 ms (`nt36xxx.c:2624`) and sends `0x53` (USB in) / `0x51` (USB out) (`nt36xxx_ext_proc.c:1399`) 500 ms after FW load. Our driver never sends `0x51`/`0x53` (firmware checks them at `TM 0x037f4`/`0x03818` for noise mode).
  3. FW upload & cascade: Both write `TX_AUTO_COPY_EN = 0x1fc925 = 0x56` (`nt36xxx.c:570`, `novatek-nvt-spi.c:564`) so ICM auto-copies both ILM and DLM to ICS; no separate ICS upload exists. Stock uses 63 KB chunks (`NVT_TRANSFER_LEN`), ours uses 4 KB chunks (`NVT_FW_CHUNK`).
  4. Android HAL (`strings` of `/home/ray/buntos-build/android/vendor/bin/hw/vendor.lenovo.hardware.touchscreen-service`): Only opens `/proc/{support_pen,Pen_ID,panel_direction,gesture_control,edge_grid_zone,game_mode}`. Stock `panel-nt36532-dsi-vdo-tianma.c` has no pen or refresh-rate hooks to touch.

### Q2. Reading (and Writing) Chip 2 (ICS) Memory from the Host

- **FACT** (`TM ILM 0x0262c..0x0267c`, `0x02580..0x0262a`, `0x02860..0x0287c`; `nt36xxx_mem_map.h`):
  - Both chips run identical firmware (`ENB_CASC_REG 0x1fb12c` selects `[0x114bfb] = 1` ICM or `2` ICS). Host SPI reaches only ICM; `MMAP_HISTORY_EVENT0_ICS` (`0x121B80`, `nt36xxx.c:1609`) is only firmware-mirrored crash history.
  - Arbitrary ICS SRAM/register access uses ICM's **cascade SPI-master DMA controller at `0x1fc914..0x1fc924`** (same block as `TX_AUTO_COPY_EN = 0x1fc925`):
    - `0x1fc918..0x1fc91a` (24-bit LE): **ICM** (local) SRAM address (`$r2` in `0x2580`)
    - `0x1fc91c..0x1fc91e` (24-bit LE): **ICS** (remote) SRAM/register address (`$r1` in `0x2580`)
    - `0x1fc920..0x1fc922` (24-bit LE): **length** in bytes (`$r3` in `0x2580`)
    - Trigger sequence: write `0x00` to `0x1fc924`; write `0x03` to `0x1fc914`; write **`0xA6`** (mode 1: **READ ICS -> ICM**, proven by read-modify-write caller `TM 0x02860..0x0287c`) or **`0x56`** (mode 2: **WRITE ICM -> ICS**) to `0x1fc924`; poll `0x1fc924` until not in `{0x56, 0x53, 0xA6, 0xA3}`.
  - **Safety/concurrency:** Live ICM firmware drives `0x1fc914..0x1fc924` every frame (`TM 0x012e4`). From the host, first halt both MCUs with `nvt_sw_reset_idle` (`0x1fb43e = 0xAA`, `novatek-nvt-spi.c:1244`, wait 10 ms — preserves SRAM and keeps the cascade SPI-master link active, as proven by `0x1fc925 = 0x56` right after reset-idle), DMA the desired ICS window (e.g. `0x120200:8`, `0x11640c:14`, `0x117bec:0x50` for TM; `-0x48` for BOE) into an ICM scratch buffer (e.g. `0x11fd2c`), read ICM `0x11fd2c` via SPI, then reload/restart firmware.

### Q3. Firmware Pressure Pipeline, Validity, and Protocol-Generation Test

- **FACT** (`TM ILM`, all confirmed present identically in BOE with `-0x48` global shift):
  - **Uplink** (`0x13166`, `0x1322c..0x1332e`): Emits 12-bit beacons (`0x0aeb`, `0x02f3`, `0x08fb`, table `0x1d3e8` TM / `0x1d0d0` BOE — **byte-identical** between BOE and TM) using complementary 32-bit BPSK/Manchester words `0x260e457b` and `0x59f1ba84`.
  - **6-bit symbol capture** (`0x12f08..0x12fb8` -> `0x130fa..0x13164`): Reads hardware demodulator FIFO at `0x124e00` / `0x123e00` / `0x123600` (configured from `0x105700..0x105f20`) and stores `(sym, slot, strength)` into `0x118b8c[]`.
  - **Word assembly** (`0x1336c..0x133e6`): Packs 4 × 6-bit symbols (`<< 0, 6, 12, 18`) into `W1` (`0x120200`, slots 0..3) and `W2` (`0x120204`, slots 4..7).
  - **Checksum** (`0x133e8..0x1341c`): 3-bit XOR parity over all seven 3-bit nibbles of `bits[20:0]` (non-inverted for `W1`, inverted `^ 7` for `W2`), compared to `bits[23:21]`.
  - **Decoder** (`0x136a8..0x13836`): Runs on **ICS**; extracts `raw = word & 0xfff` (`0x136ee`), requires signal strength `>= 1000` (`0x3e8`, `0x13770`). On checksum **fail** (`0x13796..0x137b0`), it increments `[0x116416]` (BOE `0x1163ce`) and **still writes raw `word & 0xfff`** to `[0x11640c]` (BOE `0x1163c4`), skipping `0x1341e` (buttons, pen ID, filtered pressure `+0x5a`/`+0x9e`). `0x0de96..0x0df10` copies `[0x11640c]` -> `pen_struct+0x58` -> `report_struct` -> ICS-to-ICM DMA `0x11fd2c` (`0x012e4`) -> ICM zeros `0x11fd2c` (`0x02d34`) -> `0x125846`.
  - **No alternate decoder exists:** Neither `0x136a8`, `0x1341e`, nor host commands (`0x04ef8..0x04fc0`: `0x7b 0/1/2/3`, `0x7a`) contain any pen-ID, protocol-version, pairing, or frequency-hop branch that changes how `bits[11:0]` is decoded.
- **FACT** (Testing the "different protocol generation" theory): Stream A `s0` (`bits[5:0]`) is **exact plain 6-bit binary `P[5:0]`** (0..63), and the pen locks onto our firmware's beacons. Moreover, Stream A `s1` is **many-to-one** (`000101` and `100000` repeat at distinct force levels while `s0` keeps wrapping upward), which no valid bijective pressure encoding (Gray, bit-reversed, XOR, or LPP 2.0 cipher) produces. Also, TB375FC runs this firmware with the Lenovo Tab Pen Plus (LPP 2.0) with working 4096-level pressure on Android and `antomicblitz/xiaoxin-linux` (public GitHub).

### Q4. Recoverability from Existing Recordings (`~/pen-test/results/*/events.txt`)

- **FACT** (Tested across all 5 recordings, all 7 `press` tasks, 10,000+ deduplicated words: light-vs-hard T1/T3 split, raw/bitrev/Gray, exact `8.38 ms` slot-phase separation, monotonic `s0`-wrap transition graph of 361 clean edges, speed/X/Y quartiles):
  - **Stream A (60 Hz, one of `W1`/`W2`):** `s0` (`bits[5:0]`) counts smoothly `0 -> 63` (median `|Δs0| = 3` within constant `s1`) and locks at `63` (`111111`) for 74 consecutive frames at full force (`2026-12-27_072738` & `072852`). On each `s0` wrap, `s1` steps through the **exact same sequence across different days and modes**, ending `... -> 111110 -> 011110 -> 101000 -> 000101 -> 111101 -> 010101 -> 101010 -> 000000` -> **`0x03F`** at max force (69/159 words at max force in `072852 pair/press`, 66/139 in `072738 as-it-is/press`, **0/1247** in `slow` light lines!).
  - **Stream B (alternating 60 Hz word):** At max force, locks onto `s1 = xx0000, s0 = xx0000` (`0x000..0xc30`, low 4 bits of both symbols `0000`). At medium force, `b9:6` is `{0000, 0101, 1010, 1111}` (`b9:8 == b7:6`) in 75–80% of words. This is **NOT** speed-driven (`desktop.md` claim refuted: in `2026-12-27_072329`, `b9:8 == b7:6` is *highest* at zero speed `79.8%` vs `71.7%` in Q4 fast).
  - **Not cleanly recoverable:** Because `s1` is many-to-one (`000101` -> `111110` at medium force and `111101` at high force; `100000 -> 111000 -> 100000` repeats), `P[11:6]` cannot be uniquely decoded per-frame. `distance` (0 in contact) and `tilt_x/y` do not carry pressure.

### Q5. Bluetooth / GATT Commands

- **FACT:** No file in `/home/ray/buntos-build/android/` (including `vendor.lenovo.hardware.touchscreen-service` and `/vendor/etc/`) or public documentation shows any BLE/GATT command enabling or switching pressure format. `0xFE59` is standard Nordic Secure DFU; `0xFEF0`/`0xFE40` handle BLE pairing, battery, shortcut button, and anti-lost alerts. Pairing and connecting the pen over BLE (`2026-12-27_072852`) produced the exact same `Stream A / Stream B` waveforms as unpaired runs (`2026-12-25_201529`).

---

## What Contradicts or Weakens the Primary Theory

1. **GPIO 184 mechanism unconfirmed:** `novatek-nvt-spi.c:991-1031`, `gpiolib-shared.c`, and `pinctrl-mt6897.c` show no obvious bug in source, yet BOE firmware was undeniably loaded on this Tianma tablet (`0x117a32`, `0x115d2a`, `0x115d7a`, `0x116418=0b 0b`). We have not yet checked the live GPIO 184 level (requires root).
2. **High SNR in Stream A `s0`:** It is not yet proven that swapping `novatek_ts_fw_boe.bin` -> `novatek_ts_fw_tm.bin` (and Tianma panel init) removes the `s1` scrambling and `Stream B` `xx0000` collapse; a fixed correlator-table/timing mismatch (`0x105c00`, `0x102070`, `0x113df0`, `0x7e` vs `0x80`) *can* produce deterministic zero-noise mis-correlations, **but** a pen-side quirk/defect cannot be excluded until Experiment 1 runs.
3. **Full 24-bit ICS words (`0x120200`/`0x120204`) never read:** Because earlier scans read only ICM, we have not directly observed `bits[23:12]` or ICS checksum error counter `0x1163ce` (BOE) / `0x116416` (TM).

---

## Top 3 Experiments (Cheapest First)

### Experiment 1 — Check Live GPIO 184 & Bind-Mount `novatek_ts_fw_tm.bin` (No New Kernel!)
- **Steps:**
  1. Check live GPIO 184 and firmware identity (root): `sudo grep -E "gpio-184|novatek" /sys/kernel/debug/gpio` and `echo 0x1163d0:2 0x116418:2 | sudo tee /sys/bus/spi/drivers/novatek-nvt-spi/spi0.0/pen_probe` (expect `a5 ff` at `0x1163d0` = BOE, `0b 0b` at `0x116418`).
  2. Temporarily overlay Tianma firmware over the BOE path and reload via existing `pen_mode`:
     ```bash
     sudo mount --bind /lib/firmware/lenovo/tb375fc/novatek_ts_fw_tm.bin /lib/firmware/lenovo/tb375fc/novatek_ts_fw_boe.bin
     echo default | sudo tee /sys/bus/spi/drivers/novatek-nvt-spi/spi0.0/pen_mode
     ```
  3. Re-check `0x116418:2` (should now be `a5 ff` = TM!) and run `rec.py` (`press` + `slow`).
- **Risk:** Very low (touch pauses ~1 s during reload; no reboot, no flash write).
- **Undo:** `sudo umount /lib/firmware/lenovo/tb375fc/novatek_ts_fw_boe.bin && echo default | sudo tee /sys/bus/spi/drivers/novatek-nvt-spi/spi0.0/pen_mode`.
- **New kernel needed:** **No.**
- **Result interpretation:**
  - Smooth 1..4095 pressure -> **Cause proven!** Fix GPIO 184 read in `novatek-nvt-spi` (and check `panel-novatek-nt36532`).
  - Still scrambled (or `s1` pattern shifts) -> Go to Experiment 2 (if GPIO 184 read `0`, panel DDIC also has BOE init!) or Experiment 3 (if GPIO 184 read `1` or Tianma panel init also fails).

### Experiment 2 — Fix GPIO 184 Read & Ensure Tianma Init in BOTH Panel and Touch Drivers
- **Steps:** Only if Experiment 1 showed GPIO 184 = 0 and `novatek_ts_fw_tm.bin` alone did not fix pressure:
  1. Log `dev_info` of GPIO 184 & selected panel/firmware in `panel-novatek-nt36532.c:768` and `novatek-nvt-spi.c:1028`.
  2. In `novatek-nvt-spi.c:1188-1197`, read `nvt_spi_get_fw_name(ts)` **before** asserting `reset_gpio` (GPIO 60) and verify `vddio_1v8` is high; if GPIO 184 still reads 0 (e.g., board pull/pinctrl), temporarily force `tb375fc_tianma_panel_info` and `novatek_ts_fw_tm.bin` for test, reboot, and run `rec.py`.
- **Risk:** Low (new kernel/modules alongside previous working kernel in recovery menu; ask user before reboot).
- **Undo:** Boot previous kernel package `buntos-tb375fc-kernel-21`.
- **New kernel needed:** **Yes** (module/kernel rebuild).
- **Result interpretation:**
  - Pressure works -> Both Tianma DDIC init (`0x24`/`0x25`/`0x2a` TDDI timing) and Tianma touch FW were required.
  - Still scrambled -> Rules out BOE-vs-Tianma completely; run Experiment 3.

### Experiment 3 — One-Shot ICS (Chip 2) RAM Dump via Cascade DMA `0x1fc914..0x1fc924`
- **Steps:** Add a small sysfs read trigger to `novatek-nvt-spi.c` that (while pen presses firmly on glass) acquires `ts->lock`, halts MCUs (`0x1fb43e = 0xAA`, `msleep(10)`), DMAs ICS `0x120200` (8 B), `0x11640c` (14 B, TM) and `0x117bec` (0x50 B, TM) into ICM `0x11fd2c` via `0x1fc918..0x1fc924` (`0x1fc924=0x00`, `0x1fc914=0x03`, `0x1fc924=0xA6`, poll not in `{0x56,0x53,0xA6,0xA3}`), prints the bytes to `dmesg`, and reloads firmware.
- **Risk:** Low (SRAM-only read, ~200 ms touch pause during reload; no flash/calibration writes).
- **Undo:** Unload/restore stock `novatek-nvt-spi.ko`.
- **New kernel needed:** **Yes** (module rebuild).
- **Result interpretation:**
  - `0x120200`/`0x120204` fail the 3-bit XOR checksum (`0x116416 > 0`, `+0x5a`/`+0x9e == 0`) -> Inspecting full 24-bit `W1`/`W2` (`bits[23:12]` + `bits[11:0]`) directly reveals whether the pen transmits a different packet format vs demodulator corruption.
  - Checksum passes (`0x116416 == 0`) with `0x03F` in `W1` -> The pen itself is intentionally transmitting that pattern (protocol variant or faulty pen).
