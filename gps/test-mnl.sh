#!/bin/bash
# Detached live DSP RAM boot + RF/NMEA proof via libmnl.so against /dev/gpsdl0.
# Runs completely offline, logs to /var/lib/gps-test/, and always unmounts and
# unloads the GPS modules in its EXIT trap.
#
# Usage:
#   sudo gps/test-mnl.sh -d run [seconds]     (default: 20)
#   sudo gps/test-mnl.sh undo
set -euo pipefail

MOD_DIR="/home/ray/buntos-build/gps/out"
MNL_ROOT="/home/ray/buntos-build/gps/mnlroot"
LOG_DIR="/var/lib/gps-test"

DETACH=0
if [ "${1:-}" = "-d" ]; then
	DETACH=1
	shift
fi

CMD="${1:-run}"
SECS="${2:-20}"

radio_check() {
	local tag="$1"
	echo "--- Radio check ($tag) ---"
	echo "wlan0 operstate: $(cat /sys/class/net/wlan0/operstate 2>/dev/null || echo missing)"
	ip -br addr show wlan0 2>/dev/null || true
	hciconfig hci0 2>/dev/null || true
	lsmod | grep -E '^(mtk_connsys|mt7921soc|btmtkbeif|mtk_gps_dl|tb375fc_gps_hw)\b' || true
}

cleanup() {
	set +e +o pipefail
	echo "=== Cleanup ==="
	umount "$MNL_ROOT/dev/gpsdl0" 2>/dev/null || true
	umount "$MNL_ROOT/dev/null" 2>/dev/null || true
	umount "$MNL_ROOT/dev/urandom" 2>/dev/null || true
	if grep -q '^mtk_gps_dl ' /proc/modules; then
		rmmod mtk_gps_dl || echo "WARN: rmmod mtk_gps_dl failed"
	fi
	if grep -q '^tb375fc_gps_hw ' /proc/modules; then
		rmmod tb375fc_gps_hw || echo "WARN: rmmod tb375fc_gps_hw failed"
	fi
	radio_check "after-cleanup"
	echo "=== Done $(date --iso-8601=seconds) ==="
}

if [ "$CMD" = "undo" ]; then
	cleanup
	exit 0
fi

if [ "$EUID" -ne 0 ]; then
	echo "Run as root (sudo)." >&2
	exit 1
fi

mkdir -p "$LOG_DIR"
LOG_FILE="$LOG_DIR/gps-mnl-$(date +%Y%m%d-%H%M%S).log"

if [ "$DETACH" -eq 1 ]; then
	ln -sf "$LOG_FILE" "$LOG_DIR/last-mnl.log"
	setsid "$0" run "$SECS" </dev/null >"$LOG_FILE" 2>&1 &
	echo "Detached PID $!, log: $LOG_FILE"
	exit 0
fi

trap cleanup EXIT

echo "=== MT6897 GPS DSP RAM + libmnl.so test: $(date --iso-8601=seconds) ==="
echo "Kernel: $(uname -r), duration: ${SECS}s"
radio_check "before"

for f in "$MOD_DIR/tb375fc_gps_hw.ko" "$MOD_DIR/mtk_gps_dl.ko" "$MNL_ROOT/system/bin/mnltest"; do
	if [ ! -f "$f" ]; then
		echo "ERROR: missing $f" >&2
		exit 1
	fi
done

DMESG_BEFORE="$(dmesg | awk '{ s=$0; if (sub(/^\[[[:space:]]*/, "", s)) { split(s, a, /\]/); last=a[1] } } END { printf "%.6f", last+0 }')"

echo "=== Step 1: Load DT overlay + mtk_gps_dl.ko ==="
insmod "$MOD_DIR/tb375fc_gps_hw.ko"
insmod "$MOD_DIR/mtk_gps_dl.ko"
ls -la /dev/gpsdl0 /dev/gpsdl1

echo "=== Step 2: Bind-mount /dev/gpsdl0 into isolated mnlroot ==="
mkdir -p "$MNL_ROOT/dev" "$MNL_ROOT/data/vendor/gps"
touch "$MNL_ROOT/dev/gpsdl0" "$MNL_ROOT/dev/null" "$MNL_ROOT/dev/urandom"
mount --bind /dev/gpsdl0 "$MNL_ROOT/dev/gpsdl0"
mount --bind /dev/null "$MNL_ROOT/dev/null"
mount --bind /dev/urandom "$MNL_ROOT/dev/urandom"

echo "=== Step 3: Run mnltest (${SECS}s) ==="
timeout $((SECS + 10)) env -i LD_LIBRARY_PATH=/system/lib64:/vendor/lib64:/vendor/lib64/mt6897 /usr/sbin/chroot "$MNL_ROOT" /system/bin/mnltest "$SECS" || true

echo "=== Step 4: Post-run driver status ==="
cat /sys/kernel/debug/mtk_gps_dl/status

echo "=== Step 5: Kernel log lines added during test ==="
dmesg | awk -v t="$DMESG_BEFORE" '{ s=$0; if (sub(/^\[[[:space:]]*/, "", s)) { split(s, a, /\]/); if (a[1]+0 > t+0) print $0 } }'
