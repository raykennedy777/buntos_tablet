. $T/env.sh
AX=$HOME/buntos-build/night-light/rig/ax.py; G=$HOME/buntos-build/gestures/headless/grim/usr/bin/grim
mkdir -p $XDG_RUNTIME_DIR/schemas; cp /usr/share/glib-2.0/schemas/*.xml $K/apps/usr/share/glib-2.0/schemas/*.xml $XDG_RUNTIME_DIR/schemas/; cp /usr/share/glib-2.0/schemas/*.override $XDG_RUNTIME_DIR/schemas/ 2>/dev/null; glib-compile-schemas $XDG_RUNTIME_DIR/schemas 2>/dev/null; export GSETTINGS_SCHEMA_DIR=$XDG_RUNTIME_DIR/schemas
dbus-update-activation-environment --all 2>/dev/null
/usr/libexec/xdg-desktop-portal-gtk >$T/gtk.log 2>&1 & sleep 1; /usr/libexec/xdg-desktop-portal -v >$T/portal.log 2>&1 & sleep 2
busctl --user get-property org.freedesktop.portal.Desktop /org/freedesktop/portal/desktop org.freedesktop.portal.Camera IsCameraPresent
$K/py/usr/bin/wtype -s 40000 -k Shift_L & sleep .3; LD_LIBRARY_PATH=$A RUST_LOG=snapshot=debug,aperture=debug $K/apps/snapshot-rig >$T/snapshot.log 2>&1 & S=$!; sleep 5
measure() { $G -t ppm - | python3 -c "
import sys
b=sys.stdin.buffer.read(); h=b.split(b'\n',3); w,hh=map(int,h[1].split()); d=h[3]; r=d[w*3*(hh//2):w*3*(hh//2)+w*3]; s=r[::3][w//3:2*w//3]
print('$1 middle line: mean',sum(s)//len(s),'different values',len(set(s)), 'sum',sum(d[::997])%100000)"; }
python3 $T/tree.py; python3 $AX list | grep -v "^ window: Camera" | head -20
python3 $AX press "Grant Access"; sleep 5; python3 $T/tree.py
echo "== controls"; python3 $AX list | head -40; measure first; sleep .7; measure later
echo "== who uses it"; pw-dump | python3 -c "
import json,sys
for o in json.load(sys.stdin):
    i=o.get('info') or {}; p=i.get('props') or {}
    if 'ideo' in str(p.get('media.class','')): print(o['id'],p.get('media.class'),p.get('node.name'),i.get('state'),p.get('application.name'),p.get('pipewire.access.portal.app_id'),p.get('media.role'))"
grep -v -i "theme\|dconf" $T/snapshot.log | cut -c1-260 | tail -25; echo == portal; grep -i -E "camera|access|error|fail" $T/portal.log | cut -c1-200 | tail -5; grep -v -i 'load portals\|looking for\|found .gtk\|using gtk\|providing\|implementation supports' $T/portal.log | tail -15 | cut -c1-200; cat $T/gtk.log | tail -5
ps -o pid=,pcpu=,rss=,comm= -C snapshot-rig,snapshot,pipewire,wireplumber; kill $(jobs -p) 2>/dev/null; sleep .3; fusermount3 -u $XDG_RUNTIME_DIR/doc
