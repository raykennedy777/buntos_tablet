#!/bin/bash
# run.sh: the built bunt-shell in a sway without a screen, with its own PipeWire and a made-up microphone. No real microphone or
# camera is used. Pictures and the list of controls go to this folder. About 00:00:30
R=$HOME/buntos-build/speed; export T=$HOME/buntos-build/capture-signs/rig; export SWAYSOCK=$XDG_RUNTIME_DIR/sway-capture.sock
B=$(ls $XDG_RUNTIME_DIR | grep -E '^wayland-[0-9]+$')
env -u WAYLAND_DISPLAY -u DISPLAY $R/sway.sh >$T/sway.log 2>&1 & W=$!
V=$(mktemp -d /tmp/rig-run.XXXX); chmod 700 $V; trap 'kill $W 2>/dev/null; rm -rf $V' EXIT; sleep 2
D=$(comm -13 <(echo "$B"|sort) <(ls $XDG_RUNTIME_DIR | grep -E '^wayland-[0-9]+$'|sort) | head -1); [ -n "$D" ] || { tail $T/sway.log; exit 1; }
XDG_RUNTIME_DIR=$V RIG_DISPLAY=/run/user/$(id -u)/$D sh $R/rig/in-rig.sh bash $T/in.sh
