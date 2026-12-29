#!/bin/bash
# test-driver.sh: loads the driver for /dev/apusys (driver/) and tests it with the stock libraries (user/). Run as root on the tablet.
#   load [PARAMETER=VALUE]...  load it, with each message in the log
#   status                     the driver, the IOMMU, the memory level, the temperature
#   run ARGUMENTS OF npu       one program (user/npu.c), then wait until the NPU is off and the memory level is back
#   first                      the first test: session, an empty start, our own small model, stock models. Stops at the first error
#   recover | unload
# RISK: a fault of the NPU can reset the tablet. Before "load": the yes of the user, all work saved, GPS not in use, and as ray:
#   scripts/tablet-lock.sh take npu 30
# The log goes to /var/lib/apu-test and is written to the disk line by line, so it survives a reset.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd) U=/home/ray L=/var/lib/apu-test P=/sys/module/mtk_apu/parameters D=/sys/kernel/debug/mtk_apu
KO=${KO:-$U/buntos-build/apu/out/mtk_apu.ko}; export APU_ROOT=${APU_ROOT:-$U/buntos-build/apu/root}
[ "$(id -u)" = 0 ] || { echo "run as root"; exit 1; }
mkdir -p "$L"; log=$L/driver.log
say() { echo "$(date +%T) $*" | tee -a "$log"; sync -d "$log"; }
at() { awk -v s="$1" '$3 == s && $4 == "[apuboot]" { print "0x" $1 }' /proc/kallsyms; }
loaded() { [ -d "$P" ]; }
value() { sed -n "s/^$1 //p" "$D"; }
level() { cat /sys/module/mtk_dvfsrc/parameters/level 2>/dev/null; }

load() {
	loaded && { echo "it is loaded"; exit 1; }
	[ "$(cat /sys/module/apuboot/parameters/result 2>/dev/null)" = 0 ] || { echo "apuboot is not loaded, or its cold start was not good"; exit 1; }
	! grep -qE '^(apuwarm|tb375fc_gps_hw) ' /proc/modules || { echo "a test module is loaded: apuwarm or GPS"; exit 1; }
	# Since -22 mtk_gps_dl is a part of the kernel and always loaded. A program that uses GPS holds it
	! awk '$1 == "mtk_gps_dl" && $3 > 0 { f = 1 } END { exit !f }' /proc/modules || { echo "GPS is in use"; exit 1; }
	[ "$(modinfo -F vermagic "$KO" | cut -d' ' -f1)" = "$(uname -r)" ] || { echo "$KO is for another kernel"; exit 1; }
	[ ! -f "$log" ] || mv "$log" "$L/driver-$(date -r "$log" +%Y%m%d-%H%M%S).log"
	say "$(date) $(uname -r) $(sha256sum "$KO" | cut -c1-12)"
	# The log goes on until the driver is unloaded
	setsid bash -c 'stdbuf -oL dmesg --follow-new | while IFS= read -r l; do case $l in *mtk_apu*|*SError*|*Oops*|*"Call trace"*|*iommu*|*BUG*|*WARNING*) echo "$l" >> "$0"; sync -d "$0" ;; esac; done' "$log" >/dev/null 2>&1 </dev/null &
	echo $! > /run/apu-follow; sleep 0.5; level > /run/apu-level
	insmod "$KO" at_conf="$(at conf)" at_msg="$(at msg)" at_tx="$(at tx_serial)" at_cfg="$(at cfg)" at_pgt="$(at pgt)" trace=1 "$@" ||
		{ say "NOT LOADED"; follow_end; tail -20 "$log"; exit 1; }
	sleep 0.5; [ -c /dev/apusys ] || { say "loaded without /dev/apusys: see $log"; exit 1; }
	say "loaded"
}
follow_end() { [ ! -f /run/apu-follow ] || kill -- -"$(cat /run/apu-follow)" 2>/dev/null; rm -f /run/apu-follow; }
status() {
	cat "$D"; echo "memory $(cat $P/mem_used) MB, memory level $(level) (before the load: $(cat /run/apu-level))"
	for z in /sys/class/thermal/thermal_zone*; do case $(cat "$z/type") in apu*) echo "$(cat "$z/type") $(cat "$z/temp" 2>/dev/null || echo "no value")" ;; esac; done
	echo "battery $(($(cat /sys/class/power_supply/mm8013/current_now) / 1000)) mA"
}
off() {	# the NPU goes off about 1000 ms after its last work
	for _ in $(seq 40); do [ "$(value on)" = 0 ] && break; sleep 0.1; done
	[ "$(value failed)" = 0 ] || { say "FAILED: the driver gives no more work"; return 1; }
	[ "$(value 'IOMMU faults')" = 0 ] || { say "FAILED: IOMMU faults $(value 'IOMMU faults')"; return 1; }
	[ "$(value on)" = 0 ] || { say "FAILED: the NPU stays on"; return 1; }
}
run() {
	say "npu $*"
	timeout -k 5 "${TIME:-120}" "$here/user/run.sh" "$@" 2>&1 | tee -a "$log"; r=${PIPESTATUS[0]}; sync -d "$log"
	off || return 1
	say "result $r, starts $(value starts), memory $(cat $P/mem_used) MB, level $(level)"
	return "$r"
}
first() {
	T=/data/local/tmp
	run session && run dla $T/project.dla $T/out.project 1 && run model 1 64 && run model 20 128 &&
		run dla $T/tiny.dla $T/out.tiny 1 && SET=2 run dla $T/yxs.dla $T/out.yxs 20 $T/dog.rgb || { say "STOPPED"; status; return 1; }
	"$here/user/detect.py" show "$APU_ROOT$T/out.yxs.0" $U/buntos-build/apu/dla/det/labelmap.txt | tee -a "$log"
	say "first test good"; status
}
c=${1:-}; shift || :
[ "$c" = load ] || [ -z "$c" ] || loaded || { echo "the driver is not loaded"; exit 1; }
case $c in
load) load "$@" ;;
status) status ;;
run) run "$@" ;;
first) first ;;
recover) echo 1 > $P/recover; r=$?; say "recover: $r"; exit $r ;;
unload) rmmod mtk_apu && { sleep 0.5; say "unloaded"; follow_end; } ;;
*) sed -n 2,11p "$0"; exit 2 ;;
esac
