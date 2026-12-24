#!/bin/bash
# gauge-series.sh [sleeps] [seconds]: as root, on battery, after prep.sh. Several deep sleeps in a row with the radio drivers off,
# and the raw charge before and after each. It shows if the gauge counts late: a late gauge gives most of the loss in the first
# sleeps, a real current gives the same loss in each. Start it with systemd-run, because SSH goes away with the radios.
# INFRA=2 also lets INFRA, 26 MHz and VCORE go off (1: only INFRA). It needs apuboot.ko. TIMER=<seconds>, default 300, up to 600: the SPM then
# looks for a pending wake-up at least that often, so a missed one does not leave the tablet asleep.
N=${1:-5} T=${2:-600} W=${W:-20} O=${O:-/var/lib/sleep-log/gauge-series}
R=/sys/kernel/debug/regmap/15-0055/registers ST=/sys/module/mt6897_sleep/parameters/stage SPM=/sys/kernel/debug/spmlog/state
INFRA=${INFRA:-0} TIMER=${TIMER:-300} M=/sys/module/mt6897_sleep/parameters SYNC=/sys/module/mtk_mcupm/parameters/sleep_sync
infra() { echo "$1" >$M/infra_sleep; echo "$2" >$M/wake_timer; echo "$3" >$SYNC; echo "$3" >$M/crumbs; }
mah() { printf '%d' "0x$(dd if=$R bs=9 skip=12 count=1 2>/dev/null | cut -d' ' -f2)"; }
say() { echo "$(date '+%F %T') $*" >>"$O"; }
gauge() { say "$1 raw $(mah) now $(($(cat /sys/class/power_supply/mm8013/current_now) / 1000)) mA, $(($(cat /sys/class/power_supply/mm8013/voltage_now) / 1000)) mV"; }
watch() { for ((i = 0; i < $2; i += 5)); do gauge "$1"; sleep 5; done; }
back() {
	echo 1 >$ST; [ "$INFRA" = 0 ] || infra 0 0 0; echo 0 >/sys/class/rtc/rtc0/wakealarm
	modprobe mt7921soc; systemctl restart --no-block buntos-bluetooth.service
	say "end, radios back"; sync
}
[ "$(id -u)" = 0 ] && [ -e $SPM ] && [ "$(cat /sys/module/mt6897_sleep/parameters/mem_sleep)" != 0 ] || { echo "root and prep.sh first" >&2; exit 1; }
[ "$(cat /sys/class/power_supply/mt6375-charger/online)" = 0 ] || { echo "unplug the charger" >&2; exit 1; }
if [ "$INFRA" != 0 ]; then
	[ "$TIMER" -ge 5 ] 2>/dev/null && [ "$TIMER" -le 600 ] || { echo "TIMER is 5 to 600" >&2; exit 1; }
	dmesg | grep -q 'take back ok' || { echo "load apuboot.ko first" >&2; exit 1; }
	infra "$INFRA" "$TIMER" 1
fi
say "start: $N sleeps of $T s, kernel $(uname -r), INFRA=$INFRA TIMER=$TIMER"
trap back EXIT
modprobe -r btmtkbeif mt7921soc; sleep 2
a=$(awk '/^\[now/ { n = 1 } n && $2 == "800" { print $3; exit }' $SPM)
case $a in ??????[014589cdCD]?) ;; *) say "wake signal of the radios: $a"; exit 1 ;; esac
watch settle "${SETTLE:-120}"
for ((k = 1; k <= N; k++)); do
	[ "$(cat /sys/class/power_supply/mt6375-charger/online)" = 0 ] || { say "charger, stop"; exit 1; }
	[ "$(cat /sys/class/power_supply/mm8013/capacity)" -gt 30 ] || { say "battery at 30%, stop"; exit 1; }
	! dmesg | grep -q 'off failed' || { say "off failed, stop"; exit 1; }
	n=$(cat /sys/power/suspend_stats/success); echo 3 >$ST
	c0=$(mah) t0=$(date +%s); gauge "before $k"; sync
	rtcwake -m no -s "$T" >/dev/null; systemctl suspend || { say "no suspend"; exit 1; }
	for ((i = 0; i < 60; i++)); do [ "$(cat /sys/power/suspend_stats/success)" = "$n" ] || break; sleep 1; done
	[ "$(cat /sys/power/suspend_stats/success)" != "$n" ] || { say "the sleep did not start, stop"; exit 1; }
	c1=$(mah) s=$(($(date +%s) - t0)); echo 1 >$ST
	say "sleep $k: $s s, raw $c0 -> $c1, $((c0 - c1)) mAh, $(((c0 - c1) * 3600 / s)) mA. $(dmesg | grep -oE 'wake 0x[0-9a-f]+, timer.*|released 0x[0-9a-f]+' | tail -2 | tr '\n' ' ')$(grep suspend_delta $SPM | tail -1)"
	watch "after $k" "$W"
done
