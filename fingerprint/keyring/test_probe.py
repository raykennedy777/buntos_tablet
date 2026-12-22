"""No sensor, vendor processes, files with keys, root or PAM needed."""
import contextlib
import io
import os
import struct
import subprocess
import time
import unittest
from unittest.mock import Mock
import probe


def token(op, user=17, auth=23):
    return struct.pack("<BQQQ", 0, op, user, auth) + struct.pack(">IQ", 2, 2345) + b"x" * 32


class Trial(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.key = os.fdopen(os.memfd_create("test-only"), "w+b")
        cls.addClassCleanup(cls.key.close)
        cls.filename = f"/proc/self/fd/{cls.key.fileno()}"
        cls.cert = subprocess.check_output(
            ["openssl", "req", "-newkey", "rsa:2048", "-nodes", "-x509", "-subj", "/CN=test",
             "-keyout", cls.filename, "-outform", "DER"],
            pass_fds=(cls.key.fileno(),), stderr=subprocess.DEVNULL)

    def setUp(self):
        self.fp = Mock()
        self.fp.scan.side_effect = lambda op: (7, token(op))
        self.km = Mock()
        self.km.exchange.side_effect = [
            [b"key", b"abab", self.cert.hex().encode()], [b"challenge", b"345"],
            [b"same"], [b"challenge", b"456"], [b"error", b"2", b"-26"]]
        self.reports = []

    def run_trial(self):
        probe.trial(self.fp, self.km, self.reports.append)

    def test_round_trip(self):
        self.run_trial()
        new, begin, finish, again, replay = [c.args[0] for c in self.km.exchange.call_args_list]
        self.assertEqual(new, b"new 23")
        self.assertEqual(begin, b"begin abab")
        self.assertEqual(again, begin)
        self.assertTrue(finish == replay)
        verb, hat, cipher, test = finish.split()
        self.assertEqual(verb, b"finish")
        self.assertTrue(probe.binary(hat) == token(345))
        decrypted = subprocess.check_output(
            ["openssl", "pkeyutl", "-decrypt", "-inkey", self.filename, *probe.OAEP],
            input=probe.binary(cipher), pass_fds=(self.key.fileno(),))
        self.assertTrue(len(decrypted) == 32 and decrypted == probe.binary(test))
        for field in (hat, cipher, test, self.cert.hex().encode()):
            self.assertFalse(field.decode() in str(self.reports))

    def test_no_distinct_id(self):
        for auth in (0, 17):
            self.fp.scan.side_effect = lambda op: (7, token(op, auth=auth))
            with self.assertRaises(probe.Failure):
                self.run_trial()
            self.km.exchange.assert_not_called()

    def test_changed_identity_or_stale_challenge(self):
        for second in [(8, token(345)), (7, token(345, auth=24)), (7, token(345, user=18)),
                       (7, token(346))]:
            self.setUp()
            self.fp.scan.side_effect = lambda op: second if op == 345 else (7, token(op))
            with self.assertRaises(probe.Failure):
                self.run_trial()
            self.assertEqual(self.km.exchange.call_count, 2)

    def test_no_false_pass(self):
        for idx, response in [(0, [b"error"]), (0, [b"key", b"00", b"00"]),
                              (1, [b"challenge", b"0"]), (2, [b"error", b"2", b"-26"]),
                              (3, [b"challenge", b"345"]), (4, [b"same"]),
                              (4, [b"error", b"1", b"-26"]), (4, [])]:
            self.setUp()
            replies = list(self.km.exchange.side_effect)
            replies[idx] = response
            self.km.exchange.side_effect = replies
            with self.assertRaises(probe.Failure):
                self.run_trial()


class Protocol(unittest.TestCase):
    def test_fields(self):
        op = 2**64 - 1
        good = token(op, user=0)
        self.assertEqual(probe.identity(good, op), (0, 23))
        for bad in [good[:-1], good + b"x", b"\1" + good[1:], token(1),
                    good[:25] + struct.pack(">I", 1) + good[29:],
                    good[:29] + bytes(8) + good[37:], good[:37] + bytes(32)]:
            with self.assertRaises(probe.Failure):
                probe.identity(bad, op)
        for raw in (b"", b"0", b"-12", b"18446744073709551616"):
            with self.assertRaises(probe.Failure):
                probe.number(raw)
        for raw in (b"", b"ab1", b"gg", b"a b!", b"00" * 8193):
            with self.assertRaises(probe.Failure):
                probe.binary(raw)

    def test_missed_touch_does_not_end_scan(self):
        channel = probe.Channel(Mock())
        channel.read = Mock(side_effect=[[b"nomatch"], [b"match", b"7", token(123).hex().encode()]])
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(channel.scan(123), (7, token(123)))
        channel.proc.stdin.write.assert_called_once_with(b"auth 123\n")

    def test_failed_scans(self):
        for events, reason in [([[b"nomatch"]] * 3, "Three"), ([[b"hal-error", b"1"]], "Sensor"),
                               ([[b"error", b"1"]], "command"), ([], "Unexpected")]:
            channel = probe.Channel(Mock())
            channel.read = Mock(side_effect=events or [[]])
            with contextlib.redirect_stdout(io.StringIO()), self.assertRaisesRegex(probe.Failure, reason):
                channel.scan(123)

    def test_pipe(self):
        with contextlib.ExitStack() as stack:
            r, w = os.pipe()
            reader = stack.enter_context(os.fdopen(r, "rb"))
            writer = stack.enter_context(os.fdopen(w, "wb"))
            proc = Mock(stdin=io.BytesIO(), stdout=reader)
            channel = probe.Channel(proc)
            writer.write(b"ok\nacquired 0\nmatch 7 " + token(123).hex().encode() + b"\nhal-error 1\n")
            writer.flush()
            self.assertEqual(channel.scan(123), (7, token(123)))
            self.assertEqual(proc.stdin.getvalue(), b"auth 123\n")
            with self.assertRaises(probe.Failure):
                channel.scan(234)
            with self.assertRaisesRegex(probe.Failure, "Timeout"):
                channel.read(time.monotonic() + 0.01)
            writer.close()
            with self.assertRaisesRegex(probe.Failure, "stopped"):
                channel.read(time.monotonic() + 1)


if __name__ == "__main__":
    unittest.main()
