> **Second opinion by GPT Astra (6.3), 2026-12-27, read only. Not a result.** Paths are on the tablet. What the main thread checked is in
> [desktop.md](../issues/desktop.md#fast-pen-lines-have-gaps).

# Independent pass before earlier reports

FACT — BOE header words at 0..0x14 give ILM file +0x200, target 0, size field 0x1d103 and DLM +0x22000 to 0x100000. BOE PCs here use that ILM origin. 0x354–358 constructs GP 0x116460, 0x3be loads 0x1b444 for ITB. I used a private copy of nds32.py with those changes. Some compressed and ALU mnemonics are unreliable.

FACT — BOE 0x13148–1319a combines pieces at shifts 6,12,18, stores at 0x120200 or 0x120204 and marks 1/2 at 0x1143bd. These are software assembly buffers. 0x13474–486 selects a word, 0x134a6 masks 0xfff, 0x134e4 stores an intermediate at 0x1151aa, 0x134e8 calls 0x131a0, 0x13530 can zero it, 0x13544–570 copies to 0x1163c4. 0xdd26 copies to 0x1163c2.

FACT — 0x1a92–94 passes 0x117b4c to 0x19ab8. 0x19bae–bd4 normally takes +0x58 (0x117ba4) into 0x117a32. Alternatives include constants 444/555 and, importantly, override flag 0x11255d == 1 with value at 0x11255e (0x19bf4–c00).

GUESS — A remote producer is plausible given the supplied zero structure and varying output. That discrepancy alone cannot distinguish remote copying, another writer, override or stale samples. Contact gating can remain correct with bad payload bits. Neither radio noise nor a faulty pen is established.

FACT — Vendor nt36xxx.c:2006,2019 takes bytes 71/72 big-endian directly to ABS_PRESSURE. novatek-nvt-spi.c:703,717 does the same at pen+5. Vendor nt36xxx_ext_proc.c:1368–1394 exposes 0x7b states 0..3, Linux :647 sends 01 on start, patch 0420 adds explicit alternatives. Stock ko string scan confirms fw_pen_state and nvt_pen_diff interfaces, not the userspace command history. Vendor BOE panel :366 signals unblank, Linux panel :442–450 has its own reset sequence. No demonstrated pressure transformation there.

FACT — ~/pen-test/results/2026-12-27_082511/summary.txt gives press 664 reports, 1..4093, median step 1249, hover 0/423 nonzero. events.txt and marks.jsonl separate samples and rounds.

GUESS — First sample host selector, both words, intermediates, override and output around the same IRQ repeatedly, including hover. Check for a second copy of the firmware or a different GP before assuming remote-only. A known-good compatible pen crossed with this tablet and this pen with a working receiver would isolate hardware without DMA.

# Cross-check after desktop.md and Neon

FACT — desktop.md “Fast pen lines have gaps” records BOE identification, the corrected scan, the failed pairing and firmware trials and the reversal of the first checksum diagnosis. Neither a Tianma swap nor a claim of clean low bits follows. scripts/pen-test/scan.py:7–9 includes 0x11fd3e/0x11fe3e as controls. A sweep of different windows on different frames cannot prove simultaneous state.

FACT — BOE 0x12bb6–bc8 calls assembly then decode with selector pointer 0x1143bd, structure 0x117b4c, third pointer 0x117b44 and signed signal argument. 0x135ea–ec clears the selector on a normal exit. Zero after IRQ does not mean no word was decoded.

FACT — 0x131a0–d4 has shifts 12,18,21, XOR operations, conditional XOR 7 and zero test. 0x134d2–ec passes selector==1 as the third argument. 0x13548–568 increments 0x1163ce on a zero check result OR r6==1. The other path resets it, stores pressure and calls 0x131d6. 0x13528–530 can force zero for signal <1000. 0x135d4–e0 can synthesize 1 at +0x9e and +0x5a.

GUESS — Neon's seven 3-bit XOR groups with inversion for selector 2 fit the code, but the partial decoder leaves compressed operations unresolved. Treat 0x1163ce as a consecutive rejection count, not a checksum oracle. Even perfect parity on one word is weak evidence (1/8 chance under uniform independent bits). A pair of slots need not be contemporaneous. Compare many selected words and both check outcomes across force and hover, without logging identifier payloads.

FACT — 0x2526–2540 derives role byte 0x114bb3 from 0x1fb12c. 0x222e–2234 returns role==1. 0x11ca–11e0 sends 0x100 bytes to the same numerical address on the peer, 0x11fe2c for role 1 and 0x11fd2c otherwise, using mode 2. At 0x19c70–c96 the producer copies 0x98 bytes of report from 0x117a20 to 0x11fd2c. 0x2c18–82 reads the mailbox, compares its first byte to the local tag and conditionally copies into 0x117a20 then clears 0x98 bytes. 0x2ff6–3028 also uses the upper part for role 1 history. Clearing the mailbox need not erase the retained report.

GUESS — This explains a live 0x117a32 beside a dead 0x117ba4 on the host. It is stronger evidence than the negative scan. I did not prove an exclusive role gate on every decoder call or rule out a hardware alias. A late read of the mailbox can miss the entire transfer. No checked mirror carries both assembled words.

# Cascade experiment

FACT — BOE 0x2474–247e saves mode r0, remote r1, local r2, count r3 and calls 0x2236 first. 0x2754–2770 reads a byte to stack+7, ORs 0x10 and writes it back. 0x27c0–d6 separately reads 0x1fb533 to stack+7 then tests bit 2. This supports mode 1 / A6 remote to local and mode 2 / 56 local to remote, with direct byte count (also 0x11de and 0x268c).

FACT — 0x2484–24ce programs three LE24 fields in interleaved order. 0x24d2–ea clears command, writes 03 to status/control, then issues A6 or 56. Neon omits 0x24ec–f4 reading and rewriting the command byte and 0x24f6–f8 writing 55 to 0x1fb20a. 0x2236–2282 also writes 55 there and conditionally rewrites command before waiting. 0x2504–251e loops on 56,53,A6,A3 and otherwise returns 1. No unique success code or transferred-byte verification there. 0x122a–1248 separately checks 0x1fc914.

FACT — Vendor nt36xxx.c:717–735 distinguishes AA idle reset and 69 bootloader reset. :1812–1821 uses idle reset before error clearing, history read and reload. Linux novatek-nvt-spi.c:53,526–557 uses 69, configures CRC banks, then 56 at 0x1fc925 for upload. That is a different command, register and reset state from the proposed read.

GUESS — History retention is plausible. Neither simultaneous halt, intact working RAM, continued cascade clocks, nor DMA ownership after AA is established. Live DMA competes with firmware even under a host SPI mutex. 0x11fd2c is occupied. No proven free scratch area. An inactive-looking zero window is insufficient. Reload is a plausible recovery, not proof of bounded side effects.

# Verdicts

GUESS A — Yes, 87%. Role-dependent outbound mailboxes, the receiver copy and the measured host mismatch favor second-chip production and no direct view via ordinary host reads. Physical inaccessibility by every route remains unproved.

GUESS B — No, 82%. Prefer a known-good pen cross-test if available. For controller diagnostics first expose the rejection count through the existing report for many frames. Full words are useful later if the rejection result is ambiguous. A single halted pair cannot separate a protocol mismatch from poor reception.

GUESS C — No, 96%. Do not write the proposed halt-and-DMA driver on this evidence. Reset semantics, scratch ownership and reliable completion remain open.

# Exact BOE sequence I would use

GUESS — Use the existing read helper under its normal serialization, no AA or DMA writes. On each selected IRQ keep the normal report, read 0x114bb3:1 once for role, 0x117a20:1 tag, 0x117a32:2 LE, 0x11fd2c:1 tag, 0x11fd3e:2 LE, 0x1143bd:1, 0x1163c2:4, 0x1163ce:2, 0x117ba4:4, 0x117bea:2, 0x11255b:1 and 0x11255d:3, then recheck tag and pressure. Split across IRQs if needed, keeping each comparison paired. Restore event page 0x125800. Do not save neighboring report bytes. Host zeros do not answer remote checksum validity.

FACT — od at BOE file 0x19dcc gives 02 00 00 2c (PC 0x19bcc, lhi r0,[r0+0x58]). Existing instruction 0x1354e is 3c 13 ff b7 (lhi.gp r1,[0x1163ce]). Linux :322,530–537 supplies expected CRCs. Python zlib.crc32 over ILM file [0x200,0x1d304) gives da788a9d versus header f2875e2b.

GUESS — For a later temporary diagnostic image, subject to validating the stock integrity calculation and normal loader first, substitute 3c 03 ff b7 (same GP load to r0) at 0x19dcc. First validate the path with a known constant or role byte. Read 0x117a32 directly before input filtering, suppress synthetic pen input, compare repeated ramps and resets. Separate run 02 00 00 4f selects +0x9e. Check downstream effects of changing pressure. This tests rejection or filtered output, not the full checksum. No modified image was made.

FACT — BOE running-firmware reference only, not an approved host sequence. After 0x2236 preflight, offsets relative to 0x1fc900 in order are 18=L0,1c=R0,20=N0,19=L1,1d=R1,21=N1,1a=L2,1e=R2,22=N2 (least significant byte first), 24=00,14=03,24=A6, read 24 and write back, 0x1fb20a=55, poll 24 as above. Remote windows R:N in hex are 120200:8, 1163c2:e, 117ba4:4, 117bea:2. No defensible L or post-AA sequence follows from the code.
