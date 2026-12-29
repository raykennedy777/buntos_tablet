#!/usr/bin/env python3
"""Which app and which tab uses the location: the real tracker, GeoClue and Firefox in a machine with systemd (apps.sh starts it). About 40 s.
A position comes from the invented receiver of service/test.py."""
import glob, http.server, json, os, subprocess, sys, threading, time

import gi
gi.require_version("Gio", "2.0")
from gi.repository import Gio, GLib
sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
sys.dont_write_bytecode = True
from marionette import Firefox

HERE = os.path.dirname(os.path.realpath(__file__))
PAGE = b"""<!doctype html><title>Page</title><script>let got = 0, id;
document.title = decodeURIComponent(location.search.slice(1));
const watch = () => id = navigator.geolocation.watchPosition(() => got++, e => document.title = "error " + e.message);
</script>"""


def check(what, f, want, seconds=15):
    end = time.time() + seconds
    while (got := f()) != want and time.time() < end:
        time.sleep(0.1)
    ok = got == want
    print("ok  " if ok else "BAD ", what, "" if ok else f"{got!r}, not {want!r}", flush=True)
    if not ok:
        sys.exit(1)


bus = Gio.bus_get_sync(Gio.BusType.SYSTEM)
def apps():
    try:
        got = bus.call_sync("org.buntos.LocationApps1", "/org/buntos/LocationApps1", "org.buntos.LocationApps1", "List", None, None, 0, 5000, None).unpack()[0]
    except GLib.Error:
        return []
    return [(pid, name) for pid, name, start in got if abs(start - time.time()) < 600]


run = os.environ["XDG_RUNTIME_DIR"] + "/buntos-location"
def tabs():
    return [(t["title"], t["host"], t["private"]) for f in glob.glob(run + "/*.json") for t in json.load(open(f))["tabs"]]


class Web(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200); self.send_header("Content-Type", "text/html"); self.end_headers(); self.wfile.write(PAGE)
    def log_message(self, *a):
        pass
threading.Thread(target=http.server.ThreadingHTTPServer(("127.0.0.1", 8000), Web).serve_forever, daemon=True).start()

# A normal app
client = lambda: subprocess.Popen([sys.executable, HERE + "/geoclue-client.py", "8", "wait"], stdout=subprocess.DEVNULL)
check("nobody at first", apps, [])
a = client(); check("an app, with its process and name", apps, [(a.pid, "some-normal-app")])
b = client(); check("a second one", lambda: sorted(apps()), sorted([(a.pid, "some-normal-app"), (b.pid, "some-normal-app")]))
a.kill(); check("the first one is killed", apps, [(b.pid, "some-normal-app")])
b.terminate(); check("the second one stops", apps, [])

# Firefox: the button of its own question, as a person would press it
profile = subprocess.check_output(["mktemp", "-d"], text=True).strip()
# Without this the remote protocol sets preferences of its own, also for the location
open(profile + "/user.js", "w").write('user_pref("remote.prefs.recommended", false); user_pref("browser.aboutwelcome.enabled", false); user_pref("datareporting.policy.dataSubmissionEnabled", false);\n')
ff = subprocess.Popen(["/usr/lib/firefox-esr/firefox-esr", "--headless", "--no-remote", "--profile", profile, "--marionette", "--remote-allow-system-access"],
                      stdout=subprocess.DEVNULL, stderr=open("/tmp/firefox.log", "w"))
f = Firefox()
OPEN = """const p = Services.scriptSecurityManager.getSystemPrincipal();
          const w = arguments[1] ? [...Services.wm.getEnumerator("navigator:browser")].find(w => PrivateBrowsingUtils.isWindowPrivate(w)) : window;
          w.gBrowser.selectedTab = w.gBrowser.addTab(arguments[0], {triggeringPrincipal: p}); """
IN_PAGE = """const w = arguments[2] ? [...Services.wm.getEnumerator("navigator:browser")].find(w => PrivateBrowsingUtils.isWindowPrivate(w)) : window;
             const t = w.gBrowser.tabs.find(t => t.label == arguments[0]); w.gBrowser.selectedTab = t;
             t.linkedBrowser.messageManager.loadFrameScript("data:,content.wrappedJSObject.eval(" + JSON.stringify(arguments[1]) + ")", false);"""
