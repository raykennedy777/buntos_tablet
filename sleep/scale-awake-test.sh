#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Kernel -19 or later: does patch 0410 bring the memory back to its first PLL bank? 40 rounds, awake, no sleep. On the tablet as root.
# scale-awake-test.sh <dvfsstate.ko of this kernel>	(charger in; "scale" not used before in this start; needs the lock and the user's yes)
# Restart the tablet after it: the state of the memory controller is a test state.
set -u
V=/sys/module/mtk_dvfsrc/parameters; D=/sys/kernel/debug/dvfsstate; ko=${1:?dvfsstate.ko}
[ -e $V/scale_test ] || { echo "this kernel has no scale_test"; exit 1; }
[ "$(cat $V/scale)" = 0 ] || { echo "scale is not 0: restart first"; exit 1; }
[ "$(modinfo -F vermagic "$ko" | cut -d' ' -f1)" = "$(uname -r)" ] || { echo "$ko is for another kernel"; exit 1; }
systemctl mask --runtime sleep.target suspend.target >/dev/null 2>&1
end() { echo 0 >$V/scale; rmmod dvfsstate 2>/dev/null; systemctl unmask --runtime sleep.target suspend.target >/dev/null 2>&1; }
trap end EXIT
insmod "$ko" dram=1 || exit 1; echo 1 >$D/save
echo 0 >$V/scale_deep; echo 6 >$V/scale_dram; echo 2 >$V/scale; echo 0 >$V/scale_test
burst() { taskset -c 4-7 timeout 0.$((RANDOM % 6 + 1)) dd if=/dev/zero of=/dev/null bs=64M status=none; }
bad=0
for t in 1 2; do
	for i in $(seq 20); do
		burst & sleep 0.$((RANDOM % 8 + 1)); echo $t >$V/scale_test || { echo "round $t/$i FAILED"; bad=$((bad + 1)); }; wait
	done
	echo "== test $t"; cat $V/scale_test
done
echo 0 >$V/scale; echo "== state"; cat $V/scale_state; echo "== registers that differ from the start"; cat $D/diff
echo "== kernel log"; dmesg | grep -i dvfsrc | tail -30; echo "failed rounds: $bad"; [ $bad = 0 ]
