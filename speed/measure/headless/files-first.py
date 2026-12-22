# Inside in-rig.sh, new session bus. First start of Files after a login, from a cold cache.
# FIX = none | mon (the five volume monitors run) | service (Files was once loaded without a window) | both
import sys,os,time,subprocess,json
sys.argv=["x","0"]; import files
from gi.repository import Gio,GLib
L="/tmp/files-used.json"; fix=os.environ["FIX"]
c=Gio.bus_get_sync(Gio.BusType.SESSION)
def st(ns):
    for n in ns:
        try: c.call_sync("org.freedesktop.DBus","/","org.freedesktop.DBus","StartServiceByName",GLib.Variant("(su)",(n,0)),None,0,8000,None)
        except Exception as e: print("PRE",n,e)
st(["org.freedesktop.portal.Desktop","org.a11y.Bus","org.gtk.vfs.Daemon"])	# these run already in a real session
if os.path.exists(L): files.used|=set(json.load(open(L))); files.evict()
if fix in("mon","both"): st("org.gtk.vfs.%sVolumeMonitor"%x for x in("UDisks2","MTP","GPhoto2","Goa","Afc"))
if fix in("service","both"):
    p=subprocess.Popen(["nautilus","--gapplication-service"],stderr=subprocess.DEVNULL,stdout=subprocess.DEVNULL); time.sleep(3)
    subprocess.run(["nautilus","-q"],stderr=subprocess.DEVNULL); print("   exited by request:",p.wait(5)) if os.environ.get("V") else p.wait(5)
if fix=="unit":
    subprocess.run("gdbus call --session --timeout 20 --dest org.gnome.Nautilus --object-path /org/gnome/Nautilus --method org.freedesktop.DBus.Peer.Ping".split(),stdout=subprocess.DEVNULL,check=True); time.sleep(4)
    def pid(n): return c.call_sync("org.freedesktop.DBus","/","org.freedesktop.DBus","GetConnectionUnixProcessID",GLib.Variant("(s)",(n,)),None,0,-1,None).unpack()[0]
    os.kill(pid("org.gtk.vfs.AfcVolumeMonitor"),15); os.kill(pid("org.gnome.Nautilus"),15)	# in real use it has ended by itself
time.sleep(1.5); print(fix,end=" ")
files.one("warm"); json.dump(sorted(files.used),open(L,"w"))
