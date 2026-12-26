#!/bin/bash
# test-warm.sh [starts|handshake|all]: restart the APU in the stock way (warm/apuwarm.c). Run as root.
#   starts	1 start, then 20 in a row (default)
#   handshake	1 start, with the questions about version, units and memory
#   all		both. Each part runs only after a good part before it
# RISK: a fault of the APU can reset the tablet. Save all work first, and take the tablet lock as ray:
#   scripts/tablet-lock.sh take apu 10
# The log goes to /var/lib/apu-test and is written to the disk line by line. After a failure the tablet stays awake: restart it.
set -euo pipefail
KO=${KO:-/home/ray/buntos-build/apu/out/apuwarm.ko} L=/var/lib/apu-test
[ "$(id -u)" = 0 ] || { echo "run as root"; exit 1; }
grep -q '^apuboot ' /proc/modules || { echo "apuboot is not loaded"; exit 1; }
[ "$(cat /sys/module/apuboot/parameters/result)" = 0 ] || { echo "the cold start by apuboot was not good"; exit 1; }
! grep -qE '^(apuwarm|mtk_gps_dl|tb375fc_gps_hw) ' /proc/modules || { echo "a test module is loaded: apuwarm or GPS"; exit 1; }
mkdir -p "$L"; log=$L/warm-$(date +%Y%m%d-%H%M%S).log; ln -sf "$log" "$L/last.log"
at() { awk -v s="$1" '$3 == s && $4 == "[apuboot]" { print "0x" $1 }' /proc/kallsyms; }

exec > >(tee -a "$log") 2>&1
echo "$(date) $(uname -r) $(sha256sum "$KO" | cut -c1-12)"
stdbuf -oL dmesg --follow-new | while IFS= read -r l; do case $l in *apuwarm*|*SError*|*Oops*|*iommu*) echo "$l" >> "$log"; sync -d "$log" ;; esac; done &
follow=$!
trap 'set +e +o pipefail; sleep 1; pkill -P $follow; kill $follow 2>/dev/null; sync' EXIT
sleep 0.5; sync

part() {
	echo "part: $*"; sync
	insmod "$KO" at_conf="$(at conf)" at_msg="$(at msg)" at_tx="$(at tx_serial)" at_cfg="$(at cfg)" "$@"
	r=$(cat /sys/module/apuwarm/parameters/result) g=$(cat /sys/module/apuwarm/parameters/good)
	echo "result $r, good starts $g"
	[ "$r" = 0 ] || { echo "FAILED. The tablet stays awake. Restart it before a sleep"; exit 1; }
	rmmod apuwarm
}
case ${1:-starts} in
starts) part rounds=1 pause_ms=1000; part rounds=20 ;;
handshake) part rounds=1 pause_ms=1000 handshake=1 ;;
all) part rounds=1 pause_ms=1000; part rounds=20; part rounds=1 pause_ms=1000 handshake=1 ;;
*) sed -n 2,8p "$0"; exit 2 ;;
esac
echo "all good. Log: $log"
