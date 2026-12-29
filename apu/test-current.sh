#!/bin/bash
# test-current.sh [seconds] [pairs]: the current of the same work on the NPU and on the CPU: our own model (128 x 128 x 32, 3 convolutions), 10 runs in a second.
# As root, with the driver loaded, the lock, nobody at the tablet, and 35 % battery or more. With a cable too: scripts/measure-power.sh turns the charging off for it.
# About 00:07:00 with the defaults (20 s, 1 pair for each). The screen must be off already: a change of the screen spoils the first blocks (2026-12-29)
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd) T=${1:-20} N=${2:-1}; export APU_ROOT=${APU_ROOT:-/home/ray/buntos-build/apu/root}
[ -d /sys/module/mtk_apu ] || { echo "the driver is not loaded"; exit 1; }
end="pkill -TERM -f '^/system/bin/npu '; sleep 1; true"
bash -c "$end"
for w in "NPU:model 1000000000 128" "CPU:cpu 100000 128"; do
	"$here/../scripts/measure-power.sh" ab "$T" "$N" "${w%%:*}" "CHECK=1000 RATE=10 setsid $here/user/run.sh ${w#*:} >/dev/null 2>&1 & sleep 1" "$end" | grep -E 'RESULT|charger|cable|stop'
done
