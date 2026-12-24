#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# music-power.sh: as root on the tablet, on battery: the power use with music and no light, in 3 states.
#   firefox  YouTube in Firefox (it must play when this starts), screen dark, decoder on
#   dark     sound without Firefox, screen dark: the display hardware runs on
#   off      the same sound, screen off
# It mutes the sound, presses the power key itself, and CLOSES FIREFOX for the last state. About 9 minutes.
# Start it with systemd-run and leave the tablet alone, without SSH. Result: /var/lib/sleep-log/music-power
U=ray O=/var/lib/sleep-log/music-power HERE=$(dirname "$(readlink -f "$0")") G=/sys/class/power_supply/mm8013
SETTLE=${SETTLE:-25} T=${T:-80}
say() { echo "$(date '+%F %T') $*" >>"$O"; }
as() { sudo -u $U XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus "$@"; }
mpris() { p=$(as busctl --user list --no-legend | awk '/org.mpris.MediaPlayer2.firefox/ { print $1; exit }'); [ -n "$p" ] && as busctl --user call "$p" /org/mpris/MediaPlayer2 org.mpris.MediaPlayer2.Player "$1"; }
power() { python3 - <<'P'
import struct, time
from pathlib import Path
for d in Path('/sys/class/input').glob('event*'):
    if (d / 'device/name').read_text().strip() == 'mtk-pmic-keys':
        with open('/dev/input/' + d.name, 'r+b', buffering=0) as f:
            for v in (1, 0):
                f.write(struct.pack('llHHi', 0, 0, 1, 116, v) + struct.pack('llHHi', 0, 0, 0, 0, 0)); time.sleep(.12)
P
}
light() { cat /sys/class/backlight/*/brightness; }
panel() { cat /sys/class/drm/card*-DSI-1/enabled; }
measure() {
	sleep "$SETTLE"
	s=0 n=0 end=$(($(date +%s) + T))
	while [ "$(date +%s)" -lt $end ]; do s=$((s + $(cat $G/current_now) / 1000)); n=$((n + 1)); sleep 2; done
	say "$1: $((s / n)) mA, $n readings, $(($(cat $G/voltage_now) / 1000)) mV, light $(light), panel $(panel), decoder $(cat /sys/class/video4linux/video0/device/power/runtime_status), load $(cut -d' ' -f1 /proc/loadavg)"
}
[ "$(cat /sys/class/power_supply/mt6375-charger/online)" = 0 ] || { say "charger, stop"; exit 1; }
old=$(as wpctl get-volume @DEFAULT_AUDIO_SINK@ | awk '{ print $2 }')
as wpctl set-volume @DEFAULT_AUDIO_SINK@ 0
[ -e "$HERE/noise.wav" ] || python3 - "$HERE/noise.wav" <<'P'
import random, sys, wave
with wave.open(sys.argv[1], 'wb') as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(8000)
    second = b''.join(random.randint(-500, 500).to_bytes(2, 'little', signed=True) for _ in range(8000))
    for _ in range(900): w.writeframesraw(second)
P
as python3 "$HERE/player.py" & as pw-play --volume 0.1 "$HERE/noise.wav" &
back() { pkill -f music-power/player.py; pkill -f music-power/noise.wav; as wpctl set-volume @DEFAULT_AUDIO_SINK@ "$old"; say "end, volume $old"; sync
	# Without this the tablet sleeps 60 s later, before anybody can read the result
	systemd-run --quiet --collect --unit=afk-awake systemd-inhibit --what=sleep:idle --who=tests --why="unattended tests" --mode=block sleep infinity; }
trap back EXIT
say "start: battery $(cat $G/capacity) %, kernel $(uname -r), volume was $old"
sleep 2; [ "$(light)" = 0 ] || { power; sleep 2; }
[ "$(light)" = 0 ] || { say "the screen is not dark, stop"; exit 1; }
mpris Pause; measure "dark 1"
mpris Play; measure "firefox 1"
mpris Pause; measure "dark 2"
power; sleep 2; pkill -TERM -x firefox-esr; for i in $(seq 10); do pgrep -x firefox-esr >/dev/null || break; sleep 1; done
sleep 4	# the compositor must see that the player is gone
power; sleep 1
measure "off 1"
measure "off 2"
