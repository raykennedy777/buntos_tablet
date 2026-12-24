#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# scanout-power.sh: as root, on battery: the power use of the built-in screen without light, for each refresh rate, with a
# picture and without one. It STOPS THE LOGIN SCREEN AND THE SESSION, and starts the login screen again at the end.
# It needs modetest (Debian package libdrm-tests) beside this file. Start it with systemd-run. Result: /var/lib/sleep-log/scanout-power
O=/var/lib/sleep-log/scanout-power HERE=$(dirname "$(readlink -f "$0")") G=/sys/class/power_supply/mm8013 L=$(echo /sys/class/backlight/*/brightness)
CONN=36 CRTC=51 PLANE=39 SETTLE=${SETTLE:-10} T=${T:-36}
say() { echo "$(date '+%F %T') $*" >>"$O"; }
state() { # <name> [modetest arguments]
	name=$1; shift
	[ $# = 0 ] || { sleep $((SETTLE + T + 3)) | "$HERE/modetest" -M mediatek -a "$@" >/tmp/modetest.log 2>&1 & }
	sleep 1; echo 0 >"$L"; sleep "$SETTLE"
	s=0 n=0 end=$(($(date +%s) + T))
	while [ "$(date +%s)" -lt $end ]; do s=$((s + $(cat $G/current_now) / 1000)); n=$((n + 1)); sleep 2; done
	say "$name: $((s / n)) mA, $n readings | $(sed -n "/^crtc\[$CRTC\]/,/^crtc\[/p" /sys/kernel/debug/dri/*/state 2>/dev/null | grep -E 'active=|mode:' | head -2 | tr -s '\t \n' ' ') planes with a picture: $(grep -cE 'fb=[1-9]' <(cat /sys/kernel/debug/dri/1/state)) | $(grep -iE 'fail|error|invalid' /tmp/modetest.log | head -1)"
	wait
}
old=$(cat "$L"); [ "$old" != 0 ] || old=41
back() { echo "$old" >"$L"; systemctl start greetd; say "end"; sync; }
trap back EXIT
systemctl stop greetd; sleep 5; : >/tmp/modetest.log
say "start: battery $(cat $G/capacity) %, brightness was $old"
P="-P $PLANE@$CRTC:2944x1840@AR24"
state "120 Hz, picture" -s $CONN@$CRTC:#0 $P
state "120 Hz, no picture" -s $CONN@$CRTC:#0
state "60 Hz, picture" -s $CONN@$CRTC:#2 $P
state "30 Hz, picture" -s $CONN@$CRTC:#3 $P
state "30 Hz, no picture" -s $CONN@$CRTC:#3
state "120 Hz, picture, again" -s $CONN@$CRTC:#0 $P
