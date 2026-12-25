# buntos_tablet

BuntOS on a Lenovo Xiaoxin Pad Pro 12.7 (TB375FC): fixes, scripts and notes.

| Path | Content |
|---|---|
| `source/` | Clone of [buntos-TB375FC](https://github.com/blackmallangcow/buntos-TB375FC), branch `tablet`. A separate git repository, not tracked here. |
| `patches/` | The commits of branch `tablet`, exported. This is the copy that this repo keeps. `to-apply/` holds commits made on the tablet that branch `tablet` does not have yet; the folder is gone while there are none. `rejected/` holds tried ideas that did not help. |
| `fingerprint/` | Fingerprint reader: kernel modules, Android runtime, service, install script. |
| `sleep/` | Recorder for sleep power, and the module that reads the power controller. |
| `speed/` | CPU clock boost, and the scripts that measure how fast apps open. |
| `spotlight/` | Fuzzel keyboard launcher for `⌘+Space` (follows Light/Dark theme), leaving the Dock button on the touch drawer. |
| `compositor-guard/` | One-time check after a compositor change: puts the stock file back if the new one does not stay up. |
| `scripts/` | Root access to the tablet, start-up image flash, resize test. |
| `docs/status.md` | **Start here:** what works, what is ready but off, what is open, what we learned. |
| `source-backup/` | All branches of `source/` in one file, because that repository is never pushed. |
| `docs/tablet-state.md` | Each change made to the tablet, and how to undo it. |
| `docs/build.md` | Build, install and test, from nothing or after a change. |
| `docs/research/` | Long analyses that an issue refers to. |
| `docs/issues/` | Problems by category, with cause and state. |
| `docs/remote-jobs.md` | Self-contained optimization and driver jobs that can be implemented in the cloud without tablet access. |
| `docs/tablet-jobs.md` | Hardware tests, builds, and verifications to run when back with the tablet. |
