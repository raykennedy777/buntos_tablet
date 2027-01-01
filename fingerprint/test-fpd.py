"""Runs host/fpd with a simulated sensor and checks the rules. Linux, no root.

In the test build a caller says who it is with a first word "@NAME ", because one test account
cannot connect as different users. The rest is the real file: only paths, account files and the
number of seconds differ. fppass and fpkey are pretended here; test-host.sh runs the real ones.

  test-fpd.py             all parts at the same time
  test-fpd.py PART        one part, with all of its checks"""
import atexit, json, os, shutil, signal, socket, struct, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
UID = {"root": 0, "_greetd": 990, "ann": 1001, "bob": 1002, "eve": 1003, "svc": 200}    # ann: administrator
d = tempfile.mkdtemp()
bad, n = [], 0


def eq(a, b, what):
    global n
    n += 1
    bad.append(a != b)
    print("ok  " if a == b else "FAIL", what, "" if a == b else f"{a!r} != {b!r}", flush=True)


def write(name, text, mode=0o644):
    with open(f"{d}/{name}.new", "w") as f:
        f.write(text)
    os.chmod(f"{d}/{name}.new", mode)
    os.replace(f"{d}/{name}.new", f"{d}/{name}")


def people(locked=(), expired=(), **uids):
    write("shadow", "".join(f"{u}:{'!' * (u in locked)}$y$hash:1:0:99999:7::{'9' * (u in expired)}:\n" for u in uids))
    write("passwd", "".join(f"{u}:x:{i}:{i}::/:/bin/sh\n" for u, i in uids.items()))


def fingers(new=None):
    if new is not None:
        write("fingers.json", json.dumps(new))
    return json.load(open(d + "/fingers.json"))


def owners():
    return {f: v and v["user"] for f, v in fingers().items()}


SENSOR = f'''#!/usr/bin/python3
import sys, os, threading, time
print("ready", flush=True)
def ev():
    while True:
        for l in open("{d}/ev"): print(l, end="", flush=True)
threading.Thread(target=ev, daemon=True).start()
for l in sys.stdin:
    if l != "auth-id\\n": open("{d}/cmd", "a").write(l)
    elif os.path.exists("{d}/no-id"): print("error -22", flush=True); continue
    else: print("auth-id 4711", flush=True)
    if l == "cancel\\n" and os.path.exists("{d}/slow"): time.sleep(.6)
    print("ok", flush=True)
'''
# reads the password as the real ones do, byte by byte. "slow-" passwords take a second to check
HELPER = f'''#!/usr/bin/python3
import os, sys, time, select
def byte():
    if not select.select([0], [], [], 6 if "120" in sys.argv else 3)[0]: sys.exit(2)
    return os.read(0, 1) or sys.exit(2)
p = b""
while (b := byte()) != b"\\n": p += b
p = p.decode()
open("{d}/checked", "a").write(" ".join(sys.argv[1:]) + "\\n")
if p.startswith("slow-"): time.sleep(1); p = p[5:]
if p == "broken": sys.exit(3)
if p == "killed": os.kill(os.getpid(), 14)
sys.exit(p != "pw-" + sys.argv[2 if sys.argv[1] == "relay" else 1])
'''


def build():
    src = open(HERE + "/host/fpd").read()

    def put(old, new):
        nonlocal src
        assert src.count(old) == 1, old
        src = src.replace(old, new)
    put('BASE = "/var/lib/tb375fc-fp"', f'BASE = "{d}"')
    put('"/run/tb375fc-fp/socket"', f'"{d}/s"')
    put('"/run/tb375fc-fp-keyring/socket"', f'"{d}/k"')
    put('PASSWD = "/etc/passwd"', f'PASSWD = "{d}/passwd"')
    put('"/usr/local/libexec/tb375fc-fp/fppass"', f'"{d}/helper"')
    put('"/usr/local/libexec/tb375fc-fp/fpkey"', f'"{d}/helper"')
    put('SHADOW = "/etc/shadow"', f'SHADOW = "{d}/shadow"')
    put('"/run/systemd/seats/seat0"', f'"{d}/seat"')
    put('PROC = "/proc"', f'PROC = "{d}/proc"')
    put('"/sys/class/input", "/dev/input"', f'"{d}/input", "{d}/dev"')
    put('SCREENS, LIGHTS = "/sys/class/drm", "/sys/class/backlight"', f'SCREENS, LIGHTS = "{d}/drm", "{d}/light"')
    # a FIFO knows no ioctl: the mask is written down, and a file says which key is down
    put("fcntl.ioctl(self.files[-1], 0x40104593, struct.pack(", f'open("{d}/masks", "a").write(f"{{kind}} {{bits.raw.hex().rstrip(chr(48))}}\\n"); (lambda *a: 0)(struct.pack(')
    put("fcntl.ioctl(f, 0x80604518, keys)", f'keys[116 // 8] |= os.path.exists("{d}/down") << 116 % 8')
    put("\nHOLD = .5 ", "\nHOLD = .3 ")
    put("\nRIVAL = 10 ", "\nRIVAL = 1 ")
    put("\nFIRST = 600 ", "\nFIRST = 3 ")
    put("\nSHOWN = 2 ", "\nSHOWN = .6 ")
    put("\nREFUSED = 10 ", "\nREFUSED = 1 ")
    put("\nPAUSE = 60 ", "\nPAUSE = 2 ")
    put("MAX_PAUSE = 3600", "MAX_PAUSE = 3")
    i = src.index('            ["/usr/sbin/chroot"')
    src = src[:i] + f'            ["{d}/sensor"],' + src[src.index("\n", i):]
    # the pretended accounts, and who the caller says it is
    put('if __name__ == "__main__":', f'''
real_on_screen = on_screen
def on_screen(uid):
    return real_on_screen(uid) if os.path.exists("{d}/seat") else True
class User:
    def __init__(self, name, uid):
        self.pw_name, self.pw_uid, self.pw_gid = name, uid, uid
class pwd:
    @staticmethod
    def getpwnam(name):
        if name == "tb375fc-fp": name = "root"
        if "\\0" in name: raise ValueError("embedded null byte")
        return User(name, accounts()[name])
    @staticmethod
    def getpwuid(uid):
        return next((User(n, u) for n, u in accounts().items() if u == uid), None) or {{}}[uid]
def administrator(uid):
    return str(uid) in open("{d}/admins").read().split()
class TestService(Service):
    @staticmethod
    def stranger(uid):
        return False                # the real caller is the user of the test. test-host.sh tests it
    def client_ready(self, c):
        if c.op is None and not hasattr(c, "says"):
            c.says = b""
            while not c.says.endswith(b" "):
                byte = c.conn.recv(1)
                if not byte: return self.drop(c)
                c.says += byte
            c.uid = int(c.says[1:])
        super().client_ready(c)
Service = TestService
if __name__ == "__main__":''')
    write("fpd", src)


class C:
    def __init__(self, who, q, end="\n"):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.settimeout(8)
        self.s.connect(d + "/s")
        self.s.sendall(f"@{UID[who]} {q}{end}".encode())
        self.b = b""

    def r(self, seconds=8):
        """The next line. "": the connection ended, or nothing came"""
        self.s.settimeout(seconds)
        try:
            while b"\n" not in self.b:
                more = self.s.recv(4096)
                if not more:
                    break
                self.b += more
        except (ConnectionResetError, TimeoutError):
            return ""
        line, _, self.b = self.b.partition(b"\n")
        return line.decode().strip()

    def rest(self):
        lines = []
        while line := self.r():
            lines.append(line)
        return lines

    def say(self, text):
        self.s.sendall(text.encode() + b"\n")

    def close(self):
        self.s.close()


def excepthook(*e):
    if p:
        print(log())
    sys.__excepthook__(*e)


sys.excepthook = excepthook


def one(who, q):
    c = C(who, q)
    a = c.r()
    c.close()
    if a == "password":
        time.sleep(.2)          # the helper sees that nobody is there and ends
    return a


def ask(who, q, password):
    """A request with a password. All answers after the question."""
    c = C(who, q)
    a = c.r()
    if a != "password":
        return [a]
    c.say(password)
    return c.rest()


def begin(who, q, password=None):
    """An enrolment that has the sensor."""
    c = C(who, q)
    if c.r() == "password":
        c.say(password or "pw-" + who)
        assert c.r() == "scan"
    time.sleep(.25)
    return c


def touch(e):
    with open(d + "/ev", "w") as f:
        f.write(e + "\n")
    time.sleep(.08)


def cmds():
    try:
        return open(d + "/cmd").read().split("\n")[:-1]
    except FileNotFoundError:
        return []


def log():
    return open(d + "/log").read()


p = None


@atexit.register
def end():
    if p:
        p.kill()
    shutil.rmtree(d)


def start():
    global p
    p = subprocess.Popen([sys.executable, d + "/fpd"], stderr=open(d + "/log", "a"))
    for _ in range(100):
        if os.path.exists(d + "/s") or p.poll() is not None:
            break
        time.sleep(.05)
    time.sleep(.2)


def stop():
    p.kill()
    p.wait()
    if os.path.exists(d + "/s"):
        os.unlink(d + "/s")


