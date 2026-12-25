#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Steps 4 and 6 of docs/research/mt6897-memory-scale-sleep.md: deep sleeps after the memory was slower, one more part of the chip off at a time.
# THE TABLET CAN RESTART: only with the user's yes and all work saved. As root on the tablet, on battery, with the service tb375fc-deep-sleep as always
# (it has started the AI processor; without that INFRA off resets the tablet). No restart needed before or after.
#   systemd-run --unit=scale-deep scale-deep-test.sh [part ...]	parts: 0 memory off, 1 INFRA too, 2 VCORE too (the daily sleep). Default 0 1 2
#   NEED=10 scale-deep-test.sh 2					ten sleeps in place of three
#   DRAM=6 scale-deep-test.sh ...				the lowest memory level. With 4 (default) about 2 of 5 sleeps need a repair, with 5 and 6 none did
#   scale-deep-test.sh read					the progress, also after a restart in a sleep
# A part passes with NEED good sleeps, at least 1 of them after a repair of the memory bank. The first sleep that is not good ends the test, with scale off.
# The alarm rings 20 s after the start of each sleep, and the watchdog starts a tablet that hangs again after 31 s. About 00:00:45 for each sleep, with the radios.
set -u
R=${SYSROOT:-} A=$(readlink -f "$0") V=$R/sys/module/mtk_dvfsrc/parameters O=$R/var/lib/sleep-log W=$R/sys/module/mtk_wdt/parameters/sleep_timeout
P=$R/sys/module/mt6897_sleep/parameters RUN=$R/run/deep-sleep HOOK=$R/usr/lib/systemd/system-sleep/scale-deep-part C=$R/sys/power/suspend_stats
NEED=${NEED:-3} MAX=${MAX:-$((NEED + 6))} REST=${REST:-8} DRAM=${DRAM:-4} L=$O/scale-deep.log
RTCWAKE=${RTCWAKE:-rtcwake} SYSTEMCTL=${SYSTEMCTL:-systemctl} KLOG=${KLOG:-journalctl -k -b --no-pager -o cat --since}
[ "${1:-}" != read ] || { cat "$L"; exit; }
# The hook for part 1: the hook of the service, which runs at the same time, writes 2 (also VCORE) just before the sleep. Wait for it, then write 1
if [ "${1:-}" = hook ]; then
	for i in $(seq 100); do [ "$(cat "$P/infra_sleep")" != 2 ] || { echo 1 >"$P/infra_sleep"; exit; }; sleep 0.2; done; exit
