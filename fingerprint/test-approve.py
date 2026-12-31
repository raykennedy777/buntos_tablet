"""A finger for sudo, su and polkit: the real programs with the real fpd and a simulated sensor and desktop.
It adds users and changes PAM files, so it runs only in a system that is thrown away:

  scripts/throwaway.sh "python3 fingerprint/test-approve.py [PART...]"     each part needs up to 20 s; several can run at once
"""
import glob, json, os, pty, re, select, shutil, signal, socket, subprocess, sys, termios, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
P, L = "/var/lib/tb375fc-fp", "/usr/local/libexec/tb375fc-fp"
MODULE = L + "/pam_tb375fc_fp.so"
if os.getuid() or not os.path.exists("/etc/fp-throwaway"):
    sys.exit(__doc__)
bad = n = 0


def eq(a, b, what):
    global bad, n
    n += 1
    bad += a != b
    print("ok  " if a == b else "FAIL", what, "" if a == b else f"{a!r} != {b!r}", flush=True)


def sh(command, **more):
    return subprocess.run(command, shell=True, check=True, stdout=subprocess.PIPE, text=True, **more).stdout.strip()


def write(path, text, mode=0o644):
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, mode)


FACE = '''
#include <security/pam_modules.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
int pam_sm_authenticate(pam_handle_t *p, int f, int c, const char **v)
{
	FILE *o = fopen("/face-log", "a");
	(void)p, (void)f;
	fprintf(o, "%s\\n", c ? v[0] : ""); fclose(o);
	return c && !strncmp(v[0], "purpose=", 8) && !access("/face-ok", F_OK) ? PAM_SUCCESS : PAM_AUTH_ERR;
}
int pam_sm_setcred(pam_handle_t *p, int f, int c, const char **v) { (void)p, (void)f, (void)c, (void)v; return PAM_SUCCESS; }
'''
ASK = '''
#include <security/pam_appl.h>
#include <stdlib.h>
static int talk(int n, const struct pam_message **m, struct pam_response **r, void *d) { (void)m, (void)d; *r = calloc(n, sizeof **r); return PAM_SUCCESS; }
int main(int c, char **v)
{
	struct pam_conv conv = { talk, 0 }; pam_handle_t *h; int e;
	(void)c;
	if (pam_start("buntos-face-finger", v[1], &conv, &h)) return 99;
	e = pam_authenticate(h, PAM_DISALLOW_NULL_AUTHTOK); if (!e) e = pam_acct_mgmt(h, 0);
	pam_end(h, e); return e;
}
'''
DESKTOP = '''
import os, select, socket, sys
s = socket.socket(socket.AF_UNIX); s.connect("/run/tb375fc-fp/socket"); s.sendall(b"panel\\n")
i = os.open("/panel-in", os.O_RDWR); buf = b""
while True:
    for f in select.select([s, i], [], [])[0]:
        if f == i:
            s.sendall(os.read(i, 999)); continue
        d = s.recv(4096)
        if not d: sys.exit()
        buf += d
        while b"\\n" in buf:
            l, buf = buf.split(b"\\n", 1); l = l.decode()
            open("/panel-log", "a").write(l + "\\n")
            w = l.split()
            if w[0] == "ask" and w[2] != "polkit" and not os.path.exists("/panel-mute"): s.sendall(f"shown {w[1]}\\n".encode())
'''
SENSOR = '''#!/bin/sh
echo ready
(while :; do cat /ev; done) &
while read -r l; do echo "$l" >> /cmd; echo ok; done
'''


