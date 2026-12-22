# An app that needs N ms per frame: how many frames per second the compositor lets it draw, and the longest gap.
# pace.py <seconds per step> <ms>...
import gi,sys,time
gi.require_version("Gtk","4.0"); from gi.repository import Gtk,Gdk,Graphene
span=float(sys.argv[1]); steps=[float(x) for x in sys.argv[2:]]; out=[]; T=[]; state=dict(i=0,t=time.monotonic()+.7)
def tick(w,clock):
    now=time.monotonic(); e=now+steps[state["i"]]/1000
    if now>state["t"]: T.append(now)
    if now>state["t"]+span:
        out.append(f"{steps[state['i']]:g} ms: {(len(T)-1)/(T[-1]-T[0]):3.0f}/s (gap {max(b-a for a,b in zip(T,T[1:]))*1000:3.0f})")
        T.clear(); state["i"]+=1; state["t"]=now+.2
        if state["i"]==len(steps): print("   ".join(out),flush=True); app.quit(); return False
    while time.monotonic()<e: pass
    w.queue_draw(); return True
class Area(Gtk.Widget):
    def do_snapshot(w,s):
        c=Gdk.RGBA(); c.parse("#3366cc"); s.append_color(c,Graphene.Rect().init((time.monotonic()*300)%max(1,w.get_width()),0,40,w.get_height()))
def start(app):
    w=Gtk.ApplicationWindow(application=app,default_width=500,default_height=300); a=Area(); a.add_tick_callback(tick); w.set_child(a); w.present()
app=Gtk.Application(flags=32); app.connect("activate",start); app.run([])