ANN = {"7": {"user": "ann", "uid": 1001, "name": ""}}
BOB = {"12": {"user": "bob", "uid": 1002, "name": ""}}
BOTH = ANN | BOB
EVE = {str(i): {"user": "eve", "uid": 1003, "name": ""} for i in range(20, 25)}


def old_file():
    """The first version of the file"""
    eq(fingers()["7"], {"user": "ann", "uid": 1001, "name": ""}, "the old file gets the new form")
    time.sleep(.2)
    eq((owners(), cmds()), ({"7": "ann"}, ["remove 3"]), "a finger of an account that is gone goes at the start")
    stop(); start(); c = C("_greetd", "identify"); c.r(); time.sleep(.2); touch("match 7"); eq(c.r(), "match ann", "after another start its users can still log in with a finger")


def scan():
    """The scan, as before"""
    c = C("ann", "verify ann"); eq(c.r(), "scan", "verify starts"); time.sleep(.2); eq(cmds()[-1], "auth", "sensor armed")
    touch("match 7"); eq(c.r(), "match", "own finger matches"); eq(c.r(), "", "connection ends")
    c = begin("ann", "verify ann"); touch("match 9"); eq(c.r(), "nomatch", "a finger of nobody does not match"); c.close(); time.sleep(.2); eq(cmds()[-1], "cancel", "close cancels")
    a = C("ann", "verify ann"); a.r(); b = C("ann", "verify ann"); eq(a.r(), "busy", "newest request wins"); eq(b.r(), "scan", "new one scans"); time.sleep(.3)
    touch("hal-error 5"); touch("match 7"); eq(b.r(), "match", "error of the old cancel is ignored")
    c = C("ann", "verify ann"); c.r(); time.sleep(.2); p.send_signal(signal.SIGUSR1); time.sleep(.2); eq(cmds()[-1], "cancel", "sleep stops the scan")
    k = len(cmds()); touch("hal-error 5"); time.sleep(.2); eq(len(cmds()), k, "no scan while asleep"); p.send_signal(signal.SIGUSR2); time.sleep(.3); eq(cmds()[-1], "auth", "scan again after sleep"); touch("match 7"); eq(c.r(), "match", "match after sleep")
    c = C("ann", "verify ann"); c.r(); time.sleep(.2)
    for i in range(4):
        touch("nomatch"); eq(c.r(), "nomatch", f"failure {i + 1}")
    touch("nomatch"); eq(c.r(), "blocked", "fifth failure blocks"); eq(one("ann", "verify ann"), "blocked", "stays blocked")
    eq(one("ann", "password ann"), "ok", "password clears"); c = C("ann", "verify ann"); eq(c.r(), "scan", "scan again"); c.close()
    eq(one("root", "claim ann"), "no", "no grant without a match of the login screen")
    c = C("_greetd", "verify ann"); c.r(); time.sleep(.2); touch("match 7"); c.r()
    eq(one("root", "claim ann"), "yes", "grant after a match"); eq(one("root", "claim ann"), "no", "grant works once")


def rights():
    """Who may do what"""
    for q in ("claim ann", "enroll ann", "remove ann 1", "link ann", "sync"):
        eq(one("ann", q), "denied", q.split()[0] + " needs root, also for an administrator")
    for who in ("bob", "svc", "_greetd"):
        for q in ("add ann", "delete ann 7", "fingers ann", "name ann 7 x", "keyring ann on", "keyring ann off"):
            eq(one(who, q), "denied", f"{who}: {q}")
    for q in ("add root", "add svc", "add no-such", "fingers root", "keyring bob on"):
        eq(one("ann", q), "denied", "an administrator: " + q)
    eq(one("bob", "verify ann"), "denied", "another user")
    eq(one("_greetd", "add bob"), "denied", "the login screen cannot add a finger")
    for q in ("", "nonsense", "nonsense ann", "delete ann", "delete ann 99", "delete ann 7 8", "name ann 7", "name ann 99 x", "keyring ann", "keyring ann maybe"):
        eq(one("ann", q) in ("denied", "error"), True, f"refused: {q!r}")
    for q in ("verify an\0n", "add \0", "\0", "remove ann ²", "fingers " + "é" * 60, "x" * 5000):
        C("ann", q).close(); C("root", q).close(); time.sleep(.05)
    time.sleep(.3); eq(p.poll(), None, "strange requests do not end the service")
    eq(open(d + "/checked").read() if os.path.exists(d + "/checked") else "", "", "until now nobody was asked for a password")


def add():
    """Add a finger"""
    c = C("ann", "add ann Left thumb"); eq(c.r(), "password", "add asks for the password"); time.sleep(.3); eq("enroll" in cmds(), False, "the sensor waits for the password")
    c.say("wrong"); eq(c.rest(), ["wrong"], "a wrong password ends the request"); eq("enroll" in cmds(), False, "and starts nothing")
    c = begin("ann", "add ann Left  thumb\x07"); eq(cmds()[-1], "enroll", "the right one starts the enrolment")
    touch("progress 11 3"); eq(c.r(), "progress 3", "progress"); touch("acquired 5"); eq(c.r(), "acquired 5", "hint")
    touch("enrolled 11"); eq(c.rest(), ["enrolled 11"], "enrolled"); eq(fingers()["11"], {"user": "ann", "uid": 1001, "name": "Left thumb"}, "stored with its name")
    eq(cmds()[-1], "enroll-done", "enrolment closed")
    eq(open(d + "/checked").read().split("\n")[-2], "ann 10", "the check is for the caller, and the password is not on the command line")
    eq(C("ann", "fingers ann").rest(), ["max 5", "keyring none", "finger 1 7", "finger 2 11 Left thumb", "ok"], "fingers")
    eq(C("root", "list ann").rest(), ["finger 1 7", "finger 2 11 Left thumb", "ok"], "list")
    eq(one("ann", "add ann"), "password", "one password is for one finger")
    eq(one("ann", "name ann 11 " + "ü" * 60), "ok", "a new name"); eq(fingers()["11"]["name"], "ü" * 40, "with a limit")
    eq(ask("ann", "delete ann 11", "no"), ["wrong"], "delete needs the password too"); eq(owners()["11"], "ann", "nothing was deleted")
    eq(ask("ann", "delete ann 11", "pw-ann"), ["ok"], "delete"); time.sleep(.2); eq((owners(), cmds()[-1]), ({"7": "ann"}, "remove 11"), "deleted")
    c = begin("ann", "add ann"); k = len(cmds()); touch("hal-error 4"); eq(c.rest(), ["error 4"], "the sensor is full"); time.sleep(.2); eq(cmds()[k:], ["cancel", "enroll-done"], "and it is free again")


def one_password():
    """A match is not a password, and a password is not for later"""
    c = C("ann", "verify ann"); c.r(); time.sleep(.2); touch("match 7"); c.r()
    eq(one("ann", "add ann"), "password", "after a match the password is still necessary")
    c = C("ann", "add ann\npw-ann"); eq(c.rest(), ["error"], "a password before the question is refused")
    c = C("ann", "add ann"); c.r(); eq(one("ann", "add ann"), "busy", "one check at a time for each user"); c.close(); time.sleep(.3)


def administrator():
    """An administrator and another user"""
    c = begin("ann", "add bob"); touch("enrolled 12"); c.r(); eq(owners()["12"], "bob", "an administrator adds a finger for another user")
    eq(open(d + "/checked").read().split("\n")[-2], "ann 10", "with the administrator's own password")
    c = C("bob", "verify bob"); c.r(); time.sleep(.2); touch("match 7"); eq(c.r(), "nomatch", "a finger of ann does not open bob"); touch("match 12"); eq(c.r(), "match", "a finger of bob does")
    eq(one("bob", "delete bob 7"), "error", "bob cannot delete a finger of ann by its number")
    eq(ask("ann", "delete bob 12", "pw-bob"), ["wrong"], "the password of the other user is not enough")
    c = C("ann", "add bob"); c.r(); write("admins", ""); c.say("pw-ann"); eq(c.rest(), ["denied"], "no longer an administrator when the password came"); write("admins", "1001")


def stops():
    """The sheet closes, the system sleeps, the screen is locked"""
    c = begin("ann", "add ann"); k = len(cmds()); c.close(); time.sleep(.2); eq(cmds()[k:], ["cancel", "enroll-done"], "close stops the enrolment")
    touch("enrolled 13"); eq("13" in fingers(), False, "a finger that nobody waits for is not stored"); eq(cmds()[-1], "remove 13", "and the sensor forgets it")
    c = begin("ann", "add ann"); c.close(); c = C("ann", "add bob"); c.r(); c.say("pw-ann"); c.r(); touch("enrolled 13"); time.sleep(.2); eq("13" in owners() and owners()["13"], None, "a late finger is not for the next enrolment"); touch("progress 14 5"); eq(c.r(), "progress 5", "which goes on"); c.close(); time.sleep(.3)
    c = begin("ann", "add ann"); k = len(cmds()); p.send_signal(signal.SIGUSR1); eq(c.rest(), ["cancelled"], "sleep ends the enrolment"); p.send_signal(signal.SIGUSR2); time.sleep(.3)
    eq(cmds()[k:], ["cancel", "enroll-done"], "and it does not start again after the sleep")
    c = C("ann", "add ann"); c.r(); p.send_signal(signal.SIGUSR1); time.sleep(.1); p.send_signal(signal.SIGUSR2); time.sleep(.1); c.say("pw-ann"); eq(c.rest(), ["cancelled"], "a sleep during the password ends it too")
    c = begin("ann", "add ann"); v = C("ann", "verify ann"); eq((c.rest(), v.r()), (["cancelled"], "scan"), "the lock screen takes the sensor"); time.sleep(.3); touch("enrolled 14"); eq("14" in owners(), True, "a late finger waits for its removal"); eq(owners()["14"], None, "and belongs to nobody")
    touch("match 14"); eq(v.r(), "nomatch", "it opens nothing"); v.close(); time.sleep(.3); eq(("14" in fingers(), "remove 14" in cmds()), (False, True), "and goes when the sensor is free")
    c = begin("ann", "add ann"); eq((one("_greetd", "verify eve"), c.rest()), ("none", ["cancelled"]), "the login screen too, also for a user without a finger")
    c = begin("ann", "add ann"); eq(ask("bob", "add bob", "pw-bob"), ["busy"], "another enrolment waits"); c.close(); time.sleep(.2)
    c = begin("root", "enroll bob"); v = C("bob", "verify bob"); eq(c.rest(), ["cancelled"], "the same for the command of root"); v.close(); time.sleep(.2)


