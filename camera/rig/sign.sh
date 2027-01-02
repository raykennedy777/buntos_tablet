. $T/env.sh
AX=$HOME/buntos-build/night-light/rig/ax.py; G=$HOME/buntos-build/gestures/headless/grim/usr/bin/grim
mkdir -p $XDG_RUNTIME_DIR/schemas; cp /usr/share/glib-2.0/schemas/*.xml $K/apps/usr/share/glib-2.0/schemas/*.xml $XDG_RUNTIME_DIR/schemas/; cp /usr/share/glib-2.0/schemas/*.override $XDG_RUNTIME_DIR/schemas/ 2>/dev/null; glib-compile-schemas $XDG_RUNTIME_DIR/schemas 2>/dev/null; export GSETTINGS_SCHEMA_DIR=$XDG_RUNTIME_DIR/schemas
dbus-update-activation-environment --all 2>/dev/null
python3 $HOME/buntos-build/stay-awake/rig/fake.py >/dev/null 2>&1 &
$HOME/buntos-build/capture-signs/src/target/release/bunt-shell >$T/shell.log 2>&1 & sleep 3
sign() { echo "$1: $(python3 $AX list | grep -iE 'microphone in use|camera in use' | tr '\n' ';')"; }
sign "1 nobody"
timeout 3 /opt/libcamera/bin/cam -c 1 --capture=60 >/dev/null 2>&1; sign "2 a program past PipeWire, just now"; sleep 3; sign "3 later"
/usr/libexec/xdg-desktop-portal-gtk >$T/gtk.log 2>&1 & sleep 1; /usr/libexec/xdg-desktop-portal -v >$T/portal.log 2>&1 & sleep 2
busctl --user get-property org.freedesktop.portal.Desktop /org/freedesktop/portal/desktop org.freedesktop.portal.Camera IsCameraPresent
$K/py/usr/bin/wtype -s 40000 -k Shift_L & sleep .3; LD_LIBRARY_PATH=$A RUST_LOG=snapshot=debug,aperture=debug $K/apps/snapshot-rig >$T/snapshot.log 2>&1 & S=$!; sleep 5
measure() { $G -t ppm - | python3 -c "
import sys
b=sys.stdin.buffer.read(); h=b.split(b'\n',3); w,hh=map(int,h[1].split()); d=h[3]; r=d[w*3*(hh//2):w*3*(hh//2)+w*3]; s=r[::3][w//3:2*w//3]
print('$1 middle line: mean',sum(s)//len(s),'different values',len(set(s)), 'sum',sum(d[::997])%100000)"; }
sign "4 the app asks for permission"
python3 $AX press "Grant Access"; sleep 4; sign "5 the app shows the camera"
python3 $AX press "camera in use"; sleep 1; echo "menu:"; python3 $AX list | grep -v "button: \|radio\|toggle" | grep -iE "label|menu" | head -24
pkill -x snapshot-rig; sleep .8; sign "6 just closed"; sleep 4; sign "7 later"
grep -v "dbus\|system bus" $T/shell.log | tail -4 | cut -c1-200
kill $(jobs -p) 2>/dev/null; sleep .3; fusermount3 -u $XDG_RUNTIME_DIR/doc
