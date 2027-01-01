"""fpd, fpkeyd and fpkey together, with a pretend sensor and KeyMint. No root, PAM or tablet needed.
FPKEY_PROGRAMS is the folder with the test programs (make check-keyring)."""
import contextlib
import crypt_shadow
import json
import os
import pwd
import random
import shutil
import signal
import socket
import stat
import subprocess
import tempfile
import threading
import time
import unittest
import check
import probe
import window
from simulator import Client, PROGRAMS, Tablet, wait_for

ME = pwd.getpwuid(os.getuid()).pw_name
OLD, NEW = "correct horse battery", "neues Paßwort 2"


class Keyring(unittest.TestCase):
    hold = finger = None

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="fpkey-")
        self.addCleanup(shutil.rmtree, self.dir)
        self.passwd(OLD)
        self.t = Tablet(self.dir, ME, ME, hold=self.hold, finger=self.finger)
        self.addCleanup(self.t.close)

    def tearDown(self):
        log = self.t.logged()
        self.assertIsNone(self.t.fpd.poll(), log)
        self.assertIsNone(self.t.keyd.poll(), log)
        self.assertNotIn(b"Sanitizer", log)
        self.assertNotIn(b"Traceback", log)
        for secret in (OLD, NEW, OLD.encode().hex(), NEW.encode().hex()):
            self.assertNotIn(secret.encode(), log)
        self.assertNotRegex(log, rb"[0-9a-f]{40}")      # no token, key or password in any form

    def passwd(self, password):
        with open(self.dir + "/shadow.new", "w") as f:
            f.write(f"someone:*:1::::::\n{ME}:{crypt_shadow.hash(password)}:1::::::\n")
        os.replace(self.dir + "/shadow.new", self.dir + "/shadow")

    def enabled(self):
        out = self.t.enable(OLD)
        self.assertIn("Enabled.", out, self.t.logged())

    def refresh(self, password):
        self.assertEqual(self.t.ask(f"refresh {ME} {password.encode().hex()}"), ["ok"])

    def wants(self):
        c = Client(self.dir + "/key-socket", "wants " + ME)
        try:
            return c.read()
        finally:
            c.close()