def too_many():
    """Too many"""
    eq(one("eve", "add eve"), "full", "five fingers for each user")
    crowd = [socket.socket(socket.AF_UNIX) for _ in range(40)]
    for s in crowd:
        s.connect(d + "/s")
    time.sleep(.3); eq(p.poll(), None, "many connections do not end the service")
    for s in crowd:
        s.close()
    time.sleep(.3)


def wrong_passwords():
    """Wrong passwords"""
    for i in range(4):
        eq(ask("bob", "add bob", "guess"), ["wrong"], f"wrong password {i + 1}")
    eq(one("bob", "password bob"), "ok", "the public request does not clear the count")
    c = C("bob", "delete bob 12"); c.r(); c.say("slow-guess"); c.close(); time.sleep(1.4)
    eq(one("bob", "add bob"), "wait 2", "the fifth counts, also when the client leaves before the answer")
    eq(one("bob", "delete bob 12").split()[0], "wait", "for each request with a password"); eq(one("ann", "add ann"), "password", "not for another user"); time.sleep(3.2)
    eq(ask("bob", "add bob", "killed"), ["wrong"], "a check that gets killed counts too"); eq(one("bob", "add bob"), "wait 3", "each other wrong one waits longer, up to a limit"); time.sleep(3.2)
    c = begin("bob", "add bob"); c.close(); eq(ask("bob", "add bob", "guess"), ["wrong"], "the right one clears the count"); eq(one("bob", "add bob"), "password", "so one wrong one is no wait"); time.sleep(.3)
    eq(ask("bob", "add bob", "broken"), ["error"], "an error of PAM is not a right password")
    c = C("bob", "add bob"); c.r(); eq(c.rest(), ["error"], "no password: the question ends"); eq(one("bob", "add bob"), "password", "and does not count")
    eq(one("ann", "fingers ann"), "max 5", "others are served meanwhile"); time.sleep(.3)


def keyring():
    """The keyring link"""
    s = socket.socket(socket.AF_UNIX); s.bind(d + "/k"); s.listen(50)
    def state(who): return C(who, "fingers " + who).rest()[1]
    eq(state("ann"), "keyring off", "keyring off")
    for byte, word in ((1, "on"), (2, "renew"), (3, "again")):
        open(d + "/keyring/1001", "wb").write(b"TBFPKEY1" + bytes([byte]) + b"x" * 60); eq(state("ann"), "keyring " + word, "keyring " + word)
    open(d + "/keyring/1001", "wb").write(b"TB"); eq(state("ann"), "keyring again", "a damaged record")
    eq(ask("ann", "keyring ann on", "guess"), ["wrong"], "keyring on needs the password"); eq(ask("ann", "keyring ann on", "pw-ann"), ["ok"], "keyring on")
    eq(open(d + "/checked").read().split("\n")[-2], "relay ann", "fpkey does it")
    eq(one("ann", "keyring ann off"), "ok", "keyring off needs none"); eq(os.listdir(d + "/keyring"), [], "the record is gone")
    for u in ("1001", "1003"):
        open(d + "/keyring/" + u, "wb").write(b"TBFPKEY1\1")
    s.setblocking(False)
    def heard():
        got = []
        while True:
            try:
                c, _ = s.accept(); c.setblocking(True); got.append(c.recv(99).decode().strip()); c.close()
            except BlockingIOError:
                return got
    def last(): return open(d + "/checked").read().split("\n")[-2]
    heard(); c = begin("ann", "add ann"); touch("enrolled 15"); c.r(); time.sleep(.2); eq((heard(), last()), (["enrolled ann 4711"], "ann 10 hold"), "a new finger: the keyring service hears the new ID, and had the password")
    open(d + "/no-id", "w").close(); c = begin("ann", "add ann"); touch("enrolled 16"); c.r(); time.sleep(.2); eq(heard(), ["enrolled"], "without an ID the link of all users ends"); os.unlink(d + "/no-id"); ask("ann", "delete ann 16", "pw-ann"); eq(last(), "ann 10", "delete gives no password to the keyring service")
    begin("ann", "add bob").close(); eq(last(), "ann 10", "nor does a finger for another user")
    os.rename(d + "/keyring/1001", d + "/off"); begin("ann", "add ann").close(); eq(last(), "ann 10", "nor one more finger of a user who switched it off"); os.rename(d + "/off", d + "/keyring/1001"); time.sleep(.3)
    heard(); begin("ann", "add ann").close(); time.sleep(.3); eq(heard(), ["forget"], "no finger came: the password goes")
    for f in ("7", "15"):
        eq("1001" in os.listdir(d + "/keyring"), True, "the record stays while there is a finger"); ask("ann", "delete ann " + f, "pw-ann")
    eq(os.listdir(d + "/keyring"), ["1003"], "without a finger there is no sealed password, and others keep theirs")
    eq(one("ann", "keyring ann on"), "error", "and no way to seal one")


def proof():
    """An old finger allows a new one, for the settings program only"""
    s = socket.socket(socket.AF_UNIX); s.bind(d + "/k"); s.listen(50); s.setblocking(False)
    def heard():
        got = []
        while True:
            try:
                c, _ = s.accept(); c.setblocking(True); got.append(c.recv(99).decode().strip()); c.close()
            except BlockingIOError:
                return got
    me = f"{d}/proc/{os.getpid()}"; os.makedirs(me)
    c = C("ann", "add ann"); eq((c.r(), c.r(1)), ("password", ""), "another program: only the password"); c.close(); time.sleep(.3)
    os.symlink("/usr/bin/bunt-settings", me + "/exe")
    def both(who, what):
        c = C(who, what); eq((c.r(), c.r()), ("password", "finger"), "both ways"); time.sleep(.25); return c
    k = len(cmds()); c = both("ann", "add ann Second"); eq(cmds()[k:], ["auth"], "the sensor waits for the old finger"); touch("match 12"); eq(c.r(), "nomatch", "the finger of another user does nothing")
    time.sleep(.2); touch("match 7"); eq(c.r(), "scan", "an old finger"); time.sleep(.3); eq("enroll" in cmds()[k:], False, "time to lift it"); time.sleep(1.6); eq(cmds()[-1], "enroll", "then the new one"); touch("enrolled 11"); eq(c.rest(), ["enrolled 11"], "stored"); eq(owners()["11"], "ann", "for ann")
    c = both("ann", "delete ann 11"); touch("match 7"); eq(c.rest(), ["ok"], "a finger allows to delete one"); eq(bool(owners().get("11")), False, "it is gone")
    c = both("ann", "add ann"); k = len(cmds()); c.say("pw-ann"); eq(c.r(), "scan", "the password works at the same time"); time.sleep(.2); eq(cmds()[k:], ["cancel", "enroll"], "and ends the other scan"); c.close(); time.sleep(.3)
    c = both("ann", "add ann"); c.say("wrong"); eq(c.rest(), ["wrong"], "a wrong one ends both"); time.sleep(.2); eq(cmds()[-1], "cancel", "no scan stays")
    c = both("ann", "add ann"); c.close(); time.sleep(.3); eq(cmds()[-1], "cancel", "a client that leaves too")
    c = both("ann", "add ann"); touch("match 7"); eq(c.r(), "scan", "first a finger"); c.close(); time.sleep(.3); c = C("ann", "add ann"); eq(c.r(), "password", "it is good for one request only"); c.r(); v = C("ann", "verify ann"); eq((v.r(), c.r()), ("scan", "typed"), "a lock screen takes the sensor: the password is left"); c.say("pw-ann"); eq(c.rest(), ["cancelled"], "but not for a new finger"); v.close(); time.sleep(.3)
    c = both("ann", "delete ann 7"); p.send_signal(signal.SIGUSR1); time.sleep(.2); p.send_signal(signal.SIGUSR2); time.sleep(.4); c.close(); time.sleep(.3); eq(owners().get("7"), "ann", "a sleep deletes nothing")
    c = both("ann", "add ann")
    for i in range(5): touch("nomatch"); eq(c.r(), "nomatch" if i < 4 else "typed", f"strange finger {i + 1}"); time.sleep(.2)
    c.close(); time.sleep(.3); c = C("ann", "add ann"); eq((c.r(), c.r(1)), ("password", ""), "after five only the password"); c.say("pw-ann"); eq(c.r(), "scan", "which works"); c.close(); time.sleep(.3)
    one("root", "password ann"); os.makedirs(d + "/keyring", exist_ok=True); open(d + "/keyring/1001", "wb").write(b"TBFPKEY1\1"); heard()
    c = C("ann", "add ann"); c.r(); c.r(); time.sleep(2.3); eq(heard(), ["prove ann"], "with the keyring link the scan opens the password"); touch("match 7"); c.r(); c.close(); time.sleep(.3); eq(heard(), ["forget"], "which goes when no finger comes")
    c = C("bob", "add ann"); eq(c.rest(), ["denied"], "bob for ann"); c = both("ann", "add bob"); time.sleep(.2); eq(heard(), [], "for another user it opens nothing"); touch("match 7"); eq(c.r(), "scan", "the finger of the administrator"); c.close()