def install():
    os.makedirs(L); os.makedirs(P); os.makedirs("/run/tb375fc-fp"); os.makedirs("/run/systemd/seats")
    flags = "-O2 -Wall -Wextra -Werror -fstack-protector-strong -D_FORTIFY_SOURCE=2 -fPIC -shared -Wl,-z,defs"
    sh(f"gcc-14 {flags} -DFINGER_MS=2500 -DALONE_MS=2500 -DPANEL_MS=4000 -o {MODULE} {HERE}/host/pam_tb375fc_fp.c -lpam")
    sh(f"gcc-14 -O2 -Wall -Wextra -Werror -o {L}/fppass {HERE}/host/fppass.c -lpam")
    shutil.copy(HERE + "/host/password.pam", "/etc/pam.d/tb375fc-fp")
    write("/ask.c", ASK); sh("gcc-14 -O2 -Wall -Wextra -Werror -o /ask /ask.c -lpam"); shutil.copy(HERE + "/host/face.pam", "/etc/pam.d/buntos-face-finger")
    write("/face.c", FACE)
    sh(f"gcc-14 {flags} -o /usr/lib/aarch64-linux-gnu/security/pam_buntos_face.so /face.c -lpam")
    eq(sh(f"nm -D {MODULE}").count("pthread_create"), 0, "no threads in the module")
    write("/etc/hosts", "127.0.0.1 localhost " + os.uname().nodename + "\n")
    # as on the tablet
    for name in ("sudo", "sudo-i"):
        write("/etc/pam.d/" + name, "session required pam_limits.so\nauth [success=done default=ignore] pam_buntos_face.so purpose=sudo\n@include common-auth\n"
              "auth optional pam_buntos_face.so note-password\n@include common-account\n@include common-session-noninteractive\n")
    write("/etc/pam.d/polkit-1", "auth [success=done default=ignore] pam_buntos_face.so purpose=admin\n@include common-auth\n"
          "auth optional pam_buntos_face.so note-password\n@include common-account\n@include common-password\n@include common-session-noninteractive\n")
    before = {f: open("/etc/pam.d/" + f).read() for f in FILES}
    lines("add")
    after = {f: open("/etc/pam.d/" + f).read() for f in FILES}
    eq([t.count(MODULE) for t in after.values()], [2] * 5, "two new lines in each file")
    lines("add"); eq({f: open("/etc/pam.d/" + f).read() for f in FILES}, after, "a second time changes nothing")
    lines("remove"); eq({f: open("/etc/pam.d/" + f).read() for f in FILES}, before, "remove gives the old file"); lines("add")
    write("/tmp/sudo", "auth required pam_unix.so\n")
    eq((subprocess.run([HERE + "/host/pam-lines", "add", "/tmp/sudo"], stderr=subprocess.DEVNULL).returncode, os.listdir("/tmp")), (1, ["sudo"]), "a strange file stays as it is")
    sh("useradd -r tb375fc-fp; useradd -r _greetd; sed -i '/^[^:]*:[^:]*:1[0-9][0-9][0-9]:/d' /etc/passwd /etc/group; useradd -m -s /bin/sh -u %d ann; for u in ann bob joe; do id $u >/dev/null 2>&1 || useradd -m -s /bin/sh $u; echo $u:pw-$u | chpasswd; done; usermod -aG sudo ann; usermod -aG sudo joe" % SEAT)
    eq(sh("id -u ann"), str(SEAT), "ann is the user of this session")
    os.mkfifo("/ev"); os.mkfifo("/panel-in"); os.chmod("/panel-in", 0o666)
    write("/panel-log", "", 0o666); write("/sensor", SENSOR, 0o755); write("/desktop", DESKTOP)
    shutil.copy(os.path.realpath("/usr/bin/python3"), "/usr/bin/bunt-shell")
    src = open(HERE + "/host/fpd").read()
    src, k = re.subn(r'            \["/usr/sbin/chroot".*', '            ["/sensor"],', src)
    src, j = re.subn(r"\nREFUSED = 10 ", "\nREFUSED = 0 ", src)
    eq((k, j), (1, 1), "fpd with the simulated sensor"); write("/fpd", src, 0o755)
    write(P + "/fingers.json", json.dumps({"7": {"user": "ann", "uid": uid("ann"), "name": ""}, "12": {"user": "bob", "uid": uid("bob"), "name": ""}}))
    write(P + "/tries.json", json.dumps({"known": ["ann", "bob"]}))


FILES = ("sudo", "sudo-i", "su", "su-l", "polkit-1")
SEAT = int(re.search(r"/user-(\d+)\.slice/", open("/proc/self/cgroup").read() + "/user-1000.slice/")[1])
fpd = desktop = None


def lines(op):
    subprocess.run([HERE + "/host/pam-lines", op, *("/etc/pam.d/" + f for f in FILES)], check=True)


