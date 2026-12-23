#!/usr/bin/python3 -I
"""Two checks with disposable data, before a login password is sealed on this tablet.
README.md has the order. Run it through attended.sh, with the owner present.

  save      make a key and a random test value               (two touches)
  open      after a restart: does the same key still work?   (one touch)
  refused   after a new finger: is the old key dead?         (two touches)
  result    exit 0 if both checks passed. keyring/install.sh asks for this
  forget    delete the key and the test value, keep the results

No login password is involved. STATE holds the test value in the clear: it protects nothing.
"""
import json
import os
import secrets
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import probe                                            # noqa: E402
from probe import Failure                               # noqa: E402

STATE = "/var/lib/tb375fc-fp/keyring-check.json"


def boot():
    with open("/proc/sys/kernel/random/boot_id") as f:
        return f.read().strip()


def load():
    try:
        with open(STATE) as f:
            return json.load(f)
    except FileNotFoundError:
        return {}


def store(state):
    with open(os.open(STATE + ".new", os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as f:
        json.dump(state, f)
        f.flush()
        os.fsync(f.fileno())
    os.replace(STATE + ".new", STATE)


def attempt(fp, km, state):
    """One match on the stored key. Returns finger, authenticator and the answer of KeyMint."""
    challenge = probe.begin(km, state["key"].encode())
    finger, token = fp.scan(challenge)
    auth = probe.identity(token, challenge)[1]
    return finger, auth, km.exchange(b"finish %s %s %s" % (
        token.hex().encode(), state["cipher"].encode(), state["test"].encode()))


def save(fp, km, report):
    if load().get("key"):
        raise Failure("There is a saved key already. Run: check.py forget")
    report("Touch the sensor with an enrolled finger.")
    challenge = secrets.randbelow(2**64 - 1) + 1
    finger, token = fp.scan(challenge)
    auth = probe.identity(token, challenge)[1]
    reply = km.exchange(b"new %d" % auth)
    if len(reply) != 3 or reply[0] != b"key":
        raise Failure("No TEE-enforced, fingerprint-only key.")
    test = secrets.token_bytes(32)
    state = {"key": reply[1].decode(), "cipher": probe.seal(probe.binary(reply[2]), test).hex(),
             "test": test.hex(), "auth": auth, "finger": finger, "boot": boot()}
    report("Lift, then touch again.")
    if attempt(fp, km, state)[2] != [b"same"]:
        raise Failure("The new key does not work. Nothing was saved.")
    store(state)
    report("Saved. Restart the tablet, then run: open")


def reopen(fp, km, report):
    state = load()
    if not state.get("key"):
        raise Failure("Run save first.")
    if state["boot"] == boot():
        raise Failure("This is still the boot of save. Restart the tablet first.")
    report("Touch the sensor with an enrolled finger.")
    _, auth, reply = attempt(fp, km, state)
    if auth != state["auth"]:
        raise Failure("FAILED: the authenticator ID changed, although no finger was added.")
    if reply != [b"same"]:
        raise Failure("FAILED: the key did not work after the restart.")
    state["restart"] = "passed"
    store(state)
    report("PASSED: the key works after a restart. Now add a finger, then run: refused")


def refused(fp, km, report):
    state = load()
    if state.get("restart") != "passed" or not state.get("key"):
        raise Failure("Run open first: a refused key proves something only if it worked before.")
    state.pop("enrolment", None)
    store(state)
    for text, new in (("Touch the sensor with the NEW finger.", True),
                      ("Now touch it with a finger from before.", False)):
        report(text)
        finger, auth, reply = attempt(fp, km, state)
        if new and finger == state["finger"]:
            raise Failure("That is the finger of save. Use the one that you just added.")
        if reply == [b"same"]:
            raise Failure("FAILED: this finger opens a key from before the enrolment. "
                          "A thief could add a finger. Do not install the keyring link.")
        if reply != [b"error", b"2", b"-26"]:
            raise Failure("FAILED: KeyMint gave another answer than -26.")
        if auth == state["auth"]:
            raise Failure("FAILED: refused, but the authenticator ID is still the old one.")
    state["enrolment"] = "passed"
    store(state)
    report("PASSED: a new finger makes the old key useless. Now run: forget")


def result(report):
    state = load()
    for name in ("restart", "enrolment"):
        report(f"{name}: {state.get(name, 'not passed')}")
    return all(state.get(name) == "passed" for name in ("restart", "enrolment"))


def main():
    op = sys.argv[1] if len(sys.argv) == 2 else ""
    if op not in ("save", "open", "refused", "result", "forget"):
        raise Failure(__doc__.strip())
    if os.geteuid():
        raise Failure("Requires root.")
    if op == "result":
        sys.exit(not result(print))
    if op == "forget":
        store({k: v for k, v in load().items() if k in ("restart", "enrolment")})
        return
    probe.prepare()
    with probe.helper(probe.KM, probe.SHIM + ":" + probe.HOOK) as km, \
            probe.helper(probe.FP, "/system/lib64/libfpshim.so") as fp:
        {"save": save, "open": reopen, "refused": refused}[op](fp, km, lambda msg: print(msg, flush=True))


if __name__ == "__main__":
    try:
        main()
    except Failure as error:
        sys.exit(str(error))
    except (OSError, KeyError, ValueError, subprocess.SubprocessError, KeyboardInterrupt):
        sys.exit("Check stopped.")
