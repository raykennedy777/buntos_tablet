#!/usr/bin/env python3
"""Parts for desktop.sh, on its private buses.
  desktop-parts.py service <folder>      our real GPS service with the invented receiver of service/test.py. It starts again when it ends
  desktop-parts.py compositor <folder>   a stand-in for the compositor: only the input mode, from the file <folder>/mode"""
import os, sys, time
HERE = os.path.dirname(os.path.realpath(__file__))
what, d = sys.argv[1:3]
if what == "service":
    # The service and its test use the session bus with GPS_TEST_BUS: here that is the private "system" bus
    os.environ["DBUS_SESSION_BUS_ADDRESS"] = os.environ["DBUS_SYSTEM_BUS_ADDRESS"]
    os.environ["GPS_TEST_BUS"] = "1"
    sys.path.insert(0, HERE + "/../service")
    sys.dont_write_bytecode = True
    import test
    test.SECOND = 0.1
    r = test.Run()
    os.symlink(r.d, d + "/gps")
    while True:
        r.p.wait()
        time.sleep(0.2)
        r.launch()
from gi.repository import Gio, GLib
X = """<node><interface name="org.buntos.Compositor1"><method name="GetInputMode"><arg direction="out" type="s"/></method>
<signal name="InputModeChanged"><arg type="s"/></signal></interface></node>"""
P, I = "/org/buntos/Compositor", "org.buntos.Compositor1"
mode = lambda: open(d + "/mode").read().strip()
c = Gio.bus_get_sync(Gio.BusType.SESSION)
c.register_object(P, Gio.DBusNodeInfo.new_for_xml(X).interfaces[0], lambda *a: a[-1].return_value(GLib.Variant("(s)", (mode(),))), None, None)
Gio.bus_own_name_on_connection(c, "org.buntos.Compositor", 0, None, None)
last = [mode()]
def look():
    if mode() != last[0]:
        last[0] = mode()
        c.emit_signal(None, P, I, "InputModeChanged", GLib.Variant("(s)", (last[0],)))
    return True
GLib.timeout_add(100, look)
GLib.MainLoop().run()
