#!/bin/bash
# start-test.sh run|cycles|... [n]: as root, test-mnl.sh in its own systemd unit with sleep blocked. It goes on when the terminal or the agent ends.
# The log is /var/lib/gps-test/last-mnl.log; stop it with "systemctl stop gps-test" (the EXIT trap then cleans up).
set -e
H=$(dirname "$(readlink -f "$0")") D=/var/lib/gps-test
L=$D/gps-mnl-$(date +%Y%m%d-%H%M%S).log
mkdir -p "$D"; install -m 640 -g ray /dev/null "$L"; ln -sfn "$L" "$D/last-mnl.log"
block=(systemd-inhibit --what=sleep:idle --mode=block --who=gps-test --why="GPS is open")
[ "$1" != sleep ] || block=()
systemd-run --quiet --collect --unit=gps-test -p StandardOutput="append:$L" -p StandardError="append:$L" -p KillMode=mixed \
	"${block[@]}" "$H/test-mnl.sh" "$@"
echo "$L"
