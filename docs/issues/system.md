# System issues

## Upgrades replace parts that BuntOS was built with

- **State:** works; check after each large upgrade.
- **Seen:** `apt upgrade` on 2026-12-22 replaced 342 packages, with systemd and
  the Debian Mesa libraries. The tablet started normally.
- **Protection:** BuntOS holds its own kernel, Mesa and firmware packages, and
  makes a btrfs snapshot before an install. No new snapshot was made for that
  upgrade, because one from 4 minutes earlier existed.
- **Check before a restart:** `/usr/libexec/buntos/apt-guard check`. For more
  certainty, apply the same upgrade to a copy of `final.raw` in the VM and start
  it.
- **Go back:** `apt-guard list`, then `apt-guard rollback <snapshot>`. `/home` is
  not part of the snapshot.

## Tailscale cannot set its firewall rules

- **State:** solved on 2026-12-23 with kernel `-5`: `NetfilterMode` is on, no warning, `xt_connmark` is loaded, and a
  machine in the tailnet answers. Also good after the restart at 21:53. Open: `ssh` to the tablet over Tailscale.
- **Seen:** `router config failed ... unknown option "--nfmask"`. The tablet was
  not reachable over Tailscale after a restart.
- **Cause:** the kernel has no `CONFIG_NETFILTER_XT_CONNMARK`.
- **Workaround, also necessary with kernel `-2`:** `tailscale set --netfilter-mode=off`. The tablet then cannot be
  an exit node or subnet router.
- **Fix:** `patches/0010` adds that option. After a start with that kernel:
  `sudo tailscale set --netfilter-mode=on`, then check `tailscale status` for a warning.

## `sudo` hangs after its command has ended

- **Seen:** one time, 2026-12-24 at 07:28, with kernel `-7`. `sudo true` accepted the password and `true` ended (`<defunct>`), but `sudo` waited in
  `ppoll` for 4 minutes. The next `sudo` worked.
- **Probable cause, not proven:** `sudo` missed the signal of the ended child. The face module (`pam_buntos_face.so`) starts four threads inside
  `sudo`, and a plain `sudo` has none.
- **Way out:** end the process from another `sudo`. If it comes back, take the face line out of `/etc/pam.d/sudo` (ask the user).

## `sudo` says "no new privileges" after an update of T3 Code

- **Seen:** 2026-12-24 at 08:03, in all commands of an agent. T3 Code updated itself and started again. The new app has the flag `NoNewPrivs`, and each
  command inherits it. A restart from inside T3 Code (08:05) keeps the flag.
- **Check:** `grep NoNewPrivs /proc/self/status` shows 1.
- **Way out:** quit T3 Code fully (`pgrep -x t3code` shows nothing), then start it from the dock. The desktop itself does not have the flag. Checked on 2026-12-24: `sudo` works again.
