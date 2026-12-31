#!/usr/bin/python3 -I
"""A pretend secure world for the tests: mock_tee.py sensor|keymint DIR

It speaks the line protocols of ../user/fphal.c and kmd.c and enforces the same rules: one
operation per challenge, a signed token, the fingerprint type, and the authenticator ID that
the key was made for. A new finger changes the authenticator ID. DIR holds its state.

It protects nothing. Only a program built with FPKEY_TEST can start it.
DIR/touch (a FIFO) is the finger: "finger N", "nomatch", "replay" (the last token again).
DIR/fault, if present, breaks one command: "VERB hang", "VERB exit", "VERB CODE", "auth stock".
"""
import hashlib
import hmac
import json
import os
import secrets
import struct
import subprocess
import sys
import threading
import time

MODE, DIR = sys.argv[1:3]
TEE = DIR + "/tee.json"
OAEP = ["-pkeyopt", "rsa_padding_mode:oaep", "-pkeyopt", "rsa_oaep_md:sha256",
        "-pkeyopt", "rsa_mgf1_md:sha256"]


def tee():
    with open(TEE) as f:
        return json.load(f)


def store(state):
    with open(TEE + ".new", "w") as f:
        json.dump(state, f)
    os.replace(TEE + ".new", TEE)


def mac(purpose, data):
    return hmac.new(bytes.fromhex(tee()["secret"]), purpose + data, hashlib.sha256).digest()


def out(*words):
    print(*words, flush=True)


def fault(verb):
    try:
        with open(DIR + "/fault") as f:
            word, what = f.read().split()
    except (FileNotFoundError, ValueError):
        return None
    if word != verb:
        return None
    if what == "hang":
        time.sleep(3600)
    if what == "exit":
        os._exit(1)
    return what


def note(text):
    with open(DIR + "/commands", "a") as f:
        f.write(f"{MODE} {text}\n")


# --- the sensor and its trusted application
class Sensor:
    def __init__(self):
        self.scan = None        # operation of an "auth"
        self.enrolling = False
        self.last = ""

    def fingers(self):
        while True:
            with open(DIR + "/touch") as f:
                for line in f:
                    self.touch(*line.split())

    def touch(self, what, fid="0"):
        state = tee()
        if self.enrolling and what == "finger":
            self.enrolling = False
            state["fingers"].append(int(fid))
            state["auth"] = secrets.randbits(63) + 1
            store(state)
            out("progress", fid, 1)
            out("enrolled", fid)
        elif self.scan is None:
            return
        elif what == "nomatch" or int(fid) not in state["fingers"] and what != "replay":
            out("nomatch")
        else:
            op, self.scan = self.scan, None
            if what == "replay":
                out("match", state["fingers"][0], self.last)
            elif not op:
                out("match", fid)
            else:
                body = struct.pack("<BQQQ", 0, op, state["user"], state["auth"]) + \
                    struct.pack(">IQ", 2, time.monotonic_ns() // 1000000)
                self.last = (body + mac(b"token", body)).hex()
                out("match", fid, self.last)

    def command(self, words):
        verb, *args = words
        note(" ".join(words) if verb != "auth" else "auth N" if args else "auth")
        if verb == "auth":
            if args and fault("auth") == "stock":
                return out("error -22")
            self.scan = int(args[0]) if args else 0
        elif verb == "enroll":
            self.enrolling = True
        elif verb == "cancel":
            self.scan, self.enrolling = None, False
        elif verb == "remove":
            state = tee()
            state["fingers"].remove(int(args[0]))
            store(state)
        elif verb == "auth-id":
            why = fault("auth-id")
            if why == "stock":
                return out("error -22")
            out("auth-id", 0 if why else tee()["auth"])
        elif verb != "enroll-done":
            return out("error -22")
        out("ok")


# --- KeyMint
class KeyMint:
    def __init__(self):
        self.op = None

    @staticmethod
    def openssl(args, data, der):
        with os.fdopen(os.memfd_create("k"), "w+b") as f:
            f.write(der)
            f.flush()
            return subprocess.run(["openssl", *args, "-inkey", f"/proc/self/fd/{f.fileno()}", *OAEP],
                                  input=data, pass_fds=(f.fileno(),), stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL, check=True).stdout

    def new(self, auth):
        with os.fdopen(os.memfd_create("k"), "w+b") as f:
            cert = subprocess.run(
                ["openssl", "req", "-newkey", "rsa:2048", "-nodes", "-x509", "-subj", "/CN=mock",
                 "-keyout", f"/proc/self/fd/{f.fileno()}", "-outform", "DER"],
                pass_fds=(f.fileno(),), stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=True).stdout
            f.seek(0)
            pem = f.read()
        der = subprocess.run(["openssl", "pkey", "-outform", "DER"], input=pem,
                             stdout=subprocess.PIPE, check=True).stdout
        body = struct.pack("<Q", int(auth)) + der
        out("key", (mac(b"key", body) + body).hex(), cert.hex())

    def begin(self, blob):
        blob = bytes.fromhex(blob)
        if not hmac.compare_digest(mac(b"key", blob[32:]), blob[:32]):
            return out("error 2 -33")       # INVALID_KEY_BLOB
        self.op = (secrets.randbits(63) + 1, struct.unpack_from("<Q", blob, 32)[0], blob[40:])
        out("challenge", self.op[0])

    def use(self, token, data):
        """Any try ends the operation."""
        op, self.op = self.op, None
        if op is None:
            return out("error 6 -1")
        token = bytes.fromhex(token)
        challenge, sid, der = op
        good = len(token) == 69 and hmac.compare_digest(mac(b"token", token[:37]), token[37:])
        got, user, auth = struct.unpack_from("<QQQ", token, 1)
        if not good or got != challenge or token[25:29] != b"\0\0\0\2" or sid not in (user, auth):
            return out("error 2 -26")       # KEY_USER_NOT_AUTHENTICATED
        return self.openssl(["pkeyutl", "-decrypt"], bytes.fromhex(data), der)

    def command(self, words):
        verb, *args = words
        note(verb)
        code = fault(verb)
        if code:
            return out("error 2", code)
        if verb == "new":
            self.new(*args)
        elif verb == "begin":
            self.begin(*args)
        elif verb == "unwrap":
            plain = self.use(*args)
            if plain:
                out("value", plain.hex())
        elif verb == "finish":
            plain = self.use(*args[:2])
            if plain:
                out("same" if plain.hex() == args[2] else "error 7 -1")
        elif verb == "abort":
            self.op = None
            out("ok")
        else:
            out("error 7 -1")


def main():
    fault("start")
    part = Sensor() if MODE == "sensor" else KeyMint()
    if MODE == "sensor":
        threading.Thread(target=part.fingers, daemon=True).start()
    out("ready")
    for line in sys.stdin:
        part.command(line.split())


main()
