#!/usr/bin/python3
"""Test of tb375fc-gps with an invented receiver, on a private D-Bus. No root, no GPS, about 15 s. A "second" of the service is 0.02 s.

  gps/service/test.py [name of a test]...
"""
import concurrent.futures, functools, os, re, socket, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.realpath(__file__))
if "GPS_TEST_BUS" not in os.environ:
    # Each test has its own bus and process, four at a time
    os.environ["GPS_TEST_BUS"] = "1"
    names = sys.argv[1:] or re.findall(r"^def (test_\w+)", open(__file__).read(), re.M)

    def one(n):
        t = time.time()
        p = subprocess.run(["dbus-run-session", "--", sys.executable, __file__, n], capture_output=True, text=True, timeout=60)
        print(f"BAD  {n}\n{p.stderr[-1500:]}" if p.returncode else f"ok   {n} {time.time() - t:.1f} s", flush=True)
        return p.returncode != 0
    bad = sum(concurrent.futures.ThreadPoolExecutor(4).map(one, names))
    print(f"{len(names)} tests, {bad} bad")
    sys.exit(bool(bad))
import gi
from gi.repository import Gio, GLib

SECOND = 0.02
# Reads its orders from a file: "fix", "nofix", "silent", "exit 10". Invented place: 10 N 20 E. It notes its starts and good ends.
FAKE = r'''
import functools, os, select, sys, time
d = sys.argv[1]
note = lambda s: open(d + "/notes", "a").write(s + "\n")
line = lambda b: "$%s*%02X\r\n" % (b, functools.reduce(lambda x, y: x ^ y, b.encode(), 0))
note("start")
os.write(1, b"noise of the library\n [without a line end] x:0 ")
n = 0
while True:
    order = open(d + "/order").read().split()
    if order[0] == "exit":
        note("exit"); sys.exit(int(order[1]))
    if order[0] != "silent":
        q, a, m = ("1", "A", "4.2") if order[0] == "fix" else ("0", "V", "9999999.9")
        if len(order) > 1: m = order[1]
        t = "%06d.000" % n; n += 1
        g = line(f"GNGGA,{t},1000.0000,N,02000.0000,E,{q},12,0.8,100.0,M,0.0,M,,"); r = line(f"GNRMC,{t},{a},1000.0000,N,02000.0000,E,0.0,0.0,010126,,,{a}")
        if order[0] == "broken": g = g.replace("1000", "1100")
        out = (g + line("GNGSA,A,3") + r + line(f"GNACCURACY,{m},1.0,1.0,1.0")).encode()
        os.write(1, out[:50]); os.write(1, out[50:])
    if select.select([0], [], [], 0.02)[0]:
        note("stop"); time.sleep(0.02); sys.exit(0)
'''


