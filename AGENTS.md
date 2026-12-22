# buntos_tablet

Read `docs/issues.md` before you work on a fix. Read `docs/tablet-state.md`
before you change the tablet, and add each change that you make to it.

## Guardrails

- Write only to slot B. Slot A (Android) and the calibration partitions are the
  way back.
- `preloader_a` and `preloader_b` stay as they are: a bad write there can make
  the tablet impossible to start.
- The bootloader stays unlocked. Do not use `Format All`, `Firmware Upgrade` or
  `efuse` in SP Flash Tool.
- Ask the user before a restart of the tablet or its desktop: open apps close.
- Serial numbers, calibration data, keys and the partition backup stay out of
  git, chat and outside services.
- Do not push or open an issue upstream unless the user asks.

## Machines

| Machine | Job | Access |
|---|---|---|
| Mac | Builds, in the Lima VM `buntos-dev` | `limactl shell --workdir /home/raykennedy.guest buntos-dev bash -lc '…'` |
| Tablet | Tests on real hardware | `ssh ray@192.168.31.202` |
| Legion | Root access and USB flash | `ssh ray@192.168.31.59`, folder `~/tb375fc` |

- Root on the tablet: `scripts/tablet-root.sh <<'E' … E`. It goes through the
  Legion, which holds the temporary install key.
- Put several checks in one SSH login. A login makes and removes cgroups, which
  can trigger the scheduler crash until the kernel fix is installed.
- `scripts/legion/` is a copy. The scripts run from `~/tb375fc` on the Legion.

## Build

The VM mounts this repo at the same path as on the Mac. It builds from its own
clone, `~/compsrc`, because `source/` is on a slower shared mount.

- Compositor: in `~/compsrc`,
  `CARGO_TARGET_DIR=~/buntos-build/cargo-target cargo build --release -p bunt-comp`.
  About 00:00:21 when the cache is warm.
- Kernel source as built: `~/buntos-build/tb375fc/linux-7.2.12-tb375fc/`.
- Start-up images: `source/kernel/tb375fc/test-kernel`.
- After a commit on `source` branch `tablet`, export it:
  `git -C source format-patch origin/main -o ../patches`.
- Commits in `source/` need `git commit -s` and the header rules in
  `source/CONTRIBUTING.md`.

## Traps

- **apt:** the tablet's `forky` source is newer than the BuntOS base, so a plain
  `apt install` can upgrade systemd and Mesa. Use the snapshot
  `http://snapshot.debian.org/archive/debian/20261027T083111Z`, simulate first,
  and require "0 upgraded".
- **SSH ports:** 22 is normal SSH. The USB-only server is on
  `172.16.42.1:2222`.
- **`sshd -T` reads stdin** and swallows the rest of a piped script. Add
  `</dev/null`.
- **Ardia has no touchscreen input on Linux.** Use a mouse.
