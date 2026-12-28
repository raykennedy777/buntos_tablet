# Built-in GPS receiver (MT6897 / MT6637)

State: **fixed, not installed** (full bidirectional USRT DMA L1/L5 kernel driver and standalone `libmnl.so` DSP RAM boot + live NMEA proof passed on kernel `7.2.12-tb375fc-21`; test modules unloaded, kernel patch ready in `patches/to-apply/0002-kernel-add-MT6897-GNSS-data-link-driver-and-connsys-SPI.patch`; reception and a fix outdoors are good since 2026-12-28, and a sleep after GPS remains open).

## All clear: state of each test

"All clear" means that each row is good, or has a cause and a decision by the user. Started on 2026-12-28.

| # | Test | State |
|---|---|---|
| 1 | Baseline: a long sleep without GPS or NPU | Moved to the end (2026-12-28, the user agreed), and perhaps not needed: the sleep of row 6 comes first. At 18 mA or less there, GPS leaves nothing large on. Above it: restart, then the baseline. One sleep per round is enough, because the [method](#baseline-sleep) does not depend on a gauge jump |
| 2 | Reception: satellites with C/N0 above 0, then a fix | **Good** (2026-12-28 16:26, outdoors): 42 satellites with a signal, best C/N0 38 dB-Hz, a fix. [Details](#outdoor-run). So the antenna is there |
| 3 | Fix quality: first fix cold and warm, satellites, spread | Good, one run: 201 s cold, 2 s after a pause of 5 s, 95 % of the positions within 4 m. Open: the user compares the position with a map. L1 only: the stock setup has `L1Only = 1` |
| 4 | Wi-Fi and Bluetooth during and after a run | Wi-Fi good (2026-12-28): 178 of 178 connections to the router during the cycles. 19 of 19 new logins with GPS on and 19 of 19 with it off; slow ones (over 4 s, the router refuses for a moment) came 3 times with GPS and 4 times without. Bluetooth stayed on. A connected Bluetooth device is not tested: the user skipped it for now (2026-12-28, no device there) |
| 5 | 20 cycles and one kill in the middle of a run | Good (2026-12-28 16:20): 20 of 20 with the firmware started, `radios 0x9`, `mask=0x0`, no kernel warning. The kill switched GPS off too, and it opened again after it |
| 6 | Sleep after GPS, and a sleep with a client open | Two short sleeps good (2026-12-28 16:55, kernel `-21`, new driver): GPS closed, then [GPS open](#sleep-with-a-client-open). Both `released 0x1f`, VCORE off for 99.9 % or more, no restart. **Open: the current in a long sleep.** 20 s say nothing about it. One night from full to full, after GPS and with no NPU test in this start |
| 7 | Power with GPS on, and after the close | Good (2026-12-28), indoors while it searches: about 6 mA, 8 pairs of 12 s, each between -5 and 14 mA. After the close the current is the idle value again, within 15 mA. Tracking outdoors is not measured |
| 8 | Kernel patch `0002` in its place | Good (2026-12-28). `0001`, `0002`, `0008`, `0009`, `0022` apply in this order on `tablet` (`b8074bf`). `0430` and `0431` compile with `W=1` and no warning as modules against the patched tree. A full kernel build comes on the Mac |

### Outdoor run

2026-12-28 16:26 to 16:40, open sky, tablet flat and still, no assistance data, `test-mnl.sh outdoor`:

| | Cold start, 720 s | After a pause of 5 s, 90 s |
|---|---|---|
| First satellite with a signal | 28 s | 1 s |
| First fix | 201 s | 2 s |
| Satellites with a signal | 42 (14 BeiDou, 12 GPS, 7 GLONASS, 5 Galileo, 4 QZSS) | 37 |
| Best C/N0 | 38, 37, 36, 35 dB-Hz | 38, 37, 35, 34 dB-Hz |
| Satellites in use, median | 17 (5 at the first fix, 21 after 10 min) | 23 |
| HDOP, median | 0.93 | 0.71 |
| Distance from the median position | 95 % within 1.5 m, most 12.4 m | 95 % within 4.0 m, most 4.2 m |

- The two median positions are 5 m apart, the heights 4 m. In the first run the height moved by 23 m in all.
- After about 9 min the fix changed to quality 2 (with corrections from satellites).
- **The spread flatters:** half of the positions are exactly the same, so the library holds the position while the tablet is still. It is not the accuracy. The library itself says 2.6 m (median).
- **The second start is a hot one,** 5 s after the first. A start some hours later is not measured.
- Power-off clean after both parts, no kernel warning of GPS.
- The user can compare the position with a map: `gps/nmea-summary.py --position /var/lib/gps-test/last-mnl.log` in their own terminal.

### The earlier "0 satellites" proves nothing

`libmnl.so` gives a whole epoch in one buffer. Until 2026-12-28 `mnltest` cut each buffer at 255 characters, so it could lose the satellite lines (GSV), which come late in it. RMC, AGC and TIA lines were
missing for the same reason. Now it takes each line. Indoors there are still no GSV lines in 15 s.

### Baseline sleep

- **The gauge alone cannot answer it.** The recorder reads the shown % and the raw charge. In a sleep the shown % stands still, so "loss" and "change of the difference" in the table
  of [power.md](power.md#sleep-uses-too-much-power) are the same number by definition. That table proves neither a leak nor a jump.
- **Independent measure: full, two sleeps, full again.** The gauge counts large currents well. From one full battery to the next, all current that is measured while awake (out and
  in) adds up to what the two sleeps took. A jump of the gauge in a sleep has no part in it.
  `gps/gauge-log.py` records the current, the voltage and each sleep, as `ray`, in `~/buntos-build/gps/baseline/gauge.tsv`. "Full" is the same charge current near the end, both times.
- **Expected error:** about 1 % of the charge that goes in, and some 20 mAh for "full". That is 2 to 3 mA over 13 h. 12 and 30 mA differ by 230 mAh.
- **Trap: "Full" is not always full.** On 2026-12-28 the charge from 24 % ended at 21:18 with 354 mA at 4338 mV. After 14 minutes on battery (153 mAh out), the next one ended after
  3 minutes with about 800 mA at 4330 mV and only 47 mAh in: 106 mAh short, or 13 mA over a night of 8 h. So compare the charge at the same current in the last part of the charge, not
  the word "Full". Start that charge at about 90 % or less, and keep the tablet awake in it.
- **Start of the round of 2026-12-28:** the full battery of 21:18:09. All use since then is recorded.
- **Rule, fixed before the first sleep** (mean of both sleeps by this measure):

  | Result | Meaning |
  |---|---|
  | 18 mA or less | No constant leak in this start. The 30 mA were the gauge, or a part that GPS, the NPU or the older start left on: row 6 decides |
  | 25 mA or more | A part stays on without GPS and NPU, so they are not the cause of the 30 mA |
  | Between | One more round |

  A sleep counts only with `released 0x1f` and VCORE off for more than 99 % of its time (`dmesg`, newest `state-*`).
- **For row 6** the same round follows a GPS cycle. More than 8 mA above the baseline: GPS leaves a part on.

### Sleep with a client open

- **Found on 2026-12-28 by reading the driver:** it had no sleep handling. The hook of `tb375fc-deep-sleep` takes only Wi-Fi and Bluetooth out, so a sleep with `/dev/gpsdl0` open would
  switch INFRA, 26 MHz and VCORE off below a GPS that has power. That can reset the tablet. Never tried.
- **Fix:** a PM notifier powers GPS off before the kernel freezes the programs, and refuses a new open until the wake-up. There the runtime PM of `mtk_connsys` still works. The client gets the
  end of the file, `EPOLLHUP` and `-EPIPE`, and must close and open again. `mnltest` ends by itself then.
- **Tested on 2026-12-28 16:55 (`test-mnl.sh sleep`, 20 s, watchdog armed):** the hook unloaded Bluetooth and Wi-Fi, the notifier logged `L1 is open, off for the sleep`, then `radios 0x0`.
  The sleep was as deep as the one before it with GPS closed (`released 0x1f`, VCORE off for 17.53 s of 17.53 s). `mnltest` ended by itself. GPS opened again after the wake-up and
  switched off cleanly. One sleep of each kind, not a series.

### GPS without Wi-Fi and Bluetooth

- **Found on 2026-12-28 (`test-mnl.sh alone`):** with both radio drivers unloaded GPS did not start: `common_on part1 failed`, 3 of 3. It switched off cleanly. In normal use both drivers are loaded.
- **Cause:** `mtk_connsys` has then just started the common part, and the secure firmware refuses the first GPS step until it has settled. The same call works 10 to 20 ms later.
- **Fix:** at most 5 tries with 10 ms between. 3 of 3 starts are good on try 2. With another radio on, try 1 is good as before.
- **Good too:** GPS as the last radio, as in a sleep: open, both drivers unloaded, then closed: `radios 0x0`, no warning.

## Scope

This entry covers:
1. Describing the MT6897 GNSS block (`gps@18c00000`) to Linux, connecting it to `mtk_connsys`, and providing a full USRT DMA L1/L5 GNSS data-link driver (`mtk-gps-dl`) for kernel 7.2.
2. Hardware proof on the Lenovo TB375FC: powering GPS on, verifying hardware registers, L1/L5 DSP ROM responses, bidirectional USRT DMA over LK-carved GPS EMI, full MVCD DSP RAM firmware boot (`DSP_RAMCODE_READY`) with live NMEA output via stock `libmnl.so`, and powering GPS cleanly back off with Wi-Fi, Bluetooth, and idle power unaffected.

Not yet complete: GeoClue integration, and a battery `s2idle` check after GPS. The table below has the state.

## Design

Instead of porting MediaTek's out-of-tree `gps_drv_dl_v051` (~27,000 lines of `data_link/` + `plat/v051/`, custom OSAL, legacy non-ATF/CONNAC3/MT6878/CTP/mock layers, and pre-6.4 kernel APIs) alongside `conninfra`, we wrote a focused driver (~2,010 lines) directly from the MT6897 `v051` TF-A paths:

- **Why a focused driver fits MT6897:** On MT6897 (`v051`, `GPS_DL_TFA=1`, single `MT6637` A-die), nearly all GNSS hardware sequencing (common power on/off, link on/off, TIA2 config, sleep protection, MCUB mailbox read/clear/write, DMA setup/start/stop, and MVCD DSP RAM firmware delivery) already runs in EL3 TF-A behind `MTK_SIP_KERNEL_GPS_CONTROL` (`MTK_SIP_SMC_CMD(0x537)`).
- **`conninfra` audit for MT6897:**
  - `conninfra_pwr_on/off(CONNDRV_TYPE_GPS)` maps directly to `mtk_connsys_power_on/off(cs, MTK_CONNSYS_RADIO_GPS)` (`MTK_CONNSYS_RADIO_GPS = 2`).
  - `conninfra_spi_read/write/update_bits` maps to `MTK_SIP_KERNEL_CONNSYS_CONTROL` (`0x534`) opids 20/21/22 (`SYS_SPI_GPS = 4`, `SYS_SPI_TOP = 5`). Critically, `gps_common_off` must clear `MT6637 TOP 0xB18` bit 1 so the A-die top clock buffer does not stay active and block deep sleep.
  - `conninfra_bus_clock_ctrl` is NULL/no-op on MT6897; `conninfra_spi_1_*` is MT6878 dual-A-die only; `consys_plt_pmic_gps_power_ctrl_mt6897` is a no-op returning 0; A-die chip ID is always `0x6637`.
- **GPS EMI & USRT DMA layout (verified against stock `gps_drv_dl_v051.ko`):**
  - LK carves out 1 MB of GPS EMI immediately after the 12 MB connsys EMI region (`consys_emi 0x8cc00000 + 0xc00000 = 0x8d800000`, inside `mblock-38-consys-emi-reserved@8cc00000` size `0xd00000`). The driver maps this region directly via `devm_memremap(..., MEMREMAP_WC)` and passes `0x8d80` (`emi_phys >> 16`) to `SMC_GPS_COMMON_ON_PART2`.
  - DMA buffers use the exact stock offsets (`TX L1 +0x51000`, `TX L5 +0x54000`, `RX L1 +0x57000`, `RX L5 +0x5a000`, 8 KB each) with all 7 GIC IRQs (SPI 604–610: L1/L5 DATA, NODATA, MCUB, and shared `BGF_GPS_DMA`), `kfifo` RX buffering, `read()`/`write()`/`poll()`, and EMI usage refcounting (`SMC_GPS_SW_REQUEST_EMI_USAGE`).
- **52 MHz DCXO detection:** Probes the MT6685 PMIC over SPMI (register `0x7f4` bit 0) to distinguish 52 MHz CO-TMS (`GPSDL_IOC_CO_CLOCK_FLAG = 0x51`, `GPSDL_IOC_GET_PLATFORM_CLOCK_FREQ = 1`) from 26 MHz (`0x21`, `0`).
- **MMIO overlap:** `conn_infra_base` (`0x18000000`, size `0x100000`) overlaps `consys@18001000`, `wifi@18000000`, and `bluetooth@18800000`, so the driver uses `platform_get_resource_byname()` + `devm_ioremap()` rather than `devm_platform_ioremap_resource_byname()`.
- **Zero idle power, zero performance/sleep regression:** The driver does not power GPS on during `probe()`, starts no background threads or timers, keeps all 7 GPS IRQs disabled when closed, and clears EMI usage (`emi_mask=0`), `MT6637 TOP 0xB18[1]`, TF-A sleep protection, and `MTK_CONNSYS_RADIO_GPS` on last close.
- **Testing without a reboot on kernel `-21`:** Because `mtk_connsys` pins itself with `__module_get(THIS_MODULE)` on first radio power-on, it cannot be unloaded while Wi-Fi and Bluetooth run. For live tests we use the runtime DT overlay module (`tb375fc_gps_hw.ko`) plus `mtk_gps_dl.ko` (which uses `mtk_connsys_spi_*` when `MTK_CONNSYS_HAS_SPI_API` is present and falls back to direct `0x534` SMCs on unpatched `-21`).
- **Standalone `libmnl.so` test harness (`gps/user/mnltest.c`):** Stock `libmnl.so` only links `libc++.so`, `libc.so`, `libm.so`, and `libdl.so` (no Android binder, HIDL, sensors, or RIL). `mnltest` is a freestanding arm64 bionic PIE running in an isolated `~/buntos-build/gps/mnlroot/` chroot that opens `/dev/gpsdl0`, passes the fd in `driver_cfg+0x10`, disables offload mode (`mtk_gps_set_ofl_mode(0)`), runs `mtk_gps_mnl_run()`, captures NMEA via callbacks, and cleanly shuts down via `mtk_gps_mnl_stop()`.

## Files

- **Out-of-tree build & proof harness (this repo):**
  - `gps/hw/tb375fc_gps_hw.dtso`, `gps/hw/tb375fc_gps_hw.c`, `gps/hw/Makefile` — runtime DT overlay for `/soc/gps@18c00000`
  - `gps/driver/mtk_gps_dl.c`, `gps/driver/Makefile` — MT6897 GNSS data-link driver (full USRT DMA, L1/L5, 7 IRQs, 52 MHz DCXO, MVCD)
  - `gps/build.sh` — builds both modules in `~/buntos-build/gps/` against kernel `-21`, checks `W=1`, `vermagic`, `struct module` size (`000480`), and every unresolved symbol against `/proc/kallsyms`
  - `gps/test-gps.sh` — detached self-cleaning hardware proof script (`probe_test` + `/dev/gpsdl0` & `/dev/gpsdl1` checks) with persistent disk log in `/var/lib/gps-test/`
  - `gps/gauge-log.py` — battery recorder for the baseline sleep; `gps/nmea-summary.py` — reception, time to the first fix and spread from a log, without a position
  - `gps/user/bionic.h`, `gps/user/mnltest.c`, `gps/user/Makefile`, `gps/build-mnltest.sh`, `gps/test-mnl.sh` — standalone bionic `libmnl.so` harness and detached 20–30 s live DSP RAM + NMEA test script
- **Kernel integration patch (for `source` branch `tablet` on the Mac):**
  - `patches/to-apply/0002-kernel-add-MT6897-GNSS-data-link-driver-and-connsys-SPI.patch`
    - `0430-soc-mediatek-mtk-connsys-export-A-die-RFSPI-SMC-helpers.patch` — exports `mtk_connsys_spi_read/write/update_bits()` serialized under `cs->lock`
    - `0431-soc-mediatek-add-MT6897-GNSS-data-link-driver.patch` — adds `drivers/soc/mediatek/mtk-gps-dl.c`, `CONFIG_MTK_GPS_DL`
    - `kernel/tb375fc/dts/mediatek/mt6897.dtsi` (`gps: gps@18c00000`, `status = "disabled"`), `test-stage.dtsi` (`&gps { status = "okay"; };`), `builtin-dtb.py` (disables `mediatek,mt6897-gps` when `!connsys_on`), and `tb375fc.config` (`CONFIG_MTK_GPS_DL=m`)

## Measured facts (hardware proofs on 2026-12-26)

All tests ran on Lenovo TB375FC running `7.2.12-tb375fc-21` with `wlan0` and `hci0` active, indoors.

### 1. Build & symbol checks
- `tb375fc_gps_hw.ko` (7.3 KB) and upgraded DMA `mtk_gps_dl.ko` (38 KB) compiled with `W=1` and zero warnings; `vermagic` `7.2.12-tb375fc-21 SMP preempt mod_unload aarch64`; `.gnu.linkonce.this_module` size `000480` (matching reference `spmlog.ko`); all unresolved symbols present in `/proc/kallsyms`.
- Patched in-tree `mtk-connsys.c` (`0430`) and upgraded `mtk-gps-dl.c` (`0431`, resolving `mtk_connsys_spi_{read,write,update_bits}`) compiled with `W=1` and zero warnings; `git apply --check` passed cleanly on the reconstructed `tablet` base (`aa0831c` + `patches/0001..0100`).
- `mnltest` (13 KB arm64 bionic PIE) compiled with `-Wall -Wextra` and zero warnings.

### 2. DMA + L1/L5 kernel proof (`/var/lib/gps-test/gps-proof-20261226-205406.log`)
- **Dynamic clock & EMI:** `clock_freq: 52 MHz (co_clock_flag=0x51)` (`pfreq=1`), mapped LK-carved GPS EMI at `0x8d800000` (`size=0x100000`), `l1_usrt_ctrl: 0x24010133` (RX+TX DMA enabled).
- **Hardware registers:** `conn_infra_ver: 0x02050400`, `bgf_ip_version: 0x02080000`, `gps_top_off_cs: 0x00000422` (`GPS_ACTIVE`), `gps_l1_slp_ctl: 0x00000044`, `tcxo_ms: 0 -> 31 (delta 31)`, MT6637 A-die RFSPI `TOP[0xA10]=0x800000c5`, `GPS[0x500]=0x2040`, `GPS[0x518]=0x0`.
- **TX DMA test over GIC SPI 610 (Linux IRQ 277):** `tx_dma_test: ret=0 dma_irqs=1 data_irqs=0 nodata_irqs=0 tx_bytes=4 rx_bytes=0`.
- **Both L1 and L5 DSPs booted and answered `RESET_DONE`:**
  - `/dev/gpsdl0` (L1, SPI 606 / IRQ 273): `flag=0x0008`, MVCD `67 frags / 45841 B / start=0x2400 / exec=0x6404 / key=0x92fa`, `boot_time` ioctl (28), `QUERY_STATUS` (13), and `poll()` succeeded.
  - `/dev/gpsdl1` (L5, SPI 609 / IRQ 276): `flag=0x0008`, MVCD `30 frags / 18873 B / start=0x6000 / exec=0x6004 / key=0x92fa`, `boot_time` ioctl (28), `QUERY_STATUS` (13), and `poll()` succeeded.
- **Clean teardown:** `active_links=0x0 common_on=0 connsys_on=0 emi_mask=0x0`, both modules unloaded, `wlan0` UP, `hci0` UP RUNNING PSCAN.

### 3. Live DSP RAM firmware boot + 30 s NMEA stream via `libmnl.so` (`/var/lib/gps-test/gps-mnl-20261226-212246.log`)
- **MVCD DSP RAM boot (`dmesg`):**
  - `14418.739877`: `common_on part1 ok, ver=0x02050400 emi=0x000000008d800000`
  - `14418.742135`: `L1 MCUB d2a flag=0x0008` (`DSP_RESET_DONE`, 2.2 ms after power-on)
  - `14418.806686`: `L1 MCUB d2a flag=0x0001 d0=0x0001` (`DSP_RAMCODE_READY`, 64 ms later after `libmnl.so` downloaded all 67 MVCD fragments / 45,841 B over USRT DMA)
- **Bidirectional DMA traffic over 30 s:** `dma_irq=277 (count=175)`, `l1: reset=1 ram=1 mcub=5 data=169 nodata=169 tx=10791 rx=26576`.
- **Live NMEA output from running DSP + `libmnl.so`:**
  - Startup & version banners: `$PMTK010,001*2E`, `$PMTKVER,AXN_5.0,1312,MNL_VER_24042601ALPS05_7.70_00,17,170*61`.
  - Continuous 1 Hz NMEA epochs for 30 s (66 sentence batches): `$GNGGA` + 4× `$GNGSA` (GPS, GLONASS, Galileo, BeiDou) + `$PMTKNMA,0*5C`.
  - Indoor run reported `gsv=0` (0 satellites tracked indoors on cold start with no EPO/almanac; after 20 s without RF lock, MNL performed a clean cold-start DSP reboot back to `DSP_RAMCODE_READY` in 233 ms).
- **Clean shutdown & zero idle regression:**
  - `mtk_gps_mnl_stop()` exited all 5 MNL threads cleanly (`Thread,0/1/3/4/5,Exit,OK`, `mtk gps Uninit done`) and closed `/dev/gpsdl0`.
  - Kernel log confirmed `tia2 on=0`, `SIP subsys_status_update(0, 2)`, `SIP spi_master_cfg(13, 9)`, `SIP low_power_setting(13, 9)`, `SIP conninfra_sleep(0, 0)`, `mtk-connsys: radio 2 power off, radios 0x9`, zero kernel warnings/errors.
  - Post-run driver status: `active_links: 0x0`, `common_on: 0`, `connsys_on: 0`, `emi_mask: 0x0`.
  - Both `mtk_gps_dl` and `tb375fc_gps_hw` unloaded cleanly; `~/buntos-build/gps/mnlroot/dev/*` unmounted; `wlan0` UP, `hci0` UP RUNNING PSCAN, `mtk_connsys` refcount back to `3 (btmtkbeif, mt7921soc)`.

## Conclusions (separated from measured facts)

- The full MT6897 GNSS hardware + kernel + EL3 TF-A + `libmnl.so` pipeline works end-to-end on Linux 7.2: LK loads both L1 and L5 DSP RAM images into carved EMI, our driver sequences power/clocks/EMI/IRQs/USRT DMA through `mtk_connsys` and TF-A, and stock `libmnl.so` boots the DSP into full RAM firmware (`AXN_5.0`) and streams 1 Hz NMEA without Android binder/HIDL/sensors/RIL.
- Stock Android's `MNL_Config.xml` sets `L1Only = 1`, `SwitchTIA = 1`, and `CoTMS = 1`, and stock `dtb0`/`stock.dts` contain no board-specific external GPS LNA GPIO pins.
- Idle performance, efficiency, and sleep safety are preserved by design: when no client has `/dev/gpsdl*` open, GPS holds zero power rails, zero EMI requests, zero IRQs, zero kernel threads/timers, and returns `mtk_connsys` to `radios 0x9`.
- **Proven on 2026-12-28:** the tablet has a working GNSS antenna ([outdoor run](#outdoor-run)).

## What is not tested

- **The current of a long sleep after GPS:** the night of 2026-12-26 used 30 mA, not 12 mA, after GPS and the NPU were tested on the same evening ([power.md](power.md)).
- **A connected Bluetooth device while GPS is on:** skipped for now by the user (2026-12-28, no device there). Test: `gps/start-test.sh run 60` while it plays sound.
- **A service for apps** (`gpsd` or GeoClue). Not part of the all clear.

## Next steps

1. One night from full to full (row 6, [method](#baseline-sleep)). No restart and no NPU test before it. A baseline only if the result is above 18 mA.
2. On the Mac, apply `patches/to-apply/0002-kernel-add-MT6897-GNSS-data-link-driver-and-connsys-SPI.patch` to `source` branch `tablet`, export `patches/` again, and put `CONFIG_MTK_GPS_DL=m` in the next kernel.
3. If the user wants location in apps: a small service that opens `/dev/gpsdl0` only while an app asks. After a sleep it must close and open the device again.
