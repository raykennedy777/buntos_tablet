#!/bin/bash
# speed.sh <name> [ENV=value|--helium-option]...: how fast Google Maps draws while it is dragged. About 35 s, one at a time
cd "$(dirname "$(realpath "$0")")" || exit; sed 's/timeout 50 python3 maps.py 9511 .*; pkill/timeout 60 python3 speed.py 9511 12; pkill/;s/; python3 an.py.*//' run.sh >.speed-run.sh; echo "== $1"; bash .speed-run.sh "$@"; rm -f .speed-run.sh
