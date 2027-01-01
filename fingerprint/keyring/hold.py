#!/usr/bin/python3 -I
"""Does the sensor read a finger again that stays on it? README.md, "A finger that stays".

The login screen could then find the user with the first check, and open the keyring of that user with the
second one, each with a number of its own. Three rounds of one long touch. No key, no password, no change to
the stored fingers. Run it as root with tb375fc-fp stopped and the owner present.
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
ROUNDS, HOLD, AFTER = 3, 4, 2       # seconds with the finger on it, and after "lift"


def second(fp, start, seconds):
    """Seconds from the first match to the next one, or None. All events but tokens go into the list."""
    events = []
    while True:
        try:
            fields = fp.read(start + seconds)
        except Failure as e:
            if str(e) != "Timeout.":
                raise
            return None, events
        events.append(f"{time.monotonic() - start:.2f} {fields[0].decode()}")
        if fields[0] == b"match":
            return time.monotonic() - start, events
        if fields[0] in (b"error", b"hal-error"):
            raise Failure("The sensor refused the second check.")


def trial(fp, report, sleep=time.sleep):
    good = 0
    for n in range(1, ROUNDS + 1):
        report(f"Round {n} of {ROUNDS}: touch the reader and HOLD until I say lift.")
        number = secrets.randbelow(2**64 - 1) + 1
        probe.identity(fp.scan(number)[1], number)
        start = time.monotonic()
        number = secrets.randbelow(2**64 - 1) + 1
        fp.send(b"auth %d" % number)
        took, events = second(fp, start, HOLD)
        report("Lift now.")
        if took is None:
            late, more = second(fp, start, HOLD + AFTER)
            events += ["lift"] + more
            if late is None:
                fp.send(b"cancel")
        else:
            good += 1
        print(f"   round {n}: second match " + (f"after {took:.2f} s" if took else "did not come while the finger was there"),
              events, flush=True)
        sleep(2)
        while True:                                     # the answer to "cancel", late events
            try:
                fp.read(time.monotonic() + .1)
            except Failure:
                break
    report(f"Done: {good} of {ROUNDS} long touches gave two matches.")
    return good


def main():
    if len(sys.argv) != 2 or sys.argv[1] != "--attended" or os.geteuid():
        raise Failure("Requires root and --attended.")
    probe.prepare((HAL,))
    with probe.helper(HAL, "/system/lib64/libfpshim.so") as fp:
        trial(fp, lambda msg: print(">> " + msg, flush=True))


if __name__ == "__main__":
    try:
        main()
    except Failure as error:
        sys.exit(str(error))
    except (OSError, KeyError, ValueError, subprocess.SubprocessError, KeyboardInterrupt):
        sys.exit("Test stopped.")
