#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run.sh <mtk_crtc.c with idle_hz>: runs the code for the rate of a still picture against a model of the two DSI hosts (Linux or Mac, some seconds)
D=$(dirname "$(readlink -f "$0")") T=$(mktemp -d); trap 'rm -rf $T' EXIT
sed -n '/^static unsigned int idle_hz;/,/^ \* Without CMDQ, overlays that keep each layer/p' "$1" | sed '$d' | sed '$d' >$T/idle.inc
[ -s $T/idle.inc ] && cc -O2 -Wall -Wno-unused -I$T -include stddef.h -o $T/sim $D/sim.c || exit 1
for hz in 0 30 60; do for s in 1 2 3 4; do echo "$hz $s"; done; done | xargs -P 6 -L 1 $T/sim && echo PASS