class Normal(Keyring):
    def test_enable_then_one_touch(self):
        self.assertEqual(self.t.status(), "Off.")
        self.assertFalse(self.t.match())                # nothing is sealed: a scan as before
        self.assertIsNone(self.t.take())
        self.enabled()
        info = os.stat(self.t.record)
        self.assertEqual((stat.S_IMODE(info.st_mode), info.st_uid), (0o600, os.getuid()))
        self.assertEqual(stat.S_IMODE(os.stat(self.dir + "/records").st_mode), 0o700)
        with open(self.t.record, "rb") as f:
            self.assertNotIn(OLD.encode(), f.read())
        self.assertTrue(self.t.status().startswith("On:"))
        self.assertIsNone(self.t.take())                # the test touches of "enable" give nothing
        before = len(self.t.commands())
        self.assertTrue(self.t.match())
        self.assertEqual(self.t.take(), OLD)
        self.assertIsNone(self.t.take())                # once
        self.assertEqual(self.t.commands()[before:],
                         ["keymint begin", "sensor auth N", "keymint unwrap"])  # one scan, one touch
        self.t.stop_keyd()                              # a restart keeps it
        self.t.start_keyd()
        self.assertTrue(self.t.match())
        self.assertEqual(self.t.take(), OLD)
        self.assertEqual(self.t.ask("disable " + ME), ["Off."])
        self.assertFalse(os.path.exists(self.t.record))
        self.assertFalse(self.t.match())

    def test_missed_touch_and_strange_finger(self):
        self.enabled()
        c = self.t.scan()
        self.t.touch("nomatch")
        self.assertEqual(c.read(), "nomatch")
        before = len(self.t.commands())
        self.t.touch("finger 9")                        # a stored finger of nobody
        self.assertEqual(c.read(), "nomatch")
        self.assertIsNone(self.t.take())
        self.assertTrue(wait_for(lambda: "sensor auth N" in self.t.commands()[before:]))
        self.t.touch("finger 7")
        self.assertEqual(c.read(), "match")
        self.assertEqual(self.t.take(), OLD)

    def test_enable_failures(self):
        self.assertIn("not right", self.t.enable("wrong"))
        self.assertIn("No password", self.t.enable(""))
        self.assertIn("No password", self.t.enable("x" * 513))
        self.assertEqual([x for x in self.t.commands() if x.startswith("sensor auth")], [])
        self.assertIn("no valid token", self.t.enable(OLD, ("finger 7", "replay")))
        self.t.fault("new -10")
        self.assertIn("did not make a key", self.t.enable(OLD))
        self.t.fault("unwrap -1000")
        self.assertIn("did not open", self.t.enable(OLD))
        self.t.fault("")
        self.assertEqual(self.t.status(), "Off.")
        self.assertFalse(os.path.exists(self.t.record))
        self.assertEqual(self.t.ask("link " + ME), ["no secret"])       # only while "enable" runs
        first = Client(self.dir + "/key-socket", f"enable {ME} {OLD.encode().hex()}")
        self.assertEqual(first.read(), "touch")
        self.assertEqual(self.t.ask(f"enable {ME} {OLD.encode().hex()}"), ['failed Another "enable" is running.'])
        first.close()
        self.enabled()

    def test_sleep_and_newer_request(self):
        self.enabled()
        c = self.t.scan()
        before = len(self.t.commands())
        self.t.fpd.send_signal(signal.SIGUSR1)
        self.assertTrue(wait_for(lambda: "keymint abort" in self.t.commands()[before:]))
        before = len(self.t.commands())
        self.t.fpd.send_signal(signal.SIGUSR2)
        self.assertTrue(wait_for(lambda: "sensor auth N" in self.t.commands()[before:]))
        newer = self.t.scan()
        self.assertEqual(c.read(), "busy")
        self.assertTrue(newer.number)
        self.t.touch("finger 7")
        self.assertEqual(newer.read(), "match")
        self.assertEqual(self.t.take(), OLD)
        newer = self.t.scan()
        newer.close()                                   # the login screen goes away
        time.sleep(0.2)
        self.t.touch("finger 7")
        self.assertIsNone(self.t.take())

    def test_no_secret_in_the_open(self):
        """Command lines, environments, core dumps, swap."""
        self.enabled()
        self.t.match()
        limits = open(f"/proc/{self.t.keyd.pid}/limits").read()
        self.assertRegex(limits, r"Max core file size +0 +0 ")
        locked = int(open(f"/proc/{self.t.keyd.pid}/status").read().split("VmLck:")[1].split()[0])
        if os.getuid() == 0 and b"no mlock" not in self.t.logged():
            self.assertGreater(locked, 0)
        for pid in filter(str.isdigit, os.listdir("/proc")):
            if int(pid) == os.getpid():
                continue
            for name in ("cmdline", "environ"):
                try:
                    with open(f"/proc/{pid}/{name}", "rb") as f:
                        text = f.read()
                except OSError:
                    continue
                self.assertNotIn(OLD.encode(), text)
                self.assertNotIn(OLD.encode().hex().encode(), text)
        self.assertEqual(self.t.take(), OLD)