def first():
    """The first finger after the first login"""
    s = socket.socket(socket.AF_UNIX); s.bind(d + "/k"); s.listen(50); s.setblocking(False)
    def heard():
        got = []
        while True:
            try:
                c, _ = s.accept(); c.setblocking(True); got.append(c.recv(99).decode().strip()); c.close()
            except BlockingIOError:
                return got
    def state(): return "first" in C("ann", "fingers ann").rest()
    def login():
        people(**{u: i for u, i in UID.items() if u != "ann"}); one("root", "sync"); people(**UID); heard()     # a new account
        eq((one("root", "password ann"), heard()), ("ok", ["first ann"]), "the first login with the password")
    eq(one("ann", "add ann"), "password", "before a login: the password"); time.sleep(.3); eq(one("ann", "password ann"), "ok", "the user says that there was a password"); eq((state(), heard()), (False, []), "that is no login")
    login(); eq((state(), "first" in C("ann", "fingers bob").rest()), (True, False), "ann can add a finger now"); eq(one("bob", "add bob"), "password", "bob not"); time.sleep(.3); eq(one("ann", "add bob"), "password", "nor ann for bob"); time.sleep(.3)
    c = C("ann", "add ann"); eq(c.r(), "scan", "no question"); c.close(); time.sleep(.3); eq((state(), heard()), (True, []), "a second try"); c = C("ann", "add ann"); c.r(); time.sleep(.2); touch("enrolled 7"); eq(c.rest(), ["enrolled 7"], "stored"); time.sleep(.2); eq((heard(), state()), (["enrolled ann 4711"], False), "one finger only"); eq(one("ann", "add ann"), "password", "the next one asks"); time.sleep(.3)
    ask("ann", "delete ann 7", "pw-ann"); heard(); login(); one("_greetd", "verify ann"); eq((state(), heard()), (False, ["forget"]), "a login or lock screen ends it")
    login(); p.send_signal(signal.SIGUSR1); time.sleep(.1); p.send_signal(signal.SIGUSR2); time.sleep(.1); eq((state(), heard()), (False, ["forget"]), "a sleep too")
    login(); time.sleep(3.2); eq(state(), False, "and the time"); eq(one("ann", "add ann"), "password", "then it asks"); time.sleep(.3); heard()
    eq((one("root", "password ann"), state(), heard()), ("ok", False, []), "a later login allows no finger: somebody else could have the tablet by then")
    login(); stop(); start(); eq((one("root", "password ann"), state()), ("ok", False), "nor one after a restart")
    # a lock while somebody types: the keyring service must not keep the password that comes after it
    c = C("ann", "add ann"); c.r(); one("_greetd", "verify ann"); eq(heard(), ["forget"], "a lock during the question"); c.say("pw-ann"); eq((c.rest(), heard()), (["cancelled"], ["forget"]), "and again when the password was checked")


def deleted():
    """Deleted accounts"""
    c = C("eve", "verify eve"); eq(c.r(), "scan", "eve has fingers"); c.close()
    people(**{k: v for k, v in UID.items() if k != "eve"}); eq(one("root", "sync"), "ok", "sync"); time.sleep(.3)
    eq((sorted(owners()), os.listdir(d + "/keyring")), (["12"], []), "the fingers and the sealed password of a deleted account go"); eq(cmds()[-5:], [f"remove {i}" for i in range(20, 25)], "from the sensor too")
    UID["bob"] = 1009; people(**UID); eq(one("bob", "verify bob"), "none", "same name, new number: no finger"); time.sleep(.3); eq(fingers(), {}, "it went")
    c = begin("bob", "add bob"); touch("enrolled 16"); c.r()
    people(**{k: v for k, v in UID.items() if k != "bob"}, carl=1009); UID["carl"] = 1009; eq(one("carl", "verify carl"), "none", "new name, same number: no finger"); del UID["carl"]; people(**UID); time.sleep(.2)
    c = begin("bob", "add bob"); touch("enrolled 17"); c.r(); os.mkdir(d + "/forget"); open(d + "/forget/bob", "w").close()
    eq(one("bob", "verify bob"), "none", "same name and number: the mark of userdel counts"); eq(os.listdir(d + "/forget"), [], "once")
    c = begin("bob", "add bob"); touch("enrolled 18"); c.r(); stop(); open(d + "/forget/bob", "w").close(); start(); eq(one("bob", "fingers bob"), "max 5", "after a restart"); eq(one("bob", "verify bob"), "none", "a mark from the time without the service counts too"); time.sleep(.2)
    c = begin("ann", "add bob"); people(**{k: v for k, v in UID.items() if k != "bob"}); touch("enrolled 19"); eq(c.rest(), ["cancelled"], "deleted during the enrolment"); time.sleep(.2); eq((fingers(), cmds()[-1]), ({}, "remove 19"), "nothing stays"); people(**UID)
    c = begin("ann", "add bob"); open(d + "/forget/bob", "w").close(); one("root", "sync"); eq(c.rest(), ["cancelled"], "deleted and made again during the enrolment"); touch("enrolled 21"); time.sleep(.2); eq((fingers(), cmds()[-1]), ({}, "remove 21"), "the new account does not get the finger")
    c = C("ann", "add bob"); c.r(); open(d + "/forget/bob", "w").close(); one("root", "sync"); c.say("pw-ann"); eq(c.rest(), ["cancelled"], "the same during the password")
    c = begin("bob", "add bob"); touch("enrolled 20"); c.r()
    for text in ("", "ann:x:1001:1001::/:/bin/sh\n", "root:x:zero:0::/:/bin/sh\n"):
        write("passwd", text); one("root", "sync")
    os.unlink(d + "/passwd"); one("root", "sync"); people(**UID); time.sleep(.2); eq(owners(), {"20": "bob"}, "an account file that cannot be read deletes nothing")


def identify():
    """Whose finger is it? For the login screen"""
    for who in ("ann", "bob", "svc"):
        eq(one(who, "identify"), "denied", f"{who}: identify is only for the login screen")
    c = C("_greetd", "identify ann"); eq(c.r(), "scan", "identify starts"); time.sleep(.2)
    touch("match 12"); eq(c.rest(), ["match bob"], "it finds the user of the finger")
    eq((one("root", "claim ann"), one("root", "claim bob"), one("root", "claim bob")), ("no", "yes", "no"), "the grant is for this user, once")
    c = C("_greetd", "identify"); c.r(); time.sleep(.2); touch("match 7"); eq(c.r(), "match ann", "also when no user is shown")
    c = C("ann", "verify ann"); c.r(); time.sleep(.2); touch("match 12"); eq(c.r(), "nomatch", "the lock screen stays with its user"); eq(one("root", "claim bob"), "no", "and gives no grant"); c.close(); time.sleep(.2)
    c = begin("ann", "add ann"); v = C("_greetd", "identify"); eq((c.rest(), v.r()), (["cancelled"], "scan"), "it ends an enrolment"); time.sleep(.3); touch("match 99"); eq(v.r(), "nomatch", "a finger of nobody"); v.close(); time.sleep(.2)
    # a user who is not known yet, locked, expired, gone
    tries = lambda: json.load(open(d + "/tries.json"))
    touch_one = lambda e: (lambda c: (c.r(), time.sleep(.2), touch(e), c.r(), c.close(), time.sleep(.15))[3])(C("_greetd", "identify ann"))
    people(**UID, locked=("bob",)); eq((touch_one("match 12"), one("root", "claim bob")), ("nomatch", "no"), "a locked account")
    eq(one("_greetd", "verify bob"), "none", "with verify too"); eq(one("bob", "verify bob"), "none", "and on its lock screen")
    people(**UID, expired=("bob",)); eq(touch_one("match 12"), "nomatch", "an expired account"); people(**UID)
    c = C("_greetd", "verify bob"); c.r(); time.sleep(.2); touch("match 12"); c.r(); people(**UID, locked=("bob",)); eq(one("root", "claim bob"), "no", "locked between the match and PAM"); people(**UID)
    people(**{k: v for k, v in UID.items() if k != "bob"}); eq(touch_one("match 12"), "nomatch", "a deleted account"); eq("bob" in tries()["known"], False, "is forgotten"); people(**UID)
    c = begin("ann", "add bob"); touch("enrolled 13"); c.r()
    eq((touch_one("match 13"), one("root", "claim bob")), ("first bob", "no"), "the first login of a new user needs the password")
    c = C("_greetd", "verify bob"); c.r(); time.sleep(.2); touch("match 13"); eq(c.rest(), ["first bob"], "the same with verify")
    eq(one("bob", "password bob"), "ok", "a program of the user"); eq(touch_one("match 13"), "first bob", "does not count as the first login")
    eq(one("root", "password bob"), "ok", "PAM saw the password"); eq(touch_one("match 13"), "match bob", "then the finger works")


