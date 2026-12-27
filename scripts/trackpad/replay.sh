#!/bin/bash
# Root: replay.sh <raw log>: plays recorded swipes through libinput on a virtual trackpad of another seat, so the desktop does not see
# them: as it is (out-now.log) and as if the trackpad told its size (out-size.log). Then: python3 sim.py out-now.log 30 200
H=$(dirname "$(readlink -f "$0")"); I=$(readlink -f "$1"); D=/home/ray/buntos-build/gestures/swipes; cd $D; mkdir -p quirks; cp /usr/share/libinput/*.quirks quirks/
printf '[Replay size]\nMatchName=swipe-replay\nAttrSizeHint=105x63\n' >quirks/90-replay.quirks; L=../libinput/tools/usr/libexec/libinput/libinput-debug-events; R=/run/udev/rules.d/60-swipe-replay.rules
mkdir -p /run/udev/rules.d; trap 'rm -f $R; udevadm control --reload; kill $(jobs -p) 2>/dev/null; chown ray: $D/out-*.log' EXIT
echo 'SUBSYSTEM=="input", ATTRS{name}=="swipe-replay", ENV{ID_SEAT}="seat-replay"' >$R; udevadm control --reload
run() { local o=$1; shift; env "$@" stdbuf -oL $L --enable-tap --udev seat-replay >out-$o.log 2>&1 & }
run now A=1; run size LIBINPUT_QUIRKS_DIR=$D/quirks; sleep 1
python3 -I $H/replay.py "$I"; sleep .5
