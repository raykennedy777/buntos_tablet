"""A test window that draws slowly. usage: client.py <seconds per draw> <log file>"""
import gi,sys,time
gi.require_version("Gtk","4.0"); gi.require_version("Graphene","1.0")
from gi.repository import Gtk,Gdk,Graphene
DELAY=float(sys.argv[1]); log=open(sys.argv[2],"w",buffering=1)
PINK=Gdk.RGBA(); PINK.parse("#ff00ff")
class A(Gtk.Widget):
    def do_snapshot(s,snap):
        w,h=s.get_width(),s.get_height(); time.sleep(DELAY)
        r=Graphene.Rect(); r.init(0,0,w,h); snap.append_color(PINK,r); log.write("%.4f draw %d %d\n"%(time.time(),w,h))
def act(app):
    w=Gtk.ApplicationWindow(application=app); w.set_default_size(500,350); a=A(); a.set_hexpand(True); a.set_vexpand(True); w.set_child(a); w.present()
app=Gtk.Application(application_id="t.t"); app.connect("activate",act); app.run([])
