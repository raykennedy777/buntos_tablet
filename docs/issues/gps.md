# Built-in GPS receiver (MT6897 / MT6637)

State: **fixed, not installed** (step 1 kernel integration and step 2 hardware proof complete; out-of-tree proof passed on kernel `7.2.12-tb375fc-21`, test modules unloaded, kernel patch ready in `patches/to-apply/0002-kernel-add-MT6897-GNSS-data-link-driver-and-connsys-SPI.patch`).

## Scope

This entry covers:
1. Describing the MT6897 GNSS block (`gps@18c00000`) to Linux, connecting it to `mtk_connsys`, and providing a kernel driver for kernel 7.2.
2. First hardware proof on the Lenovo TB375FC: powering GPS on, verifying hardware registers and a real response from the GNSS DSP, and powering GPS cleanly back off with Wi-Fi and Bluetooth unaffected.

Out of scope here: position calculation (`mnld` / `libmnl.so`), GeoClue integration, and RF/antenna reception tests.

## Design

Instead of porting MediaTek's out-of-tree `gps_drv_dl_v051` (~27,000 lines of `data_link/` + `plat/v051/`, custom OSAL, legacy non-ATF/CONNAC3/MT6878/CTP/mock layers, and pre-6.4 kernel APIs) alongside `conninfra`, we wrote a focused driver (~1,140 lines) directly from the MT6897 `v051` TF-A paths:

- **Why a focused driver fits MT6897:** On MT6897 (`v051`, `GPS_DL_TFA=1`, single `MT6637` A-die), nearly all GNSS hardware sequencing (common power on/off, link on/off, TIA2 config, sleep protection, MCUB mailbox read/clear/write, and MVCD DSP RAM firmware delivery) already runs in EL3 TF-A behind `MTK_SIP_KERNEL_GPS_CONTROL` (`MTK_SIP_SMC_CMD(0x537)`).
- **`conninfra` audit for MT6897:**
  - `conninfra_pwr_on/off(CONNDRV_TYPE_GPS)` maps directly to `mtk_connsys_power_on/off(cs, MTK_CONNSYS_RADIO_GPS)` (`MTK_CONNSYS_RADIO_GPS = 2`).
  - `conninfra_spi_read/write/update_bits` maps to `MTK_SIP_KERNEL_CONNSYS_CONTROL` (`0x534`) opids 20/21/22 (`SYS_SPI_GPS = 4`, `SYS_SPI_TOP = 5`). Critically, `gps_common_off` must clear `MT6637 TOP 0xB18` bit 1 so the A-die top clock buffer does not stay active and block deep sleep.
  - `conninfra_bus_clock_ctrl` is NULL/no-op on MT6897; `conninfra_spi_1_*` is MT6878 dual-A-die only; `consys_plt_pmic_gps_power_ctrl_mt6897` is a no-op returning 0; A-die chip ID is always `0x6637`.
- **MMIO overlap:** `conn_infra_base` (`0x18000000`, size `0x100000`) overlaps `consys@18001000`, `wifi@18000000`, and `bluetooth@18800000`, so the driver uses `platform_get_resource_byname()` + `devm_ioremap()` rather than `devm_platform_ioremap_resource_byname()`.
- **Zero idle power at boot:** The driver does not power GPS on during `probe()`. GPS is powered on only while `/dev/gpsdl0`, `/dev/gpsdl1`, or debugfs `probe_test` is open, and is powered fully off on close/release.
- **Testing without a reboot on kernel `-21`:** Because `mtk_connsys` pins itself with `__module_get(THIS_MODULE)` on first radio power-on, it cannot be unloaded while Wi-Fi and Bluetooth run. For step 2 we used an out-of-tree runtime DT overlay module (`tb375fc_gps_hw.ko`, following `tb375fc_fp_hw.ko`) plus `mtk_gps_dl.ko` (which uses `mtk_connsys_spi_*` when `MTK_CONNSYS_HAS_SPI_API` is present and falls back to direct `0x534` SMCs on unpatched `-21`).

## Files

- **Out-of-tree build & proof harness (this repo):**
  - `gps/hw/tb375fc_gps_hw.dtso`, `gps/hw/tb375fc_gps_hw.c`, `gps/hw/Makefile` — runtime DT overlay for `/soc/gps@18c00000`
  - `gps/driver/mtk_gps_dl.c`, `gps/driver/Makefile` — MT6897 GNSS data-link driver
  - `gps/build.sh` — builds both modules in `~/buntos-build/gps/` against kernel `-21`, checks `W=1`, `vermagic`, `struct module` size (`000480`), and every unresolved symbol against `/proc/kallsyms`
  - `gps/test-gps.sh` — detached self-cleaning hardware proof script with persistent disk log in `/var/lib/gps-test/`
