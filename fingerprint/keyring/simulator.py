"""Runs fpd and fpkeyd (test build) with the pretend secure world, for the two test files."""
import json
import os
import pwd
import random
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
PROGRAMS = os.path.abspath(os.environ.get("FPKEY_PROGRAMS", "/nonexistent"))


def wait_for(what, seconds=5):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if what():
            return True
        time.sleep(0.02)
    return False


class Client:
    """One connection. Its events are lines."""
    def __init__(self, path, request):
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.settimeout(15)
        self.sock.connect(path)
        self.sock.sendall(request.encode() + b"\n")
        self.file = self.sock.makefile()

    def read(self):
        return self.file.readline().rstrip("\n")

    def close(self):
        self.file.close()
        self.sock.close()


class Tablet:
    """GREETER is the account of the login screen. TEST_USER has the finger 7."""
    def __init__(self, folder, user, greeter, accounts=None, hold=None, finger=None):
        self.dir, self.user, self.greeter = folder, user, greeter
        self.uid = pwd.getpwnam(user).pw_uid
        self.record = f"{folder}/records/{self.uid}"
        self.env = {"PATH": "/usr/bin:/bin", "FPKEY_TEST_DIR": folder, "FPKEY_TEST_DOWN": "300",
                    "PYTHONDONTWRITEBYTECODE": "1"}
        if hold:
            self.env["FPKEY_TEST_HOLD"] = str(hold)
        if finger:
            self.env["FPKEY_TEST_FINGER"] = str(finger)
        with open(folder + "/tee.json", "w") as f:
            json.dump({"secret": random.randbytes(32).hex(), "user": 17,
                       "auth": random.getrandbits(63) + 1, "fingers": [7, 9]}, f)
        with open(folder + "/fingers.json", "w") as f:
            json.dump({"7": user}, f)
        os.mkfifo(folder + "/touch")
        for mode in ("sensor", "keymint"):
            with open(f"{folder}/{mode}", "w") as f:
                f.write(f"#!/bin/sh\nexec {sys.executable} -I {HERE}/mock_tee.py {mode} {folder}\n")
            os.chmod(f"{folder}/{mode}", 0o755)
        with open(folder + "/fpkey", "w") as f:
            f.write(f'#!/bin/sh\nFPKEY_TEST_DIR={folder} exec {PROGRAMS}/fpkey "$@"\n')
        os.chmod(folder + "/fpkey", 0o755)
        os.symlink("records", folder + "/keyring")
        if accounts:
            os.symlink(accounts, folder + "/shadow")
        self.log = open(folder + "/log", "ab")
        self.keyd = self.fpd = None
        self.start_keyd()
        self.start_fpd()

    def start_keyd(self):
        before = len(self.logged())
        self.keyd = subprocess.Popen([PROGRAMS + "/fpkeyd"], env=self.env, stderr=self.log)
        assert wait_for(lambda: b"KeyMint" in self.logged()[before:], 15), self.logged()

    def stop_keyd(self):
        self.keyd.kill()
        self.keyd.wait()
        os.unlink(self.dir + "/key-socket")

    def start_fpd(self):
        """The real service. Only its paths, its accounts and the sensor program differ."""
        with open(self.dir + "/seat", "w") as f:    # the user of the test is in front of the screen
            f.write(f"ACTIVE_UID={os.getuid()}\n")
        with open(HERE + "/../host/fpd") as f:
            src = f.read()
        i = src.index('            ["/usr/sbin/chroot"')
        src = src[:i] + f'            ["{self.dir}/sensor"],' + src[src.index("\n", i):]
        for old, new in (('BASE = "/var/lib/tb375fc-fp"', f'BASE = "{self.dir}"'),
                         ('"/run/tb375fc-fp/socket"', f'"{self.dir}/fpd-socket"'),
                         ('"/run/systemd/seats/seat0"', f'"{self.dir}/seat"'),
                         ('"/run/tb375fc-fp-keyring/socket"', f'"{self.dir}/key-socket"'),
                         ('"/usr/local/libexec/tb375fc-fp/fpkey"', f'"{self.dir}/fpkey"'),
                         ('SHADOW = "/etc/shadow"', f'SHADOW = "{self.dir}/shadow"'),
                         # the test is the settings program; it types no password
                         ('"/usr/bin/bunt-settings"', repr(os.path.realpath(sys.executable))),
                         ('"/usr/local/libexec/tb375fc-fp/fppass"', '"/usr/bin/sleep"'),
                         ("[FPPASS, user, str(PROVING", '[FPPASS, "60"] or [FPPASS, user, str(PROVING'),
                         ("PEOPLE = range(1000, 60000)", "PEOPLE = range(1, 70000)"),
                         ('GREETER = "_greetd"', f'GREETER = "{self.greeter}"'),
                         ("allowed = {0}", f"allowed = {{0, {os.geteuid()}}}"),
                         ('pwd.getpwnam("tb375fc-fp")', "pwd.getpwuid(os.getuid())")):
            assert src.count(old) == 1, old
            src = src.replace(old, new)
        with open(self.dir + "/fpd", "w") as f:
            f.write(src)
        self.fpd = subprocess.Popen([sys.executable, "-I", self.dir + "/fpd"], stderr=self.log)
        assert wait_for(lambda: os.path.exists(self.dir + "/fpd-socket")), self.logged()

    def close(self):
        for p in (self.fpd, self.keyd):
            p.kill()
            p.wait()
        self.log.close()

    def logged(self):
        with open(self.dir + "/log", "rb") as f:
            return f.read()

    def commands(self):
        try:
            with open(self.dir + "/commands") as f:
                return f.read().split("\n")[:-1]
        except FileNotFoundError:
            return []

    def fault(self, text):
        with open(self.dir + "/fault.new", "w") as f:
            f.write(text)
        os.replace(self.dir + "/fault.new", self.dir + "/fault")

    def tee(self, **change):
        with open(self.dir + "/tee.json") as f:
            state = json.load(f)
        state.update(change)
        with open(self.dir + "/tee.new", "w") as f:
            json.dump(state, f)
        os.replace(self.dir + "/tee.new", self.dir + "/tee.json")
        return state

    # --- people
    def scan(self, op="verify", user=None, more=""):
        """A client that waits for a finger. Returns when the sensor is on."""
        before = len(self.commands())
        c = Client(self.dir + "/fpd-socket", f"{op} {user or self.user}{more}")
        c.first = c.read()
        if c.first == "scan":
            c.armed = wait_for(lambda: any(x.startswith("sensor auth") for x in self.commands()[before:]), 6)
            c.number = "sensor auth N" in self.commands()[before:]
        return c

    def touch(self, event):
        with open(self.dir + "/touch", "w") as f:
            f.write(event + "\n")

    def match(self, event="finger 7"):
        """The login screen scans and a finger comes. Returns whether the scan had a number."""
        c = self.scan()
        assert c.first == "scan" and c.armed, c.first
        self.touch(event)
        answer = c.read()
        c.close()
        assert answer == "match", answer
        return c.number

    def ask(self, request):
        """One request to fpkeyd, all of its answers."""
        c = Client(self.dir + "/key-socket", request)
        lines = []
        while True:
            try:
                line = c.read()
            except ConnectionResetError:
                line = ""
            if not line:
                c.close()
                return lines
            lines.append(line)

    def take(self):
        answer = self.ask("take " + self.user)
        if len(answer) == 1 and answer[0].startswith("secret "):
            return bytes.fromhex(answer[0][7:]).decode()
        assert answer == ["no secret"], answer
        return None

    def enable(self, password, touches=("finger 7", "finger 7")):
        """The real command, with fingers. Returns what it prints."""
        p = subprocess.Popen([PROGRAMS + "/fpkey", "enable"], env={**self.env, "SUDO_USER": self.user},
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log, text=True)
        before = len(self.commands())
        p.stdin.write(password + "\n")
        p.stdin.close()
        for n, event in enumerate(touches):
            wait_for(lambda: self.commands()[before:].count("sensor auth N") > n or p.poll() is not None, 40)
            if p.poll() is not None:
                break
            self.touch(event)
        out = p.stdout.read()
        p.stdout.close()
        p.wait()
        return out

    def status(self):
        return self.ask("status " + self.user)[0]
