# Fingerprint reader

The sensor is a Goodix GF3956 in the power button. The code is in
[`fingerprint/`](../../fingerprint/README.md).

## The reader has no Linux driver

- **State:** installed on 2026-12-22. Enrol, match and login work with a real
  finger.
- **Cause:** the sensor hangs on SPI1, and only the secure world (Microtrust ISEE
  5.1.0) can read it. Images and templates never reach Linux.
- **Fix:** five kernel modules, the stock Android programs in a chroot, and a
  service (`tb375fc-fp`) that the login and lock screens ask for a scan.
- **Proof:** enrol took 20 touches; the first match took 70 ms (score 73). After a
  restart, the login screen accepted the finger 4 seconds after the service
  started. The service rules pass 62 checks with a simulated sensor.
- **Not tested:** unlock of the lock screen with a real finger; a scan after a
  real sleep; more than one finger.
- **After 5 wrong fingers** only the password works, until a correct password.

## The keyring asks for the password after a fingerprint login

- **State:** open. Seen by the user on 2026-12-22.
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
     key that the secure world releases only after a finger match. It keeps the
     protection. Not known if the stock Keymaster accepts this from our chroot.
     The match message already holds the signed token that such a key needs.
  2. *Password in a root-only file.* Simple. Anybody who can read the disk can
     open the keyring.
  3. *Keyring with an empty password.* Simplest. Same weakness, and each program
     of the user can read the file.
- **Next:** find out if option 1 is possible. Ask the user before option 2 or 3.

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
- An update of `buntos-desktop` puts the stock screens back.
- The secure world accepts `teei_daemon` one time in each boot. Do not restart
  `tb375fc-teei.service`; restart the tablet.
- The TEE writes its counters to the replay-protected memory (RPMB) of the
  storage. The user approved this on 2026-12-22. Its effect on Android in slot A
  is not known.
