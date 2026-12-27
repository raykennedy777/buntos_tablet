#!/bin/bash
# Root: record.sh <seconds>: records the trackpad (not the keyboard): raw fingers in raw.log, the gestures of libinput in gestures.log.
# Needs libinput-tools of the installed version, unpacked in ~/buntos-build/gestures/libinput/tools (dpkg-deb -x, nothing to install)
D=/home/ray/buntos-build/gestures/swipes; mkdir -p $D; E=$(grep -l "Keyboard Pack Touchpad" /sys/class/input/event*/device/name | head -1 | grep -o 'event[0-9]*'); [ -n "$E" ] || { echo "no trackpad"; exit 1; }
timeout "$1" evtest /dev/input/$E >$D/raw.log 2>&1 &
timeout "$1" stdbuf -oL $D/../libinput/tools/usr/libexec/libinput/libinput-debug-events --enable-tap --device /dev/input/$E >$D/gestures.log 2>&1 &
wait; chown ray: $D/*.log
