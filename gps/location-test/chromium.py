#!/usr/bin/env python3
"""What Chromium browsers do with the location (apps.sh starts it with TEST=chromium.py): the state of a page that asks, who GeoClue sees, and
the sessions of the portal. No test with a good or bad end: it only reports. About 15 s for each browser, all at the same time in turn."""
import json, os, subprocess, sys, tempfile, threading, time

import http.server
import gi
gi.require_version("Gio", "2.0")
from gi.repository import Gio, GLib

PAGE = b"""<!doctype html><title>Map</title><script>window.said = "nothing";
navigator.geolocation.watchPosition(p => said = "position " + p.coords.latitude, e => said = "error " + e.code + " " + e.message, {enableHighAccuracy: true})</script>"""


class Web(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200); self.send_header("Content-Type", "text/html"); self.end_headers(); self.wfile.write(PAGE)
    def log_message(self, *a):
        pass
threading.Thread(target=http.server.ThreadingHTTPServer(("127.0.0.1", 8000), Web).serve_forever, daemon=True).start()
system, session = Gio.bus_get_sync(Gio.BusType.SYSTEM), Gio.bus_get_sync(Gio.BusType.SESSION)


def call(bus, name, path, iface, method, args=None):
    try:
        return bus.call_sync(name, path, iface, method, args, None, Gio.DBusCallFlags.NO_AUTO_START, 5000, None).unpack()[0]
    except GLib.Error as e:
        return e.message[:120]
apps = lambda: call(system, "org.buntos.LocationApps1", "/org/buntos/LocationApps1", "org.buntos.LocationApps1", "List")
comm = lambda pid: open(f"/proc/{pid}/comm").read().strip()
tree = lambda path: [l.split('"')[1] for l in call(session, "org.freedesktop.portal.Desktop", path, "org.freedesktop.DBus.Introspectable", "Introspect").split("\n") if "<node name" in l]


class Browser:
    """The remote protocol over two pipes."""
    def __init__(self, program, *flags):
        r, self.w = os.pipe(); self.r, w = os.pipe()
        self.p = subprocess.Popen(["bash", "-c", f'exec "$0" "$@" 3<&{r} 4>&{w}', program, "--headless=new", "--no-sandbox", "--no-first-run", "--password-store=basic", "--disable-gpu", "--remote-debugging-pipe",
                                   "--user-data-dir=" + tempfile.mkdtemp(), *flags, "about:blank"], pass_fds=[r, w], stderr=open("/tmp/browser.log", "a"), stdout=subprocess.DEVNULL)
        os.close(r); os.close(w)
        self.n, self.rest = 0, b""

    def call(self, method, params={}, sessionId=None):
        self.n += 1
        os.write(self.w, json.dumps({"id": self.n, "method": method, "params": params, **({"sessionId": sessionId} if sessionId else {})}).encode() + b"\0")
        while True:
            while b"\0" in self.rest:
                m, self.rest = self.rest.split(b"\0", 1)
                m = json.loads(m)
                if m.get("id") == self.n:
                    return m.get("result", m)
            got = os.read(self.r, 65536)
            if not got:
                raise EOFError("the browser ended")
            self.rest += got

    def tab(self, url):
        t = self.call("Target.createTarget", {"url": url})["targetId"]
        return self.call("Target.attachToTarget", {"targetId": t, "flatten": True})["sessionId"]

    def js(self, tab, text):
        return self.call("Runtime.evaluate", {"expression": text}, tab)["result"].get("value")


# The portal has a Location part only together with a helper that can show windows
os.environ.update(XDG_CURRENT_DESKTOP="GNOME", WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_LIBINPUT_NO_DEVICES="1", GSK_RENDERER="cairo")
sway = subprocess.Popen(["sway", "-c", "/dev/null"], stderr=subprocess.DEVNULL)
while not (screens := [n for n in os.listdir(os.environ["XDG_RUNTIME_DIR"]) if n.startswith("wayland-") and not n.endswith("lock")]):
    time.sleep(.1)
os.environ["WAYLAND_DISPLAY"] = screens[0]
subprocess.run(["dbus-update-activation-environment", "--systemd", "WAYLAND_DISPLAY", "XDG_CURRENT_DESKTOP", "GSK_RENDERER"])
portal = subprocess.Popen(["/usr/libexec/xdg-desktop-portal"], stderr=open("/tmp/portal.log", "w"))
time.sleep(2)
print("Location part of the portal:", call(session, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.DBus.Properties", "Get",
                                           GLib.Variant("(ss)", ("org.freedesktop.portal.Location", "version"))))
FLAG = "--enable-features=LocationProviderManager:LocationProviderManagerMode/PlatformOnly"
for name, program, *flags in (("Helium", "/opt/helium/helium"), ("Helium, platform only", "/opt/helium/helium", FLAG),
                              ("Chromium of Debian", "/usr/bin/chromium"), ("Chromium of Debian, platform only", "/usr/bin/chromium", FLAG),
                              ("Canary", "/opt/canary/chrome"), ("Canary, platform only", "/opt/canary/chrome", FLAG)):
    if not os.path.exists(program) or os.environ.get("ONLY", "") not in name:
        continue
    try:
        b = Browser(program, *flags)
        print("\n" + name, b.call("Browser.getVersion").get("product"))
        for host in ("127.0.0.1", "localhost"):
            b.call("Browser.grantPermissions", {"origin": f"http://{host}:8000", "permissions": ["geolocation"]})
        tabs = [b.tab("http://127.0.0.1:8000/"), b.tab("http://localhost:8000/")]
        for i in range(12):
            time.sleep(.5)
            said = [b.js(t, "window.said || document.body.innerText.slice(0, 200) + location.href") for t in tabs]
            if "nothing" not in said and apps():
                break
        print("  pages:", said)
    except (EOFError, BrokenPipeError) as e:
        print("  ", e)
    a = apps()
    print("  GeoClue is used by:", [(comm(p), n) for p, n, t in a] if isinstance(a, list) else a)
    s = tree("/org/freedesktop/portal/desktop/session")
    print("  portal sessions:", [(x, tree("/org/freedesktop/portal/desktop/session/" + x), comm(call(session, "org.freedesktop.DBus", "/", "org.freedesktop.DBus", "GetConnectionUnixProcessID", GLib.Variant("(s)", (":" + x.replace("_", "."),))))) for x in s])
    b.p.kill(); b.p.wait(); time.sleep(.5)
portal.kill(); sway.kill()
os.system("tail -5 /tmp/portal.log; grep -i -E 'geoloc|location|FATAL|Received signal' /tmp/browser.log | cut -c1-250 | sort | uniq -c | head -20")