def uid(user):
    return int(sh("id -u " + user))


def screen(who=SEAT):
    write("/run/systemd/seats/seat0", f"IS_SEAT0=1\nACTIVE=c1\nACTIVE_UID={who}\n")


def start():
    global fpd, desktop
    if os.path.exists("/run/tb375fc-fp/socket"):
        os.unlink("/run/tb375fc-fp/socket")
    fpd = subprocess.Popen(["/fpd"], stderr=open("/log", "a"), start_new_session=True)
    while not os.path.exists("/run/tb375fc-fp/socket"):
        time.sleep(.05)
    time.sleep(.1)
    desktop = subprocess.Popen(["setpriv", "--reuid=ann", "--regid=ann", "--init-groups", "/usr/bin/bunt-shell", "-I", "/desktop"], start_new_session=True)
    time.sleep(.2)


def stop():
    for q in (desktop, fpd):
        if q.poll() is None:
            os.killpg(q.pid, signal.SIGKILL)
        q.wait()


def touch(e, wait=.9):
    time.sleep(wait)            # the sensor starts .7 s after the prompt
    with open("/ev", "w") as f:
        f.write(e + "\n")


class Term:
    """A program of a user in a terminal"""
    def __init__(self, command, user="ann", **env):
        self.pid, self.fd = pty.fork()
        if not self.pid:
            u = uid(user)
            os.initgroups(user, u); os.setgid(u); os.setuid(u)
            os.chdir("/")
            os.execve("/bin/sh", ["sh", "-c", command], {"PATH": "/usr/bin:/bin:/usr/sbin", "HOME": "/home/" + user, "LANG": "C.UTF-8", **env})
        self.out, self.start = "", time.time()

    def read(self, until, timeout=5, quiet=False):
        end = time.time() + timeout
        while until not in self.out and time.time() < end:
            if select.select([self.fd], [], [], .1)[0]:
                try:
                    self.out += os.read(self.fd, 4096).decode(errors="replace")
                except OSError:
                    break
        found = until in self.out
        if found:
            self.out = self.out.split(until, 1)[1]
        elif not quiet:
            print(f"     no {until!r} in {self.out!r}")
        return found

    def say(self, text):
        os.write(self.fd, text.encode())

    def end(self, timeout=5):
        stop_at = time.time() + timeout
        while time.time() < stop_at:
            if select.select([self.fd], [], [], .05)[0]:
                try:
                    self.out += os.read(self.fd, 4096).decode(errors="replace")
                except OSError:
                    break
        pid, st = os.waitpid(self.pid, os.WNOHANG)
        for _ in range(40):
            if pid:
                break
            time.sleep(.05); pid, st = os.waitpid(self.pid, os.WNOHANG)
        if not pid:
            os.kill(self.pid, 9); os.waitpid(self.pid, 0); os.close(self.fd)
            return "hangs", self.out
        os.close(self.fd)
        return os.waitstatus_to_exitcode(st), self.out.replace("\r", "").strip()


def plain(command, user="ann", stdin="", timeout=8, **env):
    """The same without a terminal: exit code, stdout, seconds"""
    t = time.time()
    r = subprocess.run(["setpriv", "--reuid=" + user, "--regid=" + user, "--init-groups", "sh", "-c", command], input=stdin, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       text=True, start_new_session=True, timeout=timeout, cwd="/", env={"PATH": "/usr/bin:/bin", "LANG": "C.UTF-8", **env})
    plain.err = r.stderr
    return r.returncode, r.stdout.strip(), time.time() - t


FINGER, ONLY = "password for ann, or touch the fingerprint reader: ", "password for ann: "
SUDO = "sudo -k id -u"