- **Kernel integration patch (for `source` branch `tablet` on the Mac):**
  - `patches/to-apply/0002-kernel-add-MT6897-GNSS-data-link-driver-and-connsys-SPI.patch`
    - `0430-soc-mediatek-mtk-connsys-export-A-die-RFSPI-SMC-helpers.patch` — exports `mtk_connsys_spi_read/write/update_bits()` serialized under `cs->lock`
    - `0431-soc-mediatek-add-MT6897-GNSS-data-link-driver.patch` — adds `drivers/soc/mediatek/mtk-gps-dl.c`, `CONFIG_MTK_GPS_DL`
    - `kernel/tb375fc/dts/mediatek/mt6897.dtsi` (`gps: gps@18c00000`, `status = "disabled"`), `test-stage.dtsi` (`&gps { status = "okay"; };`), `builtin-dtb.py` (disables `mediatek,mt6897-gps` when `!connsys_on`), and `tb375fc.config` (`CONFIG_MTK_GPS_DL=m`)

## Measured facts (hardware proof on 2026-12-26)

Test run on Lenovo TB375FC running `7.2.12-tb375fc-21` with `wlan0` and `hci0` active. Full log saved on the tablet at `/var/lib/gps-test/gps-proof-20261226-202504.log`:

- **Build & symbol checks:**
  - `tb375fc_gps_hw.ko` (7.3 KB) and `mtk_gps_dl.ko` (29 KB) compiled with `W=1` and zero warnings; `vermagic` `7.2.12-tb375fc-21 SMP preempt mod_unload aarch64`; `.gnu.linkonce.this_module` size `000480` (matching reference `spmlog.ko`); all unresolved symbols present in `/proc/kallsyms`.
  - Patched in-tree `mtk-connsys.c` (`0430`) and `mtk-gps-dl.c` (`0431`, resolving `mtk_connsys_spi_{read,write,update_bits}`) also compiled with `W=1` and zero warnings.
- **Probe:**
  - `tb375fc_gps_hw.ko` created `/proc/device-tree/soc/gps@18c00000`.
  - `mtk_gps_dl.ko` probed cleanly (`dma=0x00000000e8220000`, `l1_mcub_irq=273`, `l5_mcub_irq=276`), creating `/dev/gpsdl0`, `/dev/gpsdl1`, and `/sys/kernel/debug/mtk_gps_dl/{probe_test,status}`.
- **GPS power-on & hardware registers (`cat /sys/kernel/debug/mtk_gps_dl/probe_test`):**
  - `mtk_connsys`: `radio 2 power on: 0, radios 0xd` (added GPS bit 2 on top of BT+Wi-Fi `0x9`); all TF-A SIP calls (`conninfra_wakeup`, `a_die_cfg(9, 13)`, `subsys_status_update(1, 2)`, `spi_master_cfg(9, 13)`, `low_power_setting(9, 13)`, `conninfra_sleep`) returned `0`.
  - `power_on_ret: 0`; `tia2 on=1 gps_on=0x75 rc_sel=0x0->0x0`.
  - `conn_infra_ver: 0x02050400` (exact match to MT6897 `0x02050400`).
  - `bgf_ip_version: 0x02080000` (exact match to MT6897 `0x02080000`, offset `0x18c21010`); `bgf_ip_config: 0x00000000`.
  - `gps_top_off_cs: 0x00000422` (low nibble `0x2` = `GPS_ACTIVE`).
  - `gps_clkgen1: 0x000108d0`; `gps_l1_slp_ctl: 0x00000044` (low nibble `0x4` = L1 DSP ON).
  - `l1_usrt_ctrl: 0x24010130`; `l1_usrt_sta: 0x22000030`.
  - `GPS_AON_TOP_TCXO_MS_H/L`: `raw1=0x0/0x1` -> `raw2=0x0/0x1f` (low 16-bit millisecond counter advanced by `+30 ms` across the ~25 ms sleep + SMC interval; note that the logged combined decimal had H and L swapped, fixed afterwards in `gps/driver/mtk_gps_dl.c` and patch `0431`).
- **DSP ROM response & interrupt:**
  - `l1_mcub_irqs: 1` (Linux IRQ 273 = GIC SPI 606 fired).
  - `l1_reset_done: 1 (wait_rem=75, flag=0x0008 d0=0x0000 d1=0x0000)` — bit 3 (`GPS_MCUB_D2AF_MASK_DSP_RESET_DONE`) arrived in under 4 ms of the 300 ms timeout (`wait_rem=75` jiffies at 250 Hz).
  - `mcub_reg_rd_pc` (`SMC_GPS_DL_HW_MCUB_DSP_READ_REQUEST_OPID` for `0x9ff0`): `a2d_before=0x0 req_ret=0 wait_rem=0 flag=0x0000` (no MCUB read reply while the DSP is in ROM-only `RESET_DONE` state, before RAM code is downloaded).
