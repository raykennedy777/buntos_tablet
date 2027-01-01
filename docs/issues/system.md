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

## An upstream release will replace our desktop and kernel

- **State:** fixed on 2026-12-25 16:38, the pin file is installed. No harm was done: upstream publishes `r851`, the tablet has `r1100`.
- **Cause, desktop:** the version holds the number of commits (`0.1.0+r1030.g…`), and the apt source of upstream has priority 500.
  Upstream `v1.0.5` is at 1004 commits. The first release with more commits than ours counts as newer, so `apt upgrade`, or the button
  on the Software Update page of 1.0.5, puts it over ours, without our patches.
- **Cause, kernel:** upstream numbers its kernel packages near 395, ours are at 15. The page of 1.0.5 can offer theirs as an update.
  Deep sleep and the video decoder would then be gone.
- **Fix:** `sudo cp scripts/apt/20-buntos-own-builds.pref /etc/apt/preferences.d/`. It gives `buntos-*` from upstream priority -1. Our own
  `.deb` files still install. Checked with a temporary apt setting: the priority of `r851` goes from 500 to -1. Undo: delete the file.
- **Cost:** new upstream versions come only through a rebase of `source/` (branch `up105` is the example).

## Start and login take long

Measured on 2026-12-25, kernel `-14`. Times from the log are the same in 38 starts to about ±0.1 s.

- **State:** 5 parts of `speed/start/install.sh` and kernel `-17` run since 2026-12-25 16:40. **The login screen is ready 4.98 s after the start of Linux,
  before 7.34 s** (one start). Part `manager` is on since 2026-12-25 17:53. Part `display` ran in one start and brought
  nothing (login screen ready at 5.08 s, four starts without it: 4.98 to 5.13 s), so it is off again. **Login with `manager` (18:19, password, monitor
  connected): 0.56 s from the accepted password to the start of the desktop's compositor, 1.3 s to the first picture on both screens.** The login before it, with a finger and
  without a prepared session: 1.35 s to the compositor. The keyring opened without a question, no failed unit. Trap: an SSH login as the user before the login at the
  screen ends the prepared session at its logout. Use root for checks then. Sources: `source/` branch
  `job/system-speed` (login screen, shell, start-up image, [kernel](kernel.md#the-kernel-start-has-06-s-of-tests)).
- **Before Linux: 13.1 s.** That is the bootloader (processor counter against the clock of Linux). It holds the text of a 5 s
  warning for an unlocked tablet, so about 5 s are probably that. It is signed vendor code: it stays as it is.
- **Linux until the login screen: 7.3 s.** Where the time goes:

  | Time | Cause | Prepared | Expected gain |
  |---|---|---|---|
  | 0.42–1.03 s | The kernel tests RAID6 routines for btrfs, which has no RAID here | kernel option | 0.55 s |
  | 1.08–1.42 s | One `grep` for each of 90 partitions; each input device that is closed costs 10–43 ms | `initramfs/init`, `recovery` | about 0.25 s |
  | 3.4–4.65 s | All services wait for the sensor hub driver | part `sensors` | about 1.25 s |
  | 4.7–5.2 s | Display and GPU driver load one after the other | part `display` | 0.2–0.3 s |
  | 5.6–7.3 s | Login screen: 1.77 s after a restart, 1.24 s when its files are in memory (2 cases). 0.72 s is its user manager | parts `readahead`, `manager` | 0.5–0.9 s |

  The gains are estimates from the log. They overlap, and only a restart can prove them.
- **"Startup finished in 1 min 20 s" is harmless:** only the Wi-Fi watch and the boot check still wait then.
- **Login: 1.3 to 2.3 s** from the accepted finger or password to the first line of the shell:
  - **450 ms were a fixed wait** for the loading bar. Now 100 ms, or 300 ms with the on-screen keyboard open.
    That had a side effect: the field changed to the bar with a fade of 150 ms, so the last picture had both over each other. The change is now
    at once (installed 18:22, the user says that it is clean).
  - **The user manager takes 0.55–0.7 s** before the desktop may start. Two logins came within 10 s of a logout, while it still ran:
    0.67 and 0.73 s in all. Opening a session of the login screen's user (median of 5, normal clocks): 926 ms, and 254 ms with its manager
    running.
  - **Part `manager`** starts it 10 s after the kernel, without the services of a session. The login starts the rest. Without a session the
    manager stays (25 s seen), and after a logout it ends as before. The loading of Files waits for the login. All this was tested in the VM
    with a test user (systemd 257). Not tested: a real login with it, and the keyring.
  - **It reads 80 Android partitions with all their names,** 173,000 system calls. Part `partitions` takes a tag from them: 621 ms in place
    of 721 ms (median of 5). The main service manager (PID 1) still reads them.
  - **The shell waits for the desktop portal,** which starts at the same moment. New session bus, first picture, median of 4: 434 ms, without
    the portal 290 ms, with the new build of the shell 297 and 275 ms. The lock screen already avoided the portal.
- **Read-ahead:** the 178 MB that the login screen and the desktop need take 0.11 s with 6 readers at a time (0.28 s with one).
- **`rcu_expedited`** (part `rcu`, only during the first 40 s): user manager 776 → 713 ms, a service with a sandbox 92 → 57 ms (median of 5; the
  single values overlap). The effect on a real start is not known.
- **After a wake-up** Wi-Fi is back after 5.8–6.9 s (4 wake-ups): 3.3 s driver and firmware, 1.6 s search, the rest login and address.
  `wifi.scan-rand-mac-address=no` could save about 0.7 s of the search, at a cost in privacy. Not tested.
- **Memory and background services: nothing to gain now.** 4.2 GB are free with two browsers open, no swap is used, and no large service runs
  without need.
- **To check after the next restart:** `journalctl -b -o short-monotonic | grep -E "bunt-greeter: ready|sysinit.target"`. Before: 7.34 s and 4.7 s.
- **Order:** first `install`, then `install readahead rcu`, with the new kernel. `install manager`, `install display` and the new login screen
  only when the user is there to log in, once with the password and once with a finger. Watch for a question of the keyring.
- **With a monitor connected, the tablet screen kept the loading bar for 5 s after each login** (exact in the log: 50.68 to 55.69 s; the monitor had the desktop
  after about 1 s). Cause: the compositor holds the first picture of each screen until the shell shows a wallpaper there, for 5 s at most, and the shell
  has only one wallpaper window, on the main screen. **Fix installed on 2026-12-25 17:59** (`source/` commit "draw every screen once
  the shell shows its wallpaper", 400 tests pass). Result (18:19): 0.40 s in place of 5.02 s, and the user saw nothing odd.
- **Take it back:** `sudo speed/start/install.sh undo [part]`, then a restart. In the recovery menu, an older snapshot does the same.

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

## The finger is gone from `sudo` or `su` after an upgrade

- **Cause:** an upgrade of `sudo`, `util-linux` or `polkitd` can bring a new `/etc/pam.d` file. `apt` asks; the changed file is the one to keep.
- **Check:** `grep -c tb375fc_fp /etc/pam.d/{sudo,sudo-i,su,su-l,polkit-1}` says 2 for each.
- **Fix:** `sudo /usr/local/libexec/tb375fc-fp/pam-lines add /etc/pam.d/{sudo,sudo-i,su,su-l,polkit-1}`. Without the lines, the password works as before.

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