def sudo():
    t = Term(SUDO); eq(t.read(FINGER), True, "sudo offers the finger"); touch("match 7"); eq(t.end(), (0, "0"), "an own finger")
    eq(open("/panel-log").read().split("\n")[1].split(None, 5)[2:], ["sudo", "ann", open("/panel-log").read().split()[5], SUDO], "the desktop showed the command")
    t = Term(SUDO); t.read(FINGER); t.say("pw-ann\n"); eq(t.end(), (0, "0"), "the password at once")
    t = Term(SUDO); t.read(FINGER); touch("match 12"); eq((t.read("does not match"), t.read(FINGER)), (True, True), "the finger of bob is wrong"); touch("nomatch", 0); t.read("does not match"); t.say("pw-ann\n"); eq(t.end()[0], 0, "then the password works")
    t = Term(SUDO); t.read(FINGER); t.say("pw-bob\n"); eq(t.read("try again"), True, "a wrong password"); eq(t.read(FINGER), True, "asks again, with the finger"); touch("match 7"); eq(t.end(), (0, "0"), "which works")
    t = Term(SUDO + "; echo r=$?"); [(t.read(FINGER), t.say("wrong\n")) for _ in range(3)]; eq(t.end()[1].split("\n")[-1], "r=1", "three wrong passwords")
    t = Term(SUDO + "; read -r x; echo left=$x"); t.read(FINGER); t.say("half-a-passw"); touch("match 7"); eq(t.read("0"), True, "a finger while somebody types"); time.sleep(.4); t.say("\n"); eq((t.read("left="), t.end()), (True, (0, "")), "the half password does not go to the shell")
    t = Term(SUDO); t.read(FINGER); echo = termios.tcgetattr(t.fd)[3] & termios.ECHO; t.say("pw-ann\n"); eq((echo, "pw-ann" in t.end()[1]), (0, False), "the password does not show")
    for key, what in (("\x03", "Ctrl-C"), ("\x04", "Ctrl-D")):
        t = Term(f"trap : INT; {SUDO}; echo r=$?; stty -a | grep -o ' echo '"); t.read(FINGER); t.say(key); a = t.end(); eq((a[0], "r=0" in a[1], "echo" in a[1]), (0, False, True), what + " ends it, and the terminal shows letters again")
    for sig in ("TERM", "HUP"):
        t = Term(f"{SUDO}; echo r=$?"); t.read(FINGER); sh(f"pkill -{sig} -x sudo"); eq(t.read(FINGER, 1, True), False, f"SIG{sig}: it does not ask again"); a = t.end(); eq((a[0], "r=0" in a[1]), (0, False), "and ends")
    time.sleep(.2); eq((sh("tail -1 /panel-log")[:4], sh("tail -1 /cmd")), ("end ", "cancel"), "and nothing scans")
    t = Term(SUDO); t.read(FINGER); eq(t.read(ONLY, 5), True, "after some time only the password"); t.say("pw-ann\n"); eq(t.end()[0], 0, "which works")


def programs():
    """Agents and scripts"""
    c, _, s = plain("sudo -k -n id -u"); eq((c, s < 1), (1, True), "-n fails at once")
    for opt in ("-S", "-kS", "-S -p ''", "-u root -S", "--stdin", "--std", "A=b -S"):
        c, o, s = plain(f"sudo -k {opt} id -u", stdin="pw-ann\n"); eq((c, o, s < 1), (0, "0", True), f"{opt}: the password from stdin, without a wait")
    c, o, s = plain("sudo -k -S id -u", stdin="no\nno\nno\n"); eq((c, o), (1, ""), "a wrong one stays wrong")
    t = Term("sudo -k -S id -u"); eq(t.read(ONLY), True, "-S in a terminal"); t.say("pw-ann\n"); eq(t.end()[0], 0, "too")
    t = Term("sudo -k -p 'Give it: ' id -u"); eq(t.read("Give it: "), True, "an own prompt stays exactly as it is"); t.say("pw-ann\n"); eq(t.end()[0], 0, "and works")
    t = Term("sudo -k id -u", SUDO_PROMPT="Now: "); eq(t.read("Now: "), True, "also from SUDO_PROMPT"); t.say("pw-ann\n"); t.end()
    write("/askpass", "#!/bin/sh\necho pw-ann\n", 0o755); c, o, s = plain("sudo -k -A id -u", SUDO_ASKPASS="/askpass"); eq((c, o, s < 1), (0, "0", True), "-A asks its program")
    q = subprocess.Popen(["sh", "-c", "sleep 1; echo 'match 7' > /ev"]); c, o, s = plain(SUDO); q.wait(); eq((c, o), (0, "0"), "without a terminal the finger is enough"); eq("touch the fingerprint reader" in plain.err, True, "it says so on stderr")
    c, o, s = plain("sudo -k -- id -S -n"); eq((s > 2, s < 5), (True, True), "options of the command are not options of sudo, and nobody waits for ever"); eq((c, "a terminal is required" in plain.err), (1, True), "then it fails as before")
    write("/panel-mute", ""); c, o, s = plain(SUDO); eq((c, 1.5 < s < 4), (1, True), "no panel: no scan"); os.unlink("/panel-mute")
    t = Term(f"set -m; {SUDO} > /tmp/bg 2>&1 & sleep 3; cat /tmp/bg; kill %1 2>/dev/null; echo done"); touch("match 7", 1.2); eq(t.read("0"), True, "in the background of a terminal it does not take the keyboard"); t.end()


