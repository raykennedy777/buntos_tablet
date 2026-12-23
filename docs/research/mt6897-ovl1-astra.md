> **Report by GPT Astra, 2026-12-23, read only. Not a result.** It works from `~/buntos-build/consult/ovl1-facts.md` on the tablet. The
> summary, and what the hardware thread checked, is in [power.md](../issues/power.md#step-6-the-test-kernel). Paths are relative to
> `~/buntos-build` on the tablet.

# MT6897 OVL1 power loss and the right scanout path

## Healthy scanout first

- **FACT** (ovl1-facts.md:3–7,17–22, D:2014–31,2062–69, G/mtk_drm_drv.c:239–46,618–34, C:439–57,1568–73) DRM allocates for the first overlay. Neither panel overlay has an IOMMU specifier. Both use the same contiguous buffer, with the right address advanced by the horizontal split.
- **FACT** (F/ports-healthy.txt:1–4, ports-after-video.txt:1–4, ports.py:7–10) The files contain **whole words**, despite the script comment. Before and after video all eight words per right larb are 0x00000001, all left words zero. F/larb-before.txt:5–6 and larb-fix.txt:5–6 show exactly 1 on the two targeted right ports when broken, before clearing.
- **FACT** (F/healthy-dmesg.txt:1827–34, L:1856–63, I:790–806,1547–55,1785–1814) Both boots report hypervisor page-table copy on and media clients joining groups. The driver holds runtime PM, initializes hardware and writes the table on first attachment. A fresh boot before playback need not mean an uninitialized IOMMU.
- **FACT** (S:81–82,264–84,508–11, V/memory/mtk-smi.c:52–58,586–613) Bit 0 is named MMU_EN. Linux explicitly documents a secure-controlled mode where this bit has no effect but bank selection still works. MT6897 does **not** select that Linux secure-control flag. The generic behavior is also documented in [upstream Linux](https://github.com/torvalds/linux/blob/master/drivers/memory/mtk-smi.c).
- **FACT** (VD/mtk_drm_crtc.c:7846–58,7860–7918,12393–12408, VD/mtk_drm_ddp_comp.c:1447–94) With USE_M4U, stock turns layers off in normal boot, requests an ATF prebuilt operation described as setting smi_larb_sec_con to 1, handshakes with DISP_VA_START/END, also programs nonsecure bits and replaces boot addresses. The helper uses the first larb base and the iommus property.
- **FACT** (V/misc/mediatek/cmdq/mailbox/cmdq-util.h:15–26 and .c:621–30, Vroot/include/linux/soc/mediatek/mtk_sip_svc.h:99–100,131–33) This is CMDQ service 0x518 operation 1, **enable display VA**. The wrapper passes no port mask or disable argument. The source does not supply the firmware implementation or an inverse.
- **FACT** (I:123–36,878–935,1150–69,1252–53,1631–74,1754–69, P0213:4–15) Normal bank 0 uses a shared ARM page table with a hypervisor copy updated on mapping changes. Secure bank init/backup/restore use a separate packed command. The normal aperture includes CMA numerically. Its reserved ranges do not create identity mappings for those pages.
- **INFERENCE** The simplest model is an inherited physical-mode override for the right reader. The IOMMU can translate other clients while passing this reader's physical requests through. OVL1 power loss removes that local setting, so the same low 32-bit addresses now require translations Linux never installed. This accounts for both good-with-1 and bad-with-0. A sampled setting or a hidden identity mapping could mimic it. **The actual selector and reset value are unproved.**
- **FACT** (D:2630–35, U/bringup-checklist.md:1703, U/video-decode.md:270) The DTS comment and older notes assume cleared MMU bits or equate 1 with translation. The checklist says LK clears only the left pair and marks the check unfinished. The right-side measurements supersede those assumptions.

## Identifying the requester

- **FACT** (L:57,4386–5484, F/disp-ovl1-shutdown.log:19–29) All 460 printed faults are MDP 0x1e810000 reads, type 5, layer 0, reported PA 0. The sampled page range 0xe8301000–0xf0037000 lies inside CMA [0xe8000000,0xf8000000). The first was 263 ms after the on report. No DISP fault was printed.
- **FACT** (I:82–116,517–63, VI:129–143) Status +0x134 = 0x5 means MMU0 translation fault and invalid PA flags together. These are status bits, not a unique exception number. The handler reads ID +0x150, VA +0x13c and PA +0x140. VA bit 1 is write, bit 0 is the MMU layer indicator, unrelated to DRM plane number.
- **FACT** (I:528–36) The 34-bit path erases VA bits 8:6 before extracting PA high bits from them. Only the low PA word is reliable here. The IOVA is page-aligned by the handler.
- **FACT** (VQ/iommu_debug.c:40,603–611,2675–84,2858–63, VQ/iommu_port.h:34–36,2687–90,3025–36) All eight 0x018d0404…7 / 0x058d0404…7 IDs masked with 0x1ffc give 0x404 = (8 << 7) | (1 << 2). On MDP the MT6897 table uniquely names **L20_P1_DISP1_OVL0_2L_RDMA0**. L21 P0 RDMA1 would be DISP 0x400. Left L0 P1 would be DISP 0x004.
- **FACT** (I:538–55,1800–14, VI:1517–19,3691–3706, T:4363–86,9841–50,12564–75,12610–21) Linux uses the default three-bit larb extraction then an unpopulated remap. Stock lists L20 under MDP and L21 under DISP. Its overlay larb tuples encode 20:1 and 21:0, while both iommus entries reference DISP (20:1 and 20:0). Stock skips generic port setup.
- **INFERENCE** Trust the fault table and physical topology over the printed larb=0 or the stock DMA attachment alone. Only one reader needs to be active to explain a lost half. Nothing here tests whether L21 would work.

## Ranked initiating causes

**INFERENCE** These are subjective probabilities for the primary trigger, conditional on this one episode. Downstream symptoms can coexist.

1. **INFERENCE — 65%** Secure or firmware-owned per-port physical mode lost at OVL1 shutdown.
   - **FACT for** (T:4363–86, D:2033–69,2624–25,2654–55, L:1856–63) Both right larbs share the cycled domain. Linux binds only larbs 4 and 5. There is no corresponding L20/L21 restore in that path. The live clears failed (ovl1-facts.md:15–16).
   - **FACT against** (S:508–11, VD/mtk_drm_ddp_comp.c:1483–91) Stock also explicitly clears the nonsecure bit for bypass in its generic helper. No paired secure read or observed firmware restore establishes ownership, polarity or granularity here.
2. **INFERENCE — 12%** Nonsecure mode sampled only during cold start or before the first request, possibly with a clock/reset ordering dependency.
   - **FACT for** (ovl1-facts.md:14–16, C:661–715, P0280:54–62) Both interventions occurred after first DMA. The later blank kept the domain powered. Neither tested the first transaction after cold power-up.
   - **FACT against** (F/ports-after-video.txt:3–4, larb-fixall.txt:7–8, O:472–94) The working port reads 1. With its bit cleared, faults survive another screen cycle. DRM normally pulses overlay reset on enable. No source documents such a latch. It would have to outlive that reset or sample earlier.
3. **INFERENCE — 8%** Change in effective MDP bank, table, shadow mapping or bypass mode downstream of L20.
   - **FACT for** (P0213:4–15, U/video-decode.md:330, I:1150–55) Firmware can own mappings absent from Linux and select other banks. Neither table nor bank state was captured. The working left primary uses another IOMMU (VQ/iommu_port.h:2687–90).
   - **FACT against** (D:2606–57, I:425–36,566–71,1547–55, F/disp-ovl1-shutdown.log:2–13) MM_INFRA stayed voted on, both instances share tables, and each handled fault issues a local full TLB invalidation. A stale entry alone is a poor explanation. No evidence of identity mappings for changing desktop buffers.
4. **INFERENCE — 6%** Other L20 routing, local sub-common or common state lost.
   - **FACT for** (V/memory/mtk-smi.c:614–45,1405–06,1474–77,2950–61,3895–98, S:793–98,943–62) Stock restores bandwidth, grouping and miscellaneous larb settings. Linux preserves boot bus selection. The OVL1 SRAM sub-common at 0x1460e000 also loses power (T:4327–36).
   - **FACT against** (T:4229–40,4267–76,4363–86, VD/mtk_disp_ovl.c:2517–20,3385–88) L20's DRAM supplier is directly 0x1e80f000 in MM_INFRA. 0x1421e000 is on L21's side. PATH_SEL[19:16] is zero for DRAM in both L20 P1 samples. The reads reach the expected MDP port. Stock QoS defaults do not specify translation.
5. **INFERENCE — 4%** OVLSYS1 configuration or missing clock, distinct from an early mode latch.
   - **FACT for** (F/compare.txt:12–21, F/healthy-after-video/reg-14600000.txt:62–69,105,195,330) At 0x14600000 the stable differences survive the video control. +0xf4 changes 0xf500→0x3ffff000, +0xf8 and +0x308 each 3→0, +0x524 loses bit 4 (0x7510→0x7500). +0x100/+0x110/+0x1a0 change from zero to 0xfe801fe6/0xffffffff/0xffffffff.
   - **FACT against** (Kclk/clk-mt6897-mmsys.c:18–39,167–76,332–65, D:2041–68) The complement of CG0 is exactly 0x017fe019, covering CONFIG, mutex, OVL0_2L, DLI0–2, DLO0–6 and SMI bit 24. All requested gates read ungated (Kclk/clk-gate.c:38–55,131–62). No OVL1 gates are defined in banks 1/2. This snapshot cannot establish startup timing.
   - **FACT** (VD/mtk_drm_crtc.c:166,12343–59, C:903–05,924–28,1659–61) Stock sets +0x308 for GCE events. Linux commits the dual path directly. VD/mtk_drm_drv.c:6015–22 selects the routine in VD/mtk_drm_ddp_comp.c:2244–86 that programs DISPSYS +0xf4/+0xf8 and OVLSYS +0xf0. Its related APSRC comment at 2813–24 identifies +0xf4[13:12], already 3 in both dumps.
   - **FACT** (Ksoc/mt6897-mmsys.h:211–31, F/{healthy,broken-ovl1}/reg-14600000.txt:61,961,963,975) +0xf0/+0xf00/+0xf08/+0xf38 match at 2/0xff0001/1/0x10001. +0x2a4/+0xe6c also vary across healthy captures (lines 170,924). The cited route table does not program +0x524 or OVLSYS +0xf8.
6. **INFERENCE — 3%** Overlay's own address, shadow or datapath state restored incorrectly.
   - **FACT for** (O:663–74,727–41, VD/mtk_disp_ovl.c:290,2304–11, ovl1-facts.md:20–22) Linux writes only the low address. Stock has high bits. The dumps cover the controller, not 0x14602000.
   - **FACT against** (O:369–400,472–94,530–55,927–40, C:707–35, L:4386–96) DRM resets, programs golden settings and re-enables RDMA. The failing reads have plausible changing low CMA addresses and zero high IOVA bits. Wrong pixel routing by itself would not explain translation faults.
7. **INFERENCE — 2%** Test perturbation or unrelated activity as sole trigger.
   - **FACT for** (F/disp.sh:7–23, P0280:44–62,97–111,270–80) The test changes PM references for the full multi-controller path, clears genpd ALWAYS_ON and stay_on for one domain, and adds polling, log I/O and voter reads.
   - **FACT against** (F/disp-ovl1-shutdown.log:19–29, ovl1-facts.md:8–16, P0247:11–27, U/camera.md:191–94,207–10) Faults preceded larb writes and dumps. An earlier probe deferral cycling MM_INFRA/DIS0/OVL0 caused analogous DISP faults and a black left half across a nine-boot comparison. Preventing that cycle fixed it. That case did not isolate OVL0.

## What the experiment changed and missed

- **FACT** (L:4205–06,4358, P0280:87–88,97–110,164–198, Kpm/mtk-pm-domains.c:104–28) HWV EN bit 6 and SPM +0xfb8 bit 10 both fell and returned. The second status word went 0x1f806f80→0x1f806b80→0x1f806f80. ACK checks voter state. No failed-off recovery was logged.
- **INFERENCE** Strong evidence for a real cycle, insufficient to prove isolation release, clock order or any register restore. A pre-failure held-domain control with keep_power=0 is missing. Reasserting a hold prevents another shutdown without reconstructing previous state.
- **FACT** (F/larb.py:4–24, larb-fix.txt:1–13, larb-fixall.txt:1–8, compare.txt:36–46) Live read-modify-writes changed two ports, then all sixteen including WDMA and fake clients (VQ/iommu_port.h:3025–43). The partial-clear rows in compare.txt are a different stage from the all-zero file. Inputs were checked for voter/DPMS status, with no synchronization to scanout.
- **INFERENCE** The writes cannot explain onset. They can affect persistence and later dumps. Neither a live readback nor a held-domain blank tests the cold sampling point. Different boots, camera history and changing frames confound comparisons. Only a few words have a pre-write record.
- **FACT** (I:557–72, L:4552,4575) The ISR acknowledges and flushes even while printing is rate-limited. There were 455,101 then 505,427 suppressed callbacks per roughly five seconds.
- **INFERENCE** This measures handler pressure, not independent failed pixel reads. The storm itself can perturb deadlines and all MDP clients. A silent log alone is an inadequate recovery criterion.

## Cheapest discriminating tests, in execution order

**INFERENCE — proposals only.** Use one instrumented test kernel with default holds intact, a fixed pinned linear XRGB8888 plane, no flips/rotation/other active media and identical attachment history. Obtain approval before testing or rebooting. Use the existing logs for an initial no-kernel baseline. Never sample a powered-down or unclocked block or dump a secure page. Capture once in the owning driver, outside the IRQ for any firmware call. Arrange an automatic timeout before starting. Stop on the first failure, blank via DRM, retain holds and return to the known-good slot B kernel with an approved restart. If frozen use the agreed hardware restart path. No slot A writes. A held reblank alone failed (ovl1-facts.md:14–18).

**INFERENCE — no new kernel for the first control.** On -5, after approval, change only keep_power to 0 with all five genpd holds intact for one ordinary screen blank/unblank. Require EN bit 6 to stay high, no OVL1 off report, two correct halves and no MDP fault burst. Restore keep_power=Y while active. A failure here implicates ordinary teardown or PM reference changes and stops the cold tests. Risk of picture loss or hang and recovery as above. This control cannot inspect secure state.

### A. Is an identity translation disappearing? Cause 3, new diagnostic kernel or equivalent driver instrumentation

- **INFERENCE** Start healthy, without cycling. Compare the live right-page address with both the Linux normal-domain lookup and the existing vendor hypervisor lookup. First validate the lookup against a known live mapped normal media page. If unsupported, classify the result as unknown.
- **FACT** (VI:243–48,664–94,1169–79, T:12610–15, P0213:12–15) The lookup is HYP_PMM_IOVA_TO_PHYS (0xbb00ffa6), page low/high, table 0. For 4 KiB pages the NS result is low 32 bits of a0, PA = ((u64)(ns & 7) << 32) | (ns & 0xfffff000). Bits 9:8 and 11:10 are type and level. Linux alone sees only its own table (I:923–35).
- **INFERENCE** Repeat on several active pages either side of a permitted cycle. Log only absent/identity/other. Absent in both tables while the known pattern displays strongly favors physical mode. Identity while healthy, gone on failure favors cause 3. Identity alone cannot prove the hardware used it. A different valid mapping with the correct pattern argues against normal translation.
- **INFERENCE** At 0x1e810000 and control 0x1e802000 compare +0x000 (nonzero, stable per instance, may be a shadow TTBR), +0x048 unchanged, +0x110 bit 3 set, +0x120 low bits 0x6f and +0x124 low 14 bits 0x3fff (I:38–90,1186–92,1227–43). Capture raw +0x134/+0x13c/+0x140/+0x150 in the first ISR before masking. Expect MDP 5, CMA page with low two flags 0, PA low 0, masked ID 0x404. Do not poll transient fault status as a counter.
- **INFERENCE** Low incremental risk for driver reads while active. A bad MMIO window or unsupported call can freeze or reset the tablet. Omit the call unless verified for this firmware. Remove instrumentation on rollback. No table, control or TLB writes for this test.

### B. Does the first request sample NONSEC_CON? Cause 2, new kernel

- **INFERENCE** Repeat the held control on the diagnostic kernel, then compare a matched cold cycle with no port write against one clearing only 0x1460c384 bit 0 before **any** RDMA. Use the same readback and delay in both arms. Keep layer 1 off and 0x1460d380 untouched. Use fresh known-good starts.
- **INFERENCE** Check 0x10321410 and 0x1032141c bit 6 set, 0x1032146c bit 6 clear, then 0x14600100 & 0x017fe019 == 0 after C:673–78. Expect 0x1460c384 = 1 before intervention, 0 after, and no change in [19:8]. Abort if other bits differ. Verify immediately and at first frame. No broad clock writes (D:1175–77, Kpm/mt6897-pm-domains.h:858–67, Kclk/clk-gate.c:131–62).
- **INFERENCE** If early clear alone restores correct pixels and zero faults, favor a sampled nonsecure input. If both recover only with delay, investigate sequencing. If both fail with readback 0 in the treatment, a later software clear is unlikely to help. An even earlier reset latch is still possible.
- **INFERENCE** Risk of half-screen loss, IRQ saturation, bus hang or unintended physical access. Only use a verified DMA-idle right reader and a pinned in-range framebuffer. Abort before starting on any failed prerequisite. Roll back the test kernel as above, without live port rewrites.

### C. Is the effective mode firmware-owned? Cause 1, new kernel for observation, firmware support for proof

- **INFERENCE** Cheapest indirect check piggybacks on A and B. Keep NONSEC_CON = 1, verify unchanged normal table and the same active address before/after. Capture the following once at matching frame boundaries. Use the driver's working-register selection under its lock and restore the selector (O:282–303).
- **INFERENCE** For the specified 2944×1840 pattern at 0x14602000 expect +0x00c bit 0 set, +0x014 = 0, +0x020/+0x038 = 0x073005c0, +0x024 = 0x07000001, +0x02c low two bits = 1, +0x044 low 16 = actual pitch, +0x0c0 = 1, +0xf40 = left start + 0x1700, +0xf4c low nibble = 0. First fault should fall within the right rows, allowing burst alignment. If the left start was 0xe8300000 the first right page would be exactly 0xe8301000. That base was not measured.
- **FACT** (O:23–48,72–74,369–400,472–94,538–54,669–74,727–41, C:439–57, VD/mtk_disp_ovl.c:290,2304–11, K/drivers/gpu/drm/panel/panel-novatek-nt36532.c:605–13) These definitions and split arithmetic give the values above for one unrotated full-frame plane.
- **INFERENCE** Screen out SMI alternatives by comparing 0x1460c000 + {0x24,0x40,0x70,0x204,0x524} with same-boot healthy values (stock targets 0x370223/1/0x80/0x30/0x370223), 0x1460e000 + {0x100,0x244,0x444} (0xa/0x2083/1) and 0x1e80f220 (0x5104). These are vendor references, not Linux requirements. Only compare accessible clocked blocks. Do not replay the table (V/memory/mtk-smi.c:61–103,1405,1474–77,3852–54,3897–98).
- **INFERENCE** Correct unchanged requests, absent identity mappings, unchanged common path and failed early clear strongly favor a lost override. Direct proof requires a documented firmware report of L20:P1 effective MMU_EN (predict physical→virtual) or a supported scoped physical restore that alone cures the fault. **No verified secure register offset or such API is available in these sources.** Guessing an offset or issuing ENABLE_DISP_VA is not a test of this inverse.
- **INFERENCE** Even read-only instrumentation can fault on inaccessible registers. A wrong secure operation can blank both halves, stall CMDQ, or compromise DMA isolation. Limit this experiment to observations until the interface is known. Revert as above.

## Smallest kernel response

- **INFERENCE** For cause 1 the smallest deployable mitigation is to keep the OVL1 hold. For a real fix, implement only a documented firmware restore, scoped to the right physical scanout ports after genuine power loss. The following is a conditional integration sketch, **not a callable firmware ABI**.
- **INFERENCE** A concrete containment change for a distributed -5 test build would reject the OVL1 release in scpsys_always_on_write (P0280:266–72) before taking the lock, e.g. `if (!keep && !strcmp(name, "ovl1-shutdown")) return -EBUSY;` after domain validation. It disables this experiment and saves no power. Normal defaults already hold the domain.
- **FACT** (C:661–90,739–45,1173–95,1579–86, Kpm/mtk-pm-domains.c:314–84, P0280:116–24) The clocked, pre-start point is in mtk_crtc_ddp_hw_init immediately after mtk_crtc_ddp_clk_enable succeeds. Power-on also runs during boot handover. The existing error label below this point only unprepares the mutex and drops PM.
- **INFERENCE** Sketch for C, with a per-device context-loss flag from a completed OVL1 off/on notification, initially false. Consume it only on successful restore. Preserve the existing outer PM unwind.

```c
/* after C:677, before mtk_crtc_controllers_connect and any layer enable */
if (is_mt6897_dual_panel && right_context_lost && physical_scanout) {
        ret = restore_verified_display_pa_mode(right_ovl, L20_P1, L21_P0);
        if (ret) {
                mtk_crtc_ddp_clk_disable(mtk_crtc);
                goto err_mutex_unprepare;
        }
        right_context_lost = false;
}
```

- **INFERENCE** Keep both readers idle until success. For the one-layer experiment limit restoration to L20 P1. Do not switch unrelated ports, the boot framebuffer, DP, secure content or attached DMA clients. If B alone wins, replace the hypothetical operation with that narrow pre-start RMW via a DT-owned larb resource. Test repeated blanks, video/camera coexistence and both planes before considering sleep.
- **FACT** (K/include/soc/mediatek/smi.h:14–17, S:264–76, K/include/linux/soc/mediatek/mtk_sip_svc.h:29, VQ/iommu_secure.c:25–48,107–36) Generic CONFIG_SMI_LARB is command zero on service 0x514. Stock uses that service for packed bank commands with zero meaning INIT.
- **INFERENCE** Blindly setting the generic secure flag or passing a zero mask could affect another bank or do nothing. A wrongly scoped physical mode can turn an IOVA into arbitrary physical DMA. If the firmware provides no inverse, leave the hold in place.
- **FACT** (I:646–64,695–724,950–74,1074–96,1099–1127, K/drivers/iommu/io-pgtable-arm-v7s.c:337–48) The driver retains one IOMMU device, assumes one larb for port setup, and uses NO_PERMS. Reserved IOVA regions alone do not install mappings.
- **INFERENCE** Identity mapping can support a mixed physical/translated transition. It needs collision-free IOVA reservations before allocation, per-buffer pins and mappings covering actual scanout, shadow synchronization, both readers and retirement after final fetch. Avoid mapping all CMA into the shared media domain. Read-only isolation cannot be assumed. A DT-only attachment risks early boot corruption and conflicts with the single DMA device.
- **FACT** (P0153:4–12, P0188:4–14, P0280:4–18, ovl1-facts.md:14–18) Holds were introduced after picture loss and resets. The reported sleep current covers multiple blockers. OVL1's incremental cost is unmeasured.
- **INFERENCE** Retain keep_power=Y and OVL1 ALWAYS_ON for daily use. This preserves working state only from a good boot. The power tradeoff is preferable to an unverified global firmware operation.

## Evidence key

- **FACT** Paths below are relative to /home/ray/buntos-build. F = k5/power, L = F/broken-ovl1/dmesg.txt, facts = consult/ovl1-facts.md. Pnnnn = camfix/src/kernel/tb375fc/patches/nnnn-*.patch. U = camfix/src/docs/tb375fc. T = img/vb/stock.dts.
- **FACT** K = kbuild/tb375fc/linux-7.2.12-tb375fc. D = K/arch/arm64/boot/dts/mediatek/mt6897.dtsi. I = K/drivers/iommu/mtk_iommu.c. S = K/drivers/memory/mtk-smi.c. G = K/drivers/gpu/drm/mediatek. C = G/mtk_crtc.c. O = G/mtk_disp_ovl.c. Kclk/Ksoc/Kpm = K/drivers/{clk,soc,pmdomain}/mediatek respectively.
- **FACT** Vroot = ref/lmod. V = Vroot/drivers. VD = V/gpu/drm/mediatek/mediatek_v2. VI = V/iommu/mtk_iommu.c. VQ = V/misc/mediatek/iommu.
- **FACT** (L:2, C:1173–83,1266–68, P0280:44–62, kbuild/tb375fc/{out,out-3}/include/config/kernel.release:1) The log says -5. The supplied source lacks 0280's keep_power edits and nearby build outputs say -2/-3. Line references use the available tree plus patch text separately. Exact -5 source equivalence is unverified.
