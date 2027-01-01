# A finger that also opens the login keyring

- **State:** written and tested with a pretend sensor and KeyMint. **Not tested on
  the tablet, not installed.** The [probe](#the-probe-can-a-goodix-match-authorise-a-keymint-operation)
  passed on 2026-12-23 on the real hardware.
- **Before installation:** the owner agrees, and the
  [two checks with disposable data](#two-checks-with-disposable-data) pass.
- **Problem that it solves:** [`docs/issues/fingerprint.md`](../../docs/issues/fingerprint.md),
  "The keyring asks for the password after a fingerprint login".

## Design

```
login screen ─ fpd ─ fphal ─ sensor          fpkeyd ─ KeyMint (stock service, kmd.c)
                │  "begin": number of a KeyMint operation  │
                │  "finish": signed token of the match     │
greetd ─ PAM: claim ─ take ─ pam_gnome_keyring             │ the opened password, once, 10 s
                       └───────────────────────────────────┘
```

1. `sudo tb375fc-fp keyring enable` asks for the login password and two touches.
   The first touch gives the authenticator ID of the enrolled fingers. `fpkeyd` makes
   a KeyMint key for that ID and seals the password. The second touch must open it
   again. Only then the record is stored.
2. The login screen asks `fpd` for a scan, as before. `fpd` gets a number from
   `fpkeyd`: the challenge of a new KeyMint operation. The scan carries this number,
   so the one touch that logs in also authorises the operation.
3. After the match, `fpkeyd` holds the password for one request, at most 10 seconds.
   PAM first asks `fpd` whether there was a match (`claim`). Only then the module
   takes the password and sets `PAM_AUTHTOK`, and `pam_gnome_keyring` opens the keyring.
4. After a login with a typed password, the module offers it to `fpkeyd` if the record
   needs a new one. `fpkeyd` checks it against `/etc/shadow` before it seals it.
5. A new finger ends the key. `fpkeyd` makes a new one without a question, if it has the password:
   the person typed it for this finger (`hold`), an old finger opened the record for it (`prove`), or the
   person has just logged in for the first time (`first`). It keeps the password in locked memory for at most
   10 minutes. The new finger, a lock, a sleep and a logout delete it. After the enrolment `fpd` asks the sensor
   for the new authenticator ID (`auth-id`, no touch) and says `enrolled USER ID`.

The login screen itself does not change.

### What is stored

- The secret is the login password, because GNOME Keyring encrypts its file with it. A
  random secret would break the keyring after a login with the password.
- A random 256-bit key K encrypts the password (AES-256-GCM, padded to one length). The
  KeyMint key (RSA-2048, OAEP) encrypts K. The KeyMint process, which runs as
  `tb375fc-fp`, sees K but not the record. The record alone does not give K.
- **Key:** in the secure world; one use for each match, no time window; fingerprint
  only; bound to the authenticator ID, not to the user ID of the Gatekeeper. `kmd.c`
  refuses a key if the secure world does not confirm these properties.
- **File:** `/var/lib/tb375fc-fp/keyring/UID`, mode 600, folder 700, owner root. Another
  owner, mode or type, a hard link, or a damaged file is not used. It also holds the
  authenticator ID and a hash of the shadow field, to see a new finger or password.
- **Who can ask:** only root, over `/run/tb375fc-fp-keyring/socket`. The public socket
  of `fpd` never carries a token or a password. The user, the login screen and the lock
  screen cannot get it.
- **In memory:** the programs that hold the password wipe it, lock their memory and make no
  core dump. The service cannot swap. The password is never in a command line, an
  environment or a log. As with a typed password, copies stay for a moment in the
  memory of PAM, greetd and `pam_gnome_keyring`.

### Protects against

- **A stolen tablet that is switched off.** The disk has no key that opens the record. If
  the thief adds a finger, the authenticator ID must change, and KeyMint refuses the old
  key. **This depends on the secure world of this tablet, and check 2 must prove it.** The
  password of the Gatekeeper is on the disk, so a thief can add a finger.
- **An old copy of the record.** It is bound to the old fingers and the old password.
- **Another program of the same user.** It can ask for a scan and gets yes or no, as before.
- **The finger of another user.** All fingers have one authenticator ID, so KeyMint would accept the token of any
  stored finger. `fpd` gives the token on only if the finger belongs to the user of the record.

### Does NOT protect against

- **A changed system.** The bootloader is unlocked. Somebody who had the tablet can change the
  system so that it steals the password at the next typed login, or the opened password at
  the next touch. Do not type the password on a tablet that somebody else had.
- **Root on the running system.** It can wait for a touch, or read the memory.
- **Programs in an open session.** They can read an open keyring, as before.
- **A forced, copied or sleeping finger.** Without this link a finger gives the files in
  `/home`, but not the keyring. With it, a finger gives both.
- **A hole in the secure world.** With one, the disk is enough.

### When something fails

Each row ends with a login as today: the finger logs in, and the keyring asks for its password.
The password login never depends on this code.

| Case | Result |
|---|---|
| Not enabled, `fpkeyd` or KeyMint not running | Scan without a number |
| KeyMint hangs | `fpd` waits 2 s, PAM 4 s. Then `fpkeyd` leaves KeyMint alone for 1 minute |
| A finger was added, and `fpkeyd` has the password | A new key. The next touch opens the keyring |
| The same without the password, or KeyMint makes no key | The secret is deleted. The next login with the password renews it |
| The sensor does not tell its new authenticator ID | The secret is deleted. Off until the next `keyring enable` |
| The sensor tells a false ID | KeyMint refuses each finger. The keyring asks |
| The last finger of the user or the account was deleted | `fpd` deletes the record |
| Another user of the tablet adds a finger | All users share one authenticator ID. Each other user logs in with the password one time |
| With several users, the finger is not of the user that the login screen shows, and that user has the link | No login yet: the login screen selects the user and asks for one more touch. An old login screen: login, and the keyring asks |
| The password changed | The old one is not offered. The next login with the password renews the record |
| KeyMint refuses the key (`-33`, `-62`) | The secret is deleted. The next login with the password renews it |
| Token used twice, or false | KeyMint gives `-26`. The record stays |
| Record damaged, wrong owner or mode | Not used. `keyring status` says so |
| Module missing | PAM ignores it |
| `../install.sh` put the plain `fphal` back | Scan without a number. Run `install.sh` here again |

The two PAM modules cannot let anybody in: they come after the claim or after
`common-auth`, they always return `PAM_IGNORE`, and `[default=ignore]` drops each result. A
password from the record never goes to `pam_unix`, so a wrong one cannot lock the account.

KeyMint has no own error for a new finger. It gives `-26`, as for a false token. `fpkeyd`
sees the difference from the authenticator ID in the token.

## Files

| File | Content |
|---|---|
| `fpkeyd.c`, `record.c` | The service, and the format of the record |
| `pam_tb375fc_keyring.c`, `greetd.pam` | The PAM module and its place |
| `fpkey.c` | `tb375fc-fp keyring enable`, `disable`, `status`. `relay`: the same for the Settings program |
| `fpkey.h` | The requests on the socket |
| `kmd.c` | Drives the stock KeyMint. `unwrap` is only in the build for `fpkeyd` |
| `../user/fphal.c`, `../host/fpd` | `auth N` and `link`. Without `fpkeyd` they work as before |
| `check.py`, `probe.py`, `window.py`, `hold.py`, `attended.sh`, `window.sh`, `prepare.sh` | Tests with the owner on the tablet |
| `mock_tee.py`, `simulator.py`, `test*` | Tests without a tablet |

## Tests without a tablet

```bash
sudo apt-get install libssl-dev libpam0g-dev libcrypt-dev   # in the build chroot
make -C fingerprint/keyring OUT=/tmp/keyring host check
```

`check-keyring` runs the real `fpd`, `fpkeyd` and `fpkey` with `mock_tee.py`. The mock
speaks the protocols of `fphal.c` and `kmd.c` and enforces one operation for each
challenge, the signature, the type and the authenticator ID. The probe that passed on the
hardware also passes against it. Add `SAN='-fsanitize=address,undefined'` for the
sanitizers.

`check-pam` adds real PAM and a real `gnome-keyring-daemon`. It creates users and a PAM
service, so run it only as root in a system that you throw away.

Only programs built with `FPKEY_TEST` can use the mock. They have other paths, and
`install.sh` refuses them.

## Two checks with disposable data

They need the owner, two touches each time, one restart and one new finger. Ask for each of
these. No password is involved. Do this **before** `install.sh`: `attended.sh` refuses to run
over an installed KeyMint. Build and prepare first. The build needs `libcrypt-dev` in the chroot.
`HOME` must be your own home folder, because the chroot has another one:

```bash
scripts/build-chroot.sh "export HOME=$HOME; make -C $PWD/fingerprint/keyring CC=gcc-14 all login check"
scripts/build-chroot.sh "export HOME=$HOME; $PWD/fingerprint/keyring/prepare.sh"
```

Paste this helper in the terminal. It stops the reader for one test and starts it again:

```bash
keycheck() (
    set -e
    sudo systemctl stop tb375fc-fp
    trap 'sudo systemctl start tb375fc-fp' EXIT
    sudo fingerprint/keyring/attended.sh --attended "$HOME/buntos-build/out/keyring/extra" "$1"
)
```

1. **Restart.** Does the key live longer than one boot?
   ```bash
   keycheck save
   ```
   Restart the tablet. Paste the helper again.
   ```bash
   keycheck open        # must say PASSED
   ```
2. **New finger.** Is the old key dead?
   ```bash
   sudo tb375fc-fp enroll       # a finger that is not stored yet
   keycheck refused             # must say PASSED: the new finger, then an old one
   ```
3. Look at the results and delete the test data:
   ```bash
   sudo python3 -I fingerprint/keyring/check.py result
   sudo python3 -I fingerprint/keyring/check.py forget
   sudo tb375fc-fp list; sudo tb375fc-fp remove N      # if the new finger is not wanted
   ```

If a check says FAILED, do not install. If `refused` says that the new finger opens the key,
a thief can do the same, and this design gives no protection.

## One touch for each keyring

- **State:** passed on the tablet on 2027-01-01 at 10:57, yes to both questions. Each run needs a yes of the owner, who must be there.
- **Question 1:** does the sensor tell the ID of the stored fingers without a touch, and is it the right one?
  `fpkeyd` needs that ID to seal a password again after a new finger.
- **Question 2:** can one touch open two keys? A scan carries the number of one KeyMint operation, so today it opens
  the keyring of one user. A key with a window of 10 seconds takes each match of that time.
- **Test:** `window.py`, through `window.sh`. Three touches, a made-up secret, no password, no saved key, no change to
  the stored fingers. It works over the installed link. Only the test build of `kmd.c` knows `window` and `open`.
- **It must also show** that no touch, a false token and an old touch open nothing.

```bash
O=$HOME/buntos-build/out/keyring        # from "make all login"
(
    set -e
    sudo systemctl stop tb375fc-fp tb375fc-keyring
    trap 'sudo systemctl start tb375fc-keyring tb375fc-fp' EXIT
    sudo fingerprint/keyring/window.sh --attended "$O"
)
```

A yes to question 2 is not a decision to use it: such a key opens for each token of the last 10 seconds, so a program
of root could use one touch several times. Root can already read the memory of `fpkeyd`.

## A finger that stays

- **Question:** can one long touch give two matches, each with a number of its own? The first would find the user, the second would open the keyring of that user.
- **Answer (2027-01-01 12:38, `hold.py`, three rounds of about 4 s): no, 0 of 3.** The first match came each time. The second check gave nothing until the
  finger was lifted, then one "acquired" and no match. So a second match needs a lift and a new touch.
- **Not tried:** a cancel and a new scan while the finger stays.

## Install

A separate step. **The owner must agree first**, and `install.sh` also asks for the results of
both checks. It changes `/etc/pam.d/greetd`: keep a root terminal open until a login worked.

```bash
sudo fingerprint/keyring/install.sh --owner-agreed
sudo systemctl restart tb375fc-fp       # never tb375fc-teei
sudo tb375fc-fp keyring enable          # login password, two touches
sudo tb375fc-fp keyring status
```

Then log out and test, in this order: a login with the password; a login with the finger;
`journalctl -b -u tb375fc-keyring -u tb375fc-fp -u greetd`. Add the change to
`docs/tablet-state.md`.

- **After `../install.sh`** (new kernel): run `install.sh` here again.
- **After a new finger:** `sudo tb375fc-fp keyring enable` again.
- **Undo:** `sudo tb375fc-fp keyring disable` forgets the password.
  `sudo /usr/local/libexec/tb375fc-fp/keyring-uninstall` removes everything. The finger login
  stays.

## The probe: can a Goodix match authorise a KeyMint operation?

This is a disposable hardware test for [option 1](../../docs/issues/fingerprint.md).
`probe.py` has no password input, PAM module or persistent key store. The normal
build and installer leave it out. Never redirect either Android helper to a log.

### What counts as success

1. Ask for a real match with a random nonzero operation ID. In this Goodix ABI,
   message 5 has a 69-byte token at byte 12. The wrapper drops the group ID
   from the internal message. Check the challenge, version,
   fingerprint type, timestamp and presence of a MAC. Report only whether the
   user ID is set. Require a nonzero, separate authenticator ID.
2. Ask the stock KeyMint 3 service for a disposable RSA-2048 key restricted to
   that authenticator ID and fingerprint authentication. Check the returned
   TEE authorisations. Reject extra IDs, password auth, a timeout or a waiver.
   Use its public certificate and OpenSSL OAEP with SHA-256 for both digests
   to encrypt 32 random bytes.
3. Pass the challenge from KeyMint's `begin` to the second scan. Require
   the same finger, user and authenticator. KeyMint checks the signed token
   at `finish`. The helper compares the decrypted bytes locally.
4. Start a different operation. The previous token must now give KeyMint
   error `-26` (user not authenticated). A timeout or protocol error fails
   the test. See [KeyMint authorisation enforcement](https://source.android.com/docs/security/features/keystore/implementer-ref#authorization_enforcement).

### Offline build and checks

From the repo on the tablet, with the existing build tree and fingerprint
userspace build. The checks use synthetic token fields, temporary in-memory
OpenSSL keys and simulated replies. The C tests exercise both forms of the
HAL callback and the KeyMint authorisation checks.

```bash
scripts/build-chroot.sh "export HOME=$HOME; make -C $PWD/fingerprint/keyring CC=gcc-14 all check"
scripts/build-chroot.sh "export HOME=$HOME; $PWD/fingerprint/keyring/prepare.sh"
```

Preparation reads the local vendor tree and recovery image. It refuses to
overwrite an existing `~/buntos-build/out/keyring/extra`. Keep that private
directory outside git. It contains the stock service, extra libraries and
probe binaries. Move it aside before preparing a new build.

### Attended test

Passed on 2026-12-23 with the enrolled finger and a disposable test value.
A non-match leaves the scan running. Each stage allows up to three misses
within one minute. A sensor error stops the test immediately.

Agree on a time with the owner first. This temporarily takes the reader
away from login and lock. Keep an open terminal and password access. Check
that no other thread is measuring or testing sleep. KeyMint may write RPMB.
Never stop or restart `tb375fc-teei`.

Run the following from the repo with the owner ready to touch the sensor
twice. The wrapper mounts private copies of the binary and library directories
for the duration of the test. The sensor still uses the real device and
enrolled fingers. The test cannot enrol or remove a finger.

```bash
(
    set -e
    sudo systemctl stop tb375fc-fp
    trap 'sudo systemctl start tb375fc-fp' EXIT
    sudo fingerprint/keyring/attended.sh --attended "$HOME/buntos-build/out/keyring/extra"
)
systemctl is-active tb375fc-teei tb375fc-fp
```

If interrupted, check that `tb375fc-fp` came back. Start only that service
if needed. The namespace and its mounts end with the probe. Delete only
`~/buntos-build/out/keyring` to discard the build and local Android copies.