class Run:
    def __init__(self, enabled=None, order="fix", uid=None, device=True):
        self.tmp = tempfile.TemporaryDirectory()
        self.d = d = self.tmp.name
        open(f"{d}/fake.py", "w").write(FAKE)
        open(f"{d}/seat", "w").write(f"ACTIVE=c2\nACTIVE_UID={os.getuid() if uid is None else uid}\n")
        if device:
            open(f"{d}/device", "w")
        if enabled is not None:
            open(f"{d}/enabled", "w").write(f"{enabled}\n")
        self.order(order)
        self.listener = socket.socket(socket.AF_UNIX)
        self.listener.bind(f"{d}/sock")
        self.listener.listen()
        self.bus = Gio.bus_get_sync(Gio.BusType.SESSION)
        self.launch()

    def launch(self):
        env = dict(os.environ, LISTEN_FDS="1", GPS_DEVICE=f"{self.d}/device", GPS_RECEIVER=f"{sys.executable} {self.d}/fake.py {self.d}",
                   STATE_DIRECTORY=f"{self.d}:{self.d}/data", GPS_SEAT=f"{self.d}/seat", GPS_SECOND=str(SECOND))
        fd = self.listener.fileno()
        self.err = open(f"{self.d}/err", "a")
        self.p = subprocess.Popen([sys.executable, "-c", "import os,sys; os.dup2(int(sys.argv[1]), 3); os.execv(sys.argv[2], sys.argv[2:])", str(fd), f"{HERE}/tb375fc-gps"],
                                  env=env, pass_fds=[fd, 3], stderr=self.err)
        until(lambda: self.call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner", GLib.Variant("(s)", ("org.buntos.Location1",))))

    def order(self, o):
        open(f"{self.d}/order.new", "w").write(o)
        os.replace(f"{self.d}/order.new", f"{self.d}/order")

    def call(self, *a):
        return (self.bus.call_sync(*a, None, 0, 2000, None).unpack() or (None,))[0]

    def get(self, name):
        return self.call("org.buntos.Location1", "/org/buntos/Location1", "org.freedesktop.DBus.Properties", "Get", GLib.Variant("(ss)", ("org.buntos.Location1", name)))

    def do(self, method, kind, value):
        return self.call("org.buntos.Location1", "/org/buntos/Location1", "org.buntos.Location1", method, GLib.Variant(f"({kind})", (value,)))

    def app(self):
        c = socket.socket(socket.AF_UNIX)
        c.connect(f"{self.d}/sock")
        c.settimeout(0.5)
        return c

    def state(self, s):
        until(lambda: self.get("State") == s, lambda: f"state is {self.get('State')}, not {s}")

    def notes(self):
        try:
            return open(f"{self.d}/notes").read().split()
        except OSError:
            return []

    def log(self):
        return open(f"{self.d}/err").read()

    def close(self):
        self.p.kill()
        self.p.wait()


def until(f, why=lambda: "too late", seconds=3):
    end = time.time() + seconds
    while time.time() < end:
        if f():
            return
        time.sleep(0.005)
    raise AssertionError(why())


def silent(c, seconds):
    c.settimeout(seconds)
    try:
        got = c.recv(4096)
        raise AssertionError(f"got {got!r}" if got else "closed")
    except TimeoutError:
        c.settimeout(0.5)


def check(line):
    body, sum = line[1:].split(b"*")
    assert functools.reduce(lambda a, b: a ^ b, body, 0) == int(sum, 16), line
    return body.decode().split(",")


def test_off_at_first_and_asks():
    r = Run()
    assert r.get("Available") is True and r.get("Enabled") is False and r.get("State") == "off"
    c = r.app()
    r.state("asking")
    silent(c, 0.3)
    assert r.notes() == []
    c.close()
    r.state("off")
    return r


def test_on_gives_positions():
    r = Run(enabled=1)
    assert r.get("State") == "idle" and r.notes() == []
    c = r.app()
    r.state("fix")
    lines = c.recv(4096).split(b"\r\n")
    gga, rmc = check(lines[0]), check(lines[1])
    assert gga[0] == "GNGGA" and gga[2:6] == ["1000.0000", "N", "02000.0000", "E"] and gga[8] == "4.0", gga
    assert rmc[0] == "GNRMC" and rmc[1] == gga[1] and rmc[2] == "A", rmc
    return r


def test_accuracy():
    r = Run(enabled=1, order="fix 60.0")
    c = r.app()
    assert check(c.recv(4096).split(b"\r\n")[0])[8] == "8.0"
    return r


def test_no_fix_and_broken_lines_give_nothing():
    r = Run(enabled=1, order="nofix")
    c = r.app()
    r.state("searching")
    silent(c, 0.2)
    r.order("broken")
    silent(c, 0.2)
    r.order("fix")
    assert c.recv(4096)
    r.order("nofix")
    r.state("searching")
    return r


def test_linger_and_second_app():
    r = Run(enabled=1)
    c = r.app()
    r.state("fix")
    c.close()
    time.sleep(5 * SECOND)
    assert r.get("State") == "fix"
    c = r.app()
    time.sleep(40 * SECOND)
    assert r.notes() == ["start"] and r.get("State") == "fix"
    c.close()
    time.sleep(24 * SECOND)
    assert r.notes() == ["start"]
    until(lambda: r.notes() == ["start", "stop"])
    r.state("idle")
    until(lambda: r.p.poll() == 0, lambda: f"exit {r.p.poll()}")
    return r


def test_once():
    r = Run()
    c = r.app()
    r.state("asking")
    r.do("Answer", "s", "once")
    assert c.recv(4096) and r.get("Enabled") is False
    c.close()
    time.sleep(5 * SECOND)
    c = r.app()
    assert c.recv(4096)
    c.close()
    until(lambda: r.p.poll() == 3, lambda: f"exit {r.p.poll()}")
    assert r.notes() == ["start", "stop"]
    r.launch()
    c = r.app()
    r.state("asking")
    return r


def test_answer_on_is_kept():
    r = Run()
    c = r.app()
    r.state("asking")
    r.do("Answer", "s", "on")
    assert c.recv(4096) and r.get("Enabled") is True and open(f"{r.d}/enabled").read() == "1\n"
    return r


def test_later():
    r = Run()
    c = r.app()
    r.state("asking")
    r.do("Answer", "s", "later")
    r.state("refused")
    silent(c, 0.2)
    c.close()
    r.state("off")
    c = r.app()
    r.state("refused")
    time.sleep(120 * SECOND)
    assert r.p.poll() is None, "it must remember the answer"
    time.sleep(500 * SECOND)
    assert r.get("State") == "refused", "no second question for the same app"
    c.close()
    r.state("off")
    c = r.app()
    r.state("asking")
    r.do("Answer", "s", "later")
    r.do("SetEnabled", "b", True)
    assert c.recv(4096)
    return r


def test_answer_after_the_app_has_gone():
    r = Run()
    r.app().close()
    r.state("off")
    r.do("Answer", "s", "once")
    c = r.app()
    r.state("asking")
    return r


def test_switch_off():
    r = Run(enabled=1)
    c = r.app()
    r.state("fix")
    c.recv(4096)
    r.do("SetEnabled", "b", False)
    until(lambda: r.p.poll() == 3, lambda: f"exit {r.p.poll()}")
    assert r.notes() == ["start", "stop"] and open(f"{r.d}/enabled").read() == "0\n"
    return r


def test_switch_off_without_a_position():
    r = Run(enabled=1, order="nofix")
    c = r.app()
    r.state("searching")
    until(lambda: r.notes() == ["start"])
    r.do("SetEnabled", "b", False)
    until(lambda: r.notes() == ["start", "stop"])
    r.state("refused")
    silent(c, 0.3)
    return r


def test_sleep_and_faults():
    r = Run(enabled=1)
    c = r.app()
    r.state("fix")
    r.order("exit 10")
    until(lambda: r.notes()[-1] == "exit")
    r.state("searching")
    until(lambda: r.notes().count("start") >= 4, seconds=4)
    r.order("fix")
    r.state("fix")
    r.order("silent")
    until(lambda: "silent" in r.log())
    r.order("fix")
    r.state("searching")
    r.state("fix")
    assert c.recv(4096)
    c.close()
    return r


def test_gone_while_it_waits_for_a_retry():
    r = Run(enabled=1, order="exit 11")
    c = r.app()
    until(lambda: r.notes().count("exit") >= 2)
    c.close()
    time.sleep(35 * SECOND)
    n = len(r.notes())
    time.sleep(20 * SECOND)
    assert len(r.notes()) == n
    until(lambda: r.p.poll() == 0)
    return r


def test_no_device():
    r = Run(device=False)
    c = r.app()
    r.state("unavailable")
    r.do("SetEnabled", "b", True)
    r.state("unavailable")
    assert r.get("Available") is False
    silent(c, 0.1)
    assert r.notes() == []
    return r


def test_only_the_user_in_front():
    r = Run(uid=os.getuid() + 1)
    c = r.app()
    r.state("asking")
    for a in (("SetEnabled", "b", True), ("Answer", "s", "once")):
        try:
            r.do(*a)
            raise AssertionError("allowed")
        except GLib.Error as e:
            assert "AccessDenied" in e.message, e
    r.state("asking")
    return r


def test_the_receiver_ends_with_the_service():
    r = Run(enabled=1)
    c = r.app()
    r.state("fix")
    r.p.kill()
    until(lambda: r.notes()[-1:] == ["stop"], lambda: r.notes())
    return r


def test_signals_and_log():
    r = Run(enabled=1)
    seen = []
    r.bus.signal_subscribe("org.buntos.Location1", "org.freedesktop.DBus.Properties", "PropertiesChanged", None, None, 0,
                           lambda *a: seen.append(a[5].unpack()[1]["State"]))
    c = r.app()
    r.state("fix")
    c.close()
    r.state("idle")
    while GLib.MainContext.default().iteration(False):
        pass
    assert seen == ["searching", "fix", "searching", "idle"] or seen == ["searching", "fix", "idle"], seen
    until(lambda: "status" in r.log())
    text = r.log()
    assert "positions, status 0" in text and "1000.0" not in text and "2000.0" not in text and "Traceback" not in text, text
    return r


if len(sys.argv) == 2:
    r = globals()[sys.argv[1]]()
    r.close()
    if "Traceback" in r.log():
        sys.exit(r.log())
