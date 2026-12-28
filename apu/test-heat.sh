#!/bin/bash
# test-heat.sh [seconds] [programs] [size]: a long load on the NPU with a stop at a temperature. As root, the driver is loaded (test-driver.sh load).
# Each program checks each result. Stops at CHIP degrees on the chip (90), 100 on the CPU (the kernel slows it
# from 85 on) or BATTERY degrees at the battery (40). One line each 10 s, also in /var/lib/apu-test/heat.log
set -uo pipefail; shopt -s extglob
here=$(cd "$(dirname "$0")" && pwd) P=/sys/module/mtk_apu/parameters log=/var/lib/apu-test/heat.log; export CHECK=${CHECK:-16} APU_ROOT=${APU_ROOT:-/home/ray/buntos-build/apu/root}
T=${1:-600} N=${2:-3} SIZE=${3:-256} CHIP=${CHIP:-90} BATTERY=${BATTERY:-40}
[ -d $P ] || { echo "the driver is not loaded"; exit 1; }
declare -A z; for i in /sys/class/thermal/thermal_zone*; do z[$(<"$i/type")]=$i; done
t() { local v; v=$(cat "${z[$1]}/temp" 2>/dev/null) || v=0; echo $((v / 1000)); }
max() { local m=0 v k; for k in "${!z[@]}"; do case $k in $1) v=$(t "$k"); [ "$v" -gt $m ] && m=$v ;; esac; done; echo $m; }
line() { printf '%s NPU %s soc %s cpu %s gpu %s usb %s battery %s speed %s %s\n' "$(date +%T)" "$(max 'apu*')" "$(max 'soc*')" "$(max 'cpu*')" "$(max 'gpu*')" "$(t usb-conn-thermal)" "$(t mm8013)" "$(cat $P/heat_speed)" "$1" | tee -a "$log"; }
d=$(mktemp -d); pids=()
end() { for p in "${pids[@]}"; do kill -TERM "$p" 2>/dev/null; done; wait "${pids[@]}" 2>/dev/null; }
trap 'end; rm -rf "${d:?}"' EXIT
line "start"
for ((i = 0; i < N; i++)); do "$here/user/run.sh" model 1000000000 "$SIZE" >"$d/$i" 2>&1 & pids+=($!); done
why="time is over"; s0=$SECONDS peak=0
while [ $((SECONDS - s0)) -lt "$T" ]; do
	sleep 2
	c=$(max '@(apu|soc|gpu)*') u=$(max 'cpu*') b=$(t mm8013)
	[ "$c" -le "$peak" ] || peak=$c
	[ "$c" -gt 0 ] && [ "$b" -gt 0 ] || { why="STOP: no temperature"; break; }
	[ "$c" -lt "$CHIP" ] || { why="STOP: chip $c"; break; }
	[ "$u" -lt 100 ] || { why="STOP: CPU $u"; break; }
	[ "$b" -lt "$BATTERY" ] || { why="STOP: battery $b"; break; }
	[ "$(cat /sys/kernel/debug/mtk_apu | sed -n 's/^failed //p')" = 0 ] || { why="STOP: the driver failed"; break; }
	[ $(((SECONDS - s0) / 2 % 5)) != 0 ] || line "$((SECONDS - s0)) s"
done
end; line "$why, peak of the chip without the CPU: $peak"; for ((i = 0; i < N; i++)); do grep -E '^NPU|differ|rror [0-9]' "$d/$i" | cut -c1-150 | tee -a "$log"; done
