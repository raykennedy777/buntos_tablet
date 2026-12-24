#!/bin/bash
# Turn the built-in screen with the accelerometer, with the compositor that is installed: a test of the kernel part alone.
# On the tablet, as root: follow.sh [seconds, default 60] [user] [output]. It ends with the standard orientation.
secs=${1:-60} user=${2:-ray} out=${3:-DSI-1}
rotate() {
	runuser -u "$user" -- env DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$(id -u "$user")/bus" busctl --user call \
		org.buntos.Compositor /org/buntos/Compositor org.buntos.Compositor1 SetOutputRotation su "$out" "$1"
}
last=0
trap 'rotate 0' EXIT
while read -r line; do
	[[ $line =~ orientation[^:]*:\ ([a-z-]+) ]] || continue
	case ${BASH_REMATCH[1]} in
	normal) deg=0 ;; left-up) deg=90 ;; bottom-up) deg=180 ;; right-up) deg=270 ;; *) deg=$last ;;
	esac
	echo "${BASH_REMATCH[1]} -> $deg"
	[ "$deg" = "$last" ] || { rotate "$deg" && last=$deg; }
done < <(timeout "$secs" monitor-sensor --accel)