ALLOW = """const w = arguments[0] ? [...Services.wm.getEnumerator("navigator:browser")].find(w => PrivateBrowsingUtils.isWindowPrivate(w)) : window;
           const n = w.PopupNotifications.getNotification("geolocation"); if (!n) return false; n.mainAction.callback({checkboxChecked: false}); n.remove(); return true;"""
labels = lambda: f.js("return gBrowser.tabs.map(t => t.label)")


def page(title, host="localhost", private=False):
    f.js(OPEN, f"http://{host}:8000/?{title}", private)
    f_labels = lambda: title in f.js("return [...Services.wm.getEnumerator('navigator:browser')].flatMap(w => w.gBrowser.tabs.map(t => t.label))")
    check(f"page {title} is open", f_labels, True)


def ask(title, private=False):
    f.js(IN_PAGE, title, "watch()", private)
    check(f"{title} asks, and the user allows it", lambda: f.js(ALLOW, private), True)


check("the file of the desktop did not fail", lambda: f.js("return Services.prefs.getStringPref('general.config.filename')"), "tb375fc-location.cfg")
page("Map"); page("Weather", "weather.localhost"); page("Other")
check("no tab before a request", tabs, [])
ask("Map")
check("Firefox uses the location", lambda: [p for p, n in apps()], [ff.pid])
check("its tab", tabs, [("Map", "localhost", False)])
ask("Weather")
check("both tabs", tabs, [("Map", "localhost", False), ("Weather", "weather.localhost", False)])
f.js(IN_PAGE, "Map", "document.title = 'Map 2'"); check("a new title", tabs, [("Map 2", "localhost", False), ("Weather", "weather.localhost", False)])
f.js("gBrowser.removeTab(gBrowser.tabs.find(t => t.label == 'Map 2'))"); check("a closed tab", tabs, [("Weather", "weather.localhost", False)])
f.js("OpenBrowserWindow({private: true})")
check("a private window", lambda: f.js("return [...Services.wm.getEnumerator('navigator:browser')].filter(w => PrivateBrowsingUtils.isWindowPrivate(w) && w.gBrowserInit?.delayedStartupFinished).length"), 1)
page("Secret", private=True); ask("Secret", True)
check("a private tab has no title", tabs, [("Weather", "weather.localhost", False), ("", "", True)])
f.js("[...Services.wm.getEnumerator('navigator:browser')].find(w => PrivateBrowsingUtils.isWindowPrivate(w)).close()")
check("the private window is closed", tabs, [("Weather", "weather.localhost", False)])
f.js("gBrowser.replaceTabWithWindow(gBrowser.tabs.find(t => t.label == 'Weather'))")
check("the tab gets a window of its own", lambda: f.js("return [...Services.wm.getEnumerator('navigator:browser')].map(w => w.gBrowser.tabs.map(t => t.label).includes('Weather')).join()"), "false,true")
time.sleep(0.5); check("and is still there", tabs, [("Weather", "weather.localhost", False)])
f.js("[...Services.wm.getEnumerator('navigator:browser')][1].gBrowser.selectedBrowser.reload()"); check("a page that is loaded again", tabs, [])
check("Firefox has stopped", apps, [], 30)
page("Late"); ask("Late"); check("again", tabs, [("Late", "localhost", False)])
f.js(IN_PAGE, "Late", "navigator.geolocation.clearWatch(id)"); check("the page stops by itself, and stays open", tabs, [], 30)
check("Firefox has stopped", apps, [], 30)
f.js(IN_PAGE, "Late", "watch()"); check("allowed for now: no question", lambda: tabs() or f.js(ALLOW, False) and tabs(), [("Late", "localhost", False)])
f.js("setTimeout(() => Services.startup.quit(Services.startup.eForceQuit), 100)")
check("Firefox ends", apps, []); ff.wait(20)
check("no file is left", lambda: os.listdir(run), [])
print("all good")
