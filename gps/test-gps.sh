#!/bin/bash
# Self-contained hardware proof for MT6897 GPS on Lenovo TB375FC.
# Runs as root, requires no network, logs to /var/lib/gps-test/, and always
# powers GPS off and unloads both test modules on exit.
#
# Usage:
#   sudo gps/test-gps.sh run      # run directly
#   sudo gps/test-gps.sh -d run   # detach so SSH/Wi-Fi drop cannot interrupt it
#   sudo gps/test-gps.sh undo     # ensure both modules are unloaded
#   sudo gps/test-gps.sh log      # show latest log
set -euo pipefail

MOD_DIR="${GPS_MOD_DIR:-/home/ray/buntos-build/gps/out}"
LOG_DIR="/var/lib/gps-test"
LAST_LOG="$LOG_DIR/last.log"

mkdir -p "$LOG_DIR"

if [ "${1:-}" = "-d" ]; then
	shift
	TS="$(date +%Y%m%d-%H%M%S)"
	LOG="$LOG_DIR/gps-proof-$TS.log"
	ln -sf "$LOG" "$LAST_LOG"
	nohup "$0" "$@" >"$LOG" 2>&1 </dev/null &
	echo "Detached PID $!, log: $LOG"
	exit 0
fi

cmd="${1:-run}"

do_undo() {
	set +e +o pipefail
	if grep -q '^mtk_gps_dl ' /proc/modules; then
		rmmod mtk_gps_dl || true
	fi
	if grep -q '^tb375fc_gps_hw ' /proc/modules; then
		rmmod tb375fc_gps_hw || true
	fi
}

check_radios() {
	local tag="$1"
	echo "--- Radio check ($tag) ---"
	if [ -d /sys/class/net/wlan0 ]; then
		echo "wlan0 operstate: $(cat /sys/class/net/wlan0/operstate 2>/dev/null || echo unknown)"
		ip -brief addr show wlan0 2>/dev/null || true
	else
		echo "wlan0: not present"
	fi
	if [ -d /sys/class/bluetooth/hci0 ]; then
		echo "hci0: present ($(cat /sys/class/bluetooth/hci0/type 2>/dev/null || echo ?))"
		hciconfig hci0 2>/dev/null | head -n 3 || true
	else
		echo "hci0: not present"
	fi
	lsmod | grep -E '^(mtk_connsys|mt7921soc|btmtkbeif|mtk_gps_dl|tb375fc_gps_hw)\b' || true
}

case "$cmd" in
undo)
	do_undo
	echo "Unloaded mtk_gps_dl and tb375fc_gps_hw."
	check_radios "after-undo"
	exit 0
	;;
log)
	cat "$LAST_LOG"
	exit 0
	;;
run)
	;;
*)
	echo "Usage: $0 [-d] {run|undo|log}" >&2
	exit 2
	;;
esac

if [ "$(id -u)" -ne 0 ]; then
	echo "Run as root." >&2
	exit 1
fi

trap 'echo "=== Cleanup ==="; do_undo; sleep 1; check_radios "after-cleanup"; echo "=== Done $(date -Is) ==="' EXIT

echo "=== MT6897 GPS first proof: $(date -Is) ==="
echo "Kernel: $(uname -r)"
echo "Uptime: $(uptime)"
check_radios "before"

for ko in "$MOD_DIR/tb375fc_gps_hw.ko" "$MOD_DIR/mtk_gps_dl.ko"; do
	if [ ! -f "$ko" ]; then
		echo "ERROR: missing $ko" >&2
		exit 1
	fi
done

DMESG_BEFORE="$(dmesg | awk '{ s=$0; if (sub(/^\[[[:space:]]*/, "", s)) { split(s, a, /\]/); last=a[1] } } END { printf "%.6f", last+0 }')"

echo "=== Step 1: Load DT overlay tb375fc_gps_hw.ko ==="
insmod "$MOD_DIR/tb375fc_gps_hw.ko"
ls -la /proc/device-tree/soc/gps@18c00000

echo "=== Step 2: Load GPS driver mtk_gps_dl.ko ==="
insmod "$MOD_DIR/mtk_gps_dl.ko"
ls -la /dev/gpsdl0 /dev/gpsdl1 /sys/kernel/debug/mtk_gps_dl/

echo "=== Step 3: Run hardware proof (power on -> regs -> DSP -> power off) ==="
cat /sys/kernel/debug/mtk_gps_dl/probe_test

echo "=== Step 4: Post-proof status (must be off) ==="
cat /sys/kernel/debug/mtk_gps_dl/status

echo "=== Step 5: Verify /dev/gpsdl0 and /dev/gpsdl1 open/ioctl/poll/close ==="
python3 - <<'PY'
import fcntl, select, struct, time

for dev in ("/dev/gpsdl0", "/dev/gpsdl1"):
    fd = open(dev, "rb+", buffering=0)
    try:
        clk = fcntl.ioctl(fd, 11, 0)
        pfreq = fcntl.ioctl(fd, 30, 0)
        qstat = fcntl.ioctl(fd, 13, 0)
        bt = bytearray(16)
        fcntl.ioctl(fd, 28, bt, True)
        now_ns, cntvct = struct.unpack("<qq", bt)
        buf = bytearray(20)
        fcntl.ioctl(fd, 23, buf, True)
        code_size, start_addr, exec_addr, cipher_key, frag_num = struct.unpack("<5I", buf)
        r, w, _ = select.select([fd], [fd], [], 0.05)
        time.sleep(0.05)
        print(f"{dev}: open ok, clk={clk:#x} pfreq={pfreq} status={qstat} "
              f"boot_time=({now_ns},{cntvct}) poll_rw=({bool(r)},{bool(w)})")
        print(f"  MVCD: frags={frag_num} size={code_size} start={start_addr:#x} "
              f"exec={exec_addr:#x} key={cipher_key:#x}")
    finally:
        fd.close()
    print(f"{dev}: closed ok")
PY

echo "=== Step 6: Post-close status (must be off) ==="
cat /sys/kernel/debug/mtk_gps_dl/status

echo "=== Step 7: Kernel log lines added during test ==="
dmesg | awk -v t="$DMESG_BEFORE" '{ s=$0; if (sub(/^\[[[:space:]]*/, "", s)) { split(s, a, /\]/); if (a[1]+0 > t+0) print $0 } }'

echo "=== Step 8: Unload modules ==="
rmmod mtk_gps_dl
rmmod tb375fc_gps_hw
if [ -d /proc/device-tree/soc/gps@18c00000 ]; then
	echo "WARN: /proc/device-tree/soc/gps@18c00000 still present!"
else
	echo "OK: /proc/device-tree/soc/gps@18c00000 removed cleanly."
fi
