# Inside dbus-run-session with WAYLAND_DISPLAY of a test compositor. drawer.py <shell> <opens> [hold seconds]
# Opens the app drawer over D-Bus as the compositor does, and reads WAYLAND_DEBUG of the shell.
import subprocess,sys,time,threading,re,os
from gi.repository import Gio,GLib
N,I,P=os.environ["BN"],os.environ["BI"],os.environ["BP"]
c=Gio.bus_get_sync(Gio.BusType.SESSION); own=Gio.bus_own_name_on_connection(c,N,0,None,None)
ctx=GLib.MainContext.default()
def spin(s):
    e=time.monotonic()+s
    while time.monotonic()<e:
        ctx.iteration(False); time.sleep(.002)
spin(.3)
sh=subprocess.Popen([sys.argv[1]],env=dict(os.environ,WAYLAND_DEBUG="client"),stderr=subprocess.PIPE,stdout=subprocess.DEVNULL)
ev=[]
def rd():
    for l in sh.stderr: ev.append((time.monotonic(),l.decode(errors="replace").rstrip()))
threading.Thread(target=rd,daemon=True).start()
def cpu():
    a=open(f"/proc/{sh.pid}/stat").read().rsplit(")",1)[1].split(); return (int(a[11])+int(a[12]))*10
hold=float(sys.argv[3]) if len(sys.argv)>3 else .9
spin(4.5)
for n in range(int(sys.argv[2])):
    if os.path.exists("/run/boost-key.fifo") and os.environ.get("KEY"): open("/run/boost-key.fifo","w").write("k\n")
    i=len(ev); t=time.monotonic(); c0=cpu()
    c.emit_signal(None,P,I,"ShortcutActivated",GLib.Variant("(s)",("launcher.show",))); spin(hold)
    seg=ev[i:]; surf=None
    for _,l in seg:
        m=re.search(r'get_layer_surface\(.*?(wl_surface[#@]\d+).*"bunt-launcher"',l)
        if m: surf=m.group(1)
    if surf: last=surf
    s=surf or last
    com=[(x-t)*1000 for x,l in seg if s+".commit" in l]; att=[(x-t)*1000 for x,l in seg if s+".attach(" in l and "nil" not in l]
    if n==0: open("/tmp/drawer-first.log","w").write("\n".join(f"{(x-t)*1000:8.1f} {l}" for x,l in seg))
    gaps=[b-a for a,b in zip(att,att[1:])]
    print(f"open {n+1}: first picture {att[0]:.0f} ms, last {att[-1]:.0f} ms, frames {len(att)}, worst gap {max(gaps or [0]):.0f} ms, shell cpu {cpu()-c0} ms" if att else f"open {n+1}: no picture ({len(seg)} lines)",flush=True)
    c.emit_signal(None,P,I,"ShortcutActivated",GLib.Variant("(s)",("launcher.show",))); spin(float(os.environ.get("PAUSE",".5")))
sh.kill()
