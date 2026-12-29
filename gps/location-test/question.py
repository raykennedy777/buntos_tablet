#!/usr/bin/env python3
"""The question of the shell while location is off, its three answers, "Stop Now" and the notes of who got the location (apps.sh starts it).
The real shell, GeoClue, GPS service and tracker, on a screen that nobody sees, 1280 x 960. About 30 s."""
import os, sys

src = open("/opt/gps/location-test/screen.py").read()
# The screen and the helpers of screen.py, without its tests
exec(compile(src[:src.index('gset("reset"')], "screen.py", "exec"))
ONCE, ON, LATER, ICON, STOP, AWAY = (640, 488), (640, 524), (640, 560), (1056, 14), (950, 145), (200, 700)
state = lambda what, name, on: check(what, lambda: (get("State"), get("Enabled")), (name, on))
ask = lambda: subprocess.Popen(["/opt/gps/location-test/geoclue-client.py", "8", "wait"], stdout=subprocess.DEVNULL)
switch = lambda on: subprocess.run(["busctl", "call", "org.buntos.Location1", "/org/buntos/Location1", "org.buntos.Location1", "SetEnabled", "b", on], check=True)


def gone(app):
    app.kill(); app.wait()


gset("reset", "org.buntos.shell", "location-apps"); gset("set", "org.gnome.desktop.interface", "color-scheme", "prefer-light")
switch("false")
shell = subprocess.Popen(["/usr/bin/bunt-shell"], stderr=open("/tmp/pictures/shell.log", "w"))
time.sleep(3); state("location is off", "off", False)
a = ask(); state("an app asks", "asking", False); time.sleep(1); shot("q1-question")
check("an app that waits is not noted", lambda: "Maps" in history(), False)
gone(a); state("the app has gone", "off", False); time.sleep(.5); shot("q2-gone")
a = ask(); state("asks again", "asking", False); time.sleep(.6); click(*ONCE); state("Only This Time", "fix", False)
check("now it is noted", lambda: "Maps" in history(), True)
click(*ICON); shot("q3-once"); click(*STOP); state("Stop Now", "off", False); gone(a); time.sleep(1)
a = ask(); state("asks for the third time", "asking", False); time.sleep(.6); click(*ON); state("Turn On Location", "fix", True); gone(a)
switch("false"); state("turned off", "off", False); time.sleep(1)
a = ask(); state("asks for the last time", "asking", False); time.sleep(.6); click(*LATER); state("Not Now", "refused", False)
click(*ICON); shot("q4-refused"); gone(a)
check("the shell runs", shell.poll, None); shell.terminate()
bad = [l for l in open(f"{OUT}/shell.log") if "panicked" in l or "CRITICAL" in l or "ocation" in l]
check("no error in its log", lambda: bad, [])
switch("true"); sway.terminate()
print("all good")