class SeveralUsers(Keyring):
    """The login screen takes the finger of any user, but the scan has the number of one."""
    OTHER = "daemon"

    def login(self, finger):
        c = self.t.scan("identify")
        self.assertTrue(c.number)
        self.t.touch(finger)
        return c.read()

    def two_users(self):
        self.t.fpd.kill()
        self.t.fpd.wait()
        os.unlink(self.dir + "/fpd-socket")
        with open(self.dir + "/fingers.json", "w") as f:
            json.dump({"7": ME, "9": self.OTHER}, f)
        with open(self.dir + "/shadow", "a") as f:
            f.write(f"{self.OTHER}:{crypt_shadow.hash(NEW)}:1::::::\n")
        os.unlink(self.dir + "/tries.json") if os.path.exists(self.dir + "/tries.json") else None
        self.t.start_fpd()

    def test_the_finger_of_another_user_opens_nothing(self):
        self.two_users()
        self.enabled()
        before = len(self.t.commands())
        self.assertEqual(self.login("finger 9"), "match " + self.OTHER)
        self.assertIsNone(self.t.take())                # not for the shown user
        self.assertEqual(self.t.ask("take " + self.OTHER), ["no secret"])       # and not for the other
        self.assertNotIn("keymint unwrap", self.t.commands()[before:])
        self.assertTrue(wait_for(lambda: "keymint abort" in self.t.commands()[before:]))
        self.assertEqual(self.login("finger 7"), "match " + ME)
        self.assertEqual(self.t.ask("take " + self.OTHER), ["no secret"])
        self.assertEqual(self.t.take(), OLD)

    def test_one_more_touch_for_the_user_of_the_finger(self):
        """A login screen that can ask for it, and the other user seems to have a sealed password."""
        self.two_users()
        self.enabled()
        shutil.copy(self.t.record, f"{self.dir}/records/{pwd.getpwnam(self.OTHER).pw_uid}")
        before = len(self.t.commands())
        c = self.t.scan("identify", more=" again")
        self.assertTrue(c.number)
        self.t.touch("finger 9")
        self.assertEqual(c.read(), "again " + self.OTHER)
        self.assertEqual(c.read(), "")
        self.assertEqual(self.t.ask("take " + self.OTHER), ["no secret"])
        self.assertIsNone(self.t.take())
        self.assertNotIn("keymint unwrap", self.t.commands()[before:])
        c = self.t.scan("identify", self.OTHER, " again")       # the record is a copy, so it has no number
        self.assertFalse(c.number)
        self.t.touch("finger 9")
        self.assertEqual(c.read(), "match " + self.OTHER)       # a fault locks nobody out
        self.assertEqual(self.t.ask("take " + self.OTHER), ["no secret"])
        c = self.t.scan("identify", more=" again")
        self.t.touch("finger 7")
        self.assertEqual(c.read(), "match " + ME)
        self.assertEqual(self.t.take(), OLD)


class Relay(Keyring):
    """keyring USER on, from the settings program: the real fpkey between fpd and fpkeyd."""
    def ask(self, password=OLD):
        c = Client(self.dir + "/fpd-socket", f"keyring {ME} on")
        self.assertEqual(c.read(), "password")
        c.sock.sendall(password.encode() + b"\n")
        return c

    def touch(self, event):
        before = len(self.t.commands())
        wait_for(lambda: (self.t.commands() or [""])[-1].startswith("sensor auth"))
        self.t.touch(event)
        return before

    def test_two_touches(self):
        c = self.ask()
        self.assertEqual(c.read(), "touch 1")
        self.touch("nomatch")
        self.assertEqual(c.read(), "nomatch")
        self.touch("finger 7")
        self.assertEqual(c.read(), "touch 2")
        time.sleep(0.3)
        self.touch("finger 7")
        self.assertEqual([c.read(), c.read()], ["ok", ""])
        self.assertTrue(self.t.match())
        self.assertEqual(self.t.take(), OLD)
        c = Client(self.dir + "/fpd-socket", f"keyring {ME} off")
        self.assertEqual(c.read(), "ok")
        self.assertEqual(self.t.status(), "Off.")

    def test_wrong_password(self):
        for i in range(5):
            self.assertEqual(self.ask("wrong").read(), "wrong")
        self.assertRegex(Client(self.dir + "/fpd-socket", f"keyring {ME} on").read(), "^wait (59|60)$")
        self.assertEqual([x for x in self.t.commands() if x.startswith("sensor auth")], [])

    def test_the_client_goes_away(self):
        c = self.ask()
        self.assertEqual(c.read(), "touch 1")
        self.assertTrue(wait_for(lambda: (self.t.commands() or [""])[-1].startswith("sensor auth")))
        c.close()
        self.assertTrue(wait_for(lambda: self.t.commands()[-1] == "sensor cancel"), self.t.commands())
        c = self.ask()                                  # it is free again
        self.assertEqual(c.read(), "touch 1")
        c.close()

    def test_blocked_and_no_service(self):
        c = self.ask()
        self.assertEqual(c.read(), "touch 1")
        for i in range(4):
            self.touch("nomatch")
            self.assertEqual(c.read(), "nomatch")
        self.touch("nomatch")
        self.assertEqual([c.read(), c.read()], ["blocked", "error"])
        self.t.stop_keyd()
        self.assertEqual(Client(self.dir + "/fpd-socket", f"keyring {ME} on").read(), "error")
        self.t.start_keyd()


