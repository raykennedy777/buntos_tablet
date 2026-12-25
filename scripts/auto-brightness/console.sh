#!/bin/bash
# Root, on the tablet, with the tablet lock: a test compositor on console 3 turns its screen off or dark after 4 s without input.
# The desktop is hidden for about 25 s each time. No decoder runs: the player is only a name on the bus of the test.
#   console.sh off  <bunt-comp> <service>   screen off: bl_power; a service of console 1 must write nothing
#   console.sh dark <bunt-comp>             screen dark: a program that writes the brightness 1 time must not light it
H=$(dirname "$(readlink -f "$0")") B=/sys/class/backlight/backlight W=/run/ab-test
service=
S=${SECOND:-$H/../../speed/measure/second-console.sh}
fuser -s /dev/video* && { echo "a program has a video device open: stop"; exit 1; }
before=$(cat $B/brightness)
mkdir -p $W; install -m 755 "$2" $W/bunt-comp
cat > $W/player.py <<'P'
from gi.repository import Gio, GLib
X = """<node><interface name="org.mpris.MediaPlayer2.Player"><property name="PlaybackStatus" type="s" access="read"/>
<property name="CanControl" type="b" access="read"/></interface></node>"""
bus = Gio.bus_get_sync(Gio.BusType.SESSION)
bus.register_object("/org/mpris/MediaPlayer2", Gio.DBusNodeInfo.new_for_xml(X).interfaces[0], None,
                    lambda *a: GLib.Variant("s", "Playing") if a[4] == "PlaybackStatus" else GLib.Variant("b", True), None)
Gio.bus_own_name_on_connection(bus, "org.mpris.MediaPlayer2.chromium.test", 0, None, None)
GLib.MainLoop().run()
P
printf '#!/bin/bash\nexport BUNT_IDLE_BLANK_SECS=4\n%s\nexec %s/bunt-comp\n' \
	"$([ "$1" = dark ] && echo "python3 $W/player.py &")" $W > $W/start
chmod 755 $W $W/start
if [ "$1" = off ]; then
	mkdir -p $W/home/.config/buntos; echo 0 > $W/home/.config/buntos/auto-brightness; echo 30 > $W/home/in_illuminance_raw; chown -R ray $W/home
	# in the manager of the user, as the real one: logind finds the session of a caller by its unit
	runuser -u ray -- env XDG_RUNTIME_DIR=/run/user/$(id -u ray) systemd-run -q --user --unit=ab-test -E HOME=$W/home -E LIGHT_SENSOR=$W/home "$3"
	service=1
	sleep 6
fi
bash "$S" start $W/start 25
s=$(loginctl list-sessions --no-legend | awk '/ tty3 /{print $1}' | tail -1)
p=$(busctl call org.freedesktop.login1 /org/freedesktop/login1 org.freedesktop.login1.Manager GetSession s "$s" | awk -F'"' '{print $2}')
t0=$(date +%s%3N) last= wrote= end=$((SECONDS + 18))
[ "$1" = off ] && echo 3000 > $W/home/in_illuminance_raw
while [ $SECONDS -lt $end ]; do
	now="bl_power $(cat $B/bl_power) brightness $(cat $B/brightness)"
	[ "$now" = "$last" ] || { echo "$(($(date +%s%3N) - t0)) ms: $now"; last=$now; }
	if [ "$1" = dark ] && [ -z "$wrote" ] && [ "$(cat $B/brightness)" = 0 ]; then
		wrote=1
		runuser -u ray -- busctl call org.freedesktop.login1 "$p" org.freedesktop.login1.Session SetBrightness ssu backlight backlight 20
		echo "$(($(date +%s%3N) - t0)) ms: the other program wrote 20"
	fi
	sleep .02
done
bash "$S" stop
journalctl -t bunt-comp -t start --since -40s -o cat --no-pager | grep -E 'dark|idle|backlight|panic' | tail
if [ -n "$service" ]; then
	user() { runuser -u ray -- env XDG_RUNTIME_DIR=/run/user/$(id -u ray) systemctl --user "$@"; }
	echo "service: $(user is-active ab-test)"
	for i in $(seq 100); do [ "$(cat $B/brightness)" = 90 ] && break; sleep .1; done
	echo "back on console 1, 3000 lux: $(cat $B/brightness) after $((i / 10)) s"; user stop ab-test
fi
echo "$before" > $B/brightness; rm -rf $W; echo "brightness $(cat $B/brightness), console $(cat /sys/class/tty/tty0/active)"
