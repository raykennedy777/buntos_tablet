# Fingerprint reader of the TB375FC

State, limits and open problems: [`docs/issues/fingerprint.md`](../docs/issues/fingerprint.md).

```
login / lock screen ─ socket ─ fpd ─ fphal ─ stock Goodix HAL ─ gf_tee.ko, isee-ffa.ko ─ secure world ─ sensor
```

| Path | Content |
|---|---|
| `kernel/hw` | Live device tree overlay and the 3.0 V supply. Ours. |
| `kernel/ffa` | `arm_ffa` of Linux 7.2.12, built as modules |
| `kernel/isee` | TEE driver from [MT6895-isee](https://github.com/rubens-mt6895-mainline/MT6895-isee), with the port from [tb375fc-deepin25-port](https://github.com/Hewuliu/tb375fc-deepin25-port) |
| `kernel/gf` | Sensor driver from [Lenovo's kernel modules](https://github.com/lenovo-mt8792-devs/android_kernel_lenovo_mt8792-modules), without the display hooks |
| `user/fphal.c` | Runs the stock HAL; commands on stdin, events on stdout |
| `user/shim.c` | Gives the Android programs what Android would: properties, log, a silent binder |
| `user/gkhat.c` | Gets the token from the stock Gatekeeper that a new finger needs |
| [`keyring/`](keyring/README.md) | A finger at the login screen also opens the login keyring. Its own tests and installer; `install.sh` leaves it out |
| `host/fpd` | The service. Its head lists the requests and who can make them |
| `host/fppass.c`, `host/password.pam` | Checks a password: before a finger is added or removed, and for the panel of `sudo` |
| `host/account-hook` | `userdel` and `useradd` run it: the fingers of a deleted account go |
| `host/setup`, `host/teei` | Load the modules, fill the chroot, start the TEE daemon. After two failed boots, `setup` stops trying |
| `host/pam_tb375fc_fp.c`, `host/pam-lines` | A finger for `sudo`, `su` and polkit: the PAM module, and what puts its lines in the PAM files. `host/face.pam`: the same for a change to the face recognition. Installed by `install-approve.sh`, not by `install.sh`. Design: [fingerprint-first.md](../docs/research/fingerprint-first.md) |
| `host/greetd.pam` | One finger match on the login screen counts as one password |
| `runtime/make.sh` | Collects the stock files from slot A |

Load order: `ffa-core`, `ffa-module`, `tb375fc_fp_hw`, `isee-ffa`, `gf_tee`.

## Build and install

```bash
fingerprint/runtime/make.sh                # first time only
fingerprint/build.sh
python3 fingerprint/test-fpd.py            # the rules, with a simulated sensor (00:00:15)
fingerprint/test-host.sh                   # real password check and account hooks, in a container (docker, or scripts/throwaway.sh)
scripts/throwaway.sh "python3 fingerprint/test-approve.py"    # sudo, su and polkit, in a system that is gone after it (00:02:00)
sudo fingerprint/install.sh ~/buntos-build/teeiroot
```

`install.sh` and `runtime/make.sh` were rewritten after the first install. The output of
`make.sh` was compared with the working files; `install.sh` has not run in this form.

Restart the tablet, then `sudo tb375fc-fp enroll`. `tb375fc-fp` alone shows the
other commands. For the log of the HAL, set `FPD_DEBUG=1` in the service.

## Who can add a finger

A finger opens the login, so a new finger is as strong as a new password. The Settings program shows the
fingers, but it decides nothing: `fpd` runs as root and checks each request.

| Rule | How |
|---|---|
| A new check for each finger that is added or removed: the password, or an old finger in the Settings program | `fpd` starts `fppass` with the connection of the client. The answer is good for this one request on this one connection. There is no ticket that another program could use |
| The password stays out of the long-running service, logs and command lines | Only `fppass` reads it. It has no core file, locks its memory, and ends after the check |
| Another program gets no old finger | Only `/usr/bin/bunt-settings` may use an old finger here, and one touch is good for one request. All others need the password |
| A face is never enough, and the password check takes only the password | `password.pam` has only `pam_unix`. It does not include `common-auth`, where such a module can be |
| An administrator can do it for others, with their own password | The caller must be in the group `sudo`, and the target an account for people (1000 to 59999). Both are checked again after the password |
| `sudo` without a terminal: the desktop takes the password | Only `/usr/bin/bunt-shell` of the person at the screen, only for the prompt that is open (`answer N`). An open field allows nothing. The limit of wrong passwords counts |
| The login screen cannot add a finger | Its account `_greetd` can only ask for a scan |
| Wrong passwords have a limit | 5, then a pause of 1 minute that doubles up to 1 hour. One check at a time for each caller. It counts when the client leaves early, and it stays after a restart |
| A full disk or a power cut gives no free try | A password counts as wrong from the question until it was right. Each scan starts with a write. If a count cannot be written, `fpd` checks no password and starts no scan, and a scan that is on ends with the same answer for each finger. Each file is complete on the disk before the answer goes out |
| Only the user on the screen gets the sensor | `fpd` asks `systemd-logind` who that is, for a scan, a new finger and the keyring link. A program that goes on after a logout, or an SSH session, gets `busy` |
| Nobody finishes the work of another person | An enrolment ends when the sheet closes, the system sleeps, or a lock or login screen asks for a scan. A finger that arrives late belongs to nobody, and the sensor forgets it |
| A deleted account leaves nothing | Name and number must both fit. The hooks also mark the name, so a new account with the same name and number gets no finger, also when an enrolment is on. `uninstall` takes the fingers from all accounts. The sealed keyring password goes too |

Limits that stay:

- If the disk gets full between the start of a scan and the touch, and the service then restarts, that one wrong finger is forgotten.
  The next scan needs a write first.
- A program of the user can show a false password window, or read the password while the user types it in the
  same session. `sudo` has the same limit.
- `root` can do everything.
- `usermod -l` (new name) or `-u` (new number) deletes the fingers of that account: `fpd` cannot tell it from a new one.

## Whose finger is it

With several users, the login screen sends `identify`, and `fpd` answers with the user of the finger. The lock
screen sends `verify`: there only the fingers of the user of the session count.

- **Strange fingers:** each one was a guess for all users, so it counts for all of them. After 5, a user has a
  pause of 1 minute that doubles up to 1 hour. An own match ends only the own pause, so nobody can use their own
  finger to guess the finger of somebody else without a limit. The pause ends by itself, so nobody can block the others
  for ever. The counts stay after a restart.
- **Five wrong fingers at the lock screen** still block that user until a correct password, also here.
- **The finger of a user with a pause, a block, or a locked or expired account** gives the same answer as a strange finger.
- **The first login** of a new account needs the password: it makes the login keyring.
- **The keyring** opens with the touch only for the user that the login screen shows, or, if that user did not enable
  it, for the first user who did. One scan carries the number of one KeyMint operation, and the operation belongs to
  one sealed password. The others get their session, and the keyring asks for its password.
- **A match is good for 10 seconds, one login, and not after a sleep.** One that comes after the sleep signal does not count. The sensor is in the power button, so one touch
  can be a match and also start a sleep.
- **An open session:** the login screen starts a new session, as it does after a password.