class Refused(Keyring):
    def test_replay(self):
        self.enabled()
        self.assertTrue(self.t.match())
        self.assertEqual(self.t.take(), OLD)
        self.assertTrue(self.t.match("replay"))         # the same token on a new operation
        self.assertIsNone(self.t.take())
        self.assertIn(b"the match does not belong to this scan", self.t.logged())
        self.assertTrue(self.t.match())                 # nothing broke
        self.assertEqual(self.t.take(), OLD)

    def test_replay_that_only_keymint_can_see(self):
        """The host check looks at the number. With the number changed, the signature is wrong: -26."""
        self.enabled()
        self.t.match()
        self.t.take()
        self.t.stop_keyd()
        self.t.start_keyd()
        c = Client(self.dir + "/key-socket", "begin " + ME)
        number = int(c.read().split()[1])
        real = random.randbytes(32)
        body = b"\0" + number.to_bytes(8, "little") + (17).to_bytes(8, "little") + \
            self.t.tee()["auth"].to_bytes(8, "little") + b"\0\0\0\2" + b"\1" * 8
        c.sock.sendall(b"finish " + (body + real).hex().encode() + b"\n")
        self.assertEqual(c.read(), "")
        self.assertIsNone(self.t.take())
        self.assertIn(b"(-26, token refused)", self.t.logged())
        self.assertTrue(self.t.status().startswith("On:"))      # one bad token does not switch it off

    def test_new_finger(self):
        self.enabled()
        c = Client(self.dir + "/fpd-socket", "enroll " + ME)
        self.assertEqual(c.read(), "scan")
        self.assertTrue(wait_for(lambda: self.t.commands()[-1] == "sensor enroll"))
        self.t.touch("finger 11")
        self.assertEqual([c.read(), c.read()], ["progress 1", "enrolled 11"])
        self.assertTrue(wait_for(lambda: self.t.status().startswith("Waiting: a finger was added")), self.t.status())
        for finger in ("finger 11", "finger 7"):        # both log in, without the keyring
            self.assertFalse(self.t.match(finger))
            self.assertIsNone(self.t.take())
        self.refresh(OLD)                               # a login with the password
        self.assertTrue(self.t.match("finger 11"))
        self.assertEqual(self.t.take(), OLD)

    def test_new_finger_behind_our_back(self):
        """Somebody else's system added a finger, and put our old file back afterwards."""
        self.enabled()
        with open(self.t.record, "rb") as f:
            old = f.read()
        self.t.tee(auth=12345, fingers=[7, 9, 11])
        self.assertTrue(self.t.match())
        self.assertIsNone(self.t.take())
        self.assertTrue(self.t.status().startswith("Off: the fingers changed"))
        self.assertLess(os.stat(self.t.record).st_size, 100)    # the sealed password is gone
        self.assertFalse(self.t.match())
        with open(self.t.record, "wb") as f:
            f.write(old)
        # The host check is only for the message. KeyMint refuses too, also with a changed file
        with open(self.t.record, "r+b") as f:
            f.seek(16)
            f.write((12345).to_bytes(8, "little"))
        self.assertTrue(self.t.match())
        self.assertIsNone(self.t.take())
        self.assertIn(b"(-26, token refused)", self.t.logged())

    def test_bad_files(self):
        self.enabled()
        with open(self.t.record, "rb") as f:
            good = f.read()

        def put(data):
            if os.path.lexists(self.t.record):
                os.unlink(self.t.record)
            with open(os.open(self.t.record, os.O_WRONLY | os.O_CREAT, 0o600), "wb") as f:
                f.write(data)
        for data in (b"", good[:30], good[:60], good[:-1], good + b"x", b"x" * 100000, bytes(len(good))):
            put(data)
            self.assertFalse(self.t.match())
            self.assertIsNone(self.t.take())
            self.assertIn("damaged", self.t.status())
        put(good[:-300] + bytes([good[-300] ^ 1]) + good[-299:])        # the password part
        self.assertTrue(self.t.match())
        self.assertIsNone(self.t.take())
        put(good)
        os.chmod(self.t.record, 0o644)
        self.assertFalse(self.t.match())
        os.chmod(self.t.record, 0o600)
        os.rename(self.t.record, self.dir + "/elsewhere")
        os.symlink(self.dir + "/elsewhere", self.t.record)
        self.assertFalse(self.t.match())
        put(good)
        if os.getuid() == 0:
            os.chown(self.t.record, 65534, 0)
            self.assertFalse(self.t.match())
            os.chown(self.t.record, 0, 0)
        os.chmod(self.dir + "/records", 0o755)
        self.assertFalse(self.t.match())
        os.chmod(self.dir + "/records", 0o700)
        self.assertTrue(self.t.match())
        self.assertEqual(self.t.take(), OLD)

    def test_garbage_on_the_socket(self):
        self.enabled()
        random.seed(3)
        words = ["begin", "link", "finish", "take", "wants", "refresh", "enable", "disable", "status",
                 "enrolled", ME, "root", "nobody-here", "00", "zz", "f" * 138, "a" * 1025, " ", "\0", ""]
        for i in range(300):
            line = " ".join(random.choice(words) for _ in range(random.randrange(5)))
            if line.startswith(("disable", "enrolled")):
                continue
            s = socket.socket(socket.AF_UNIX)
            s.connect(self.dir + "/key-socket")
            s.settimeout(10)
            s.sendall(line.encode() + b"\n" * (i % 3))
            s.close()
        for data in (b"x" * 5000, b"begin " + ME.encode() + b"\nbegin " + ME.encode() + b"\n"):
            s = socket.socket(socket.AF_UNIX)
            s.connect(self.dir + "/key-socket")
            try:
                s.sendall(data)
            except OSError:
                pass
            s.close()
        self.assertTrue(self.t.match())
        self.assertEqual(self.t.take(), OLD)