def guessing():
    """Strange fingers at the login screen"""
    def scan(shown="ann"):
        c = C("_greetd", "identify " + shown); a = c.r(); time.sleep(.2)
        return c, a
    c, _ = scan()
    for i in range(3):
        touch("nomatch"); eq(c.r(), "nomatch", f"strange finger {i + 1}")
    touch("match 12"); eq(c.r(), "match bob", "bob logs in")
    c, _ = scan(); touch("nomatch"); eq(c.r(), "nomatch", "strange finger 4"); touch("nomatch"); eq(c.r(), "nomatch", "strange finger 5")
    touch("match 7"); eq(c.r(), "nomatch", "ann has a pause: the match of bob did not clear the count of ann")
    c.close(); time.sleep(.2); eq(one("root", "claim ann"), "no", "no grant in the pause")
    c, _ = scan(); touch("match 12"); eq(c.r(), "match bob", "ann does not hold up bob")
    time.sleep(2); c, _ = scan(); touch("match 7"); eq(c.r(), "match ann", "the pause ends by itself, and an own match clears it")
    c, _ = scan()
    for i in range(5):
        touch("nomatch"); c.r()
    eq(c.rest(), ["wait 2"], "five for all: the scan ends"); eq(one("_greetd", "identify"), "wait 2", "for all users"); time.sleep(.2)
    k = len(cmds()); stop(); start(); eq(one("_greetd", "identify"), "wait 2", "a restart gives no free tries"); eq("auth" in cmds()[k:], False, "and no scan")
    time.sleep(2.1); c, a = scan(); eq(a, "scan", "one more try after the pause"); touch("nomatch"); eq(c.rest(), ["nomatch", "wait 3"], "then a longer pause")
    eq(one("bob", "password bob"), "ok", "a program of a user"); eq(one("_greetd", "identify")[:4], "wait", "does not end the pause")
    one("root", "password bob"); c, a = scan(); eq(a, "scan", "a password login of bob does"); touch("match 7"); eq(c.r(), "nomatch", "for bob only"); touch("match 12"); eq(c.r(), "match bob", "bob")
    # the hard block of the lock screen
    one("root", "password ann"); c = C("ann", "verify ann"); c.r(); time.sleep(.2)
    for i in range(5):
        touch("nomatch"); c.r()
    c, a = scan(); eq((a, c.r()), ("blocked", "scan"), "a blocked user stays blocked, the others do not"); touch("match 7"); eq(c.r(), "nomatch", "the finger of the blocked user"); touch("match 12"); eq(c.r(), "match bob", "the finger of bob")
    stop(); start(); eq(one("ann", "verify ann"), "blocked", "also after a restart"); eq(one("root", "password ann"), "ok", "the password"); c = C("ann", "verify ann"); eq(c.r(), "scan", "ends it"); c.close(); time.sleep(.2)
    fingers({}); stop(); start(); eq(one("_greetd", "identify ann"), "none", "no fingers")


def identify_keyring():
    """The number of the scan is for one user"""
    got, broken = [], threading.Event()
    s = socket.socket(socket.AF_UNIX); s.bind(d + "/k"); s.listen(5)
    def keyd():
        while True:
            c, _ = s.accept(); f = c.makefile(); got.append(f.readline().strip())
            if got[-1].startswith("begin") and broken.is_set(): c.sendall(b"no secret\n")
            elif got[-1].startswith("begin"): c.sendall(b"challenge 77\n"); got.append(f.readline().strip() or "gone")
            f.close(); c.close()
    threading.Thread(target=keyd, daemon=True).start()
    def seal(*uids):
        for f in os.listdir(d + "/keyring"): os.unlink(d + "/keyring/" + f)
        for u in uids: open(f"{d}/keyring/{u}", "wb").write(b"TBFPKEY1\1")
    def login(finger, shown="ann", more=""):
        got.clear(); c = C("_greetd", "identify " + shown + more); c.r(); time.sleep(.3); a = cmds()[-1]; touch(f"match {finger} abcd"); w = c.r(); time.sleep(.1); g = got[:2]; c.close(); time.sleep(.15)
        return a, w, g
    seal(1001, 1002)
    eq(login(7), ("auth 77", "match ann", ["begin ann", "finish abcd"]), "the shown user: the token opens the keyring")
    eq(login(12), ("auth 77", "match bob", ["begin ann", "gone"]), "another user: a login, and the token goes nowhere")
    eq(login(99), ("auth 77", "nomatch", ["begin ann", "gone"]), "a finger of nobody")
    eq(login(12, "bob"), ("auth 77", "match bob", ["begin bob", "finish abcd"]), "when bob is shown, it is for bob")
    seal(1002); eq(login(12), ("auth 77", "match bob", ["begin bob", "finish abcd"]), "only bob has the link: it is for bob")
    eq(login(7), ("auth 77", "match ann", ["begin bob", "gone"]), "and not for ann")
    seal(); eq(login(7), ("auth", "match ann", []), "nobody has the link: no number")

    # a login screen that can ask for one more touch
    more = lambda finger, shown="ann": login(finger, shown, " again")
    k = len(log().splitlines()); seal(1001, 1002)
    eq(more(7), ("auth 77", "match ann", ["begin ann", "finish abcd"]), "the shown user: one touch")
    one("root", "claim ann"); one("root", "claim bob")
    eq(more(12), ("auth 77", "again bob", ["begin ann", "gone"]), "another user: one more touch, and the token goes nowhere")
    eq((one("root", "claim bob"), one("root", "claim ann")), ("no", "no"), "the first touch lets nobody in")
    eq(more(12, "bob"), ("auth 77", "match bob", ["begin bob", "finish abcd"]), "the second one, with bob shown, opens everything")
    eq(one("root", "claim bob"), "yes", "and lets bob in")
    eq(more(7, "bob"), ("auth 77", "again ann", ["begin bob", "gone"]), "ann comes second: it asks ann")
    eq(more(99), ("auth 77", "nomatch", ["begin ann", "gone"]), "a finger of nobody")
    seal(1001); eq(more(12), ("auth 77", "match bob", ["begin ann", "gone"]), "bob has no link: one touch, a second one could not open anything")
    open(f"{d}/keyring/1002", "wb").write(b"TBFPKEY1\2"); eq(more(12)[1], "match bob", "the same while the link of bob waits for a password")
    seal(); eq(more(7)[:2], ("auth", "match ann"), "nobody has the link: one touch")
    seal(1001, 1002); broken.set(); eq(more(12)[:2], ("auth", "match bob"), "the keyring service fails: one touch, nobody is locked out")
    eq(more(12, "bob")[:2], ("auth", "match bob"), "also at the second touch"); broken.clear()
    eq([one(w, "identify ann again") for w in ("ann", "bob")], ["denied"] * 2, "only the login screen asks that")
    eq([one("_greetd", "identify ann " + w) for w in ("more", "again again")], ["denied"] * 2, "no other word")


def sleep():
    """A match is not for after the sleep"""
    c = C("_greetd", "identify"); c.r(); time.sleep(.2); touch("match 7"); eq(c.r(), "match ann", "a match")
    p.send_signal(signal.SIGUSR1); time.sleep(.1); p.send_signal(signal.SIGUSR2); time.sleep(.1); eq(one("root", "claim ann"), "no", "no grant after the sleep")
    c = C("_greetd", "identify"); c.r(); time.sleep(.2); p.send_signal(signal.SIGUSR1); time.sleep(.1); touch("match 7"); eq(one("root", "claim ann"), "no", "a match after the sleep signal is none")
    p.send_signal(signal.SIGUSR2); time.sleep(.3); eq(one("root", "claim ann"), "no", "also not when it is awake"); touch("match 7"); eq(c.r(), "match ann", "the scan goes on after the sleep")


def screen():
    """Only the user in front of the screen gets the sensor"""
    write("seat", "IS_SEAT0=1\nACTIVE=c1\nACTIVE_UID=1001\n"); g = C("_greetd", "identify"); eq(g.r(), "scan", "the login screen scans"); time.sleep(.2)
    eq((one("bob", "verify bob"), one("bob", "add bob")), ("busy", "busy"), "a user who is not on the screen does not get the sensor")
    s = socket.socket(socket.AF_UNIX); s.bind(d + "/k"); s.listen(50); s.setblocking(False)
    eq(one("bob", "keyring bob on"), "busy", "also not for the keyring link")
    write("seat", "ACTIVE_UID=1002\n"); c = C("bob", "keyring bob on"); c.r(); write("seat", "ACTIVE_UID=1001\n")
    eq((one("root", "link bob"), one("root", "link ann")), ("busy", "scan"), "also not when the screen changes during the password"); c.close(); time.sleep(.3); os.unlink(d + "/k")
    g = C("_greetd", "identify"); g.r(); time.sleep(.2)
    touch("match 12"); eq(g.r(), "match bob", "and the login screen keeps it")
    eq((one("ann", "verify ann"), one("ann", "add ann"), one("bob", "fingers bob")), ("scan", "password", "max 5"), "the user on the screen gets it, and lists are for all"); time.sleep(.2)
    write("seat", "IS_SEAT0=1\nACTIVE_UID=10011\n"); eq(one("ann", "verify ann"), "busy", "another number that begins the same")
    write("seat", "IS_SEAT0=1\n"); eq((one("ann", "verify ann"), one("root", "verify ann")), ("busy", "scan"), "nobody on the screen: only root")