def field(password, no=None):
    """The desktop sends a password for the prompt that is open"""
    no = no or sh("grep ^ask /panel-log | tail -1").split()[1]
    code = "import socket, sys; s = socket.socket(socket.AF_UNIX); s.connect('/run/tb375fc-fp/socket'); f = s.makefile('rw'); print('answer', sys.argv[1], file=f, flush=True); print(f.readline().strip(), flush=True); sys.argv[2] and print(sys.argv[2], file=f, flush=True) or sys.stdin.read(); print(f.read().strip())"
    return subprocess.Popen(["setpriv", "--reuid=ann", "--regid=ann", "--init-groups", "/usr/bin/bunt-shell", "-I", "-c", code, no, password], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)


def answer():
    """The password in the panel"""
    def later(*passwords):
        time.sleep(1); got.extend(field(p).communicate()[0].split() for p in passwords)
    def agent(*passwords):
        got.clear(); q = threading.Thread(target=later, args=passwords); q.start(); a = plain(SUDO); q.join(); return a
    got = []
    c, o, s = agent("pw-ann"); eq((c, o, got), (0, "0", [["password", "ok"]]), "sudo without a terminal: the password in the panel")
    c, o, s = agent("pw-bob"); eq((c, o, got), (1, "", [["password", "wrong"]]), "a wrong one does not"); eq(4 < s < 7, True, "but gives more time")
    c, o, s = agent("no", "pw-ann"); eq((c, o, got), (0, "0", [["password", "wrong"], ["password", "ok"]]), "a second try")
    t = Term(SUDO); t.read(FINGER); time.sleep(.3); f = field(""); time.sleep(1); eq((t.read("0", .5, True), t.read(ONLY, 2.2, True)), (False, False), "a terminal: the open field allows nothing, and gives more time"); t.say("pw-ann\n"); eq(t.end()[0], 0, "the terminal still takes the password"); f.kill()
    t = Term(SUDO); t.read(FINGER); time.sleep(.3); eq(field("pw-ann").communicate()[0].split(), ["password", "ok"], "the panel for a terminal"); eq(t.end(), (0, "0"), "works too")
    t = Term(SUDO); t.read(FINGER)
    for i in range(5): touch("nomatch", .9 if not i else .2)
    t.read(ONLY); t.say("\x03"); t.end(); c, o, s = agent("pw-ann"); eq((c, o, got), (0, "0", [["password", "ok"]]), "after five wrong fingers"); eq(sh("grep -c ^typed /panel-log"), "1", "the panel starts with the field")


def face():
    """A change to the face recognition"""
    def ask(user="ann", *then):
        q = subprocess.Popen(["/ask", user]); [t() for t in then]; t = time.time(); return q.wait() == 0, time.time() - t
    eq(ask("ann", lambda: touch("match 7"))[0], True, "an own finger"); eq(sh("grep -c 'ask .* face ann' /panel-log"), "1", "the desktop showed it")
    eq(ask("ann", lambda: touch("match 12"))[0], False, "the finger of bob"); eq(ask("ann")[0], False, "nobody")
    eq(ask("ann", lambda: time.sleep(1), lambda: field("pw-ann").communicate())[0], True, "the password in the panel"); eq(ask("ann", lambda: time.sleep(1), lambda: field("pw-bob").communicate())[0], False, "a wrong one")
    a = ask("bob"); eq((a[0], a[1] < 1), (False, True), "bob is not on the screen"); a = ask("joe"); eq((a[0], a[1] < 1), (False, True), "joe has no finger")
    write("/panel-mute", ""); eq(ask("ann")[0], False, "no panel"); os.unlink("/panel-mute")
    os.rename(MODULE, MODULE + ".away"); eq(ask("ann")[0], False, "without the module"); os.rename(MODULE + ".away", MODULE)
    os.kill(fpd.pid, signal.SIGSTOP); eq(ask("ann")[0], False, "the service does not answer"); os.kill(fpd.pid, signal.SIGCONT)


