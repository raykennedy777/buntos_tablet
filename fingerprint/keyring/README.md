# Can a Goodix match authorise a KeyMint operation?

This is a disposable hardware test for [option 1](../../docs/issues/fingerprint.md).
It has no password input, PAM module or persistent key store. The normal build
and installer leave it out. Never redirect either Android helper to a log.

## What counts as success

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

## Offline build and checks

From the repo on the tablet, with the existing build tree and fingerprint
userspace build. The checks use synthetic token fields, temporary in-memory
OpenSSL keys and simulated replies. The C tests exercise both forms of the
HAL callback and the KeyMint authorisation checks.

```bash
scripts/build-chroot.sh "make -C $PWD/fingerprint/keyring CC=gcc-14 all check"
scripts/build-chroot.sh "$PWD/fingerprint/keyring/prepare.sh"
```

Preparation reads the local vendor tree and recovery image. It refuses to
overwrite an existing `~/buntos-build/out/keyring/extra`. Keep that private
directory outside git. It contains the stock service, extra libraries and
probe binaries. Move it aside before preparing a new build.

## Attended test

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

## Before using a login password

Even success proves only compatibility for the current fingers and boot.

- Check with disposable data that the key still works across boots and that
  adding a finger invalidates the old authorisation. Get the owner's consent
  before changing enrolment or rebooting. The existing enrolment helper keeps
  its own Gatekeeper credential on disk. A key bound just to that user ID
  would not establish that the finger was enrolled when the key was made.
  [Android's enrolment invalidation rules](https://developer.android.com/reference/android/security/keystore/KeyGenParameterSpec.Builder#setInvalidatedByBiometricEnrollment(boolean))
  describe the property to test. This chroot does not run Android Keystore.
- The sensor has one group. The Linux finger-to-account map alone cannot give
  hardware isolation between users. Restrict any pilot to one owner. Verify
  the vendor's trust boundary before treating the result as theft protection.
  With the bootloader unlocked, a modified OS could capture a future login.
- Proposed login design for review: after successful password authentication,
  atomically refresh a per-user encrypted record on every password login,
  including the first after a change. Use a fresh TEE key and its returned
  certificate. Never trust a cached public key from writable storage. If refresh
  fails, invalidate the old record. Keep plaintext out of files, logs,
  command lines, swap and core dumps.
- On a greeter scan, start a fresh operation before the touch. Verify ownership
  and bind that operation to the existing short-lived, single-use root claim.
  Only the PAM transaction consuming the claim may pass the result to
  `pam_gnome_keyring`. Cancel on timeout, disconnect, sleep or enrolment
  change. Preserve today's login and keyring prompt on every failure. Never
  offer password retrieval over the public sensor socket. Test with synthetic
  credentials and show the owner the design before any installation.
