#!/bin/bash
# The question window, the switch and the icon of bunt-shell in a hidden session: real shell, real GeoClue, our real service, an invented
# receiver. No GPS, no root, nothing on the user's screen, no contact with the real system bus. About a minute.
#   desktop.sh <bunt-shell> <folder for the pictures>
# It needs the tools in ~/buntos-build: speed/ (sway), hands-on/grim, gestures/headless/rig/pointer.py.
set -u
HERE=$(cd "$(dirname "$0")" && pwd); B=$HOME/buntos-build
if [ -z "${DESKTOP_IN:-}" ]; then
	export SHELL_BIN=$(realpath "$1") OUT=$(mkdir -p "$2" && realpath "$2") DESKTOP_IN=1 T=$(mktemp -d /tmp/desktop.XXXX)
	export SWAYSOCK=$T/sway.sock
	before=$(ls "$XDG_RUNTIME_DIR" | grep -E '^wayland-[0-9]+$')
	env -u WAYLAND_DISPLAY -u DISPLAY "$B/speed/sway.sh" >"$T/sway.log" 2>&1 & W=$!
	# A bus of our own in the place of the system bus
	cat >"$T/bus.conf" <<-X
		<busconfig><type>system</type><listen>unix:path=$T/system</listen><auth>EXTERNAL</auth>
		<policy context="default"><allow user="*"/><allow own="*"/><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/></policy></busconfig>
	X
	dbus-daemon --config-file="$T/bus.conf" --nofork & S=$!
	trap 'kill $W $S 2>/dev/null; rm -rf "${T:?}"' EXIT
	sleep 1.5
	export RIG_DISPLAY=$(comm -13 <(echo "$before" | sort) <(ls "$XDG_RUNTIME_DIR" | grep -E '^wayland-[0-9]+$' | sort) | head -1)
	[ -n "$RIG_DISPLAY" ] || { tail "$T/sway.log"; exit 1; }
	bash "$HERE/../../speed/measure/headless/in-rig.sh" bash "$0"
	exit
fi
export DBUS_SYSTEM_BUS_ADDRESS=unix:path=$T/system
cd "$OUT"; rm -f ./*.png; echo pointer >"$T/mode"; bad=0
python3 "$HERE/desktop-parts.py" service "$T" 2>"$T/service.log" &
python3 "$HERE/desktop-parts.py" compositor "$T" &
# GeoClue with the configuration that install.sh installs, but with the socket of the test
until [ -S "$T/gps/sock" ]; do sleep .1; done
mkdir "$T/conf.d"; sed "s|^nmea-socket=.*|nmea-socket=$(realpath "$T/gps")/sock|" "$HERE/../service/files/etc/geoclue/conf.d/90-tb375fc-gps.conf" >"$T/conf.d/90.conf"
geoclue() { bwrap --dev-bind / / --bind "$T/conf.d" /etc/geoclue/conf.d --die-with-parent /usr/libexec/geoclue -t 0 >>"$T/geoclue.log" 2>&1 & GEO=$!; }
geoclue
gsettings set org.gnome.desktop.interface color-scheme prefer-light
gsettings set org.buntos.shell control-center-layout "['focus:medium', 'location:medium', 'display:wide', 'sound:wide']"
"$SHELL_BIN" >shell.log 2>&1 & SH=$!
sleep 4
mkfifo "$T/mouse"; python3 "$B/gestures/headless/rig/pointer.py" <"$T/mouse" >"$T/mouse.log" 2>&1 & exec 7>"$T/mouse"

shot() { "$B/hands-on/grim/usr/bin/grim" ${2:+-g "$2"} "$1.png"; }
click() { echo "$1 $2" >&7; sleep .8; }
get() { busctl --address="$DBUS_SYSTEM_BUS_ADDRESS" --json=short get-property org.buntos.Location1 /org/buntos/Location1 org.buntos.Location1 "$1" | sed 's/.*"data"://;s/["}]//g'; }
# state <text for the report> <State> <Enabled>
state() {
	local s e i
	for i in $(seq 60); do s=$(get State) e=$(get Enabled); [ "$s $e" != "$2 $3" ] || break; sleep .1; done
	[ "$s $e" = "$2 $3" ] && echo "ok   $1: $s, enabled $e" || { echo "BAD  $1: $s, enabled $e, not $2 $3"; bad=1; }
	sleep .6
}
app() { python3 "$HERE/geoclue-client.py" 8 >"$T/app" 2>&1 & A=$!; }
gone() { kill $A 2>/dev/null; wait $A 2>/dev/null; }
. "${STEPS:-$HERE/desktop-steps.sh}"
exec 7>&-
kill $SH $(jobs -p) 2>/dev/null
grep -iE "panicked|location|geoclue|CRITICAL" shell.log && bad=1
[ $bad = 0 ] && echo "all good" || echo "NOT good"
exit $bad
