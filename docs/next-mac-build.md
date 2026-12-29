# Left after kernel -22

The work on the Mac is done (2026-12-29): kernel `-22`, desktop packages r1149 and `buntos-mesa` 26.3.0~rc3-2 are built and installed, all 45 waiting patches and the revert of the AV1 software way are on both branches of `source/`, and
`patches/` (0101 to 0146) and `source-backup/` are new. Delete this file when the four checks on the tablet are done.

1. **One normal night on `-22`,** on battery, with `gps/gauge-log.py`. The first deep sleep is good ([power.md](issues/power.md)).
2. **Firefox outdoors** gets a position through the location question ([gps.md](issues/gps.md)).
3. **Pen:** a test without the fallback in `local-overrides.quirks`, then remove it ([desktop.md](issues/desktop.md#fast-pen-lines-have-gaps)).
4. **A long sleep after NPU use,** skipped by the user for now. It needs the normal night of step 1 for comparison, and `mtk_apu.ko` built again for `-22` ([npu.md](issues/npu.md)).
