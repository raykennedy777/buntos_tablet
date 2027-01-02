#!/bin/bash
# run.sh <script>: a script in a hidden sway with its own PipeWire that has the new libcamera. The cameras are the real ones
B=$HOME/buntos-build; export K=$B/camera-apps T=$B/camera-apps/rig SWAYSOCK=$XDG_RUNTIME_DIR/sway-camera.sock; R=$B/speed
O=$(ls $XDG_RUNTIME_DIR | grep -E '^wayland-[0-9]+$')
env -u WAYLAND_DISPLAY -u WAYLAND_SOCKET -u DISPLAY $R/sway.sh >$T/sway.log 2>&1 & W=$!
V=$(mktemp -d /tmp/rig-run.XXXX); chmod 700 $V; trap 'kill $W 2>/dev/null; rm -rf $V' EXIT; sleep 1.5
D=$(comm -13 <(echo "$O"|sort) <(ls $XDG_RUNTIME_DIR | grep -E '^wayland-[0-9]+$'|sort) | head -1); [ -n "$D" ] || { tail $T/sway.log; exit 1; }
XDG_RUNTIME_DIR=$V RIG_DISPLAY=/run/user/$(id -u)/$D sh $R/rig/in-rig.sh bash $T/${1:?script}