def place():
    """Where the person is, and who has the reader"""
    for name in ("SSH_CONNECTION", "SSH_TTY"):
        t = Term(SUDO, **{name: "1.2.3.4 5 6.7.8.9 22"}); eq(t.read(ONLY, 2), True, name + ": the password at once"); t.say("pw-ann\n"); eq(t.end()[0], 0, "which works")
    screen(uid("bob")); t = Term(SUDO); eq(t.read(ONLY, 2), True, "another user is on the screen"); t.say("pw-ann\n"); eq(t.end()[0], 0, "the password works"); screen()
    a = Term(SUDO); a.read(FINGER); b = Term(SUDO); eq(b.read(ONLY, 2), True, "a second sudo gets only the password"); touch("match 7"); eq(a.end(), (0, "0"), "the finger is for the first one"); eq(select.select([b.fd], [], [], .3)[0], [], "the second one still waits"); b.say("pw-ann\n"); eq(b.end()[0], 0, "for the password")
    a = Term(SUDO); a.read(FINGER); time.sleep(.8); s = socket.socket(socket.AF_UNIX); s.connect("/run/tb375fc-fp/socket"); s.sendall(b"verify ann\n"); eq(a.read(ONLY, 2), True, "the lock screen takes the reader, sudo goes on with the password"); s.close(); a.say("pw-ann\n"); eq(a.end()[0], 0, "which works")
    a = Term(SUDO); a.read(FINGER); time.sleep(.3); no = sh("tail -1 /panel-log").split()[1]; open("/panel-in", "w").write(f"cancel {no}\n"); eq(a.read(ONLY, 2), True, "refused at the desktop: the password"); a.say("\x03"); a.end()


def broken():
    """Each part missing in turn. A wrong password never gets in"""
    def both(what, prompt=ONLY, seconds=3):
        t = Term(SUDO); eq(t.read(prompt, seconds), True, what + ": the password"); t.say("wrong\n"); eq(t.read("try again"), True, "a wrong one is refused"); t.read("password for ann"); t.say("pw-ann\n"); eq(t.end()[0], 0, "the right one works")
    os.kill(fpd.pid, signal.SIGSTOP); both("the service hangs"); os.kill(fpd.pid, signal.SIGCONT)
    t = Term(SUDO); t.read(FINGER); os.killpg(fpd.pid, 9); eq(t.read(ONLY, 3), True, "the service ends during the question"); t.say("pw-ann\n"); eq(t.end()[0], 0, "the password works")
    stop(); both("no service"); os.unlink("/run/tb375fc-fp/socket"); both("no socket"); start()
    os.rename(MODULE, "/m"); both("no module"); os.rename("/m", MODULE)
    write("/tmp/m", ""); os.rename(MODULE, "/m"); shutil.copy("/tmp/m", MODULE); both("a damaged module"); os.rename("/m", MODULE)
    face = "/usr/lib/aarch64-linux-gnu/security/pam_buntos_face.so"; os.rename(face, "/f"); both("no face module", FINGER); os.rename("/f", face)


