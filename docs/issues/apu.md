# AI processor (APU)

State on 2026-12-26: **the restart test is built and not run.** The study with the parts and the order of work is in `docs/research/mt6897-apu.md`.

| Step | State |
|---|---|
| 1. Restart in the stock way | Module `apu/warm/apuwarm.c` builds for kernel 21. Not loaded yet |
| 2. Questions to the firmware (version, units, memory) | In the same module (`handshake=1`). Not run yet |
| 3 to 7. IOMMU, driver, `/dev/apusys`, chroot, models, sleep | Not started |

## Test of the restart

1. Build: `apu/build.sh`. It needs no root and loads nothing.
2. Ask the user. A fault of the APU can reset the tablet, and open apps close.
3. As `ray`: `scripts/tablet-lock.sh take apu 10`.
4. As root: `apu/test-warm.sh starts`, then `apu/test-warm.sh handshake`. Good is: result 0 and 20 good starts.
5. As `ray`: `scripts/tablet-lock.sh free apu`.

The log is `/var/lib/apu-test/last.log`. It goes to the disk line by line, so it survives a reset.

## Traps

- **Never repeat the cold start.** The firmware calls 7, 30, 9, 10 and 11 of `apuboot` reset the tablet the second time.
- **Never write to the power controller at `0x190f0000`** from Linux, and read IOMMU registers only while the APU has power.
- **`apuboot` stays loaded.** The firmware knows its buffers until the tablet restarts, and the sleep needs its result.
- **After a failed test the tablet stays awake** (wakeup source `apuwarm`). Restart it before a sleep.
