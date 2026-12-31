"""The whole login: greetd.pam with the real PAM modules and a real gnome-keyring-daemon. Only the
sensor and KeyMint are pretended. Must run as root in a system that is thrown away, because it adds
the users fpkey-test and _greetd, and /etc/pam.d/fpkey-test:

  touch /etc/fpkey-throwaway; make check-pam
"""
import os
import pwd
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from simulator import HERE, PROGRAMS, Client, Tablet, wait_for

USER, GREETER, SERVICE = "fpkey-test", "_greetd", "fpkey-test"
OLD, NEW = "disposable one", "disposable zwei ü"
MODULE = "/usr/local/libexec/tb375fc-fp/pam_tb375fc_keyring.so"
# In the session: finish the start of the daemon on the bus, then ask for the login keyring
SESSION = """dbus-run-session -- sh -c '
gnome-keyring-daemon --start --components=secrets >/dev/null 2>&1
P="--session --print-reply=literal --dest=org.freedesktop.secrets"
dbus-send $P /org/freedesktop/secrets/collection/login org.freedesktop.DBus.Properties.Get \
    string:org.freedesktop.Secret.Collection string:Locked
{more}
'"""


class Login(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if os.getuid() or not os.path.exists("/etc/fpkey-throwaway"):
            sys.exit(__doc__)
        for name in (USER, GREETER):
            subprocess.run(["userdel", "-rf", name], stderr=subprocess.DEVNULL, check=False)
            subprocess.run(["useradd", "-m", "-s", "/bin/sh", name], check=True)
        cls.uid = pwd.getpwnam(USER).pw_uid

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="fpkey-")
        os.chmod(self.dir, 0o755)
        self.addCleanup(shutil.rmtree, self.dir)
        self.passwd(OLD)
        shutil.rmtree(f"/home/{USER}/.local", ignore_errors=True)
        shutil.rmtree(f"/run/user/{self.uid}", ignore_errors=True)
        os.makedirs(f"/run/user/{self.uid}", mode=0o700)
        os.chown(f"/run/user/{self.uid}", self.uid, self.uid)
        self.t = Tablet(self.dir, USER, GREETER, accounts="/etc/shadow")
        self.addCleanup(self.t.close)
        os.chmod(self.dir + "/fpd-socket", 0o666)
        self.pam()

    def pam(self, module=PROGRAMS + "/pam_tb375fc_keyring.so", drop=""):
        """The file that gets installed. Only the paths of the test programs differ."""
        with open(HERE + "/../host/tb375fc-fp") as f:
            command = f.read().replace("/run/tb375fc-fp/socket", self.dir + "/fpd-socket")
        with open(self.dir + "/tb375fc-fp", "w") as f:
            f.write(command)
        os.chmod(self.dir + "/tb375fc-fp", 0o755)
        with open(HERE + "/greetd.pam") as f:
            text = f.read()
        self.assertEqual((text.count(MODULE), text.count("/usr/local/bin/tb375fc-fp")), (2, 2))
        text = text.replace(MODULE, module).replace("/usr/local/bin/tb375fc-fp", self.dir + "/tb375fc-fp")
        if drop:
            text = "\n".join(x for x in text.split("\n") if drop not in x)
        with open("/etc/pam.d/" + SERVICE, "w") as f:
            f.write(text)

    @staticmethod
    def passwd(password):
        subprocess.run(["chpasswd"], input=f"{USER}:{password}\n", text=True, check=True)

    def login(self, password="", more=""):
        """Returns the line of pamlogin and whether the login keyring is open (None: no session)."""
        p = subprocess.run([PROGRAMS + "/pamlogin", SERVICE, USER, SESSION.replace("{more}", more)],
                           input=password + "\n", stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                           env={"PATH": "/usr/bin:/bin", "FPKEY_TEST_DIR": self.dir}, timeout=60, check=False)
        subprocess.run(["pkill", "-9", "-u", USER], check=False)
        wait_for(lambda: subprocess.run(["pgrep", "-u", USER], stdout=subprocess.DEVNULL, check=False).returncode)
        shutil.rmtree(f"/run/user/{self.uid}/keyring", ignore_errors=True)
        first, _, rest = p.stdout.partition("\n")
        locked = re.search(r"boolean (true|false)", rest)
        self.session = rest
        return first, locked and locked[1] == "false"

    def finger(self, event="finger 7"):
        """The login screen, as its own user."""
        real = os.geteuid()
        os.seteuid(pwd.getpwnam(GREETER).pw_uid)
        try:
            c = Client(self.dir + "/fpd-socket", "verify " + USER)
        finally:
            os.seteuid(real)
        self.assertEqual(c.read(), "scan")
        before = len(self.t.commands())
        wait_for(lambda: any("sensor auth" in x for x in self.t.commands()[before:]), 3)
        self.t.touch(event)
        self.assertEqual(c.read(), "match")
        c.close()

    BY_FINGER = "auth 0 account 0 cred 0 session 0 prompts 0 item 0"
    BY_PASSWORD = "auth 0 account 0 cred 0 session 0 prompts 1 item 0"
    DENIED = "auth 7 account -1 cred -1 session -1 prompts 1 item 0"

    def ready(self):
        """The first password login makes the login keyring, with a secret in it."""
        self.assertEqual(self.login(OLD, 'printf %s sesame | secret-tool store --label=x test yes')[0], self.BY_PASSWORD)
        self.assertIn("Enabled.", self.t.enable(OLD), self.t.logged())

    LOOKUP = "timeout 5 secret-tool lookup test yes"

    def test_finger_opens_the_keyring(self):
        self.ready()
        self.finger()
        self.assertEqual(self.login(more=self.LOOKUP), (self.BY_FINGER, True))
        self.assertIn("sesame", self.session)
        self.assertEqual(self.login("wrong"), (self.DENIED, None))      # the claim was for one login
        self.assertEqual(self.login(OLD), (self.BY_PASSWORD, True))     # as before
        self.assertEqual(self.login(""), (self.DENIED, None))

    def test_today(self):
        """Not enabled: the finger logs in and the keyring stays closed. This is the reported problem."""
        self.login(OLD)
        self.finger()
        self.assertEqual(self.login(), (self.BY_FINGER, False))

    def test_every_failure_leaves_the_login(self):
        self.ready()

        def both(closed=False):
            self.finger()
            self.assertEqual(self.login(), (self.BY_FINGER, closed))
            self.assertEqual(self.login("wrong"), (self.DENIED, None))
            self.assertEqual(self.login(OLD), (self.BY_PASSWORD, True))
        self.pam(module="/nonexistent/module.so")
        both()
        self.pam(drop="pam_gnome_keyring")
        self.finger()
        self.assertEqual(self.login(), (self.BY_FINGER, False))
        self.pam()
        self.t.fault("unwrap hang")
        start = time.monotonic()
        both()
        self.assertLess(time.monotonic() - start, 20)
        self.t.fault("begin -1000")
        time.sleep(0.4)
        both()
        self.t.fault("")
        self.t.stop_keyd()
        both()
        with open(self.t.record, "r+b") as f:
            f.truncate(500)
        self.t.start_keyd()
        both()

    def test_new_finger_behind_our_back(self):
        """The fingers changed without fpd: no login renews the record, the person must switch it on again."""
        self.ready()
        self.t.tee(auth=999, fingers=[7, 11])
        self.finger()
        self.assertEqual(self.login(), (self.BY_FINGER, False))
        self.assertTrue(self.t.status().startswith("Off: the fingers changed"), self.t.status())
        self.assertEqual(self.login(OLD), (self.BY_PASSWORD, True))
        self.assertTrue(self.t.status().startswith("Off: the fingers changed"), self.t.status())

    def test_password_changed_by_root(self):
        """The keyring still has the old password, so it stays closed: no lockout, no loop. After its
        password follows, a finger works again."""
        self.ready()
        self.passwd(NEW)
        self.finger()
        self.assertEqual(self.login(), (self.BY_FINGER, False))
        self.assertEqual(self.login(OLD), (self.DENIED, None))
        self.assertEqual(self.login(NEW), (self.BY_PASSWORD, False))
        self.assertTrue(wait_for(lambda: self.t.status().startswith("On:"), 10), self.t.status())
        self.finger()
        self.assertEqual(self.login(), (self.BY_FINGER, False))
        shutil.rmtree(f"/home/{USER}/.local")           # a keyring with the new password
        self.assertEqual(self.login(NEW), (self.BY_PASSWORD, True))
        self.finger()
        self.assertEqual(self.login(), (self.BY_FINGER, True))

    def test_other_users_get_nothing(self):
        self.ready()
        self.finger()
        uid = pwd.getpwnam(USER).pw_uid
        code = "import socket,sys; s=socket.socket(socket.AF_UNIX); s.connect(sys.argv[1])"
        for who in (uid, pwd.getpwnam(GREETER).pw_uid):
            p = subprocess.run(["setpriv", f"--reuid={who}", "--clear-groups", "python3", "-c", code,
                                self.dir + "/key-socket"], stderr=subprocess.PIPE, text=True, check=False)
            self.assertIn("PermissionError", p.stderr)
        # also with an open door, the service looks at who asks
        os.chmod(self.dir + "/key-socket", 0o666)
        code += "; s.send(b'take %s\\n'); print(s.recv(100))" % USER
        p = subprocess.run(["setpriv", f"--reuid={uid}", "--clear-groups", "python3", "-c", code,
                            self.dir + "/key-socket"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, check=False)
        self.assertNotIn("secret", p.stdout)
        self.assertEqual(self.t.take(), OLD)            # root, as the PAM module
        # a scan by a program of the user gives yes or no, and no KeyMint operation
        with open(self.dir + "/seat", "w") as f:        # the user is in front of the screen
            f.write(f"ACTIVE_UID={uid}\n")
        before = len(self.t.commands())
        p = subprocess.Popen(["setpriv", f"--reuid={uid}", "--clear-groups", "env", "PAM_USER=" + USER,
                              self.dir + "/tb375fc-fp", "verify"], stdout=subprocess.PIPE, text=True)
        wait_for(lambda: self.t.commands()[before:])
        self.assertEqual(self.t.commands()[before:], ["sensor auth"])
        self.t.touch("finger 7")
        self.assertIn("match", p.communicate()[0])
        self.assertIsNone(self.t.take())


if __name__ == "__main__":
    unittest.main(warnings="ignore")