def full_disk():
    """The files cannot be written"""
    tries = lambda: json.load(open(d + "/tries.json"))
    def full(on):       # a folder in the place of the new file
        for name in ("tries.json.new", "fingers.json.new"):
            os.mkdir(f"{d}/{name}") if on else os.rmdir(f"{d}/{name}")
    def restart():
        stop(); start()
    for finger, what in (("nomatch", "a strange finger"), ("match 7", "a good finger"), ("match 9", "a finger of nobody")):
        c = C("_greetd", "identify"); c.r(); time.sleep(.2); full(True); touch(finger); a = c.rest(); full(False)
        if finger == "match 7":
            eq((a, one("root", "claim ann")), (["match ann"], "yes"), "the count was on the disk when the scan started, so the own finger works")
        else:
            eq(a, ["error"], what + " that cannot be counted ends the scan")
    c = begin("ann", "verify ann"); full(True); touch("nomatch"); eq(c.rest(), ["error"], "the same at the lock screen")
    touch("match 7"); eq((one("ann", "verify ann"), one("_greetd", "identify"), one("root", "claim ann")), ("error", "error", "no"), "no scan while the disk is full")
    for i in range(3):
        restart(); eq((one("_greetd", "identify"), ask("ann", "delete ann 7", "guess"), os.path.exists(d + "/checked")), ("error", ["error"], False), "also not after a restart, and no password is checked")
    eq(p.poll(), None, "the service goes on"); full(False)
    c = C("ann", "delete ann 7"); eq((c.r(), tries()["passwords"]), ("password", {"1001": 1}), "a password counts before it is checked"); c.say("slow-guess"); time.sleep(.3); restart()
    eq(tries()["passwords"], {"1001": 1}, "so a restart does not forget it"); eq(ask("ann", "name ann 7 x", ""), ["ok"], "the disk has space again")
    c = C("ann", "delete ann 7"); c.r(); c.close(); time.sleep(.3); eq(tries()["passwords"], {"1001": 1}, "a question without an answer is taken back")
    c = begin("ann", "add ann"); eq(tries()["passwords"], {}, "a right one clears the count"); c.close(); time.sleep(.2)
    c = C("_greetd", "identify"); eq(c.r(), "scan", "the finger works again"); time.sleep(.2); touch("match 7"); eq(c.r(), "match ann", "for its user")
    c = begin("ann", "add ann"); full(True); touch("enrolled 30"); eq(c.rest(), ["error"], "a new finger that cannot be stored"); full(False); one("ann", "delete ann 7"); time.sleep(.3)
    eq(("30" in fingers(), "remove 30" in cmds()), (False, True), "does not stay in the sensor")


def caller(command="sudo\0apt\0install\0a b\0", exe="/usr/bin/bunt-shell", cgroup="user-1001.slice/session-c1.scope"):
    """What /proc says about the program at the other end. Here one test program is all of them."""
    me = f"{d}/proc/{os.getpid()}"
    shutil.rmtree(d + "/proc", ignore_errors=True)
    os.makedirs(me)
    write(f"proc/{os.getpid()}/cmdline", command)
    write(f"proc/{os.getpid()}/cgroup", f"0::/user.slice/{cgroup}\n")
    os.symlink(exe, me + "/exe")


def seat(uid=1001, session="c1"):
    write("seat", f"IS_SEAT0=1\nACTIVE={session}\nACTIVE_UID={uid}\n")


def panel(who="ann"):
    c = C(who, "panel")
    eq(c.r(), "ok", "the desktop shows the prompts")
    return c


def approve():
    """sudo and polkit ask for a finger"""
    seat(); caller()
    for who in ("ann", "bob", "_greetd", "svc"):
        eq(one(who, "approve ann sudo"), "denied", f"{who}: only root asks")
    eq(one("root", "approve ann sudo"), "away", "no desktop: the password at once")
    eq((one("_greetd", "panel"), one("bob", "panel")), ("denied", "denied"), "the login screen and a user who is not on the screen show no prompts")
    caller(exe="/usr/bin/python3"); eq(one("ann", "panel"), "denied", "nor does another program of the user")
    caller(exe="/usr/bin/bunt-shell (deleted)"); eq(one("ann", "panel"), "ok", "the desktop from before an update does"); caller(); time.sleep(.1)
    w = panel()
    k = len(cmds()); c = C("root", "approve ann sudo"); a = c.r(); no = a.split()[-1]
    eq((a[:4], w.r()), ("ask ", f"ask {no} sudo ann {os.getpid()} sudo apt install 'a b'"), "the desktop hears the program and the command")
    time.sleep(.2); eq("auth" in cmds()[k:], False, "no scan before the desktop shows it"); w.say("shown " + no)
    eq((c.r(), w.r()), ("scan", "scan " + no), "then the scan"); eq("auth" in cmds()[k:], False, "but not at once: a finger could be there for something else"); time.sleep(.9); eq(cmds()[-1], "auth", "after a moment the sensor is on")
    touch("match 12"); eq((c.r(), w.r()), ("nomatch", "nomatch " + no), "a finger of another user is wrong")
    touch("match 7"); eq((c.rest(), w.r(), w.r()), (["match"], "match " + no, "end " + no), "an own finger")
    eq((one("root", "claim ann"), "match for ann (sudo)" in log()), ("no", True), "it gives no login")
    def ask(user="ann", purpose="sudo"):
        c = C("root", f"approve {user} {purpose}"); no = c.r().split()[-1]; w.r(); w.say("shown " + no); c.r(); w.r(); time.sleep(.9)
        return c, no
    # another user of the tablet is asked for, for example the administrator
    c, no = ask("bob", "polkit"); touch("match 7"); eq(c.r(), "nomatch", "polkit asks for bob: the finger of ann is wrong"); w.r(); touch("match 12"); eq(c.r(), "match", "the finger of bob is right"); w.r(); w.r()
    # two at the same time
    c, no = ask(); eq(one("root", "approve ann polkit"), "busy", "a second prompt does not get the reader"); touch("match 7"); eq(c.r(), "match", "and the first one keeps it"); w.r(); w.r()
    c = C("root", "approve ann sudo"); no = c.r().split()[-1]; w.r(); eq(one("root", "approve ann sudo"), "busy", "also before it is shown"); c.close(); eq(w.r(), "end " + no, "the program left: the desktop hears it")
    c = C("root", "approve ann polkit"); no = c.r().split()[-1]; w.r(); w.say("shown 999"); eq((c.rest(), w.r()), (["away"], "end " + no), "nobody shows it: the password")
    c = C("root", "approve ann polkit"); no = c.r().split()[-1]; w.r(); w.say("no " + no); eq((c.rest(), w.r()), (["away"], "end " + no), "the desktop does not know this request")
    c, no = ask(); w.say("cancel " + no); eq((c.rest(), w.r()), (["cancelled"], "end " + no), "the user refuses"); time.sleep(.2); eq(cmds()[-1], "cancel", "the sensor stops")
    eq(one("root", "approve ann sudo"), "busy", "and the next one does not come at once"); time.sleep(1.1)
    # who comes before
    c, no = ask(); v = C("ann", "verify ann"); eq((c.rest(), v.r(), w.r()), (["busy"], "scan", "end " + no), "the lock screen takes the reader"); time.sleep(.2)
    eq(one("root", "approve ann sudo"), "busy", "and keeps it"); touch("match 7"); eq(v.r(), "match", "for its own scan"); v.close(); time.sleep(.2)
    c = C("root", "approve ann sudo"); no = c.r().split()[-1]; w.r(); v = C("_greetd", "identify"); eq((c.rest(), v.r(), w.r()), (["busy"], "scan", "end " + no), "the login screen too, before it is shown"); v.close(); time.sleep(.2)
    e = begin("ann", "add ann"); eq(one("root", "approve ann sudo"), "busy", "an enrolment goes on"); e.close(); time.sleep(.2)
    c, no = ask(); p.send_signal(signal.SIGUSR1); eq((c.rest(), w.r()), (["cancelled"], "end " + no), "a sleep ends it"); eq(one("root", "approve ann sudo"), "busy", "none while asleep"); p.send_signal(signal.SIGUSR2); time.sleep(.3)
    # where the program is
    for where, what in (("user-1001.slice/session-7.scope", "a session over SSH"), ("user-1002.slice/session-c1.scope", "another user"), ("user-1002.slice/user@1002.service/x.scope", "a service of another user"),
                        ("user-1001.slice/session-c1.scopex", "a strange name"), ("../system.slice/x.service", "a system service"), ("", "nothing")):
        caller(cgroup=where); eq(one("root", "approve ann sudo"), "away", what + ": the password")
    for where in ("user-1001.slice/user@1001.service/app.slice/t3.scope", "user-1001.slice/session-c1.scope/x"):
        caller(cgroup=where); c, no = ask(); touch("match 7"); eq(c.r(), "match", "a program of the user on the screen"); w.r(); w.r()
    caller(cgroup="../system.slice/polkit-agent-helper@1.service"); c, no = ask("ann", "polkit"); touch("match 7"); eq(c.r(), "match", "polkit: its helper is a system service, and the desktop knows the request"); w.r(); w.r(); caller()
    c, no = ask(); seat(1002, "c2"); touch("match 7"); eq((c.rest(), w.r()), (["cancelled"], "end " + no), "another user came on the screen"); seat()
    # what it says
    caller("sudo\0sh\0-c\0echo a\nask 9 sudo ann 1 x\x1b[2J\u202e\0" + "y" * 1500 + "\0"); c = C("root", "approve ann sudo"); c.r(); a = w.r(); c.close(); w.r()
    eq(("\x1b" in a, "\u202e" in a, a.count("ask")), (False, False, 2), "a command cannot make lines of its own")
    caller("sudo\0sh\0-c\0" + "y" * 9000 + "\0"); eq((one("root", "approve ann sudo"), one("root", "approve ann sudo alone"), w.r(.2)), ("away", "away", ""), "one that is too long to show gets no finger"); caller()
    for q in ("approve ann", "approve ann sudo x", "approve ann other"):
        eq(one("root", q), "error", "refused: " + q)
    eq((one("root", "approve eve sudo"), one("root", "approve no-such sudo")), ("none", "denied"), "no finger")
    # wrong ones
    c, no = ask()
    for i in range(4):
        touch("nomatch"); c.r(); w.r()
    touch("nomatch"); eq((c.rest(), w.r()), (["blocked"], "end " + no), "five wrong fingers"); eq((one("root", "approve ann sudo"), one("ann", "verify ann")), ("blocked", "blocked"), "then only the password, also at the lock screen")
    stop(); start(); w = panel(); eq(one("root", "approve ann sudo"), "blocked", "also after a restart")
    eq((one("ann", "typed ann"), one("root", "typed ann")), ("denied", "ok"), "sudo saw the password"); c, no = ask(); eq(json.load(open(d + "/tries.json"))["failures"], {}, "that ends it"); c.close(); w.r()
    # the desktop ends
    c, no = ask(); w.close(); eq(c.rest(), ["cancelled"], "without the desktop there is no prompt"); time.sleep(.2); eq((cmds()[-1], one("root", "approve ann sudo")), ("cancel", "away"), "and no scan")
    a = panel(); a.close(); b = panel(); c = C("root", "approve ann sudo"); c.r(); eq(b.r()[:4], "ask ", "a new desktop after the old one hears the prompts"); b.say("x" * 5000); eq(c.rest(), ["cancelled"], "a desktop that sends nonsense goes")