def strangers():
    """Something else answers instead of the service"""
    fake = "/tmp/fake.py"; stop(); os.path.exists("/run/tb375fc-fp/socket") and os.unlink("/run/tb375fc-fp/socket")
    for answer in ("yes", "matchx", "ask", "ask 1\nmatched", "", "x" * 3000, "ask 1\n" + "x" * 3000):
        write(fake, f"import socket\ns = socket.socket(socket.AF_UNIX); s.bind('/run/tb375fc-fp/socket'); s.listen(5)\nwhile True:\n c, _ = s.accept(); c.recv(99); c.sendall({answer!r}.encode() + b'\\n'); c.close()\n")
        q = subprocess.Popen(["python3", fake]); time.sleep(.3); t = Term(SUDO); eq(t.read("password for ann", 3), True, f"a strange answer {answer[:12]!r}"); t.say("wrong\n"); eq(t.read("try again"), True, "opens nothing"); t.read("password for ann"); t.say("\x03"); t.end(); q.kill(); q.wait(); os.unlink("/run/tb375fc-fp/socket")
    # somebody else who listens on the socket
    q = subprocess.Popen(["setpriv", f"--reuid={uid('ann')}", "--clear-groups", "python3", "-c", "import socket\ns = socket.socket(socket.AF_UNIX); s.bind('/tmp/own'); s.listen(5)\nwhile True:\n c, _ = s.accept()\n try: c.sendall(b'ask 1\\nmatch\\n')\n except OSError: pass"]); time.sleep(.3)
    os.symlink("/tmp/own", "/run/tb375fc-fp/socket"); t = Term(SUDO); eq(t.read(ONLY, 3), True, "a match from a program that is not root counts for nothing"); t.say("\x03"); t.end(); q.kill(); q.wait(); os.unlink("/run/tb375fc-fp/socket")
    start()


def fingers():
    """No finger, blocked, the face"""
    def log(): return open("/face-log").read().split() if os.path.exists("/face-log") else []
    k = len(log()); t = Term(SUDO); t.read(FINGER); t.say("pw-ann\n"); t.end(); eq(log()[k:], ["note-password"], "with a finger the face is not asked")
    k = len(log()); t = Term(SUDO); t.read(FINGER); touch("match 7"); t.end(); eq(log()[k:], [], "a finger is enough")
    k = len(log()); t = Term(SUDO, "joe"); eq(t.read("password for joe: ", 2), True, "a user without a finger: as before"); t.say("pw-joe\n"); t.end(); eq(log()[k:], ["purpose=sudo", "note-password"], "with the face")
    write("/face-ok", ""); t = Term(SUDO, "joe"); eq(t.end(), (0, "0"), "which works"); os.unlink("/face-ok")
    t = Term(SUDO); t.read(FINGER); time.sleep(.8)
    for _ in range(5):
        touch("nomatch", .1)
    eq((t.read("Too many wrong fingers"), t.read(ONLY)), (True, True), "five wrong fingers"); t.say("wrong\n"); t.read("try again"); eq(t.read(ONLY, 3), True, "no finger any more"); t.say("pw-ann\n"); eq(t.end()[0], 0, "the password works")
    t = Term(SUDO); eq(t.read(FINGER, 2), True, "and brings the finger back"); t.say("\x03"); t.end()
    sh("usermod -L ann"); t = Term(SUDO); eq(t.read(FINGER, 1, True), False, "a locked account has no finger"); t.say("\x03"); t.end(); sh("usermod -U ann")


def su():
    t = Term("su bob -c 'id -un'"); eq(t.read("[su] password for bob, or touch the fingerprint reader: "), True, "su asks for bob"); touch("match 7"); eq(t.read("does not match"), True, "the finger of ann is wrong"); touch("match 12", 0); eq((t.read("bob"), t.end()[0]), (True, 0), "the finger of bob is right")
    t = Term("su bob -c 'id -un'"); t.read("reader: "); t.say("pw-ann\n"); eq((t.end()[0]), 1, "the password of ann is wrong")
    t = Term("su - bob -c 'id -un'"); t.read("reader: "); t.say("pw-bob\n"); eq(t.end(), (0, "bob"), "the password of bob")
    c, o, s = plain("su bob -c 'id -un'", stdin="pw-bob\n"); eq((c, o, s < 1), (0, "bob", True), "from stdin")
    t = Term("su bob -c 'id -un'"); t.read("reader: "); t.say("\x03"); a = t.end(); eq((a[0] in (130, -2, 1), "bob" in a[1]), (True, False), f"Ctrl-C ({a[0]})")
    eq(sh("su bob -c 'id -un'"), "bob", "root needs nothing")


