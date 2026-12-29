#!/bin/bash
# apps.py in a machine of its own (systemd-nspawn), in the build VM. Nothing outside of the machine changes. About a minute.
#   apps.sh <Debian forky root with systemd, firefox-esr, geoclue-2.0, python3-gi>      LOCATION_KEEP=1 leaves it running
#   TEST=chromium.py apps.sh <root>      what Chromium browsers do. It needs them, libglib2.0-bin and xdg-desktop-portal
#   apps.sh <root> <source tree> <folder with bunt-shell and bunt-settings> <folder for pictures>      screen.py in its place. The root needs
#       sway, grim, libgtk-4-1, libgtk4-layer-shell0, librsvg2-common, libglib2.0-bin and xdg-desktop-portal too
#   TEST=question.py apps.sh <the same four>      the question while location is off, as desktop.sh does it on the tablet
# A bare machine: no GPS. A drop-in gives the GPS service an invented device and receiver, the rest is as install.sh puts it.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd); R=$(realpath "$1"); M=location-test
inside() { sudo systemd-run -q -M $M --wait --pipe "$@"; }
sudo machinectl terminate $M 2>/dev/null && sleep 1 || true
sudo rm -rf "$R/opt/gps"; sudo mkdir -p "$R/opt/gps"; sudo cp -r "$HERE/../service" "$HERE/../location-test" "$R/opt/gps/"
(cd "$HERE/../service/files" && find . -type f -printf '%P\n') | while read -r f; do sudo install -Dm644 "$HERE/../service/files/$f" "$R/$f"; done
sudo install -Dm755 -t "$R/usr/libexec/buntos" "$HERE"/../service/tb375fc-{gps,location-apps}
sudo mkdir -p "$R/etc/systemd/system/tb375fc-gps.service.d"
sudo python3 - "$R" <<'P'
import re, sys
r = sys.argv[1]
fake = re.search(r"FAKE = r'''(.*?)'''", open(r + "/opt/gps/service/test.py").read(), re.S)[1].replace("0.02)[0]", "1)[0]")
open(r + "/usr/libexec/buntos/fake-gps", "w").write(fake)
open(r + "/etc/systemd/system/tb375fc-gps.service.d/fake.conf", "w").write("""[Service]
Environment=GPS_DEVICE=/usr/libexec/buntos/fake-gps GPS_SEAT=/usr/libexec/buntos/fake-seat
Environment="GPS_RECEIVER=/usr/bin/python3 /usr/libexec/buntos/fake-gps /var/lib/tb375fc-gps"
BindReadOnlyPaths=
BindReadOnlyPaths=/usr /bin /lib /etc/ld.so.cache /etc/passwd /etc/group /run/dbus/system_bus_socket
DevicePolicy=auto
""")
open(r + "/usr/libexec/buntos/fake-seat", "w").write("ACTIVE_UID=1000\n")
P
sudo chroot "$R" sh -c 'id tester >/dev/null 2>&1 || useradd -m -u 1000 tester; systemd-sysusers; systemctl enable tb375fc-gps.socket 2>/dev/null
	mkdir -p /var/lib/tb375fc-gps/data; echo fix >/var/lib/tb375fc-gps/order; echo 1 >/var/lib/tb375fc-gps/enabled; chown -R tb375fc-gps: /var/lib/tb375fc-gps'
TEST=${TEST:-$([ $# -gt 1 ] && echo screen.py || echo apps.py)}
if [ $# -gt 1 ]; then
	sudo install -m755 "$3"/bunt-{shell,settings} "$R/usr/bin/"
	sudo cp "$2/shell/data/org.buntos.shell.gschema.xml" "$R/usr/share/glib-2.0/schemas/"
	sudo mkdir -p "$R/usr/share/icons/hicolor/scalable/actions"; sudo cp "$2"/shell/data/icons/*.svg "$R/usr/share/icons/hicolor/scalable/actions/"
	sudo cp "$2/settings/data/org.buntos.Settings.desktop" "$R/usr/share/applications/"; sudo cp "$2/settings/data/org.buntos.Settings.svg" "$R/usr/share/icons/hicolor/scalable/apps/"
	for a in "Maps /opt/gps/location-test/geoclue-client.py" "Weather /usr/bin/true"; do
		printf '[Desktop Entry]\nType=Application\nName=%s\nExec=%s\nIcon=mark-location\n' $a | sudo tee "$R/usr/share/applications/org.example.${a%% *}.desktop" >/dev/null
	done
fi
sudo chroot "$R" glib-compile-schemas /usr/share/glib-2.0/schemas
sudo systemd-run -q --unit=$M systemd-nspawn -q -b -M $M -D "$R" --private-network --resolv-conf=off --link-journal=no
for i in $(seq 100); do inside /bin/true 2>/dev/null && break; sleep .2; done
until inside systemctl is-active -q dbus.socket; do sleep .2; done
inside loginctl enable-linger tester
# The agent: here the demo agent of GeoClue, in the place of the shell
[ $# -gt 1 ] || sudo systemd-run -q -M $M -u agent --uid=1000 /usr/libexec/geoclue-2.0/demos/agent
r=0; inside --uid=1000 -E XDG_RUNTIME_DIR=/run/user/1000 -E DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus -E HOME=/home/tester ${SIGN:+-E "SIGN=$SIGN"} ${SWITCH:+-E "SWITCH=$SWITCH"} ${ONLY:+-E "ONLY=$ONLY"} ${TEST_LANG:+-E "TEST_LANG=$TEST_LANG"} \
	python3 /opt/gps/location-test/$TEST || r=$?
[ $r = 0 ] || { inside journalctl -b --no-pager -u 'tb375fc*' -u geoclue -u agent | tail -40; inside tail -20 /tmp/firefox.log; }
[ $# -eq 1 ] || { mkdir -p "$4"; inside tar -cC /tmp/pictures . | tar -xC "$4"; }
[ -n "${LOCATION_KEEP:-}" ] || sudo machinectl terminate $M
exit $r