def tricks():
    """A touch that was for something else, and a program that says it is the desktop"""
    os.makedirs(d + "/input/event1/device/capabilities"); os.makedirs(d + "/input/event2/device/capabilities"); os.makedirs(d + "/dev"); os.makedirs(d + "/drm/card1-A"); os.makedirs(d + "/drm/card1-DSI-1"); os.makedirs(d + "/drm/version"); os.makedirs(d + "/light/panel")
    write("input/event1/device/capabilities/key", "18000000000000 0\n"); write("input/event2/device/capabilities/key", "400 0 0 0 0 0\n")
    for x in "12": os.mkfifo(d + "/dev/event" + x)
    def screen(inner="On", outer=None, light="256", power="0"):
        for name, state in (("DSI-1", inner), ("A", outer)):
            write(f"drm/card1-{name}/status", "connected\n" if state else "disconnected\n"); write(f"drm/card1-{name}/dpms", (state or "Off") + "\n"); write(f"drm/card1-{name}/enabled", "enabled\n" if state == "On" else "disabled\n")
        write("light/panel/brightness", light + "\n"); write("light/panel/bl_power", power + "\n")
    screen(); seat(); caller(); w = panel()
    def press(code=116, value=1):
        f = os.open(d + "/dev/event1", os.O_WRONLY | os.O_NONBLOCK); os.write(f, struct.pack("@llHHi", 1, 2, 1, code, value) + struct.pack("@llHHi", 1, 2, 0, 0, 0)); os.close(f)
    def ask(more="", wait=.9):
        c = C("root", "approve ann sudo" + more); no = c.r().split()[-1]; w.r(); w.say("shown " + no); eq((c.r(), w.r()), ("scan", "scan " + no), "a prompt"); time.sleep(wait)
        return c, no
    # the power button
    c, no = ask(); touch("match 7"); eq(c.r(.1), "", "a match waits a moment"); eq((c.rest(), w.r(), w.r()), (["match"], "match " + no, "end " + no), "without the button it counts")
    c, no = ask(); k = len(cmds()); touch("match 7"); press(); eq((c.r(.6), w.r(.1)), ("", ""), "the finger that then presses the button allows nothing"); time.sleep(1); eq(cmds()[k:], ["auth"], "the scan starts again")
    press(value=0); touch("match 7"); eq(c.r(), "match", "the next touch counts"); w.r(); w.r()
    c, no = ask(); press(); touch("match 7"); eq(c.r(.6), "", "nor one that pressed it before"); c.close(); w.r(); time.sleep(.2)
    c, no = ask(); press(115); touch("match 7"); eq(c.r(), "match", "another key does not matter"); w.r(); w.r()
    c, no = ask(); touch("match 7"); c.close(); eq(w.r(), "end " + no, "the program leaves in that moment"); time.sleep(.4); eq((p.poll(), "match for ann" in log().split("\n")[-2]), (None, True), "no match for it")
    c, no = ask(); touch("match 7"); w.say("cancel " + no); eq((c.rest(), w.r()), (["cancelled"], "end " + no), "refused in that moment"); time.sleep(1.1)
    c, no = ask(); touch("match 7"); seat(1002, "c2"); eq(c.rest(), ["cancelled"], "another user comes in that moment"); seat(); w.r()
    v = begin("ann", "verify ann"); press_free = not any("event1" in os.readlink(f"/proc/{p.pid}/fd/{f}") for f in os.listdir(f"/proc/{p.pid}/fd")); touch("match 7"); eq((v.r(), press_free), ("match", True), "the lock screen waits for nothing: there the button is a normal way")
    # screens
    c, no = ask()
    for how, what in ((("Off",), "the screen is off"), (("Off", "Off"), "both screens are off"), (("On", None, "0"), "only the light is off"), (("On", None, "256", "4"), "the light has no power")):
        screen(*how); touch("match 7"); eq(c.r(.5), "", what + ": a touch allows nothing"); time.sleep(.9)
    screen("Off", "On", "0"); touch("match 7"); eq(c.r(), "match", "a monitor is on: it counts"); w.r(); w.r(); screen()
    # what the kernel is asked for
    eq(set(open(d + "/masks").read().split("\n")[:-1]), {"0 02", "1 " + "00" * 14 + "1"}, "only the power key wakes this program")
    c, no = ask(); write("down", ""); touch("match 7"); eq(c.r(.5), "", "the button is still down"); os.unlink(d + "/down"); time.sleep(.9); touch("match 7"); eq(c.r(), "match", "and up again"); w.r(); w.r()
    # the sensor program has not answered the last cancel
    write("slow", ""); v = begin("ann", "verify ann"); v.close(); time.sleep(.05); v = C("ann", "verify ann"); v.r(); time.sleep(.25); touch("match 7"); eq(v.r(.1), "", "a match from before the cancel"); time.sleep(.5); touch("match 7"); eq(v.r(), "match", "one after it"); os.unlink(d + "/slow")
    # a match from the scan before
    c, no = ask(wait=0); time.sleep(.15); touch("match 7"); eq((c.r(.5), w.r(.1)), ("", ""), "a match before the scan of this prompt starts is not for it"); time.sleep(.4); touch("match 7"); eq(c.r(), "match", "one after it is"); w.r(); w.r()
    c, no = ask(wait=0); [touch("nomatch") for _ in range(3)]; eq(c.r(.2), "", "the same for a wrong one"); c.close(); w.r(); time.sleep(.2)
    # wrong fingers at an open session
    c, no = ask()
    for i in range(5):
        touch("nomatch"); a = c.r(); w.r(); eq(one("ann", "password ann"), "ok", "a program of the user says that there was a password")
    eq((a, one("root", "approve ann sudo")), ("blocked", "blocked"), "that gives no more tries at a prompt"); v = begin("ann", "verify ann"); eq(v.r(.1), "", "only at the lock screen"); v.close(); time.sleep(.2)
    stop(); start(); w = panel(); eq(one("root", "approve ann sudo"), "blocked", "also after a restart"); eq((one("ann", "has ann"), one("root", "typed ann"), one("ann", "has ann")), ("no", "ok", "yes"), "a password that root saw does")
    c, no = ask(); [(touch("nomatch"), c.r(), w.r()) for _ in range(5)]; v = C("ann", "verify ann"); eq(v.r(), "blocked", "the lock screen counts them too"); one("ann", "password ann"); v = begin("ann", "verify ann"); touch("match 7"); eq(v.r(), "match", "a finger of the user"); c, no = ask(); eq(c.r(.1), "", "clears both"); c.close(); w.r(); time.sleep(.2)
    # two desktops
    c, no = ask(); eq(one("ann", "panel"), "busy", "a second desktop gets nothing"); eq((c.rest(), w.r()), (["away"], "end " + no), "and the prompt that is open ends"); eq(one("root", "approve ann sudo"), "away", "the next one too"); time.sleep(1.1); c, no = ask(); touch("match 7"); eq(c.r(), "match", "when it stops, the first one goes on"); w.r(); w.r()
    seat(1002, "c2"); b = C("bob", "panel"); eq((b.r(), w.rest()), ("ok", []), "the desktop of the next user takes the place of a program that stayed after a logout"); b.close(); seat(); time.sleep(.1); w = panel()
    c, no = ask(); [(touch("nomatch"), c.r(), w.r()) for _ in range(5)]; eq(one("ann", "has ann"), "no", "five wrong ones"); k = C("ann", "add ann"); k.r(); k.say("pw-ann"); k.r(); k.close(); time.sleep(.2); eq(one("ann", "has ann"), "yes", "a right password in Settings clears them")
    # whose finger
    eq([one(*q) for q in (("bob", "has ann"), ("ann", "has bob"), ("ann", "has eve"), ("_greetd", "has ann"), ("ann", "has root"))], ["denied"] * 5, "who may ask for a finger"); seat(1002, "c2"); eq((one("bob", "has ann"), one("bob", "has bob"), one("bob", "has eve"), one("ann", "has ann")), ("yes", "yes", "denied", "denied"), "the user on the screen may, for an administrator")