class Helper:
    """The window of polkit starts this program and talks to it"""
    def __init__(self, user="ann"):
        a, b = socket.socketpair()
        self.p = subprocess.Popen(["/usr/lib/polkit-1/polkit-agent-helper-1", user], stdin=b, stdout=b, stderr=subprocess.PIPE, text=True, start_new_session=True)
        b.close(); self.s = a; self.s.settimeout(6); self.f = a.makefile(); self.say("cookie")

    def say(self, text):
        self.s.sendall(text.encode() + b"\n")

    def line(self):
        try:
            return self.f.readline().strip()
        except OSError:
            return "timeout"

    def number(self):
        return re.search(r"\(finger (\d+)\)", self.line())[1]

    def ok(self):
        """Without polkitd it always ends with FAILURE; what PAM said is on stderr"""
        err = self.p.communicate()[1]
        return "pam_authenticate failed" not in err


def show(no):
    time.sleep(.1)
    with open("/panel-in", "w") as f:
        f.write(f"shown {no}\n")


def polkit():
    h = Helper(); no = h.number(); show(no); touch("match 7"); eq(h.ok(), True, "polkit: a finger")
    h = Helper(); no = h.number(); show(no); time.sleep(.2); h.say("pw-ann"); eq(h.line()[:20], "PAM_PROMPT_ECHO_OFF ", "a password before the question"); eq(h.ok(), True, "works")
    h = Helper(); no = h.number(); show(no); time.sleep(.2); h.say("wrong"); h.line(); eq(h.ok(), False, "a wrong one does not")
    h = Helper(); h.number(); t = time.time(); eq((h.line()[:20], 1 < time.time() - t < 4), ("PAM_PROMPT_ECHO_OFF ", True), "a window that nobody shows gets no finger"); h.say("pw-ann"); eq(h.ok(), True, "but the password")
    def faces(): return open("/face-log").read().split().count("purpose=admin") if os.path.exists("/face-log") else 0
    h = Helper(); no = h.number(); show(no); time.sleep(.2); h.say(""); eq(h.line()[:20], "PAM_PROMPT_ECHO_OFF ", "OK without a password: the question"); h.say("pw-ann"); eq((h.ok(), faces()), (True, 1), "after the face")
    write("/face-ok", ""); k = faces(); h = Helper(); no = h.number(); show(no); time.sleep(.2); h.say(""); eq((h.ok(), faces() - k), (True, 1), "which can answer then")
    k = faces(); os.kill(fpd.pid, signal.SIGSTOP); h = Helper(); eq((h.line()[:20], faces() - k), ("PAM_PROMPT_ECHO_OFF ", 0), "no answer of the service: no face without OK"); os.kill(fpd.pid, signal.SIGCONT); h.say("pw-ann"); eq(h.ok(), True, "but the password")
    os.unlink("/face-ok")
    h = Helper("bob"); no = h.number(); show(no); touch("match 7"); time.sleep(.8); eq(h.p.poll(), None, "for bob the finger of ann is wrong"); touch("match 12", 0); eq(h.ok(), True, "and that of bob is right")
    h = Helper(); no = h.number(); show(no); time.sleep(.9); h.f.close(); h.s.close(); t = time.time(); h.p.wait(); time.sleep(.2); eq((time.time() - t < 1.5, sh("tail -1 /cmd")), (True, "cancel"), "the window closes: no scan stays")
    h = Helper(); no = h.number(); show(no); t = Term(SUDO); eq(t.read(ONLY, 2), True, "sudo meanwhile gets the password"); touch("match 7"); eq((h.ok(), t.read("0", 1, True)), (True, False), "and the finger is for the window"); t.say("\x03"); t.end()


began = time.time(); install(); screen(); start()
if bad:
    sys.exit("the setup is wrong")
try:
    for part in (sudo, programs, answer, face, place, broken, strangers, fingers, su, polkit):
        if len(sys.argv) < 2 or part.__name__ in sys.argv[1:]:
            print("---", part.__name__); part()
    eq(fpd.poll(), None, "the service still runs")
    eq([w for w in ("pw-", "Traceback") if w in open("/log").read()], [], "no password and no crash in the log")
finally:
    stop()
if bad:
    print(open("/log").read()[-3000:])
print(f"{n - bad} of {n} checks passed in {time.time() - began:.0f} s")
sys.exit(bool(bad))
