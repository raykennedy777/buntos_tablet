. $T/env.sh
AX=$HOME/buntos-build/night-light/rig/ax.py; G=$HOME/buntos-build/gestures/headless/grim/usr/bin/grim
mkdir -p $XDG_RUNTIME_DIR/schemas; cp /usr/share/glib-2.0/schemas/*.xml $K/apps/usr/share/glib-2.0/schemas/*.xml $XDG_RUNTIME_DIR/schemas/; cp /usr/share/glib-2.0/schemas/*.override $XDG_RUNTIME_DIR/schemas/ 2>/dev/null; glib-compile-schemas $XDG_RUNTIME_DIR/schemas 2>/dev/null; export GSETTINGS_SCHEMA_DIR=$XDG_RUNTIME_DIR/schemas
dbus-update-activation-environment --all 2>/dev/null
/usr/libexec/xdg-desktop-portal-gtk >$T/gtk.log 2>&1 & sleep 1; /usr/libexec/xdg-desktop-portal -v >$T/portal.log 2>&1 & sleep 2
busctl --user get-property org.freedesktop.portal.Desktop /org/freedesktop/portal/desktop org.freedesktop.portal.Camera IsCameraPresent
$K/py/usr/bin/wtype -s 55000 -k Shift_L & sleep .3
(cd $T; python3 -m http.server 8765 --bind 127.0.0.1 >/dev/null 2>&1) &
go() { n=$1; shift; echo "== $n"; "$@" >$T/browser.log 2>&1 & B=$!; for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14; do sleep 1; python3 $AX press "Grant Access" 2>/dev/null; python3 $T/tree.py | grep -q "OK \|ERROR" && break; done; python3 $T/tree.py; kill $B; wait $B 2>/dev/null; }
U=http://127.0.0.1:8765/page.html
go "Helium as it is" /opt/helium/helium --user-data-dir=$XDG_RUNTIME_DIR/h1 --no-first-run --password-store=basic --ozone-platform=wayland --use-fake-ui-for-media-stream $U
go "Helium with the PipeWire camera" /opt/helium/helium --user-data-dir=$XDG_RUNTIME_DIR/h2 --no-first-run --password-store=basic --ozone-platform=wayland --use-fake-ui-for-media-stream --enable-features=WebRtcPipeWireCamera $U
kill $(jobs -p) 2>/dev/null; sleep .3; fusermount3 -u $XDG_RUNTIME_DIR/doc
