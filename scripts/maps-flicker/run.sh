#!/bin/bash
# run.sh <name> [ENV=value|--helium-option]...: drag Google Maps in Helium for 6 s on a hidden sway, count the pictures that differ from both neighbours.
# About 25 s. "BAD 0" is good. Run one at a time: two share the screen and hide the fault. Example: run.sh fixed LD_LIBRARY_PATH=$HOME/.local/lib/helium-mesa
cd "$(dirname "$(realpath "$0")")" || exit; t=${1:?name}; shift; e=(); a=()
for x; do case $x in --*) a+=("$x");; *) e+=("$x");; esac; done
export OUT=${OUT:-$HOME/.cache/maps-flicker}; mkdir -p "$OUT"; rm -rf "${OUT:?}/$t"; had=$(ls "$XDG_RUNTIME_DIR")
~/buntos-build/speed/sway.sh >"$OUT/sway.log" 2>&1 </dev/null & sway=$!; sleep 2
WAYLAND_DISPLAY=$(ls "$XDG_RUNTIME_DIR" | grep -E '^wayland-[0-9]+$' | grep -vxF "$had" | head -1); export WAYLAND_DISPLAY
[ -n "$WAYLAND_DISPLAY" ] || { echo "no hidden screen"; exit 1; }
env "${e[@]}" ./rig.sh ~/.config/gtk-4.0 9511 "https://www.google.com/maps/@-42.88,147.32,13z" "${a[@]}" >"$OUT/helium.log" 2>&1 &
timeout 50 python3 maps.py 9511 "$OUT/$t" | cut -d'|' -f3-; pkill -f "user-data-dir=$OUT/prof"; kill $sway; python3 an.py "$OUT/$t" | tail -1
