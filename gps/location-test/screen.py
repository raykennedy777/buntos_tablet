#!/usr/bin/env python3
"""The sign in the menu bar and System Settings › Location, with pictures (apps.sh starts it): the real shell, Settings, tracker, GeoClue and Firefox
on a screen that nobody sees. A position comes from the invented receiver. About 40 s."""
import json, os, signal, subprocess, sys, time

OUT = "/tmp/pictures"
os.makedirs(OUT, exist_ok=True)
sys.argv = [sys.argv[0]]
src = open("/opt/gps/location-test/apps.py").read()
# The helpers of apps.py, without its tests
exec(compile(src[:src.index("# A normal app")] + src[src.index("# Firefox: the button"):src.index('check("the file of the desktop')], "apps.py", "exec"))

os.environ.update(XDG_CURRENT_DESKTOP="buntOS", XDG_SESSION_TYPE="wayland", WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_LIBINPUT_NO_DEVICES="1",
                  GSK_RENDERER="cairo", LIBGL_ALWAYS_SOFTWARE="1", LANG=os.environ.get("TEST_LANG", "C.UTF-8"), GTK_A11Y="none", GDK_DEBUG="no-portals",  # the portal waits for a desktop that is not here
                   SWAYSOCK="/tmp/sway.sock")
open("/tmp/sway.conf", "w").write("output HEADLESS-1 resolution 1280x960\noutput * bg #4a6a8a solid_color\ndefault_border none\nfor_window [app_id=org.buntos.Settings] floating enable, resize set 900 860, move position 20 60\n")
sway = subprocess.Popen(["sway", "-c", "/tmp/sway.conf"], stderr=open("/tmp/sway.log", "w"))
check("a screen", lambda: os.path.exists("/tmp/sway.sock"), True)
os.environ["WAYLAND_DISPLAY"] = next(n for n in sorted(os.listdir(os.environ["XDG_RUNTIME_DIR"])) if n.startswith("wayland-") and not n.endswith("lock"))
from pointer import Pointer
mouse = Pointer(1280, 960)
click = mouse.click
shot = lambda name: subprocess.run(["grim", f"{OUT}/{name}.png"])
get = lambda name: json.loads(subprocess.check_output(["busctl", "--json=short", "get-property", "org.buntos.Location1", "/org/buntos/Location1", "org.buntos.Location1", name]))["data"]
gset = lambda *a: subprocess.run(["gsettings", *a], check=True)
history = lambda: subprocess.check_output(["gsettings", "get", "org.buntos.shell", "location-apps"], text=True)

gset("reset", "org.buntos.shell", "location-apps"); gset("set", "org.gnome.desktop.interface", "color-scheme", "prefer-light")
subprocess.run(["busctl", "--user", "call", "org.freedesktop.impl.portal.PermissionStore", "/org/freedesktop/impl/portal/PermissionStore",
                "org.freedesktop.impl.portal.PermissionStore", "SetPermission", "sbssas", "location", "true", "location", "org.example.Weather", "2", "EXACT", "1790000000"], check=True)
shell = subprocess.Popen(["/usr/bin/bunt-shell"], stderr=open("/tmp/pictures/shell.log", "w"))
settings = subprocess.Popen(["/usr/bin/bunt-settings", "location"], stderr=open("/tmp/pictures/settings.log", "w"))
time.sleep(4); shot("1-nobody")
LONG = "Trams and buses near me - live departures for every stop"
f.js(OPEN, "http://localhost:8000/?" + LONG.replace(" ", "%20"), False); page("Map", "maps.localhost")
check("the page is open", lambda: LONG in labels(), True)
ask("Map"); ask(LONG)
maps = subprocess.Popen(["/opt/gps/location-test/geoclue-client.py", "8", "wait"], stdout=subprocess.DEVNULL)
f.js("OpenBrowserWindow({private: true})")
check("a private window", lambda: f.js("return [...Services.wm.getEnumerator('navigator:browser')].filter(w => PrivateBrowsingUtils.isWindowPrivate(w) && w.gBrowserInit?.delayedStartupFinished).length"), 1)
page("Secret", private=True); ask("Secret", True)
check("two apps", lambda: len(apps()), 2); check("three tabs", lambda: len(tabs()), 3)
check("the shell notes them", lambda: all(a in history() for a in ("firefox-esr", "org.example.Maps")), True)
time.sleep(1); shot("2-used")
SIGN = [int(n) for n in os.environ.get("SIGN", "1056 14").split()]
click(*SIGN); shot("3-menu")
f.js(IN_PAGE, "Map", "document.title = 'Berlin'"); time.sleep(1); shot("4-menu-new-title")
click(640, 940)
gset("set", "org.gnome.desktop.interface", "color-scheme", "prefer-dark"); time.sleep(1)
click(*SIGN); shot("5-menu-dark"); click(640, 940)
SWITCH = [int(n) for n in os.environ.get("SWITCH", "870 150").split()]
click(*SWITCH); check("the switch in Settings turns location off", lambda: get("Enabled"), False); time.sleep(1); shot("6-off-dark")
click(*SWITCH); check("and on", lambda: get("Enabled"), True)
maps.kill(); ff.terminate(); time.sleep(1); shot("7-after")
weather = lambda: subprocess.check_output(["busctl", "--user", "call", "org.freedesktop.impl.portal.PermissionStore", "/org/freedesktop/impl/portal/PermissionStore",
                                           "org.freedesktop.impl.portal.PermissionStore", "Lookup", "ss", "location", "location"], text=True)
if os.environ["LANG"] == "C.UTF-8":  # the place is another one in other languages
    click(866, 443); check("the switch of the Flatpak app takes the permission back", lambda: '"NONE" "1790000000"' in weather(), True); time.sleep(1); shot("8-taken-back")
    click(866, 443); check("and gives it again", lambda: '"EXACT" "1790000000"' in weather(), True)
for name, p in (("shell", shell), ("settings", settings)):
    check(f"{name} runs", p.poll, None); p.terminate()
    log = [l for l in open(f"{OUT}/{name}.log") if "location" in l.lower() or "panicked" in l or "Location" in l]
    print("".join(log), end="")
sway.terminate()
print("all good")
