#!/usr/bin/env python3
"""One position from GeoClue as a normal app. Arguments: accuracy level, 8 exact, 4 city; "wait" to go on until SIGTERM."""
import signal, sys, time
import gi
gi.require_version("Gio","2.0")
from gi.repository import Gio, GLib
lvl=int(sys.argv[1]); b=Gio.bus_get_sync(Gio.BusType.SYSTEM)
B="org.freedesktop.GeoClue2"; call=lambda p,i,m,a=None: b.call_sync(B,p,i,m,a,None,0,30000,None)
c=call("/org/freedesktop/GeoClue2/Manager",B+".Manager","GetClient").unpack()[0]
s=lambda k,v: call(c,"org.freedesktop.DBus.Properties","Set",GLib.Variant("(ssv)",(B+".Client",k,v)))
s("DesktopId",GLib.Variant("s","some-normal-app")); s("RequestedAccuracyLevel",GLib.Variant("u",lvl))
t=time.time(); l=GLib.MainLoop()
def got(*a):
    o=a[5].unpack()[1]; g=lambda k: call(o,"org.freedesktop.DBus.Properties","Get",GLib.Variant("(ss)",(B+".Location",k))).unpack()[0]
    print("position after %.1f s: %.3f %.3f accuracy %s m"%(time.time()-t,g("Latitude"),g("Longitude"),g("Accuracy"))); l.quit()
b.signal_subscribe(B,B+".Client","LocationUpdated",c,None,0,lambda *a: got(*a))
wait="wait" in sys.argv; got=(lambda *a: None) if wait else got
call(c,B+".Client","Start"); print("start accepted, level",lvl)
signal.signal(signal.SIGTERM,lambda *a: l.quit())
if not wait: GLib.timeout_add_seconds(8,lambda: (print("no position in 8 s"), l.quit()))
l.run(); call(c,B+".Client","Stop")
