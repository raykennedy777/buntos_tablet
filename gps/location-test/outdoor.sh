#!/bin/bash
# The whole chain outdoors: real GPS, tb375fc-gps, GeoClue, Firefox on http://127.0.0.1:8765/. Root. It needs gps/service/install.sh install.
# Loads the test modules, turns location on, and after the time (default 900 s) turns it off and unloads them. "stop" ends it earlier.
#   sudo gps/location-test/outdoor.sh [seconds | stop]		log: /var/lib/gps-test/outdoor.log, without positions
set -u
[ "${1:-}" != stop ] || exec systemctl stop gps-outdoor
HERE=$(cd "$(dirname "$0")" && pwd); M=/home/ray/buntos-build/gps/out; SECS=${1:-900}
if [ -z "${INVOCATION_ID:-}" ] || [ "${2:-}" != inside ]; then
	exec systemd-run --quiet --collect --unit=gps-outdoor -p KillMode=mixed "$HERE/outdoor.sh" "$SECS" inside
fi
mkdir -p /var/lib/gps-test; exec >/var/lib/gps-test/outdoor.log 2>&1
chgrp ray /var/lib/gps-test/outdoor.log
P="org.buntos.Location1 /org/buntos/Location1 org.buntos.Location1"
as() { runuser -u ray -- env XDG_RUNTIME_DIR=/run/user/1000 "$@"; }
end() {
	trap - EXIT TERM
	for i in 1 2 3; do busctl call $P SetEnabled b false && break; sleep 1; done
	[ "$(busctl get-property $P Enabled)" = "b false" ] || echo "LOCATION IS STILL ON"
	sleep 4
	systemctl stop tb375fc-gps.service
	as systemctl --user stop gps-agent
	kill $W
	rmmod mtk_gps_dl; rmmod tb375fc_gps_hw
	echo "$(date +%T) end, GPS modules loaded: $(lsmod | grep -cE '^(mtk_gps_dl|tb375fc_gps_hw)')"
	exit 0
}
as python3 -u "$HERE/web.py" $((SECS + 60)) & W=$!
trap end EXIT TERM
echo "$(date +%T) start"
insmod $M/tb375fc_gps_hw.ko && insmod $M/mtk_gps_dl.ko || exit 1
as systemd-run --user --quiet --collect --unit=gps-agent /usr/libexec/geoclue-2.0/demos/agent
busctl call $P SetEnabled b true
for ((i = 0; i < SECS; i += 5)); do
	now=$(busctl get-property $P State); [ "$now" = "${last:-}" ] || echo "$(date +%T) $now"; last=$now
	sleep 5 & wait $!
done
