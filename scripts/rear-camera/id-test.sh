#!/bin/bash
# id-test.sh [scan=0]: on the tablet as root, in the folder of rear_camera_id.ko. Powers the rear camera for less than a
# second, reads its chip ID and powers it off. The module does not stay loaded, so there is nothing to undo.
set -u
cd "$(dirname "$0")" || exit 1
[ "$(id -u)" = 0 ] || { echo "run this as root" >&2; exit 1; }
want=$(modinfo -F vermagic rear_camera_id.ko | cut -d' ' -f1)
[ "$want" = "$(uname -r)" ] || { echo "the module is for $want, this kernel is $(uname -r)" >&2; exit 1; }
rails() { grep -E 'vsim2|cam' /sys/kernel/debug/regulator/regulator_summary | cut -c1-90; }
echo "== rails before"; rails
since=$(date +%s.%N)
insmod rear_camera_id.ko "$@" 2>&1 | grep -v 'Operation canceled'
echo "== rails after (must be the same)"; rails
echo "== result"; journalctl -k --no-pager -o cat --since "@${since%.*}" | grep -E 'rear-camera-id|BUG|WARNING|SError|Oops'
