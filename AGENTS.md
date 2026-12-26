# buntos_tablet

Start with `docs/status.md`: what works, what is off, what is open. Read the matching file in `docs/issues/` before you work on a fix, and update its
state after. Read `docs/tablet-state.md` before you change the tablet, and add
each change that you make to it.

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
| Tablet | Tests on real hardware | `ssh ray@xiaoxin-pad` (Tailscale) or `ssh ray@192.168.31.202` |
| Legion | Root access and USB flash | `ssh ray@192.168.31.59`, folder `~/tb375fc` |

- Root on the tablet: `scripts/tablet-root.sh <<'E' … E`. It goes through the
  Legion, which holds the temporary install key. **Legion off:** ask the user for the `sudo` password with `request_secret` (`delivery: file`), copy the script to the
  tablet as `ray`, and run `sudo -S -p '' bash <file>` there with the password file as stdin.
- This repo is `raykennedy777/buntos_tablet` on GitHub (private), with a copy on
  the Mac in `~/projects` and on the tablet in `~/Projects`. Pull before you
  start, and push after each commit.
- On the tablet there is no `source/`, no build VM and no key for the Legion.
  `scripts/build-chroot.sh` builds there, in `~/buntos-build` (`docs/build.md`,
  section 8). Rust builds and tests there only through `scripts/cargo-gentle.sh`: `cargo` itself makes the desktop stutter. Root is `sudo` with the password of `ray`.
- `scripts/legion/` is a copy. The scripts run from `~/tb375fc` on the Legion.

## Build

Read `docs/build.md` before you build, install or test a kernel, an image or the
compositor.

- After a commit on `source` branch `tablet`, delete `patches/*.patch` and export
  again: `git -C source format-patch $(git -C source merge-base aa0831c tablet)..tablet -o ../patches`. Put the same commit on `up105b` (the installed desktop), then make
  `source-backup/` again (its README has the command): `source/` is never pushed.
- Commits in `source/` need `git commit -s` and the header rules in
  `source/CONTRIBUTING.md`.

- Commits made on the tablet go to `patches/to-apply/`. On the Mac, apply them to
  branch `tablet` with `git am`, export, and delete them there.

## Threads

Fingerprint, power and speed each have a thread. They share one tablet.

- Work in your own worktree. After each commit, rebase on `origin/main` and push
  to `main`.
- Ask the user before you load a driver, test sleep, or replace the compositor,
  the login screen or a boot service.
- Before you measure, check with `uptime` and `ps` that no other thread builds or
  measures.
- `scripts/tablet-lock.sh take <name> <minutes>` before you load, measure, install on
  or restart the tablet, `free <name>` after. It runs on the Mac.

## Traps

- **Never commit from `/var/lib/tb375fc-fp`, `~/buntos-build/android` or
  `~/buntos-build/teeiroot`:** they hold vendor files, sensor calibration and
  fingerprint templates.
- **apt:** the tablet follows Debian `forky`, which changes daily. Simulate each
  install with `apt-get -s install` first. If it wants to upgrade system parts,
  ask the user.
- **After an upgrade by the user,** follow `docs/issues/system.md` before a
  restart.
- **Test of a sleep:** only on battery. Never start a video decoder while the built-in screen is off, and never turn the service `tb375fc-deep-sleep` off for a test:
  without it the deepest part resets the tablet (`docs/issues/power.md`).
- **`bunt-comp --version` starts the compositor.** Do not call it.
- **SSH as `ray` before the user has logged in** ends the prepared session. Use root.
- **SSH ports:** 22 is normal SSH. The USB-only server is on
  `172.16.42.1:2222`.
- **`sshd -T` reads stdin** and swallows the rest of a piped script. Add
  `</dev/null`.
- **Start T3 Code over SSH** with the command in `docs/issues/apps.md`. Links from
  the Mac fail while the app is closed.