- **DSP RAM firmware in TF-A (MVCD):**
  - `mvcd_l1_atf: 1 (frags=67 size=45841 start=0x2400 exec=0x6404 key=0x92fa)`
  - `mvcd_l5_atf: 1 (frags=30 size=18873 start=0x6000 exec=0x6004 key=0x92fa)`
- **MT6637 A-die RFSPI over TF-A (`0x534`):**
  - `TOP[0xA10]=0x800000c5 (ret=0)`, `GPS[0x500]=0x2040 (ret=0)`, `GPS[0x518]=0x0 (ret=0)`.
- **Character device check (`/dev/gpsdl0`):**
  - Open succeeded (powered L1 on, MCUB `flag=0x0008` fired again); `GPSDL_IOC_CO_CLOCK_FLAG` returned `0x21`; `GPSDL_IOC_GPS_GET_DSP_BOOTUP_INFO` returned the exact L1 MVCD metadata above; close succeeded and powered GPS off.
- **Power-off, unload, and radio health:**
  - `power_off: done (active_links=0x0 common_on=0 connsys_on=0)`; `mtk_connsys`: `radio 2 power off, radios 0x9`; zero kernel warnings or errors during `MT6637 TOP 0xB18[1]=0` clear and TF-A sleep-protection steps.
  - `rmmod mtk_gps_dl` and `rmmod tb375fc_gps_hw` succeeded; `/proc/device-tree/soc/gps@18c00000` removed cleanly.
  - `wlan0` remained `UP` with its IPv4/IPv6 addresses intact, `hci0` remained `UP RUNNING PSCAN`, and `mtk_connsys` module refcount returned to `3 (btmtkbeif, mt7921soc)`.

## Conclusions (separated from measured facts)

- The GNSS silicon block on the MT6897 and its link to the MT6637 A-die are alive, wired, and fully supported by the tablet's existing LK bootloader and EL3 TF-A firmware.
- Where the DSP firmware comes from is now answered: LK already loads both the L1 (45,841 B) and L5 (18,873 B) DSP RAM images into the carved-out connsys EMI region and registers them in TF-A MVCD at boot. No separate Linux firmware file is needed for the DSP itself.
- The `mcub_reg_rd_pc` timeout in ROM-only state matches MediaTek's `gps_dl_hal.c`, which only starts MCUB DSP register polling after the RAM code has been downloaded and signaled `DSP_RAMCODE_READY`.
- Moving to the position step looks realistic on the software/chip side, subject to the unproven RF front-end (antenna and LNA wiring).

## What is not tested

- **L5 link power-on** (`/dev/gpsdl1`, GIC SPI 609). Note that stock Android's `MNL_Config.xml` enables `L1Only=1`, so stock firmware may only use L1 on the TB375FC even though TF-A holds an L5 image.
- **DSP RAM boot & data path:** sending the MVCD fragments via `SMC_GPS_MVCD_SEND_DSP_FRAGEMENT` (`0x20`), waiting for `DSP_RAMCODE_READY`, and reading/writing packets over the USRT PIO/DMA interface.
- **External LNA GPIOs:** vendor reference board `tb8792p1_64_wifi.dts` uses GPIO 190/191 for L1/L5 LNAs; not confirmed for the TB375FC.
- **RF antenna and satellite reception:** no RF signal or satellite carrier-to-noise measurement has been taken yet.
- **Deep sleep (`s2idle`) after a GPS power cycle:** power-off cleaned up `MT6637 0xB18[1]`, TF-A sleep protection, and `mtk_connsys` (`radios 0x9`), but a full battery deep-sleep test after a GPS cycle has not yet been run.

## Next steps

1. On the Mac, apply `patches/to-apply/0002-kernel-add-MT6897-GNSS-data-link-driver-and-connsys-SPI.patch` to `source` branch `tablet`, re-export `patches/`, and include it in the next kernel build.
2. Add MVCD RAM download (`SMC_GPS_MVCD_SEND_DSP_FRAGEMENT`) and USRT PIO/DMA `read()`/`write()`/`poll()` to `mtk-gps-dl.c` so the DSP boots into RAM code and answers host commands.
3. Verify battery deep sleep (`s2idle`) after a GPS power cycle.
4. Check satellite C/N0 (via `mnld` or a minimal PMTK/MNL handshake) and confirm whether the TB375FC has a connected GNSS antenna and external LNA pins.
