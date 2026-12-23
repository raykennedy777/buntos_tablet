# TB375FC display overlay and IOMMU

Written on 2026-12-23 from source code only. Nothing here was tried on the tablet.

## Conclusion

1. **Do not wire the overlay to the IOMMU to make the desktop faster.** The compositor
   never puts an app buffer on a display plane, so the failed mapping does not cost a
   GPU pass today. The compositor's own buffers do not use `swiotlb`.
2. **The warning is a failed import that nobody needs.** Mesa offers every app buffer
   to the display driver "in case". The display driver cannot take it, Mesa ignores the
   error, and the GPU draws as before.
3. **A wider DMA mask alone does not help, and is not safe.** It silences the warning,
   but the scattered buffers still fail. A contiguous buffer above 4 GiB would then be
   accepted, and this driver writes only 32 address bits: it would show the wrong memory.
4. **A device tree change alone cannot work.** Each overlay reads layer 0 through one
   IOMMU and layer 1 through the other. The Linux driver allows one IOMMU and one larb
   per device. Driver work is needed first ([section 6](#6-what-is-missing)).
5. **The start is the main risk.** With `iommus` on the overlay, the kernel turns on
   translation while the bootloader's picture is still read by physical address.
6. **Side finding for the sleep work:** after a power cycle the display larb ports
   probably come up with the MMU **on**, and nothing in this kernel turns it off. This
   can explain a gray or black half after a display domain was off. Read these bits
   first ([step 4](#step-4-the-same-bits-around-a-power-cycle)).

**Recommended now:** steps 1 to 4 of the test plan. They change nothing. Do the rest only if direct
scanout becomes a goal.

## How to read this

**Fact** = read in the source, or a measurement that upstream wrote down. **Inference** = my conclusion, not tested.

| Short name | Source |
|---|---|
| K | BuntOS kernel: Linux 7.2.12 with `kernel/tb375fc/patches` of upstream commit `aa0831c` |
| U | `blackmallangcow/buntos-tb375fc`, commit `aa0831c` |
| V | `OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_mt6897`, branch `oneplus/mt6897_b_16.0.0_oneplus_pad`, commit `76792af3e1fefabd34be6dd684bfc9facc4d5b17`, folder `kernel/kernel_device_modules-6.1/` |
| VD | V `drivers/gpu/drm/mediatek/mediatek_v2/` |
| VT | V `arch/arm64/boot/dts/mediatek/mt6897.dts` |
| M | Mesa mirror `chaotic-cx/mesa-mirror`, branch `26.3`, commit `d49ebef13186ddc4a0219dd79fc4c70b56b01b85` (26.3.3). BuntOS builds 26.3.0-rc3 (U `bsp/lenovo-tb375fc/mesa/build.sh:14`) |
| D | K `arch/arm64/boot/dts/mediatek/mt6897.dtsi` |

V is a kernel for another tablet with the same SoC. Its larb, port and register numbers
belong to the SoC. Its board parts do not count here.

## 1. Is the premise right?

| Claim in the job | Result |
|---|---|
| `ovl_2l0`, `ovl_2l1` and `ovl_2l2` have no `iommus` | **Right.** D:2014–2021, 2024–2031, 2062–2069 |
| App buffers go through `swiotlb` | **Partly.** They are sent there and rejected. Only small ones are copied |
| The desktop's 21 MB framebuffers go through `swiotlb` | **Wrong.** They are contiguous memory below 4 GiB |
| This blocks direct scanout | **Partly.** It is one of several blocks. The compositor has it switched off first |
| `disp_iommu` is the IOMMU of the overlays | **Half.** Every overlay uses `disp_iommu` and `mdp_iommu` |
| Read `dma_mask` in sysfs | **Not possible.** Only PCI devices have that file (K `drivers/pci/pci-sysfs.c:398–413`) |

### Who prints the warning

**Fact.**

- The text is in K `kernel/dma/swiotlb.c:1428–1432`. It is rate limited, so 702 per hour
  is a minimum. It also gives the size, and how much of the pool is in use.
- All display memory is mapped for one device, the first overlay: K
  `drivers/gpu/drm/mediatek/mtk_drm_drv.c:618–634`, `mtk_crtc.c:1573`. The first part of the
  path is `OVL_2L0` (`mtk_drm_drv.c:239–246`), so it is `14402000.ovl`. It maps for both halves
  and for DisplayPort too.
- That device has a **32-bit** mask. No file of the display driver sets one, and the
  default is 32 bits (K `drivers/base/platform.c:571–581`).
- The bus is not the limit: `dma-ranges` gives 64 GiB (D:1034).
- The 8 GiB model has RAM from `0x40000000` to `0x240000000` (U `docs/hw/lenovo-tb375fc.md:267`).
  Only the first 3 GiB are below the 4 GiB line.

### Who asks for the import

**Fact.** Mesa's Panfrost driver imports each dmabuf and then calls
`renderonly_create_gpu_import_for_resource()` when the screen device and the GPU are
separate (M `src/gallium/drivers/panfrost/pan_resource.c:393–397`). That calls
`drmPrimeFDToHandle()` on the display card (M
`src/gallium/auxiliary/renderonly/renderonly.c:152`). The code says "failure is expected in
some cases" and goes on.

**Fact.** Upstream saw the same: one warning per app buffer, "no effect on the screen" (U
`docs/tb375fc/bringup-checklist.md:1678`), and with Firefox a 2 MiB warning many times a
second (U `docs/tb375fc/video-decode.md:737`).

**Inference.** The compositor process causes the warnings, when it sees an app buffer for
the first time. Step 2 checks this.

## 2. Why `swiotlb` cannot carry these buffers

**Fact.**

- One mapping holds at most 128 slots of 2 KiB = **256 KiB** (K `include/linux/swiotlb.h:26,32`,
  `kernel/dma/swiotlb.c:1217`). A 2 MiB piece fails even when the pool is empty.
- The GPU driver asks for 2 MiB pages by default (K
  `drivers/gpu/drm/panthor/panthor_drv.c:1805`). That fits the size upstream saw.
- Each piece of a buffer is mapped alone. One failure ends the whole import (K
  `kernel/dma/direct.c:465–511`).
- The display needs **one** contiguous range: it programs one start address per layer. The
  import checks this and returns `-EINVAL` (K `drivers/gpu/drm/drm_gem_dma_helper.c:476`,
  `drm_prime.c:886`).

So there are two separate obstacles:

| Obstacle | Fixed by a wider mask | Fixed by the IOMMU |
|---|---|---|
| Memory above 4 GiB | Yes, if the driver also writes the high address bits | Yes |
| Memory in many pieces | No | Yes |

A larger `swiotlb=` value fixes neither.

**Cost of a failed import. Inference.** It happens once per new buffer, not per frame. A buffer
with small pieces is copied until a large piece fails or the contiguity check stops it. I expect no visible
cost, but did not measure it.

### What the compositor does

**Fact.**

- It creates the exporter with `None` as import node, with the comment that app buffers do
  not go on a plane (U `comp/src/udev.rs:593–595`, `:1198`). In smithay this means: no
  direct scanout (U `third_party/smithay/src/backend/drm/exporter/gbm.rs:46–50`).
- The reason is blur: it copies the scene from the screen buffer, and a window on its own
  plane would be missing (U `comp/src/dmabuf.rs:14–17`).
- Its own buffers are linear, in the 256 MB CMA area, and the overlay reads them by physical
  address (U `docs/tb375fc/bringup-checklist.md:1666`,
  `kernel/tb375fc/config/tb375fc.config:222`).

**What direct scanout needs besides the IOMMU:**

| Need | Now |
|---|---|
| Import node in the compositor | Off |
| Linear app buffers | Not requested. The plane takes linear only (K `mtk_plane.c:72`), GPU buffers are often tiled or compressed |
| Buffer the same size as on the screen | The plane cannot scale (K `mtk_plane.c:108–109`) |
| No blur, rounded corner or overlap on that window | A fullscreen window at best |

## 3. DMA mask: 32, 34, 35 or 36 bits

**Fact.** The address path of the overlay:

- K `drivers/gpu/drm/mediatek/mtk_disp_ovl.c:669` puts the address in an `unsigned int`, and
  `:734–735` writes only the low register. **The high bits are lost without an error.**
- The hardware has a register for the high bits, `0x0f4c + 0x20 × layer` (VD
  `mtk_disp_ovl.c:298`). Bits 0–3 are for the layer, bits 8–11 for the header of a compressed
  buffer (`:2354–2357`, `:2386–2389`).
- The vendor uses a 34-bit mask for MT6897 (VD `mtk_disp_ovl.c:5497–5499`, `:5722`;
  `mtk_drm_drv.c:9593–9595`).
- The IOMMU takes 34-bit addresses and gives 35-bit memory addresses (K
  `drivers/iommu/mtk_iommu.c:1785–1789`).

| Change | Scattered buffer | Contiguous buffer above 4 GiB | Use |
|---|---|---|---|
| None (32 bits) | Warning, import fails | Warning, import fails | Works today |
| Mask 34 only | No warning, import fails | **Import works, wrong address on the plane** | Do not use |
| Mask 34 and the high register | No warning, import fails | Works | Quiet log. Such buffers are rare |
| Mask 35 or 36 | As 34 | As 34 for this tablet: 8 GiB of RAM ends at 9 GiB, 12 GiB would end at 13 GiB | No gain. The vendor does not use it |
| IOMMU, mask still 32 | Works | Works | Addresses from the IOMMU stay below 4 GiB, so the high register is not needed |

**Fact** for the last row: the kernel picks IOMMU addresses inside the device's mask (K
`drivers/iommu/dma-iommu.c:760–804`, `:1507`).

Keep the **coherent** mask at 32 bits in any test. The compositor's buffers use it.

## 4. Ports, larbs, clocks and power domains

### Ports of the overlays that BuntOS uses

**Fact.** Port numbers: V `include/dt-bindings/memory/mt6897-larb-port.h`. Overlay to larb:
VT:8595–8598, 8639–8642, 8684–8687. IOMMU side: VT:13498 on for `disp_iommu`, VT:13546 on for
`mdp_iommu`; upstream's binding header has the same split.

| Node | Part of the picture | Layer 0 (`RDMA0`), main plane | Layer 1 (`RDMA1`), cursor plane | Header port |
|---|---|---|---|---|
| `ovl_2l0` `14402000` | Left half | larb0 port 1, **disp** (h:30) | larb1 port 0, **mdp** (h:39) | larb0 port 0 (h:29) |
| `ovl_2l1` `14602000` (vendor `disp1_ovl0_2l`) | Right half | larb20 port 1, **mdp** (h:344) | larb21 port 0, **disp** (h:353) | larb20 port 0 (h:343) |
| `ovl_2l2` `14404000` | DisplayPort | larb0 port 4, **disp** (h:33) | larb1 port 3, **mdp** (h:42) | larb0 port 3 (h:32) |

- "Layer 0 = first larb entry, layer 1 = second" is **fact** in the vendor code: it picks
  the larb register by layer number (VD `mtk_disp_ovl.c:2564–2566`, `mtk_drm_ddp_comp.c:1062–1088`).
- The header port is for compressed buffers. BuntOS uses linear only, so it is not needed.
- The right half is the mirror image: its main plane goes through `mdp_iommu`.
- In K a port number is `larb × 32 + port` (K `include/dt-bindings/memory/mtk-memory-port.h:11`).
  The header for MT6897 has only the video decoder ports so far.

**Not used by BuntOS:** larb32 and larb33 (`POSTMASK0` port 0, `MDP_RDMA0` 1, `ODDMR` 2–4, `WDMA1` 5,
`UFBC_WDMA1` 6; h:484–499) and the write-back ports (`WDMA0`, `WDMA2`) on larbs 0, 1, 20 and 21. In K a larb number has 5 bits, so 32 and
33 do not fit. That is no problem as long as these blocks stay off.

### Larbs and the parts between them and the IOMMU

**Fact.** VT:3779–3935. Clock and domain names are the ones in D.

| Node | Address | Goes to | Clock (`apb` and `smi`) | Power domain |
|---|---|---|---|---|
| larb0 | `1440c000` | `smi_disp_common` | `ovlsys0` `CLK_OVLSYS0_SMI_SUB_COMMON0` | OVL0 |
| larb1 | `1440d000` | sub-common `1401e000` → `smi_mdp_common` | as larb0 | OVL0 |
| larb20 | `1460c000` | `smi_mdp_common` | `ovlsys1` `CLK_OVLSYS1_SMI_SUB_COMMON0` | OVL1 |
| larb21 | `1460d000` | sub-common `1421e000` → `smi_disp_common` | as larb20 | OVL1 |
| sub-common | `1401e000` | `smi_mdp_common` | `dispsys0` `CLK_DISPSYS0_SMI_SUB_COMM0` | DIS0 |
| sub-common | `1421e000` | `smi_disp_common` | `dispsys1` `CLK_DISPSYS1_SMI_SUB_COMM0` | DIS1 |
| `disp_iommu` | `1e802000` | memory | `mminfra` `CLK_MMINFRA_SMI` | MM_INFRA |
| `mdp_iommu` | `1e810000` | memory | as above | MM_INFRA |

Each larb also has a second path to the on-chip SRAM. BuntOS does not use it.

### What the BuntOS drivers have

| Part | State (**fact**) |
|---|---|
| IOMMU data | Both IOMMUs, one shared page table, one bank (K `mtk_iommu.c:1760–1814`). Normal addresses go from 4 KiB to 16 GiB, with holes for the bootloader, camera and video processor |
| IOMMU nodes | On. Only `larb5` and `larb4` are listed (D:2625, 2655) |
| Hypervisor | It keeps a copy of the page table. The driver makes a call for each change (K `mtk_iommu.c:878–892`) |
| Larb data | Turns ports on, no bandwidth settings (K `mtk-smi.c:508–511`). The vendor also sets limits per port (V `drivers/memory/mtk-smi.c:586–645`) |
| Sub-common | No MT6897 entry. The MT8195 entry writes no registers and would fit (K `mtk-smi.c:847–850`, `:873`) |

## 5. The start: from the bootloader to Linux

### What is known

**Fact.**

- The bootloader shows its picture from `0xfc16f000`, a physical address (K
  `mt6897-lenovo-tb375fc.dts:1000–1008`).
- The display traffic already passes both IOMMUs, with translation off per port (U
  `docs/tb375fc/video-decode.md:270`; D:2599–2603, 2630–2635).
- The bit is bit 0 of `larb base + 0x380 + 4 × port` (K `drivers/memory/mtk-smi.c:81–82`).
- Upstream notes that the bootloader clears it on larb0 and larb1 and **does not touch
  larb20 and larb21**. The check on hardware is an open box (U
  `docs/tb375fc/bringup-checklist.md:1703`).
- Loading SMI and IOMMU while the bootloader's picture is on breaks the picture: white with
  vertical lines for about 4 seconds. After the compositor's first picture it is fine (U
  `docs/tb375fc/video-decode.md:688–700`). Which of the three parts breaks it is not known.
- So `mtk_smi` and `mtk_iommu` are modules on the blacklist, and `video-up` loads them when the
  screen has been on for 3 seconds (U
  `bsp/lenovo-tb375fc/mkosi.extra/usr/libexec/buntos/video-up`).

### What the Linux driver does and when

**Fact.** All in K `drivers/iommu/mtk_iommu.c` unless noted.

| Moment | Action | Effect on the picture |
|---|---|---|
| IOMMU probe | Clocks, a hypervisor question, waits for all listed larbs. No register that changes the bus (D:2599–2603) | None expected |
| First device attaches | `mtk_iommu_hw_init` (`:1172–1262`): bus mode, clock gating, fault address, interrupt. Then the page table address | All display traffic passes here |
| Attach of a port | Only remembers the port (`:646–665`) | None |
| Larb wakes up | Sets the MMU bit of the remembered ports (`mtk-smi.c:278–283`). **Never clears a bit** | From here the port is translated |

`iommu-addresses` in the device tree would not protect the bootloader's buffer: this driver
has its own list of reserved ranges and does not read that property (`:1099–1128`).

### Why `iommus` on the overlay breaks the start

**Inference from facts.**

1. The display driver is loaded before the login screen, and the overlay would now wait for
   the IOMMU. The IOMMU is loaded only after the screen is on. **Each waits for the other.**
   After the 10 second limit (K `drivers/base/Kconfig:76–79`) the overlay starts **without**
   the IOMMU, and it does not get one later (K `drivers/iommu/iommu.c:477–503`). `display-up` also
   stops waiting after 10 seconds, so the compositor may start on the simple framebuffer.
2. If the IOMMU is loaded first, its setup runs while the bootloader's picture is on. That is
   the known broken case.
3. In that order the display driver also wakes the overlay at probe, to hold the power domains
   (K `mtk_crtc.c:1579–1586`, `:175–191`). This wakes the larb and sets the MMU bit. The
   overlay still has the address `0xfc16f000`, which is not in the page table. Result: faults and
   a broken picture until the first commit.

### How the vendor does it

**Fact.** At the first use, in one command queue packet after a frame ends:

1. All layers off, except the bootloader's picture (VD `mtk_drm_crtc.c:12648–12651`).
2. A call to the secure firmware, which sets the larb's secure registers (`:8038–8053`,
   `:8067–8079`).
3. MMU bit of each port in `iommus` (`mtk_drm_ddp_comp.c:1447–1492`).
4. The layer address changes from physical to IOMMU address (`mtk_disp_ovl.c:4099–4178`).

So the bit and the address change **together, between two frames**. The vendor's IOMMU driver leaves the
bits alone (`SKIP_CFG_PORT`, V `drivers/iommu/mtk_iommu.c:1517–1519`, `:3678`).

The vendor lists all overlay ports under `disp_iommu`, also those on larb20 behind
`mdp_iommu` (VT:8686–8687). This works there because both use one table and the entry is not used to set the bit.

**A safe moment in BuntOS. Inference.** The first commit stops the bootloader's video before it
changes the path (K `mtk_dsi.c:1104–1128`, `:1166`; `mtk_crtc.c:680–692`). Between that stop and the new
start nothing reads memory. There the bits and the new addresses can be set without a race. No
command queue is needed.

## 6. What is missing

**Fact.** Three checks in K stop a pure device tree change:

| Attempt | Stopped by |
|---|---|
| `ovl_2l0` with ports on larb0 and larb1 | "Can only use one larb" (`mtk_iommu.c:950–971`). MT6897 lacks the flag for several larbs. Even with it, `mtk_iommu_config` uses only the first larb (`:646–647`) |
| All four larbs under one IOMMU, as the vendor | "mediatek,smi property is not right": all larbs of an IOMMU need the same common (`:1343–1354`) |
| Only layer 0 in `iommus` | It attaches, but the cursor plane then gets an IOMMU address on a port without translation. The right half has the same problem on both layers |

**Work list, in this order:**

| # | Part | Change |
|---|---|---|
| 1 | Binding header | The six ports of section 4 |
| 2 | Device tree | Four larbs, two sub-commons, longer `mediatek,larbs` lists |
| 3 | `mtk_iommu` | One device with ports on both IOMMUs. Loop over larbs when ports are set. Put the larb name in fault messages |
| 4 | `mtk-smi` | Clear the MMU bit of ports that nobody attached. Set display bits when the display driver says so, not when the larb wakes |
| 5 | Display driver | Attach the ports of all three overlays to the one mapping of `ovl_2l0`. Set bits while the output is stopped |
| 6 | Start order | Load IOMMU and SMI before the display driver without breaking the bootloader's picture, or let the display attach at the first commit |
| 7 | Firmware | Find out whether larbs 0, 1, 20 and 21 need the secure call. For larbs 4 and 5 the normal register is enough: video decoding works |

For part 3 both IOMMUs already give one group and one page table (`mtk_iommu.c:1031–1070`,
`:699–705`). That helps.

### Device tree sketch

> **Untested. Do not install it as it is.** It only describes the larbs. It does not attach an
> overlay and changes no mapping. It compiles with `dtc` 1.7.0 on top of
> `mt6897-lenovo-tb375fc.dts` without a new warning. No kernel was built with it.

```dts
&{/soc} {
	smi_disp_dram_sub0: smi@1401e000 {
		compatible = "mediatek,mt6897-smi-sub-common",
			     "mediatek,mt8195-smi-sub-common";
		reg = <0 0x1401e000 0 0x1000>;
		mediatek,smi = <&smi_mdp_common>;
		clocks = <&dispsys0 CLK_DISPSYS0_SMI_SUB_COMM0>,
			 <&dispsys0 CLK_DISPSYS0_SMI_SUB_COMM0>,
			 <&dispsys0 CLK_DISPSYS0_SMI_SUB_COMM0>;
		clock-names = "apb", "smi", "gals0";
		power-domains = <&scpsys MT6897_POWER_DOMAIN_DIS0_SHUTDOWN>;
	};
	/* smi@1421e000: dispsys1, DIS1, to smi_disp_common */

	larb0: larb@1440c000 {
		compatible = "mediatek,mt6897-smi-larb";
		reg = <0 0x1440c000 0 0x1000>;
		mediatek,larb-id = <0>;
		mediatek,smi = <&smi_disp_common>;
		clocks = <&ovlsys0 CLK_OVLSYS0_SMI_SUB_COMMON0>,
			 <&ovlsys0 CLK_OVLSYS0_SMI_SUB_COMMON0>;
		clock-names = "apb", "smi";
		power-domains = <&scpsys MT6897_POWER_DOMAIN_OVL0_SHUTDOWN>;
	};
	/* larb1  1440d000: ovlsys0, OVL0, to smi_disp_dram_sub0 */
	/* larb20 1460c000: ovlsys1, OVL1, to smi_mdp_common */
	/* larb21 1460d000: ovlsys1, OVL1, to smi@1421e000 */
};

&disp_iommu { mediatek,larbs = <&larb5>, <&larb0>, <&larb21>; };
&mdp_iommu  { mediatek,larbs = <&larb4>, <&larb1>, <&larb20>; };
```

**Risk of the sketch alone. Inference.** The IOMMU waits for every larb in its list. If one new larb
does not start, video decoding and the camera stop working too.

## 7. Power and sleep

**Fact.**

- The five display domains stay on, also in sleep (patches 0153 and 0188), because the
  hardware voter does not finish turning them off.
- Patch 0250 keeps both IOMMUs awake while the tablet is awake. A sleeping IOMMU still
  translated with old entries, and that damaged memory.
- When the display domains were turned off and on by accident, `disp_iommu` reported 1,290
  faults and half the screen was black, but only after the IOMMU had been set up (U
  `docs/tb375fc/camera.md:192–213`).
- The four ports of larb14 have the MMU bit on right after power on (U `docs/tb375fc/camera.md:270`).

**Inference.**

- The display larbs come up the same way. The bootloader clears the bits once. A power cycle
  sets them again, and nothing in K clears them, because no driver knows these larbs.
- Until the IOMMU is set up, a set bit may do no harm. After `video-up` ran, it breaks the picture.
- The gray half after waking in patch 0188 may have this cause, or the voter. The larb bits can
  separate the two. The restart about a minute later is not explained by this.
- This matters for [`docs/issues/power.md`](../issues/power.md#test-plan-for-sleep), test 3:
  it releases `ovl1-shutdown` and turns it on again.
- With the overlay on the IOMMU, the larbs restore the right bits at each wake. That is a
  reason for the work list that has nothing to do with speed.
- It also adds work to sleep: larbs, sub-commons and both IOMMUs become suppliers of the
  display, and MM_INFRA can go off only after all of them.

## 8. Test plan

Rules for each step:

- Write only to slot B. Never touch `preloader_a` or `preloader_b`.
- **Ask the user before a restart, a driver load, a sleep test or a new compositor.**
- Check with `uptime` and `ps` that no other thread builds or measures.
- Write each change in `docs/tablet-state.md`. Do not publish serial numbers.
- Root commands go through `scripts/tablet-root.sh <<'E' … E`.

Steps 1 to 4 use the current kernel.

### Step 1: facts from the running system

```bash
cat /proc/cmdline; grep MemTotal /proc/meminfo; grep 'System RAM' /proc/iomem
journalctl -k -b | grep 'swiotlb buffer is full' | tail -20
grep . /sys/kernel/debug/swiotlb/io_tlb_*
ls -l /sys/bus/platform/devices/14402000.ovl/iommu_group
ls /sys/kernel/iommu_groups/*/devices
grep -E 'CONFIG_(FTRACE|KPROBES|IO_STRICT_DEVMEM|SWIOTLB)[= ]' /boot/config-$(uname -r)
```

| | |
|---|---|
| Expected | `sz` above 262144 while `used` is far below `total`. No `iommu_group` for the overlay. Groups with the video and camera devices only |
| If different | `sz` below 262144 and a full pool: another user fills the pool. Look for it before anything else |
| Stop, way back | Read only, nothing to undo |

The build config may be in `/usr/lib/modules/$(uname -r)/config` instead.

### Step 2: who asks, and with which mask

Only if `CONFIG_FTRACE` is on. The trace line prints the mask (K
`include/trace/events/swiotlb.h`).

```bash
cd /sys/kernel/tracing
echo stacktrace > events/swiotlb/swiotlb_bounced/trigger
echo 1 > events/swiotlb/swiotlb_bounced/enable
sleep 20                      # open an app window now
echo 0 > events/swiotlb/swiotlb_bounced/enable
echo '!stacktrace' > events/swiotlb/swiotlb_bounced/trigger
tail -80 trace; echo > trace
```

| | |
|---|---|
| Expected | Process `bunt-comp`, device `14402000.ovl`, `dma_mask=ffffffff`, and `drm_gem_prime_import_dev` in the stack. Events come with new windows, not with each frame |
| If different | An event per frame means a real cost: go back to section 1 |
| Stop, way back | Stop if the desktop gets slow. The last lines turn it off |

### Step 3: the MMU bits of the display larbs

**Done on 2026-12-23.** larb0 and larb1: all 8 ports 0. larb20 and larb21: all 8 ports 1, with a good picture. So the row "If different"
applies, and the inference in section 7 about these bits is wrong for `ovl1`. See [power.md](../issues/power.md#step-6-the-test-kernel).

A read of a block without power or clock can hang the tablet. **Ask the user first** and have open
work saved. Do it with the screen on. In `0x10321410`, bits 3 to 6 (DIS0, DIS1, OVL0, OVL1)
must all be 1, otherwise stop. The larb clock is on while the screen is on.

```bash
busybox devmem 0x10321410 32
for l in 1440c 1440d 1460c 1460d; do for p in 0 1 2 3 4 5 6 7; do
  a=$(printf '0x%s%03x' $l $((0x380 + 4 * p))); echo "$a $(busybox devmem $a 32)"
done; done
```

| | |
|---|---|
| Expected | Bit 0 is 0 in the used ports (`1440c384`, `1440c390`, `1440d380`, `1440d38c`, `1460c384`, `1460d380`) |
| If different | Bit 0 is 1 with a good picture: that port ignores this register, or the IOMMU lets it pass. Write it down, it changes section 6 part 7 |
| Stop, way back | Stop at the first error. Only reads. If the tablet hangs, hold the power button; the same kernel starts again |

### Step 4: the same bits around a power cycle

Do this with test 3 in `docs/issues/power.md`, not alone. Read the bits before the domain is
released, and after it is on again **with the screen on**.

| | |
|---|---|
| Expected (**inference**) | Bit 0 changes from 0 to 1 on the larbs of that domain. `dmesg` shows `fault type=` lines, and half of the screen is wrong |
| If the bits stay 0 | My explanation is wrong. The voter remains the suspect |
| Stop | At `off failed` in `dmesg`, at the first fault, or at a wrong half |
| Way back | Restart, after asking the user |

**Decide here.** Without a plan for direct scanout, stop. If step 4 shows bits that change, a
small fix may be enough for sleep: clear bit 0 of the used ports after each power on.

### Steps 5 to 9: separate test kernels

For each: build with a new number, install the package in slot B (`docs/build.md`, kernel
section), and check with `buntos-bootimg status` that the old kernel is kept.

**Way back for all:** recovery menu, previous kernel. If the menu cannot be reached:
fastboot, `fastboot flash boot_b <old boot.img>`. Have that file on the Legion **before** the restart.

| Step | Change | Expected | Stop condition |
|---|---|---|---|
| 5. Address bits | High address register, then a 34-bit streaming mask. Never the mask alone | No warnings. Imports of scattered buffers still fail. Picture, cursor and DisplayPort as before. No gain in speed | A wrong picture, or a cursor that shows garbage |
| 6. Larbs only | The device tree sketch, complete, no overlay attached | Same start as before. Video decoding and camera work. The bits of step 3 are unchanged | White screen at the start, missing `/dev/video*`, IOMMU waits forever |
| 7. Attach | Work list 3 to 7. First with the login screen only, USB SSH ready | `iommu_group` exists for the overlay. No `fault type=` line. Both halves and the cursor are right. Screen off and on ten times | One fault line, a wrong half, or a restart |
| 8. DisplayPort and sleep | The kernel of step 7 | External screen on and off. One sleep of 5 minutes, then one hour. No memory errors in `dmesg` | As step 7, and `off failed` |
| 9. Direct scanout | Compositor with an import node, for one fullscreen window without blur, behind a switch | A plane in `/sys/kernel/debug/dri/*/state` shows the app's buffer. Lower GPU load at 120 Hz | Flicker, torn picture, missing blur, faults |

In step 7 measure the new cost: each new app buffer now writes the page table and calls the
hypervisor. Compare the start of an app and `mouse input is late` reports with the kernel before.

**If the step 7 picture is broken but SSH works:** do not load or unload drivers by hand. Save
`dmesg`, then ask for the restart.

## 9. Open questions

1. What are the MMU bits now, and after a power cycle? Steps 3 and 4.
2. Do the display larbs need the secure call? The vendor makes it for MT6897, and I did not find
   what the firmware writes. For some other chips the normal bit has no effect without it (K
   `mtk-smi.c:264–268`).
3. Where does the vendor set the MMU bit for layer 1? Its `iommus` lists layer 0 and
   the header port only. Perhaps the firmware call does it.
4. Which part breaks the bootloader's picture: IOMMU setup, SMI common setup, or the video
   domains that go on and off?
5. Does the display need the vendor's bandwidth limits per larb port once translation adds
   delay? At 120 Hz a late read shows as flicker.
6. Is `FTRACE` in the installed kernel? The config that I could see comes from another base.
7. How much would direct scanout save? Not measured. Without a number, section 6 is not
   worth its risk for speed.

## Checked here

- Read: the files cited above. Two of them, the vendor tree and Mesa, came from GitHub.
- Compiled: the full device tree sketch, with `cpp` and `dtc`, in a copy. Result: no errors.
- Not done: no kernel build, no driver change, no test on the tablet.
