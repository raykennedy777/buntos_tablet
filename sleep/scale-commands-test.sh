#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Does a deep sleep with memory scaling OFF also change the voltage commands of the SPM for a moment? As root on the tablet, on battery, after the first use
# of scaling in this start (only then the driver compares). With the user's yes: THE TABLET CAN RESTART.
#   systemd-run --unit=scale-commands scale-commands-test.sh [part]	part 0 (default): memory off, INFRA stays on. 2: the daily sleep
# Shows how many commands are different over time, never a voltage. Log: /var/lib/sleep-log/scale-commands.log
set -u
V=/sys/module/mtk_dvfsrc/parameters W=/sys/module/mtk_wdt/parameters/sleep_timeout RUN=/run/deep-sleep C=/sys/power/suspend_stats
L=/var/lib/sleep-log/scale-commands.log part=${1:-0}
say() { echo "$(date '+%F %T.%3N') $*" | tee -a "$L"; }
stop() { say "STOP: $*"; exit 1; }
count() { sed -n 's/^voltage commands *\([0-9]*\) .*/\1/p' "$V/scale_state"; }
[ "$(cat "$V/scale")" = 0 ] || stop "scale is on"
grep -q '^used 1, init again 0' "$V/scale_state" && ! grep -q DIFFERENT "$V/scale_state" && [ "$(count)" = 0 ] || stop "not as before the first use"
[ -e "$RUN/ready" ] && [ -e "$RUN/infra" ] && [ "$(cat /sys/module/apuboot/parameters/result)" = 0 ] || stop "the deep sleep service is not ready"
! grep -qx 1 /sys/class/power_supply/*/online || stop "a charger is in"
trap 'echo 0 >"$W"; echo 0 >"$V/scale_deep"; touch "$RUN/infra"; say end' EXIT
echo 1 >"$V/scale_deep"; [ "$part" = 2 ] || rm "$RUN/infra"
n=$(cat "$C/success") f=$(cat "$C/fail") since=$(date '+%F %T')
say "part $part: goes to sleep, scale is off"; sync
rtcwake -m no -s 20 >/dev/null || stop "no alarm"
echo 31 >"$W"
systemctl suspend || stop "no sleep"
old=0 end=$((SECONDS + 45))	# SECONDS stands still or jumps in the sleep, both end the loop only later or after it
while :; do
	now=$(count); [ "$now" = "$old" ] || say "$now voltage commands are different"; old=$now
	if [ "$(cat "$C/success")" != "$n" ] || [ "$(cat "$C/fail")" != "$f" ]; then done_at=${done_at:-$SECONDS}; [ $((SECONDS - done_at)) -lt 6 ] || break; fi
	[ $SECONDS -lt $end ] || [ -n "${done_at:-}" ] || break
	sleep 0.01
done
echo 0 >"$W"
say "awake, good sleeps $(($(cat "$C/success") - n)), failed $(($(cat "$C/fail") - f)), now $(count) different"
journalctl -k -b --no-pager -o short-precise --since "$since" | grep -E 'memory scaling was used|after the sleep|stage [0-9] state .* released|BUG:|Oops|Call trace' | tee -a "$L"
