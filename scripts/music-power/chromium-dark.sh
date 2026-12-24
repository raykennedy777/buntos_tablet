#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# chromium-dark.sh: as root on the tablet while music plays in Chromium: presses the power key, measures the current of the dark screen,
# jumps to the end of the track and checks that the next one starts, then turns the screen on. About 100 s. Start it with systemd-run.
O=/var/lib/music-power/chromium-dark.log; : >$O; exec >>$O 2>&1
B() { sudo -u ray DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus busctl --user "$@"; }
P=$(B list --no-legend | awk '/MediaPlayer2.chromium/{print $1;exit}'); I=org.mpris.MediaPlayer2.Player; G=/sys/class/power_supply/mm8013
prop() { B get-property $P /org/mpris/MediaPlayer2 $I $1; }
st() { m=$(prop Metadata); echo "$(date +%T) $1 $(prop PlaybackStatus) track $(echo "$m" | grep -o 'xesam:title" s "[^"]*"' | md5sum | cut -c1-6) len $(($(echo "$m" | grep -o 'mpris:length" x [0-9]*' | grep -o '[0-9]*$')/1000000)) pos $(($(prop Position | cut -d' ' -f2)/1000000)) | light $(cat /sys/class/backlight/*/brightness) panel $(cat /sys/class/drm/card*-DSI-1/enabled) vdec $(cat /sys/class/video4linux/video0/device/power/runtime_status) | $(($(cat $G/current_now)/1000)) mA"; }
key() { python3 - <<'P'
import struct, time
from pathlib import Path
for d in Path('/sys/class/input').glob('event*'):
    if (d / 'device/name').read_text().strip() == 'mtk-pmic-keys':
        with open('/dev/input/' + d.name, 'r+b', buffering=0) as f:
            for v in (1, 0):
                f.write(struct.pack('llHHi', 0, 0, 1, 116, v) + struct.pack('llHHi', 0, 0, 0, 0, 0)); time.sleep(.12)
P
}
avg() { s=0 n=0; end=$(($(date +%s)+$2)); while [ $(date +%s) -lt $end ]; do s=$((s+$(cat $G/current_now)/1000)); n=$((n+1)); sleep 2; done; echo "$(date +%T) AVERAGE $1: $((s/n)) mA, $n readings, load $(cut -d' ' -f1 /proc/loadavg)"; }
st light; avg "screen on" 10; key; sleep 3; st dark; sleep 12; avg "dark, this track" 24; st dark
L=$(prop Metadata | grep -o 'mpris:length" x [0-9]*' | grep -o '[0-9]*$'); T=$(prop Metadata | grep -oE 'mpris:trackid" o "[^"]*' | sed 's/.*"//')
B call $P /org/mpris/MediaPlayer2 $I SetPosition ox "$T" $((L-6000000)); echo "seek $?"
for i in $(seq 13); do sleep 2; st next; done; sleep 4; avg "dark, next track" 20; st dark; key; sleep 3; st light; sync
echo DONE
