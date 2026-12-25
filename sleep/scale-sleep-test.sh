#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Steps 2 and 3 of docs/research/mt6897-memory-scale-sleep.md, on battery, about 00:04:00: what a good deep sleep changes (two sleeps without
# "scale"), then one light sleep after the memory was slower. On the tablet as root, with the user's yes, "scale" not used in this start:
#   systemd-run --unit=scale-sleep scale-sleep-test.sh <dvfsstate.ko of this kernel> <results folder>
# It writes no voltages to the log of the system. Results stay out of git.
set -u
V=/sys/module/mtk_dvfsrc/parameters; D=/sys/kernel/debug/dvfsstate; ko=${1:?dvfsstate.ko} out=${2:?results folder}
mkdir -p "$out"; exec >"$out/log.txt" 2>&1
[ "$(cat $V/scale)" = 0 ] && grep -q '^used 0' $V/scale_state || { echo "scale was used in this start"; exit 1; }
[ "$(modinfo -F vermagic "$ko" | cut -d' ' -f1)" = "$(uname -r)" ] || { echo "$ko is for another kernel"; exit 1; }
grep -qx 1 /sys/class/power_supply/*/online && { echo "a charger is in"; exit 1; }
trap 'echo 0 >$V/scale; rmmod dvfsstate; echo "end $(date +%T)"; sync' EXIT
say() { echo "== $(date +%T) $*"; }
nap() {	# nap <name>: one sleep, 45 s, by the normal way. The clock wakes the tablet
	n0=$(cat /sys/power/suspend_stats/success) t0=$(date '+%F %T')	# not /proc/uptime: it counts the sleep, dmesg does not
	say "$1"; rtcwake -m no -s 45 >/dev/null || exit 1
	systemctl suspend
	for i in $(seq 60); do sleep 1; [ "$(cat /sys/power/suspend_stats/success)" -gt "$n0" ] && [ "$(systemctl is-active sleep.target suspend.target systemd-suspend.service | grep -c '^active\|^activating')" = 0 ] && break; done
	sleep 5; say "sleeps $n0 -> $(cat /sys/power/suspend_stats/success), failed $(cat /sys/power/suspend_stats/fail)"
	journalctl -k -b --since "$t0" --no-pager -o cat | grep -E 'mt6897-sleep|dvfsrc|memory scaling|PM: suspend|not allowed|after the sleep' | grep -v TZ_LOG | tail -20
	cat $D/diff >"$out/$1.diff"; echo "registers that differ: $(wc -l <"$out/$1.diff") lines"
	grep -E '^used|DRAM_|LEVEL|OPP|BOOT|different|DIFFERENT' $V/scale_state
	sync; sleep 25
}
insmod "$ko" dram=1 || exit 1; echo 1 >$D/save; cat $D/diff >"$out/start.diff"
nap deep1; nap deep2
if [ "$(cat /sys/power/suspend_stats/fail)" != 0 ]; then say "a sleep failed, so no test with scale"; exit 1; fi
echo 0 >$V/scale_deep; echo 6 >$V/scale_dram; echo 2 >$V/scale; sleep 4; say "scale on"; cat $V/level
nap light
say "scale works again?"; for i in 1 2 3 4 5; do cat $V/level; sleep 0.5; done
echo 0 >$V/scale; sleep 1; say "scale off"; cat $V/scale_state; cat $V/level; cat $D/diff >"$out/end.diff"