class Broken(Keyring):
    def login(self, seconds):
        """A match works within the time, and there is no secret."""
        start = time.monotonic()
        number = self.t.match()
        self.assertIsNone(self.t.take())
        self.assertLess(time.monotonic() - start, seconds)
        return number

    def test_keymint_hangs(self):
        self.enabled()
        self.t.fault("begin hang")
        self.assertFalse(self.login(7))                 # fpd waits 2 s, KeyMint gets 3 s
        self.assertIn(b"KeyMint does not answer", self.t.logged())
        self.t.fault("unwrap hang")
        time.sleep(0.4)
        self.assertTrue(self.login(6))
        self.t.fault("start hang")
        time.sleep(0.4)
        self.assertFalse(self.login(8))
        self.t.fault("")
        time.sleep(0.4)
        self.assertTrue(self.t.match())                 # it comes back by itself
        self.assertEqual(self.t.take(), OLD)

    def test_keymint_dies(self):
        self.enabled()
        self.t.fault("begin exit")
        self.assertFalse(self.login(2))
        self.t.fault("start exit")
        self.assertFalse(self.login(2))
        self.t.fault("begin -1000")
        time.sleep(0.4)
        self.assertFalse(self.login(3))
        self.assertTrue(self.t.status().startswith("On"))
        self.t.fault("")
        self.assertTrue(self.t.match())

    def test_no_service(self):
        self.enabled()
        c = self.t.scan()
        self.t.stop_keyd()
        self.t.touch("finger 7")                        # it stops in the middle of a scan
        self.assertEqual(c.read(), "match")
        c = self.t.scan()
        self.assertFalse(c.number)
        self.t.touch("finger 7")
        self.assertEqual(c.read(), "match")
        self.assertIn("does not run", subprocess.run(
            [PROGRAMS + "/fpkey", "status"], env=self.t.env, stdout=subprocess.PIPE, text=True).stdout)
        self.t.start_keyd()

    def test_plain_sensor_program(self):
        """A new run of ../install.sh put the sensor program without numbers back."""
        self.enabled()
        self.t.fault("auth stock")
        c = self.t.scan()
        self.assertTrue(wait_for(lambda: self.t.commands()[-1] == "sensor auth", 4))
        self.t.touch("finger 7")
        self.assertEqual(c.read(), "match")
        self.assertIsNone(self.t.take())
        self.assertIn(b"run keyring/install.sh again", self.t.logged())
        self.assertFalse(self.t.match())

    def test_key_lost(self):
        """KeyMint refuses the key: a reset of the secure world, or a new Android version."""
        for code in (-33, -62):
            self.enabled()
            self.t.fault(f"begin {code}")
            self.assertFalse(self.login(2))
            self.t.fault("")
            self.assertTrue(self.t.status().startswith("Waiting"), f"{self.t.status()} {self.t.logged()}")
            self.assertEqual(self.wants(), "yes")
            self.refresh(OLD)
            self.assertEqual(self.wants(), "no")
            self.assertTrue(self.t.match())
            self.assertEqual(self.t.take(), OLD)


