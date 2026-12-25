# Kernel tuning: speed and efficiency

Work of 2026-12-25 on kernel `7.2.12-tb375fc-14`. How to measure power: [screen-on-power.md](screen-on-power.md). Settings on the tablet were changed only
for a measurement and are back.

**Since kernel `-17` (2026-12-25) all of this is in the running kernel.** `mtk_dvfsrc.scale` is on since 2026-12-26; its results are in [screen-on-power.md](screen-on-power.md#memory-clock-and-core-voltage-never-go-down).

**Merged from:** `source/` branch `job/kernel-tuning`, `f68a8c7` (patch 0375 and the kernel options), `8927d50` (`mkinitramfs.sh` uses
`BUNTOS_BUILD_DIR`) and `551e1da` (0375 after a review: the steps check the level).
A full test build on the base of kernel -15 (`next15`) passes both QEMU tests (`dev` and `release`: 1665 modules, no Oops, none refused). That build had no debug information, to save disk space,
so the type data (BTF) is not tested. QEMU does not have the hardware that 0375 controls.

## Ranked

| | What | Gain | Risk | State |
|---|---|---|---|---|
| 1 | Memory clock and core voltage scale (patch 0375, `mtk_dvfsrc.scale`) | Not measured. Core 0.775 V to the voltage of step 4, memory from level 8 to 7 or lower | Medium: a wrong floor can disturb the picture or hang the tablet. Off by default | Ready, needs the next kernel |
| 2 | Multi-gen LRU (`CONFIG_LRU_GEN`) | Not measured. For a full memory only | Low, has a switch | Ready, needs the next kernel |
| 3 | Limit of 2.2 GHz for the fast cores during a long build | 47 ± 25 mA, 3 °C cooler, same speed after 15 s | None, but 12 % slower in the first 3 s, then 3 % | A setting, not installed |
| 4 | TEO governor for the CPU sleep states | Not known, to compare | Low, `menu` stays the default | Ready, needs the next kernel |

## Memory clock and core voltage (0375)

- **Seen:** 2765 of 2765 readings at the top level: core step 5 (0.775 V), memory level 8.
- **Cause:** offset `0x200` of DVFSRC holds `0x3ff`, the request of the `INIT` call of the firmware. Only `START` takes it away, and the driver never sends it.
- **The boot loader has a request too:** offset `0x10` = `0x7000`, memory level 7, which needs core step 4. Without clearing it, no lower floor has an effect.
- **The hardware can scale by itself:** the boot firmware has set up the bandwidth monitor and its thresholds (4.8 to 40.8 GB/s), equal to the stock device tree.
- **What nobody asks for here:** display, camera and decoder bandwidth, and the CPU (the vendor's `cm_mgr`). 0375 stands in for them: 14 GB/s for the
  display (two layers at 144 Hz 7.3, external 4K screen 2.4, and more layers), the top level while the video coprocessor (decoder, camera) runs, a middle or high level while a fast core runs over 55 or 85 % of its top clock.
- **Nothing is written until `scale` is used**, also not at a restart. The first start proves that our peak request holds the same level as the init call. If not,
  or if a request does not count, the init request comes back and `scale` stays 0, with a line in `dmesg`. Before a sleep and a restart it comes back too.
- **The decoder or the camera does not start** if the level does not reach the top within 10 ms (error `-110`).
- **Tested without the tablet:** `scripts/kernel-test/dvfsrc-model/run.sh` runs the code of the patch against a model of the registers, with faults.
- **Core step 4 is the lowest.** The stock clock table allows 624 MHz at step 3, and our display, MDP and MMINFRA clocks run at 687.5 MHz.
- **The voltage of a step is different per chip.** So it is not known yet how much step 4 saves. The first start of the scaling logs the voltage of each step from
  the firmware. These values are calibration data: keep them out of git.

Use, as root (`P=/sys/module/mtk_dvfsrc/parameters`):

```bash
cat $P/level                # voltage step, memory level, requests
echo 1 >$P/scale            # the state of the boot loader: step 4, memory 7
echo 7 >$P/scale_dram; echo 2 >$P/scale   # own floor. A new floor counts only after "scale" is written again
echo 0 >$P/scale            # back to the top, no restart
```

Test: `screen-power-test.sh memory`. If it is good, set it with `options mtk_dvfsrc scale=…` in `/etc/modprobe.d/`. Next step after that: lower display clocks
(458 MHz need only step 2), which lets the voltage go further down.

## Kernel options

- **Multi-gen LRU on.** In the first hour, with two browsers, programs had to wait 882 times for free memory (`allocstall`), and 270000 pages came back after they were
  thrown out. Off without a restart: `echo 0 >/sys/kernel/mm/lru_gen/enabled`.
- **TEO built, `menu` stays.** `echo teo >/sys/devices/system/cpu/cpuidle/current_governor`.
- **NUMA balancing off:** there is one memory node.
- **Debug options:** none of the slow ones is on (no KASAN, lockdep, ftrace, KFENCE, page poisoning).
- **Not tried:** LTO, AutoFDO (both need Clang, now it is GCC), 16k pages (a risk for programs and the vendor parts), `sched_ext`.

## Measured, no gain

| Lead | Result |
|---|---|
| `schedutil` rate limit 500 us instead of 1500 | Frame time the same: 5.8 and 5.9 ms at 120 Hz, 12.3 and 12.4 ms at 60 Hz |
| No deep CPU sleep states | The same frame times. The wake-up is not what costs |
| Prime core over 3.1 GHz | No faster: 1902 units/s at 3.1 GHz, 1889 at 3.35. The hardware stops at about 3.1. A limit there saves nothing: -6 ± 34 mA |
| Heat limit | 85 °C, reaches 88 to 93 °C for a moment. A limit of the clock gives the same speed in the long run, so the heat is the limit, not the governor |
| Energy model | Right for normal programs, no change (below) |
| GPU between frames | Off 94 % of the time on a quiet desktop, else 265 MHz |
| Interrupts on a quiet desktop | About 1000 function calls between CPUs and 1000 timers per second, mostly from the browsers. No device wakes the CPUs without a reason |
| UFS, Wi-Fi | Hibernation after 2 ms, clock gate, power saving: all on |

**Small or mid cores, same work** (4 programs, A-B-B-A, one pair each):

| Work | Small cores against mid cores |
|---|---|
| Sorting and hashing in the L1 cache | **118 ± 31 mA less** |
| Python | **76 ± 26 mA more** |

A mid core is 1.25 times as fast as a small one at 2.0 GHz in the first, 1.7 times in `gzip` and 4 times in Python. The model (338 against 1080, as in the
stock kernel) says 3.2 times. Programs of a desktop are more like Python.

**Speed of the memory at the top level**, to compare with after 0375: 98 ns and 36 GB/s on a mid core, 138 ns and 26 GB/s on a small one.
