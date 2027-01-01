# Fingerprint first, password as the fallback

State: **installed on 2027-01-01 and tested by hand with the real reader**, after two independent reviews. The tables below are the design; "Asks now" is the state before it.
The parts that exist: [`fingerprint/README.md`](../../fingerprint/README.md), [`docs/issues/fingerprint.md`](../issues/fingerprint.md).

"Finger" below means a finger of the account that the prompt asks about.

## Each place that asks for a password

| Place | Asks now | Will ask |
|---|---|---|
| Login screen | Finger or password | No change |
| First login of a new account | Password | Password: it makes the login keyring. One time only |
| Finger card of the first login | Password again, then the finger | Finger only, for 10 minutes after the password login |
| Lock screen | Finger, face or password | No change |
| `sudo` in a terminal | Password (the face is off) | Finger or typed password, at the same time |
| `sudo` of a program without a terminal, for example an agent | Fails: "a terminal is required" | A panel with the command, 30 s for a finger or for the button "Use Password…" |
| `sudo -n`, `sudo -S` | No question, password on stdin | No change, no wait |
| `sudo` over SSH | Password | Password at once: the person is not at the reader |
| `su` | Password of the other account | Finger or password of that account |
| Polkit windows: packages, Software Update, users, "Add User", network, disks, time, agent access | Password | Finger or password, in the same window |
| Settings › Fingerprint, own fingers and those of other users: first finger | Password | Password |
| The same: one more finger, or remove one | Password | An old finger or the password |
| Settings › Face: add or remove | Password | An old finger or the password |
| Keyring switch in Settings | Password and two touches | On with the first finger, no extra question |
| Keyring window after a finger login (Helium, T3 Code and others that use it) | Password, each time that the link is off | Does not come. If it must, one window, one time |
| Another keyring that an app made with its own password | That password | No change: it is not the login password |
| Change of the password (`passwd`, Settings) | Old and new password | No change: the keyring file needs the old password too |
| `chsh`, `chfn` | Password | No change: rare, and the files belong to a Debian package |
| Text console (`login`) | Password | No change: nothing can show there what a touch approves |
| SSH | Key | No change: `sshd` takes no password |

## Design

```
sudo, su, polkit ─ PAM module (C, no thread) ─ fpd ─ sensor
                                                │
                        desktop shell ──────────┘  shows what the touch approves
```

- **PAM module** `pam_tb375fc_fp.so`, before the face line in `sudo`, `sudo-i`, `polkit-1`, `su` and `su-l`. `common-auth` stays as it is. If the
  module or the service is gone, PAM ignores the line.
- **New request of `fpd`, for root only:** `approve USER PURPOSE`. `fpd` reads the program and its command from `/proc`, not from the caller.
- **Consent:** the scan starts only after the shell has said that it shows this request: a panel with the program and the command for `sudo` and `su`,
  the normal window for polkit. The shell knows its own polkit request by a number that goes through the polkit helper. No panel: no scan. A touch
  in the first 0.7 s does not count.
- **One prompt at a time:** the first one has the reader. Each other one gets "busy" and asks for the password at once. It never waits in a queue. A lock or
  login screen ends an open request.
- **Whose finger:** the finger must belong to the account that PAM names. A finger of somebody else counts as wrong. When an account without
  administrator rights installs something, the finger of the administrator approves it.
- **Local only:** the process that asks must belong to the session on the screen. SSH, a dark screen and a locked screen give the password at once.
- **Fallback:** in a terminal the module waits for the sensor and the keyboard together. A touch counts until Enter; then the typed line is the password. In the polkit window the field is open all the time. After 5 rejected scans, or without a finger, only the password is asked.
  The panel has the button "Use Password…", for a person with gloves and for a program without a terminal. The password goes from the shell to `fppass`,
  not to the program that asks. If `fpd` itself does not run, there is no panel: a terminal, the polkit window, login and lock take the password, and a
  `sudo` without a terminal fails as before.
- **Limits of the wait:** 60 s in a terminal, then the plain password question. 30 s without a terminal. An open password field in the panel adds 2 minutes.
- **Finger and face:** the finger comes first. With a finger set up, `sudo` and polkit do not ask for the face, because a look at the screen is no consent.
  Without a finger the face works as before.
- **`sudo` that hangs:** the module has no thread, and with a finger the threads of the face module do not start.

### Keyring

1. **The finger that is added also seals the password again.** The step already has the password, and the driver can report the new
   authenticator ID without a touch. To be checked on the hardware. If it cannot, one touch more.
2. **An old finger does the same:** its touch opens the sealed password, and `fpkeyd` keeps it in locked memory until the new finger is stored.
3. **First login:** `fpkeyd` keeps the typed password in locked memory for at most 10 minutes, for the first finger of that account. It is gone after
   that finger, a lock, a sleep or a logout.
4. **Not possible with this hardware:** a finger of user A ends the link of user B, because the secure world has one key for all fingers. Only the
   password or a finger of B can open the secret of B. So B types the password one time after it. The only other way, a separate finger group
   for each user, would end "the login screen finds the user by the finger".
5. **One touch for the keyring of each user:** today a scan carries the number of one KeyMint operation, so it opens one keyring. A key that accepts each
   match for 10 seconds could remove that limit. This needs a hardware test with disposable data.

### What a program of the same user can still do

It can show a false window or replace `sudo` in the shell of the user, as with a password today. The panel protects against a touch for the wrong prompt,
not against a hostile program in the session.

**One thing is worse than with a password:** the reader is in the power button, so people touch it many times each day without a question on the screen. A
program that pretends to be the desktop can wait for such a touch. What the service does against it:

- A match for a prompt waits 0.5 s. It does not count if the power button is pressed, or if all screens are off.
- While two programs say that they are the desktop, no prompt gets a finger.
- It cannot stop a hostile program that ends or stops the real desktop, takes over its connection (`pidfd_getfd`; this kernel has no Yama), or draws a
  false panel and gets a deliberate touch.

**More commands without a terminal:** `sudo` remembers a permission for 15 minutes, for the same terminal, or without one for the same parent program. So
`sh -c 'sudo a; sudo b'` needs one touch, and the panel says that. `Defaults timestamp_timeout=0` would end it, but then each `sudo` in a terminal and over
SSH asks too.

## Choices of the user (2027-01-01)

1. `sudo` of a program without a terminal: **a panel with the command, 30 s for the touch**, then it fails as before. Later the user asked for a way to
   choose the password there too: gloves, or a reader that does not work.
2. One more finger, a removed finger, a face: **an old finger is enough**, the password is the fallback. A finger gives `sudo`, and `sudo` can add a
   finger, so for an administrator the password adds no protection here.
3. First login: **the password stays in locked memory for 10 minutes.** Android does the same with a value made from the PIN
   (`GK_PW_HANDLE_STORE_DURATION_MS` in `LockSettingsService`); `fprintd` asks again. Only after the very first login: later somebody else could have the
   tablet, and a finger stays for ever.
4. One touch for the keyring of each user: **prepare the hardware test.** It needs one more yes before it runs.

## Order of the work

1. Tests, `fpd` request, PAM module. 2. Polkit window and panel in the shell. 3. Keyring. 4. Fingers, face and first login. After each part: an independent
review, the yes of the user, a test under another PAM service name, then the installation.

Installation: `fingerprint/install-approve.sh apply`, test, `keep`. Without `keep` a timer takes the lines out of the PAM files after 15 minutes. The desktop programs come from
`patches/to-apply/0008` to `0011`. The face service asks for the finger with an empty password; the PAM service `buntos-face-finger` answers it.
