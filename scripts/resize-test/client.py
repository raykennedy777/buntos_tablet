import gi,sys,time,os
gi.require_version("Gtk","4.0")
from gi.repository import Gtk,Gdk,GLib
DELAY=float(sys.argv[1]); log=open(sys.argv[2],"w",buffering=1)
class A(Gtk.DrawingArea):
    def __init__(s): super().__init__(); s.set_draw_func(s.d)
    def d(s,a,cr,w,h):
        time.sleep(DELAY); cr.set_source_rgb(1,0,1); cr.paint(); log.write("%.4f draw %d %d\n"%(time.time(),w,h))
def act(app):
    w=Gtk.ApplicationWindow(application=app); w.set_decorated(False); w.set_default_size(500,350); w.set_child(A()); w.present()
app=Gtk.Application(application_id="t.t"); app.connect("activate",act); app.run([])