fi
say() { echo "$(date '+%F %T') $*" | tee -a "$L"; sync; }
stop() { say "STOP: $*"; exit 1; }
mkdir -p "$O"
[ -e "$V/scale_deep" ] || stop "this kernel has no patch 0410"
[ "$(cat "$V/scale")" = 0 ] || stop "scale is on already"
! grep -q 'DIFFERENT\|init again [1-9]' "$V/scale_state" || stop "the registers are not as before the first use: restart first"
[ -e "$RUN/ready" ] && [ -e "$RUN/infra" ] && [ "$(cat "$R/sys/module/apuboot/parameters/result")" = 0 ] || stop "the deep sleep service is not ready"
! grep -qx 1 "$R"/sys/class/power_supply/*/online || stop "a charger is in"
end() {
	echo 0 >"$W"; echo 0 >"$V/scale"; echo 0 >"$V/scale_deep"; echo "$dram" >"$V/scale_dram"; rm -f "$HOOK"; [ -e "$RUN/infra" ] || touch "$RUN/infra"; say "end, scale is off"
}
dram=$(cat "$V/scale_dram")
trap end EXIT
burst() { taskset -c 4-7 timeout 0.$((RANDOM % 6 + 1)) dd if=/dev/zero of=/dev/null bs=64M status=none 2>/dev/null; }	# moves the memory between its levels
nap() {	# one sleep on the normal way
	n=$(cat "$C/success") f=$(cat "$C/fail")
	since=$(date '+%F %T')
	"$RTCWAKE" -m no -s 20 >/dev/null || stop "$name: no alarm"
	echo 31 >"$W"
	"$SYSTEMCTL" suspend || stop "$name: no sleep"
	for i in $(seq 60); do sleep 1; [ "$(cat "$C/success")" = "$n" ] && [ "$(cat "$C/fail")" = "$f" ] || break; done
	echo 0 >"$W"
	[ "$(cat "$C/fail")" = "$f" ] && [ "$(cat "$C/success")" -gt "$n" ] || stop "$name: the sleep did not start, or failed"
	for i in $(seq 40); do case $("$SYSTEMCTL" is-active systemd-suspend.service) in active | activating | deactivating) sleep 1 ;; *) break ;; esac; done
}

say "new test, kernel $(uname -r), parts ${*:-0 1 2}, $NEED good sleeps each, lowest memory level $DRAM"
echo 1 >"$V/scale_deep" && echo "$DRAM" >"$V/scale_dram" && echo 2 >"$V/scale" || stop "scale does not turn on"
for part in ${@:-0 1 2}; do
	rm -f "$HOOK"; touch "$RUN/infra"
	case $part in
	0) rm "$RUN/infra" ;;
	1) printf '#!/bin/sh\n[ "$1" != pre ] || exec %s hook\n' "$A" >"$HOOK"; chmod +x "$HOOK" ;;
	2) ;;
	*) stop "no part $part" ;;
	esac
	good=0 fixed=0 try=0
	while [ $good -lt "$NEED" ] || [ $fixed = 0 ]; do
		try=$((try + 1)) name=part-$part-$try; [ $try -le "$MAX" ] || stop "part $part: $good good sleeps, none after a repair"
		for n in 1 2 3; do burst; sleep 0.$((RANDOM % 5 + 1)); done
		say "$name: goes to sleep"
		nap
		log=$($KLOG "$since" | grep -v TZ_LOG)
		m=$(grep -oE 'memory scaling was used, .*' <<<"$log" | tail -1) s=$(grep -oE 'stage [0-9] state .* released .*' <<<"$log" | tail -1)
		say "$name: awake. ${m:-no line of 0410}; ${s:-no stage}"
		# Each deep sleep changes these 8 commands and gives them back 0.5 s later, also with scale off. While scale is on, 22 and 23 stay different.
		# The next sleep compares all 32 again
		log=$(grep -vE 'after the sleep: voltage command ([0-5]|21|23) is not as before' <<<"$log")
		for i in $(seq 30); do v=$(sed -n 's/^voltage commands *\([0-9]*\) .*/\1/p' "$V/scale_state"); [ "${v:-99}" -gt 2 ] || break; sleep 0.1; done
		[ "${v:-99}" -le 2 ] || stop "$name: ${v:-?} voltage commands do not come back"
		bad=$(grep -E 'after the sleep: |no scaling after|off failed|bus_prot timeout|iommu.*fault|does not wake up|BUG:|Oops|Internal error|Call trace' <<<"$log")
		[ -z "$bad" ] || { say "$bad"; stop "$name: a fault in the kernel log"; }
		case $m in *"registers as before, "*"stage 3 allowed") ;; *) stop "$name: not allowed, or not as before" ;; esac
		case "$part $s" in "0 stage 3 "* | "1 stage 3 "*"released 0x1e" | "2 stage 3 "*"released 0x1f") ;; *) stop "$name: not the depth of this part" ;; esac
		[ "$(cat "$V/scale")" = 2 ] || stop "$name: scale is not on after the sleep"
		good=$((good + 1)); case $m in *" 0 repairs"*) ;; *) fixed=$((fixed + 1)) ;; esac
		sleep "$REST"
	done
	say "PART $part PASSED: $good good sleeps, $fixed after a repair"
done
say "ALL PASSED"
