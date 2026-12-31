#!/usr/bin/python3 -I
"""Attended Goodix / KeyMint compatibility test. No PAM, passwords or saved keys."""
import contextlib
import os
import pwd
import resource
import secrets
import select
import struct
import subprocess
import sys
import time

ROOT = "/var/lib/tb375fc-fp/root"
KM = "/vendor/bin/hw/android.hardware.security.keymint@3.0-service.beanpod"
FP = "/vendor/bin/fp-probe"
SHIM = "/system/lib64/libkmshim.so"
HOOK = "/system/lib64/libkmd.so"
OAEP = ["-pkeyopt", "rsa_padding_mode:oaep", "-pkeyopt", "rsa_oaep_md:sha256",
        "-pkeyopt", "rsa_mgf1_md:sha256"]


class Failure(Exception):
    """Only fixed diagnostics may reach the terminal."""


def number(raw):
    if not raw.isdigit() or len(raw) > 20 or not 0 < int(raw) < 2**64:
        raise Failure("Invalid or missing identifier or challenge.")
    return int(raw)


def binary(raw):
    if not 0 < len(raw) <= 16384 or len(raw) % 2 or raw.strip(b"0123456789abcdef"):
        raise Failure("Invalid binary field.")
    return bytes.fromhex(raw.decode("ascii"))


def seal(cert, test):
    # KeyMint gives us a DER certificate. Keep inputs out of files and argv.
    with os.fdopen(os.memfd_create("probe"), "w+b") as f:
        f.write(cert)
        f.seek(0)
        result = subprocess.run(
            ["/usr/bin/openssl", "pkeyutl", "-encrypt", "-certin", "-keyform", "DER",
             "-inkey", f"/proc/self/fd/{f.fileno()}", *OAEP],
            input=test, pass_fds=(f.fileno(),), stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL, env={}, timeout=5)
    if result.returncode or len(result.stdout) != 256:
        raise Failure("Cannot encrypt the test value.")
    return result.stdout


class Channel:
    def __init__(self, proc):
        self.proc = proc
        self.buf = b""

    def read(self, deadline):
        while b"\n" not in self.buf:
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([self.proc.stdout], [], [], left)[0]:
                raise Failure("Timeout.")
            chunk = os.read(self.proc.stdout.fileno(), 4096)
            if not chunk or len(self.buf) + len(chunk) > 40000:
                raise Failure("Helper stopped or sent an oversized reply.")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return line.split()

    def send(self, request):
        self.proc.stdin.write(request + b"\n")
        self.proc.stdin.flush()

    def exchange(self, request):
        self.send(request)
        return self.read(time.monotonic() + 10)

    def scan(self, challenge):
        self.send(b"auth %d" % challenge)
        deadline = time.monotonic() + 60
        misses = 0
        while True:
            fields = self.read(deadline)
            if fields[:1] in ([b"ok"], [b"acquired"]):
                continue
            if fields == [b"nomatch"]:
                misses += 1
                if misses == 3:
                    raise Failure("Three rejected scans.")
                print("No match. Lift and try again.", flush=True)
                continue
            if fields[:1] == [b"hal-error"]:
                raise Failure("Sensor reported an error during the scan.")
            if fields[:1] == [b"error"]:
                raise Failure("The sensor rejected the scan command.")
            if len(fields) != 3 or fields[0] != b"match":
                raise Failure("Unexpected sensor response.")
            return number(fields[1]), binary(fields[2])


@contextlib.contextmanager
def helper(path, preload):
    account = pwd.getpwnam("tb375fc-fp")
    cmd = ["/usr/sbin/chroot", f"--userspec={account.pw_uid}:{account.pw_gid}",
           "--groups=", ROOT, path]
    with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, cwd="/", env={"LD_PRELOAD": preload}) as proc:
        try:
            channel = Channel(proc)
            if channel.read(time.monotonic() + 10) != [b"ready"]:
                raise Failure("Helper did not start.")
            yield channel
        finally:
            with contextlib.suppress(BrokenPipeError):
                proc.stdin.close()
            try:
                proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                proc.kill()


def identity(token, challenge):
    if len(token) != 69 or token[0] != 0:
        raise Failure("Unexpected Goodix token layout.")
    op, user, auth = struct.unpack_from("<QQQ", token, 1)
    kind, ms = struct.unpack_from(">IQ", token, 25)
    if op != challenge:
        raise Failure("Goodix did not return the requested challenge.")
    if kind != 2 or not ms or not any(token[37:]):
        raise Failure("Missing timestamp, MAC or fingerprint authentication type.")
    if not auth or auth == user:
        raise Failure("No distinct fingerprint authenticator ID.")
    return user, auth


def begin(km, blob):
    reply = km.exchange(b"begin " + blob)
    if len(reply) != 2 or reply[0] != b"challenge":
        raise Failure("KeyMint did not start a new operation.")
    return number(reply[1])


def trial(fp, km, report):
    report("Touch the sensor with an enrolled finger.")
    first = secrets.randbelow(2**64 - 1) + 1
    fid, token = fp.scan(first)
    user, auth = identity(token, first)
    report("Goodix returned the challenge and a distinct authenticator ID. " +
           ("The user ID is set." if user else "The user ID is zero."))
    reply = km.exchange(b"new %d" % auth)
    if len(reply) != 3 or reply[0] != b"key":
        raise Failure("No TEE-enforced, fingerprint-only key.")
    blob = reply[1]
    binary(blob)
    test = secrets.token_bytes(32)
    encrypted = seal(binary(reply[2]), test)
    challenge = begin(km, blob)
    if challenge == first:
        raise Failure("Repeated challenge.")
    report("Lift, then touch again with the same finger.")
    other, fresh = fp.scan(challenge)
    if other != fid or identity(fresh, challenge) != (user, auth):
        raise Failure("Finger or identity changed between scans.")
    finish = b"finish %s %s %s" % tuple(x.hex().encode() for x in (fresh, encrypted, test))
    if km.exchange(finish) != [b"same"]:
        raise Failure("KeyMint did not recover the test value with the Goodix token.")
    report("The fresh fingerprint token unlocked the test value.")
    if begin(km, blob) in (first, challenge):
        raise Failure("Repeated challenge.")
    # Only KEY_USER_NOT_AUTHENTICATED counts. A transport error proves nothing.
    if km.exchange(finish) != [b"error", b"2", b"-26"]:
        raise Failure("KeyMint did not confirm rejection of the previous token.")
    report("KeyMint rejected the previous token for a new challenge.")


def prepare(files=(KM, FP, SHIM, HOOK), services=("tb375fc-fp",)):
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    if not all(os.path.isfile(ROOT + p) for p in files):
        raise Failure("The probe is not staged.")
    for name in services:
        if subprocess.check_output(["/usr/bin/systemctl", "show", "-p", "ActiveState",
                                    "--value", name], timeout=5).strip() != b"inactive":
            raise Failure("The fingerprint service must be inactive.")


def main():
    if sys.argv[1:] != ["--attended"] or os.geteuid():
        raise Failure("Requires root and --attended.")
    prepare()
    with helper(KM, SHIM + ":" + HOOK) as km, helper(FP, "/system/lib64/libfpshim.so") as fp:
        trial(fp, km, lambda msg: print(msg, flush=True))


if __name__ == "__main__":
    try:
        main()
    except Failure as error:
        sys.exit(str(error))
    except (OSError, KeyError, subprocess.SubprocessError, KeyboardInterrupt):
        sys.exit("Probe stopped.")