class Changed(Broken):
    test_keymint_hangs = test_keymint_dies = test_no_service = test_plain_sensor_program = test_key_lost = None

    def test_password_changed(self):
        self.assertEqual(self.wants(), "no")            # not enabled: PAM keeps the password to itself
        self.refresh(OLD)
        self.assertFalse(os.path.exists(self.t.record))
        self.enabled()
        self.assertEqual(self.wants(), "no")
        before = os.stat(self.t.record).st_ino
        self.refresh(OLD)
        self.assertEqual(os.stat(self.t.record).st_ino, before)         # nothing to do
        self.passwd(NEW)
        self.assertEqual(self.wants(), "yes")
        self.assertFalse(self.t.match())                # the old password is not offered
        self.assertIsNone(self.t.take())
        self.assertTrue(self.t.status().startswith("Waiting"))
        self.refresh(OLD)                               # not the password now
        self.assertEqual(self.wants(), "yes")
        self.t.fault("new -10")
        self.refresh(NEW)
        self.assertEqual(self.wants(), "yes")           # tries again at the next login
        self.t.fault("")
        self.refresh(NEW)
        self.assertEqual(self.wants(), "no")
        self.assertTrue(self.t.match())
        self.assertEqual(self.t.take(), NEW)


class NewFinger(Keyring):
    """A new finger ends the key. The password that allowed it is sealed again, without one more touch."""
    OTHER = "daemon"
    finger = 3000

    def secret(self, password):
        return password.encode().hex()

    def enroll(self, finger, user=ME):
        before, known = len(self.t.commands()), self.t.logged().count(b"the new finger is known")
        c = Client(self.dir + "/fpd-socket", "enroll " + user)
        self.assertEqual(c.read(), "scan")
        self.assertTrue(wait_for(lambda: "sensor enroll" in self.t.commands()[before:]))
        self.t.touch(f"finger {finger}")
        self.assertEqual((c.read(), c.read()), ("progress 1", f"enrolled {finger}"))
        self.assertTrue(wait_for(lambda: self.t.logged().count(b"the new finger is known") > known))
        c.close()

    def opens(self, password, finger="finger 7"):
        self.assertTrue(self.t.match(finger))
        self.assertEqual(self.t.take(), password)

    def test_the_password_that_allowed_it(self):
        self.enabled()
        self.assertEqual(self.t.ask(f"hold {ME} {self.secret('wrong')}"), ["no"])
        self.assertEqual(self.t.ask(f"hold {ME} {self.secret(OLD)}"), ["ok"])
        scans = [x for x in self.t.commands() if x.startswith("sensor auth N")]
        self.enroll(11)
        self.assertTrue(self.t.status().startswith("On:"), self.t.logged())
        self.assertEqual([x for x in self.t.commands() if x.startswith("sensor auth N")], scans)        # no touch for it
        self.opens(OLD)
        self.opens(OLD, "finger 11")
        self.enroll(12)                                 # it was good for one finger
        self.assertTrue(self.t.status().startswith("Waiting"), f"{self.t.status()} {self.t.logged()}")
        self.assertFalse(self.t.match())
        self.refresh(OLD)                               # one login with the password
        self.opens(OLD, "finger 12")

    def test_an_old_finger_that_allowed_it(self):
        self.enabled()
        before = len(self.t.commands())
        c = Client(self.dir + "/fpd-socket", "add " + ME)           # as the settings program
        self.assertEqual((c.read(), c.read()), ("password", "finger"))
        self.assertTrue(wait_for(lambda: "sensor auth N" in self.t.commands()[before:]))
        self.t.touch("finger 7")
        self.assertEqual(c.read(), "scan")
        self.assertIsNone(self.t.take())                # not for a login
        self.assertTrue(wait_for(lambda: "sensor enroll" in self.t.commands()[before:]))
        self.t.touch("finger 11")
        self.assertEqual((c.read(), c.read()), ("progress 1", "enrolled 11"))
        self.assertTrue(wait_for(lambda: self.t.status().startswith("On:")), self.t.logged())
        self.opens(OLD, "finger 11")

    def test_the_first_finger_after_the_first_login(self):
        self.assertEqual(self.wants(), "no")
        self.t.ask("first " + ME)
        self.assertEqual(self.wants(), "yes")
        self.refresh("wrong")                           # ends it
        self.enroll(11)
        self.assertEqual(self.t.status(), "Off.")
        self.t.ask("first " + ME)
        self.refresh(OLD)
        self.assertEqual(self.wants(), "no")
        self.assertFalse(os.path.exists(self.t.record))
        self.enroll(12)
        self.assertTrue(self.t.status().startswith("On:"), self.t.logged())
        self.opens(OLD)

    def test_nothing_stays(self):
        self.enabled()
        self.t.ask(f"hold {ME} {self.secret(OLD)}")
        self.t.ask("forget")
        self.enroll(11)
        self.assertTrue(self.t.status().startswith("Waiting"))
        self.t.ask("disable " + ME)
        self.t.ask("first " + ME)
        self.refresh(OLD)
        self.t.ask("forget")
        self.enroll(12)
        self.assertEqual(self.t.status(), "Off.")
        self.t.ask(f"hold {ME} {self.secret(OLD)}")
        time.sleep(3.1)
        self.enroll(13)
        self.assertEqual(self.t.status(), "Off.")       # the time is over
        self.t.ask(f"hold {ME} {self.secret(OLD)}")
        self.passwd(NEW)
        self.enroll(14)
        self.assertEqual(self.t.status(), "Off.")       # not the password now

    def test_a_finger_of_another_user(self):
        with open(self.dir + "/shadow", "a") as f:
            f.write(f"{self.OTHER}:{crypt_shadow.hash(NEW)}:1::::::\n")
        self.enabled()
        self.t.ask(f"hold {ME} {self.secret(OLD)}")
        self.enroll(11, self.OTHER)                     # the held password is not for this one
        self.assertTrue(self.t.status().startswith("Waiting"))
        self.assertEqual(self.t.ask("status " + self.OTHER), ["Off."])
        self.refresh(OLD)
        self.opens(OLD)

    def test_no_id_or_no_key(self):
        for fault in ("auth-id stock", "auth-id 0"):
            self.enabled()
            self.t.ask(f"hold {ME} {self.secret(OLD)}")
            self.t.fault(fault)
            self.enroll(random.randrange(20, 9999))
            self.assertTrue(self.t.status().startswith("Off:"), fault)
            self.t.fault("")
            self.assertFalse(self.t.match())            # the login works, without the keyring
        self.enabled()
        self.t.ask(f"hold {ME} {self.secret(OLD)}")
        self.t.fault("new -10")
        self.enroll(12)
        self.assertTrue(self.t.status().startswith("Waiting"), f"{self.t.status()} {self.t.logged()}")
        self.t.fault("")
        self.refresh(OLD)
        self.opens(OLD)

    def test_a_false_id_opens_nothing(self):
        self.enabled()
        self.t.ask(f"hold {ME} {self.secret(OLD)}")
        self.enroll(11)
        self.t.tee(auth=99)                             # a finger that nobody told: as from a thief
        self.assertTrue(self.t.match())
        self.assertIsNone(self.t.take())
        self.assertTrue(self.t.status().startswith("Off:"))
        self.refresh(OLD)
        self.assertTrue(self.t.status().startswith("Off:"))     # the password alone does not make a new one


