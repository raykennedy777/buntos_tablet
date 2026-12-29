#!/bin/bash
# test-sleep.sh [sleeps]: deep sleeps of 20 s (10), each with a run of our own model before and after. From the third-last on, a program works on the NPU
# while the tablet goes to sleep. THE TABLET CAN RESTART: only with the yes of the user and all work saved, on battery, as root, with the driver loaded
# (test-driver.sh load), the service tb375fc-deep-sleep as always, and the lock. The first sleep that is not good ends the test. Log: /var/lib/apu-test/sleep.log
# It waits while a program blocks the sleep, such as T3 Code with an agent at work: start it with systemd-run and end the turn.
# The alarm rings after 20 s, and the watchdog starts a tablet that hangs again after 31 s. About 00:00:35 for each sleep.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd) N=${1:-10} REST=${REST:-8} L=/var/lib/apu-test/sleep.log P=/sys/module/mtk_apu/parameters D=/sys/kernel/debug/mtk_apu
W=/sys/module/mtk_wdt/parameters/sleep_timeout C=/sys/power/suspend_stats RUN=/run/deep-sleep; export APU_ROOT=${APU_ROOT:-/home/ray/buntos-build/apu/root}
say() { echo "$(date '+%F %T') $*" | tee -a "$L"; sync; }
stop() { say "STOP: $*"; exit 1; }
value() { sed -n "s/^$1 //p" "$D"; }
[ -d $P ] || stop "the driver is not loaded"
[ "$(cat /sys/module/apuboot/parameters/result)" = 0 ] && [ -e $RUN/ready ] && [ -e $RUN/infra ] || stop "the deep sleep service is not ready"
! grep -qx 1 /sys/class/power_supply/*/online || stop "a charger is in"
t=$(mktemp -d); w=
end() { [ -z "$w" ] || kill -TERM "$w" 2>/dev/null; echo 0 >$W; rm -rf "${t:?}"; }
trap end EXIT
model() {	# 20 runs, right against the CPU
	timeout 30 "$here/user/run.sh" model 20 128 >"$t/run" 2>&1 && grep -q '^0 of 20 runs differ' "$t/run" && grep -q 'largest [01]$' "$t/run" || { cat "$t/run" >>"$L"; stop "$1: the run is wrong"; }
}
off() { for _ in $(seq 40); do [ "$(value on)" = 0 ] && return; sleep 0.1; done; stop "$1: the NPU stays on"; }
blocked() { systemd-inhibit --list --no-legend --no-pager | awk '$NF == "block" { for (i = 1; i < NF; i++) if ($i ~ /(^|:)sleep(:|$)/) print }'; }
free() {	# T3 Code blocks a sleep while an agent works: wait up to 10 minutes, never override it
	for _ in $(seq 300); do [ -n "$(blocked)" ] || return 0; sleep 2; done; stop "$1: a program blocks the sleep: $(blocked)"
}
nap() {
	free "$1"
	n=$(cat $C/success) f=$(cat $C/fail)
	rtcwake -m no -s 20 >/dev/null || stop "$1: no alarm"
	echo 31 >$W
	systemctl suspend || stop "$1: no sleep"
	for _ in $(seq 60); do sleep 1; [ "$(cat $C/success)" = "$n" ] && [ "$(cat $C/fail)" = "$f" ] || break; done
	echo 0 >$W
	[ "$(cat $C/fail)" = "$f" ] && [ "$(cat $C/success)" -gt "$n" ] || stop "$1: the sleep did not start, or failed"
	for _ in $(seq 40); do case $(systemctl is-active systemd-suspend.service) in active | activating | deactivating) sleep 1 ;; *) break ;; esac; done
}
say "new test, kernel $(uname -r), $N sleeps, level $(cat /sys/module/mtk_dvfsrc/parameters/level)"
for ((i = 1; i <= N; i++)); do
	model "before $i"; busy=
	if [ "$i" -gt $((N - 3)) ]; then
		CHECK=1 "$here/user/run.sh" model 1000000000 128 >"$t/busy" 2>&1 & sleep 2
		w=$(pgrep -f '^/system/bin/npu model 1000000000' | head -1); [ -n "$w" ] || stop "$i: no program"; busy=", a program works"
	else
		off "before $i"
	fi
	s0=$(value starts) t0=$(cut -d' ' -f1 /proc/uptime) since=$(date '+%F %T')
	nap "$i"
	log=$(journalctl -k -b --no-pager -o cat --since "$since")
	s=$(grep -oE 'stage [0-9] state .* released .*' <<<"$log" | tail -1)
	bad=$(grep -E 'mtk_apu: (no|IOMMU|command|the APU)|iommu.*fault|does not wake up|BUG:|Oops|Internal error|Call trace|SError' <<<"$log")
	if [ -n "$w" ]; then
		sleep 1; kill -TERM "$w"; for _ in $(seq 50); do kill -0 "$w" 2>/dev/null || break; sleep 0.1; done; w=
		r=$(grep -E 'runs differ' "$t/busy"); case $r in "0 of "*) busy+=" ($r)" ;; *) cat "$t/busy" >>"$L"; stop "$i: the program that worked: ${r:-no result}" ;; esac
	fi
	model "after $i"; off "after $i"
	say "sleep $i$busy: ${s:-no stage}; NPU starts $((s0)) to $(value starts), faults $(value 'IOMMU faults'), level $(cat /sys/module/mtk_dvfsrc/parameters/level)"
	[ -z "$bad" ] || { say "$bad"; stop "$i: a fault in the kernel log"; }
	case $s in "stage 3 "*"released 0x1f"*) ;; *) stop "$i: not the deepest sleep" ;; esac
	[ "$(value failed)" = 0 ] && [ "$(value 'IOMMU faults')" = 0 ] || stop "$i: the driver failed"
	sleep "$REST"
done
say "ALL PASSED: $N sleeps"
