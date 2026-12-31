#!/usr/bin/python3 -I
"""Two questions to the hardware, with disposable data. README.md, "One touch for each keyring".

  1. Does the sensor tell the ID of the stored fingers without a touch, and is it the right one?
     fpkeyd needs that to seal a password again after a new finger.
  2. Can one touch open two keys? Today a scan carries the number of one KeyMint operation, so it
     opens the keyring of one user. A key with a window takes each match of the last seconds.

Three touches. No password, no saved key, no change to the stored fingers. Run it through
attended.sh, with the owner present.
"""
import os
import secrets
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import probe                                            # noqa: E402
from probe import Failure                               # noqa: E402

HAL = "/vendor/bin/fphal"
WINDOW = 10         # seconds
REFUSED = [b"error", b"2", b"-26"]      # KEY_USER_NOT_AUTHENTICATED


def said(reply):
    """The answer of KeyMint for the terminal: never a key or a value."""
    return b" ".join(reply).decode() if reply[:1] == [b"error"] and len(reply) == 3 else "no error"


def touch(fp, report, text):
    report(text)
    number = secrets.randbelow(2**64 - 1) + 1
    _, token = fp.scan(number)
    return token, probe.identity(token, number)[1]


def new_key(km, auth):
    reply = km.exchange(b"window %d %d" % (auth, WINDOW))
    if len(reply) != 3 or reply[0] != b"key":
        raise Failure(f"NO: KeyMint makes no key with a window that it enforces itself ({said(reply)}).")
    test = secrets.token_bytes(32)
    return reply[1] + b" %s %s" % (probe.seal(probe.binary(reply[2]), test).hex().encode(), test.hex().encode())


def trial(fp, km, report, sleep=time.sleep):
    def attempt(key, token):
        return km.exchange(b"open %s %s" % (token.hex().encode() if token else b"-", key))

    def refused(key, token, what):
        reply = attempt(key, token)
        if reply == [b"same"]:
            raise Failure(f"FAILED: {what} opens the key. Do not use a key with a window.")
        if reply != REFUSED:
            raise Failure(f"FAILED: {what}: another answer than -26 ({said(reply)}).")

    def both(token):
        start = time.monotonic()
        for key in keys:
            reply = attempt(key, token)
            if reply != [b"same"]:
                raise Failure(f"NO: the touch did not open key {keys.index(key) + 1} ({said(reply)}).")
        return time.monotonic() - start

    reply = fp.exchange(b"auth-id")
    told = int(reply[1]) if len(reply) == 2 and reply[0] == b"auth-id" and reply[1].isdigit() else 0
    first, auth = touch(fp, report, "Touch the fingerprint reader with a stored finger. (1 of 3)")
    report("1. The ID without a touch: " + ("YES, and it is the right one." if told == auth else
                                            "WRONG: another ID than in the token." if told else "NO: the sensor tells none."))
    keys = [new_key(km, auth) for _ in range(2)]
    refused(keys[0], None, "no touch")
    token, _ = touch(fp, report, "Lift, then touch again. (2 of 3)")
    seconds = both(token)
    report(f"2. One touch opened two keys, in {seconds:.1f} s together.")
    false = token[:-1] + bytes([token[-1] ^ 1])
    refused(keys[0], false, "a false token")
    report(f"A false token is refused. Now wait {WINDOW + 3} seconds.")
    sleep(WINDOW + 3)
    for old in (token, first):
        refused(keys[0], old, "an old touch")
    both(touch(fp, report, "Touch one more time. (3 of 3)")[0])
    report("PASSED: a touch opens both keys, and only for its window.")
    return told == auth


def main():
    if len(sys.argv) != 1 or os.geteuid():
        raise Failure("Requires root. Run it through attended.sh.")
    probe.prepare((probe.KM, HAL, probe.SHIM, probe.HOOK), ("tb375fc-fp", "tb375fc-keyring"))
    with probe.helper(probe.KM, probe.SHIM + ":" + probe.HOOK) as km, \
            probe.helper(HAL, "/system/lib64/libfpshim.so") as fp:
        sys.exit(not trial(fp, km, lambda msg: print(msg, flush=True)))


if __name__ == "__main__":
    try:
        main()
    except Failure as error:
        sys.exit(str(error))
    except (OSError, KeyError, ValueError, subprocess.SubprocessError, KeyboardInterrupt):
        sys.exit("Test stopped.")