def answer():
    """The password in the panel, instead of the finger"""
    seat(); caller(); w = panel()
    def ask(user="ann", purpose="sudo"):
        c = C("root", f"approve {user} {purpose}"); no = c.r().split()[-1]; w.r(); w.say("shown " + no); eq((c.r(), w.r()), ("scan", "scan " + no), "a prompt")
        return c, no
    def field(c, no):
        """The field of the panel is open. After wrong ones there is a pause"""
        while True:
            k = C("ann", "answer " + no); a = k.r(); eq(c.r(), "typing", "the program waits longer")
            if a == "password": return k
            time.sleep(int(a.split()[1]) + .1)
    c, no = ask()
    for who in ("bob", "root", "_greetd", "svc"):
        eq(one(who, "answer " + no), "denied", f"{who} gives no password for it")
    caller(exe="/usr/bin/python3"); eq(one("ann", "answer " + no), "denied", "nor does another program of the user"); caller()
    eq(([one("ann", "answer " + x) for x in ("999", "0", "-1", "x")], one("ann", "answer")), (["cancelled"] * 4, "denied"), "only for the prompt that is open")
    k = field(c, no); eq(c.r(.5), "", "the open field allows nothing"); k.close(); eq(c.r(.5), "", "nor does a closed one")
    for word, what in (("", "an empty one"), ("pw-bob", "a wrong one"), ("broken", "a check that cannot tell"), ("killed", "a check that is killed")):
        k = field(c, no); k.say(word); eq((k.rest() in (["wrong"], ["error"]), c.r(.3), w.r(.3)), (True, "", ""), what + " allows nothing, and the prompt stays")
    k = field(c, no); k.say("pw-ann"); eq((k.rest(), c.rest(), w.r(), w.r()), (["ok"], ["match"], "match " + no, "end " + no), "the right one allows it"); eq("password for ann (sudo)" in log(), True, "the log says so")
    eq((one("root", "claim ann"), one("ann", "answer " + no)), ("no", "cancelled"), "it gives no login, and counts once"); time.sleep(.2); eq(cmds()[-1], "cancel", "no scan stays")
    # both at once
    c, no = ask(); time.sleep(.9); k = field(c, no); touch("match 7"); eq((c.rest(), w.r(), w.r()), (["match"], "match " + no, "end " + no), "the finger works while somebody types")
    c, no = ask(); k.say("pw-ann"); eq((k.rest(), c.r(.4)), (["cancelled"], ""), "a late password does not count for the next prompt")
    k = field(c, no); k.say("slow-pw-ann"); time.sleep(.2); w.say("cancel " + no); eq((c.rest(), k.rest(), w.r()), (["cancelled"], ["cancelled"], "end " + no), "refused during the check"); time.sleep(1.1)
    c = C("root", "approve ann sudo"); no = c.r().split()[-1]; w.r(); eq(one("ann", "answer " + no), "cancelled", "not before the prompt is on the screen"); c.close(); w.r()
    c, no = ask("bob", "polkit"); k = field(c, no); k.say("pw-ann"); eq((k.rest(), c.r(.3)), (["wrong"], ""), "polkit asks for bob: the password of ann is wrong")
    k = field(c, no); k.say("pw-bob"); eq((k.rest(), c.r()), (["ok"], "match"), "and that of bob is right"); w.r(); w.r()
    # too many wrong fingers
    c, no = ask(); time.sleep(.9)
    for i in range(5):
        touch("nomatch"); c.r(); w.r()
    c.close(); eq(one("root", "approve ann sudo"), "blocked", "after five wrong fingers a terminal asks for the password itself"); eq((one("root", "approve ann sudo x"), one("root", "approve ann alone")), ("error", "error"), "refused: other words")
    k = len(cmds()); c = C("root", "approve ann sudo alone"); no = c.r().split()[-1]; w.r(); w.say("shown " + no); eq(w.r(), "typed " + no, "without a terminal the panel asks for the password"); time.sleep(1); eq((cmds()[k:], c.r(.2)), ([], ""), "and nothing scans")
    k = field(c, no); k.say("pw-bob"); eq((k.rest(), c.r(.3)), (["wrong"], ""), "a wrong one"); k = field(c, no); k.say("pw-ann"); eq((k.rest(), c.rest()), (["ok"], ["match"]), "the right one"); w.r(); w.r()
    c, no = ask(); c.close(); eq(json.load(open(d + "/tries.json"))["failures"], {}, "then the finger works again")


def stale_answer():
    """The keyring service answers in the moment when the login screen leaves"""
    s = socket.socket(socket.AF_UNIX); s.bind(d + "/k"); s.listen(5)
    open(d + "/keyring/1001", "wb").write(b"TBFPKEY1\1")
    for i in range(20):
        c = C("_greetd", "identify ann"); c.r(); k, _ = s.accept(); k.recv(99)
        os.kill(p.pid, signal.SIGSTOP); c.close(); k.sendall(b"challenge 5\n"); os.kill(p.pid, signal.SIGCONT); time.sleep(.12); k.close()
    eq(p.poll(), None, "the service goes on")


def first_start():
    """The accounts cannot be read"""
    stop(); fingers({"7": "ann"}); os.unlink(d + "/passwd"); start(); eq((p.poll() not in (None, 0), fingers()), (True, {"7": "ann"}), "the first start does not guess the accounts")
    people(**UID); start()


PARTS = {
    "old_file": (old_file, {"7": "ann", "3": "gone"}),
    "scan": (scan, ANN),
    "rights": (rights, ANN),
    "add": (add, ANN),
    "one_password": (one_password, ANN),
    "administrator": (administrator, ANN),
    "stops": (stops, BOTH),
    "too_many": (too_many, BOTH | EVE),
    "wrong_passwords": (wrong_passwords, BOTH),
    "keyring": (keyring, ANN | EVE),
    "proof": (proof, BOTH),
    "first": (first, BOB),
    "deleted": (deleted, BOB | EVE),
    "identify": (identify, BOTH),
    "guessing": (guessing, BOTH),
    "identify_keyring": (identify_keyring, BOTH),
    "sleep": (sleep, ANN),
    "screen": (screen, BOTH),
    "full_disk": (full_disk, BOTH),
    "approve": (approve, BOTH),
    "tricks": (tricks, BOTH),
    "answer": (answer, BOTH),
    "stale_answer": (stale_answer, ANN),
    "first_start": (first_start, ANN),
}

if len(sys.argv) < 2:
    jobs = [(name, subprocess.Popen([sys.executable, __file__, name], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)) for name in PARTS]
    failed = []
    for name, job in jobs:
        print(f"--- {name}\n{job.communicate()[0]}", end="")
        if job.returncode:
            failed.append(name)
    print("FAILED: " + ", ".join(failed) if failed else "all parts passed")
    sys.exit(bool(failed))

part, stored = PARTS[sys.argv[1]]
os.mkfifo(d + "/ev")
os.mkdir(d + "/keyring")
write("sensor", SENSOR, 0o755)
write("helper", HELPER, 0o755)
write("admins", "1001")
build()
people(**UID)

fingers(stored)
write("tries.json", json.dumps({"known": ["ann", "bob", "eve"]}))
start()
part()
eq(p.poll(), None, "the service still runs")
eq([w for w in ("pw-", "guess", "Traceback") if w in log()], [], "no password and no crash in the log")
if any(bad):
    print(log())
print(f"{n - sum(bad)} of {n} checks passed")
sys.exit(any(bad))