class Timing(Keyring):
    hold = 700

    def test_the_secret_expires(self):
        self.enabled()
        self.t.match()
        time.sleep(1)
        self.assertIsNone(self.t.take())
        self.t.match()
        self.assertEqual(self.t.take(), OLD)

    def test_many_at_once(self):
        self.enabled()
        c = self.t.scan()
        got = []
        crowd = [threading.Thread(target=lambda: got.append(self.t.take())) for _ in range(5)]
        for x in crowd:                                 # they came before the match: they wait
            x.start()
        time.sleep(0.3)
        self.assertEqual(got, [])
        self.t.touch("finger 7")
        self.assertEqual(c.read(), "match")
        for x in crowd:
            x.join()
        self.assertEqual(sorted(got, key=str), [None] * 4 + [OLD])      # one gets it
        c = self.t.scan()
        start = time.monotonic()                        # no match: nobody waits long
        self.assertIsNone(self.t.take())
        self.assertLess(time.monotonic() - start, 4)
        self.t.touch("finger 7")
        self.assertEqual(c.read(), "match")


class Attended(unittest.TestCase):
    """The programs for the tablet, probe.py and check.py, against the pretend secure world. That
    also shows that it behaves as the real one did in the attended test."""
    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="fpkey-")
        self.addCleanup(shutil.rmtree, self.dir)
        self.tee = {"secret": "00" * 32, "user": 17, "auth": 23, "fingers": [7]}
        self.write()
        os.mkfifo(self.dir + "/touch")
        self.said = []
        self.finger = "finger 7"
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        self.km, self.fp = (stack.enter_context(self.helper(mode)) for mode in ("keymint", "sensor"))
        for name, value in (("STATE", self.dir + "/state.json"), ("boot", lambda: self.booted)):
            self.addCleanup(setattr, check, name, getattr(check, name))
            setattr(check, name, value)
        self.booted = "first"

    def write(self):
        with open(self.dir + "/tee.json", "w") as f:
            json.dump(self.tee, f)

    @contextlib.contextmanager
    def helper(self, mode):
        here = os.path.dirname(os.path.abspath(__file__))
        with subprocess.Popen(["python3", "-I", here + "/mock_tee.py", mode, self.dir],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE) as p:
            channel = probe.Channel(p)
            self.assertEqual(channel.read(time.monotonic() + 10), [b"ready"])
            yield channel
            p.kill()

    def report(self, text):
        """Each prompt gets its finger, as soon as the sensor is on."""
        self.said.append(text)
        if text.startswith(("Touch", "Lift", "Now touch")):
            finger = "finger 11" if "NEW" in text else self.finger

            def touch():
                before = self.scans
                wait_for(lambda: self.count() > before)
                self.scans += 1
                with open(self.dir + "/touch", "w") as f:
                    f.write(finger + "\n")
            self.scans = self.count()
            threading.Thread(target=touch).start()

    def count(self):
        try:
            with open(self.dir + "/commands") as f:
                return f.read().count("sensor auth")
        except FileNotFoundError:
            return 0

    def test_probe(self):
        probe.trial(self.fp, self.km, self.report)      # ends with the replay: -26
        self.assertEqual(self.said[-1], "KeyMint rejected the previous token for a new challenge.")

    def test_checks(self):
        def fails(run, text):
            with self.assertRaisesRegex(probe.Failure, text):
                run(self.fp, self.km, self.report)
        fails(check.reopen, "save first")
        check.save(self.fp, self.km, self.report)
        self.assertEqual(os.stat(check.STATE).st_mode & 0o777, 0o600)
        fails(check.save, "saved key already")
        fails(check.reopen, "still the boot")
        fails(check.refused, "open first")
        self.booted = "second"
        check.reopen(self.fp, self.km, self.report)
        self.assertFalse(check.result(self.said.append))
        self.tee["fingers"].append(11)                  # a secure world that keeps its ID
        self.write()
        fails(check.refused, "A thief could add a finger")
        self.assertFalse(check.result(self.said.append))
        self.tee["auth"] = 24
        self.write()
        check.refused(self.fp, self.km, self.report)
        self.assertTrue(check.result(self.said.append))

    def later(self, seconds):
        """The clock of the pretend secure world is the real one, so its window is 1 second here."""
        time.sleep(min(seconds, 1.2))

    def test_window(self):
        def run():
            return window.trial(self.fp, self.km, self.report, self.later)

        def fault(text):
            with open(self.dir + "/fault", "w") as f:
                f.write(text)
        self.addCleanup(setattr, window, "WINDOW", window.WINDOW)
        window.WINDOW = 1
        self.assertTrue(run())
        self.assertIn("YES, and it is the right one", " ".join(self.said))
        self.assertIn("PASSED", self.said[-1])
        fault("auth-id 0")                              # a sensor that does not tell its ID
        self.said.clear()
        self.assertFalse(run())
        self.assertIn("the sensor tells none", " ".join(self.said))
        self.assertIn("PASSED", self.said[-1])
        fault("window -38")
        with self.assertRaisesRegex(probe.Failure, "NO: KeyMint makes no key.*error 2 -38"):
            run()
        fault("open -28")
        with self.assertRaisesRegex(probe.Failure, "another answer than -26"):
            run()
        fault("open -26")
        with self.assertRaisesRegex(probe.Failure, "did not open key 1"):
            run()
        fault("none 0")
        window.WINDOW = 60                              # a window that does not end
        with self.assertRaisesRegex(probe.Failure, "FAILED: an old touch opens the key"):
            run()
        for line in self.said:
            self.assertNotRegex(line, "[0-9a-f]{16}")


if __name__ == "__main__":
    unittest.main(warnings="ignore")
