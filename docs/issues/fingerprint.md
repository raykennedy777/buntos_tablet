# Fingerprint reader

The sensor is a Goodix GF3956 in the power button. The code is in
[`fingerprint/`](../../fingerprint/README.md).

## The reader has no Linux driver

- **State:** installed on 2026-12-22. Enrol, match, login and lock-screen
  unlock work with a real finger.
- **Cause:** the sensor hangs on SPI1, and only the secure world (Microtrust ISEE
  5.1.0) can read it. Images and templates never reach Linux.
- **Fix:** five kernel modules, the stock Android programs in a chroot, and a
  service (`tb375fc-fp`) that the login and lock screens ask for a scan.
- **Proof:** enrol took 20 touches; the first match took 70 ms (score 73). After a
  restart, the login screen accepted the finger 4 seconds after the service
  started. The service rules pass 62 checks with a simulated sensor.
- **Lock screen:** the owner unlocked it with a finger on 2026-12-23.
  Both `tb375fc-fp` and `bunt-lock` logged the match at 06:07:38.
- **After a sleep:** a finger unlocked the screen 1 s after a sleep of 30 minutes, on
  2026-12-23 at 06:53:22.
- **Not tested on the tablet:** more than one finger, and more than one user.
- **Stops the sleep five times:** see [power.md](power.md#the-first-five-attempts-to-sleep-fail).
- **After 5 rejected scans** only the password works, until a correct password.

## No way to add a finger without a command line

- **State:** solved, installed on 2026-12-25 19:54, hand test with the real reader good at 20:30: a wrong password is refused, a new own finger opens the lock screen, a second
  user with an own finger, their first login by password, and after it each finger opens the desktop of its user. In the session of the second user, the finger of
  the first one is refused. In `source` on `tablet` and `up105b`. It is part of the installed desktop packages.
- **Wish of the user:** fingers in the first setup, for a new user, and for any user at any time, always optional. And the login
  screen logs in the user whose finger is on the reader.
- **Settings › Users & Groups:** a group "Fingerprint" for the own account (list, add, name, remove, and the switch for the
  keyring), the button "Fingerprints…" for each other user (only for an administrator), and "Add User".
- **First setup and new user:** a card at the first login, like the face card, with "Set Up Later". After "Add User" the same step
  comes at once, for the administrator. *Why not a step in the login screen:* the setup ends with the automatic login, so
  the card is the next thing that the user sees. In the session, the caller is the new account and proves its own password.
  The login screen has no such proof: it would need a request that lets `_greetd` add a finger to an existing account, and
  that request would open each account.
- **Rules of the service and the attacks behind them:** [`fingerprint/README.md`](../../fingerprint/README.md), "Who can add a
  finger" and "Whose finger is it".
- **Several users and one touch:** the login works for each user. The keyring opens only for the shown user, or for the first
  one who turned the link on: a scan carries the number of one KeyMint operation. The others type the keyring password.
- **A new finger for any user turns off the keyring link of all users:** the secure world has one key for all fingers.
  Settings says so, and the switch turns it on again (password and two touches).
- **"Add User" gives a standard account no device groups** (`video`, `render`, `input`). With `input`, a program that goes on
  after a logout could read the next password. `systemd-logind` opens the screen and the camera for the user at the tablet.
  *Cost:* a standard account has no power menu by the long press of the power button.
- **Without the reader or its service** nothing of this shows.
- **Review:** an independent one found 1 high, 4 medium and 5 low points. A second one checked the fixes and found 3 medium and 3 low
  ones: a full disk gave one free guess after each start, the keyring switch took the reader from the background, the undo of the
  installation could give an old finger to a new account, and smaller ones. All are fixed, with tests.
- **Left:** the card of the first login with the real reader.

## A finger first, the password as the fallback

- **State (2027-01-01 11:50):** installed and running since the login at 11:35. Works with the real reader: `sudo` in a terminal (11:47:04), `sudo` of an agent without a
  terminal through the panel (11:48:02), a polkit window (`pkexec`, 11:48:08), the login. A plain touch does not count as a press of the power button. The password works in
  `sudo`, `sudo -i`, `su` and `su -l`.
- **Wish of the user:** a person types the password to set up the first finger, and after that only as the fallback.
- **Design, list of all prompts, choices of the user, limits:** [research](../research/fingerprint-first.md).
- **Code:** `fpd` ("approve"), `pam_tb375fc_fp.so`, `fpkeyd`; the desktop part is `patches/to-apply/0008` to `0011`.
- **Install and undo:** first the desktop, `fingerprint/install-desktop.sh apply <folder>`, then a new login. Then `fingerprint/install-approve.sh apply`, test, `keep`;
  `undo`. Without `keep` the PAM files go back after 15 minutes and at each start.
- **Keyring of a new account:** the first login needs the password ("first" in `fpd`), and that login makes the keyring and opens it. A later login with a finger
  opens it if the link is on. Proof: `keyring/test_pam.py` with the real PAM modules and the real `gnome-keyring-daemon`. To check on the tablet with a new account.
- **Tests:** `test-fpd.py`, `test-host.sh`, `test-approve.py` and `test-install.sh` in `scripts/throwaway.sh`; `keyring/README.md`.
- **First review:** 2 high, 5 medium and some low points. All of them were tricks to get a touch or a finger for something that the person did not see:
  a hidden program that pretends to be the desktop, a late match, a press of the power button, a count of wrong fingers that a program could clear, and a
  first finger after each login. They are fixed with tests, or written down as a limit.
- **Second review:** no way in without the finger or the password. 2 medium points (the check of dark screens did not work on this tablet; a program of a
  user who logged out held up the next user) and 3 low ones. All are fixed, with tests.
- **Hardware test passed (2027-01-01 10:57, [`window.py`](../../fingerprint/keyring/README.md#one-touch-for-each-keyring), three touches):** the sensor tells the right ID
  without a touch, and one touch opens two keys with a window of 10 s in 0.1 s. No touch, a false token and an old touch open nothing. Not used yet: the use for
  the keyring of each user is a decision of the user.
- **Panel, "Use Password…":** works without a terminal (11:53:21, the log says "password for", not "match for").
- **Keyring link:** it was off since 08:36:14, because a finger was added with the old service. The owner switched it on in Settings at 11:50:40 (password, two touches).
- **First login of a new account (2027-01-01, test account made in Settings, approved with a finger):** login with the password 12:22:30, which made and opened the
  keyring; a finger set up 12:23:07 without the password again; login with that finger 12:23:20, keyring open. `userdel -r` took the finger and the sealed password away.
- **The link of the other user** went to "log in with the password once" with that new finger, and the password login at 12:24:27 sealed it again.
- **Wrong finger in the panel:** refused 12:28:21, the panel stayed open, a stored finger opened it 12:28:23. **Lock screen:** works (12:21:57).
- **Not a fault:** "couldn't initialize slot with master password" from `gnome-keyring-daemon` at a login a few seconds after a logout. The daemon of the
  login before still runs. A private daemon gives the same line with the right password and "ok", and "denied" with a wrong one.
- **The login screen shows another user (installed 2027-01-01 12:52, shows from the next logout):** the number of a scan is for the shown user. If that user has no link, it is for the first user
  who has one. If the finger belongs to another user with a link, `fpd` now answers "again USER" and lets nobody in. The login screen selects that user and says
  "Touch again to log in." The next touch logs in and opens the keyring. Without a link, or if the keyring service fails, one touch logs in as before.
  One long touch is not enough ([`hold.py`](../../fingerprint/keyring/README.md#a-finger-that-stays)). A key with a window of 10 s is weaker and is not used.
- **The login screen starts with the user who logged in last** (same build): the name is in `/var/lib/greetd/.local/state/bunt-greeter/last-user`. Before, it always started with the first account.
- **Install and undo of both:** `fingerprint/install-login.sh apply ~/buntos-build/fpfirst/ready-login`, `undo`. Source: `patches/to-apply/0012`. An old `fpd` with the new login screen, and the reverse,
  work as before. Tests: part `identify_keyring` of `test-fpd.py`, `SeveralUsers` of `test_keyring.py`, and the real `bunt-greeter` with a pretended reader and greetd, 30 of 30.
- **Left, by hand, when a second person has turned on "Open saved passwords at login":** one touch with the name of the other person on the screen, "Touch again to log in.", the second touch,
  and no keyring window after it, for both. The user wants to do this with the other person, without a test account.
- **Left, by hand:** a new finger in Settings with an old one as the proof; the next login of the owner with a finger (the keyring must open).
- **Test with a person:** ask for it after the login, and after `keep`. An answer can come later than the 15 minutes of the undo timer, and then the finger is gone.

## Five rejected scans at the login screen

- **Seen on 2026-12-23:** `tb375fc-fp` recorded five non-matches between
  05:58:49 and 05:58:54. The last two were 263 ms apart. That is a count
  of scan results. The log cannot tell how many times the finger touched
  the button or why the scans failed.
- **Confirmed:** the fifth rejection disabled fingerprint login as designed.
  The password login at 05:59 opened the session. A subsequent `verify`
  returned `scan`, confirming the block had cleared. Both services had
  stayed up since boot. No reader errors appeared in that interval.
- **Retest:** the normal service matched the enrolled finger at 06:04:12.
  In the separate KeyMint test, each of the two successful matches was
  preceded by a non-match. The owner lifted and tried again for the last
  prompt. A single touch counting twice is unproven. The cause of the
  missed matches remains open. No changes to the five-failure limit.

## The keyring asks for the password after a fingerprint login

- **State:** solved on 2026-12-23 with option 1, installed and tested on the tablet.
- **Seen:** `gkr-pam: couldn't unlock the login keyring`, then a password window
  when T3 Code opened the keyring.
- **Cause:** GNOME Keyring encrypts its file with the login password. A finger
  match gives a yes or no, not a password. The lock screen does not have this
  problem, because the keyring stays open while the screen is locked.
- **Matters:** `/home` is not encrypted, and the bootloader is unlocked. The
  keyring password is the only protection of the saved secrets if somebody takes
  the tablet.
- **Options:**
  1. *Sealed by the secure world.* Encrypt the keyring password with a Keymaster
     key whose private operation requires a fresh finger match. The stock
     KeyMint service accepted a real Goodix match. Protection after a
     change of enrolled fingers is still unconfirmed.
  2. *Password in a root-only file.* Simple. Anybody who can read the disk can
     open the keyring.
  3. *Keyring with an empty password.* Simplest. Same weakness, and each program
     of the user can read the file.
- **Evidence on 2026-12-23:** the earlier hardware trial reported successful
  decryption with a Gatekeeper token and error `-26` for invalid tokens.
  It observed no RPMB counter increase for KeyMint and four writes per
  Gatekeeper token. This observation is specific to that run. The owner
  approved the KeyMint trial. A password-type token cannot demonstrate a
  fingerprint match.
- **Goodix trial at 06:06:** the owner approved the
  [isolated probe](../../fingerprint/keyring/README.md). The wrapper removes
  the group ID, moving the token from byte 16 to byte 12. The first build
  read four bytes too late. After correction, Goodix returned the requested
  challenge, a user ID and a distinct authenticator ID. A fresh match
  authorised decryption of 32 random bytes using a TEE fingerprint-only key.
  KeyMint rejected the same token on a new challenge with `-26`. No login
  password was involved. RPMB writes were not measured in this trial.
- **Written on 2026-12-23:** the service `fpkeyd`, a PAM module and
  `tb375fc-fp keyring enable|disable|status`. The one touch that logs in also
  opens the keyring. The login screen does not change. Design, threat model and
  exact commands: [`fingerprint/keyring/README.md`](../../fingerprint/keyring/README.md).
- **Checked without the tablet:** every tested failure ends with the login of today.
  With the PAM file and each module missing in turn, a wrong password never got in
  without a finger match. A real `gnome-keyring-daemon` opened with a simulated finger.
- **On the tablet (2026-12-23):** the build and its 29 tests pass, and both checks with
  disposable data passed:
  1. The key still opened the test value after a restart (19:37).
  2. After a new finger was added, the old key refused the new and the old finger with
     `-26`, and the authenticator ID had changed (19:38). So a thief who adds a finger
     cannot open a password that was sealed before.
- **Installed (2026-12-23 19:39),** with the owner's yes. All three services run, and the new `/etc/pam.d/greetd`
  still refuses a wrong password.
- **Enabled (19:42) and one finger login (19:43):** the log says `match for ray`, then `gkr-pam: unlocked login
  keyring`. The keyring is open, and the user saw no password window.
- **Login with the password (19:47),** after a restart with `tb375fc-fp` disabled: it works, and it opens the
  keyring of a new daemon. So the login does not depend on the fingerprint services.
- **Finger login after a restart (19:52), the full test:** `match for ray` at 19:52:20, then `gkr-pam: unlocked login
  keyring` at 19:52:22, with a new keyring daemon. No password window came. **Works.**
- **After a new finger or a new kernel:** see "Install" in the README. Not tested yet: a changed login password.
- **PAM files on the tablet** (read on 2026-12-23, `libpam-gnome-keyring` 51.1-3): `pam_gnome_keyring.so` is in
  `common-auth` (optional, last line), `common-password`, and `common-session` (`auto_start`). `greetd` includes
  `common-auth` and `common-session`, and `bunt-lock` includes `common-auth`. So a typed password opens the
  keyring at the login screen and at the lock screen, and `host/greetd.pam` needs no extra line. A later package
  can add itself only to `common-password`: run `grep gnome_keyring /etc/pam.d/common-*` again before the
  installation. The keyring installer handles that case, `host/greetd.pam` does not.
- Options 2 and 3 require an explicit choice by the owner.

## Solved during the work

| Seen | Cause | Fix |
|---|---|---|
| Overlay refused with `-22` | Built with symbols (`dtc -@`) | Build without `-@` |
| TEE driver did nothing | `microtrust,real-drv` was absent | Added to the overlay |
| Touches gave no response | `PrivateNetwork=yes` hid the netlink socket that reports each touch | `RestrictAddressFamilies=AF_UNIX AF_NETLINK` |
| HAL stopped after the first signal | `libgf_hal.so` calls `ptrace(PTRACE_TRACEME)` | `shim.c` answers that call |

## Limits

- The modules fit one kernel version. After a kernel update the services do not
  start, and the password works as before. Build again and run `install.sh`.
- An update of `buntos-desktop` from upstream puts the stock screens back. Our own packages have the finger.
- The secure world accepts `teei_daemon` one time in each boot. Do not restart
  `tb375fc-teei.service`; restart the tablet.
- The TEE writes its counters to the replay-protected memory (RPMB) of the
  storage. The user approved this on 2026-12-22. Its effect on Android in slot A
  is not known.
