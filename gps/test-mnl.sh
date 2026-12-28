#!/bin/bash
# Live test of the GPS receiver with the stock libmnl.so. Root. It loads the two test modules, and its EXIT trap always unmounts and unloads
# them. Logs: /var/lib/gps-test/. They hold positions: root and group ray only, never in git or chat. gps/nmea-summary.py shows them without.
#
#   sudo gps/test-mnl.sh [-d] run [seconds]	one run (default 20). -d: detached, survives a closed terminal
#   sudo gps/test-mnl.sh [-d] cycles [n]	n times open, 2 s of work, close, then one kill in the middle of a run (default 20)
#   sudo gps/test-mnl.sh outdoor [seconds] [delay] [warm]	wait, a cold start (default 720 s after 120 s), then a warm start (90 s)
#   sudo gps/test-mnl.sh power [pairs]	current with GPS off and on, in turns of 12 s (default 5). Do not touch the tablet
#   sudo gps/test-mnl.sh wifi [n]		n new Wi-Fi logins without GPS, then n with it (default 5)
#   sudo gps/test-mnl.sh alone			GPS without Wi-Fi and Bluetooth: opened as the first radio, closed as the last one
#   sudo gps/test-mnl.sh sleep			two sleeps of 20 s with the watchdog: GPS closed, then GPS open. Not below an inhibitor
#   sudo gps/test-mnl.sh cold			forget the satellites and the position: the next run is a cold start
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
case "$CMD" in power | wifi) SECS="${2:-5}" ;; *) SECS="${2:-20}" ;; esac
case "$CMD" in run | outdoor | cycles | power | wifi | alone | sleep | cold | undo) ;; *) sed -n 2,14p "$0"; exit 2 ;; esac
[[ "$SECS" =~ ^[0-9]+$ ]] || { echo "not a number: $SECS" >&2; exit 2; }

radio_check() {
	local tag="$1"
	echo "--- Radio check ($tag) ---"
	echo "wlan0 operstate: $(cat /sys/class/net/wlan0/operstate 2>/dev/null || echo missing)"
	ip -br addr show wlan0 2>/dev/null || true
	hciconfig hci0 2>/dev/null || true
	lsmod | grep -E '^(mtk_connsys|mt7921soc|btmtkbeif|mtk_gps_dl|tb375fc_gps_hw)\b' || true
}

RADIOS_OUT=0
radios_out() {
	RADIOS_OUT=1
	systemctl stop tb375fc-deep-sleep-wifi.service buntos-bluetooth.service 2>/dev/null || true
	timeout 15 modprobe -r btmtkbeif mt7921soc
	sleep 1
}
# As the sleep hook does it after a wake-up
radios_back() {
	modprobe mt7921soc
	systemctl restart buntos-bluetooth.service
	RADIOS_OUT=0
}

cleanup() {
	set +e +o pipefail
	echo "=== Cleanup ==="
	pkill -TERM -x mnltest && sleep 2
	[ "$RADIOS_OUT" = 0 ] || radios_back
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

forget() { rm -f "$MNL_ROOT/data/vendor/gps/"{mtkgps.dat,mtkgps_ofl.dat,cache.dat}; }
if [ "$CMD" = "cold" ]; then
	forget
	echo "the next run is a cold start"
	exit 0
fi

mkdir -p "$LOG_DIR"
umask 027
LOG_FILE="$LOG_DIR/gps-mnl-$(date +%Y%m%d-%H%M%S).log"

if [ "$DETACH" -eq 1 ]; then
	ln -sf "$LOG_FILE" "$LOG_DIR/last-mnl.log"
	: >"$LOG_FILE"
	chgrp ray "$LOG_FILE"
	setsid "$0" "$CMD" "$SECS" </dev/null >"$LOG_FILE" 2>&1 &
	echo "Detached PID $!, log: $LOG_FILE"
	exit 0
fi

trap cleanup EXIT

echo "=== MT6897 GPS DSP RAM + libmnl.so test: $(date --iso-8601=seconds) ==="
echo "Kernel: $(uname -r), $CMD $SECS"
radio_check "before"

for f in "$MOD_DIR/tb375fc_gps_hw.ko" "$MOD_DIR/mtk_gps_dl.ko" "$MNL_ROOT/system/bin/mnltest"; do
	if [ ! -f "$f" ]; then
		echo "ERROR: missing $f" >&2
		exit 1
	fi
done

MARK="gps-test $$ $(date +%s)"
echo "$MARK" >/dev/kmsg
kernel_lines() { dmesg | sed -n "/$MARK/,\$p" | grep -v 'PWR \(SINFO\|RATIO\)' || true; }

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

mnl() {
	timeout $(($1 + 10)) env -i LD_LIBRARY_PATH=/system/lib64:/vendor/lib64:/vendor/lib64/mt6897 \
		/usr/sbin/chroot "$MNL_ROOT" /system/bin/mnltest "$1"
}

# Everything off again, and the Wi-Fi and Bluetooth bits as before
is_off() {
	local st last
	st=$(cat /sys/kernel/debug/mtk_gps_dl/status)
	last=$(dmesg | grep -oE 'radio 2 power off, radios 0x[0-9a-f]+' | tail -n 1)
	grep -q '^active_links: 0x0$' <<<"$st" && grep -qE '^common_on: +0$' <<<"$st" &&
		grep -qE '^connsys_on: +0$' <<<"$st" && grep -q 'mask=0x0)' <<<"$st" &&
		[ "$last" = "radio 2 power off, radios $RADIOS" ] && return 0
	echo "NOT OFF: ${last:-no power-off line}"
	echo "$st"
	return 1
}

# The bits of Wi-Fi (0) and Bluetooth (3) that must be left after the power-off
RADIOS=0x9
if [ "$CMD" = "cycles" ]; then
	bad=0
	for ((n = 1; n <= SECS; n++)); do
		# Only the lines without a position
		r=0; out=$(mnl 2 2>&1) || r=$?
		ram=$(grep -c '^l1: .*reset=1 ram=1' /sys/kernel/debug/mtk_gps_dl/status || true)
		off=ok; is_off || off=BAD
		wifi=$(cat /sys/class/net/wlan0/operstate)
		echo "cycle $n: exit $r, firmware $ram, off $off, wlan0 $wifi, $(grep -c '^\[NMEA' <<<"$out" || true) sentences"
		[ "$r$ram$off$wifi" = "01okup" ] || bad=$((bad + 1))
	done
	echo "cycles: $SECS, bad: $bad"
	echo "=== Kill in the middle of a run ==="
	mnl 20 >/dev/null 2>&1 &
	sleep 6
	grep '^active_links' /sys/kernel/debug/mtk_gps_dl/status
	pkill -KILL -x mnltest || echo "no client to kill"
	wait || true
	sleep 1
	if is_off; then echo "kill: off ok"; else echo "kill: BAD"; fi
	mnl 4 >/dev/null 2>&1 && is_off && echo "after the kill: opens again, off ok" || echo "after the kill: BAD"
elif [ "$CMD" = "outdoor" ]; then
	[ $# -ge 2 ] || SECS=720
	sleep "${3:-120}"
	forget
	echo "=== Part cold: ${SECS}s ==="
	mnl "$SECS" || true
	is_off && echo "off ok" || true
	sleep 5
	echo "=== Part warm: ${4:-90}s ==="
	mnl "${4:-90}" || true
	is_off && echo "off ok" || true
elif [ "$CMD" = "power" ]; then
	# Mean of current_now, without the first 4 s of each turn
	current() {
		sleep 4
		for ((i = 0; i < 16; i++)); do cat /sys/class/power_supply/mm8013/current_now; sleep 0.5; done |
			awk '{ s -= $1 } END { printf "%.0f\n", s / NR / 1000 }'
	}
	list=
	for ((n = 1; n <= SECS; n++)); do
		a=$(current)
		mnl 30 >/dev/null 2>&1 & job=$!
		b=$(current)
		pkill -KILL -x mnltest || true
		wait $job || true
		is_off || true
		echo "pair $n: off $a mA, on $b mA, difference $((b - a)) mA"
		list+="$((b - a))"$'\n'
	done
	c=$(current)
	echo "after the last close: $c mA"
	sort -n <<<"${list%$'\n'}" | awk '{ v[NR] = $1; s += $1 } END { printf "GPS takes: mean %.0f mA, median %d mA\n", s / NR, v[int((NR + 1) / 2)] }'
elif [ "$CMD" = "wifi" ]; then
	con=$(nmcli -t -f NAME,DEVICE con show --active | sed -n 's/:wlan0$//p')
	logins() {
		local ok=0 t0 ms
		for ((n = 1; n <= SECS; n++)); do
			nmcli -w 5 dev disconnect wlan0 >/dev/null 2>&1 || true
			sleep 1
			t0=$(date +%s%3N)
			if nmcli -w 25 con up id "$con" ifname wlan0 >/dev/null 2>&1; then ok=$((ok + 1)); fi
			ms=$(($(date +%s%3N) - t0))
			echo "$1 login $n: $ms ms, wlan0 $(cat /sys/class/net/wlan0/operstate)"
		done
		echo "$1: $ok of $SECS logins"
	}
	logins "GPS off"
	mnl 300 >/dev/null 2>&1 & job=$!
	sleep 2
	grep '^active_links' /sys/kernel/debug/mtk_gps_dl/status
	logins "GPS on"
	pkill -KILL -x mnltest || true
	wait $job || true
	is_off && echo "off ok" || true
elif [ "$CMD" = "alone" ]; then
	RADIOS=0x0
	sync
	radios_out
	echo "both radio drivers are out: $(dmesg | grep -oE 'power off, radios 0x[0-9a-f]+' | tail -n 1)"
	for n in 1 2 3; do
		mnl 4 >/dev/null 2>&1 && ok=0 || ok=$?
		echo "first and last radio $n: exit $ok, firmware $(grep -c '^l1: .*reset=1 ram=1' /sys/kernel/debug/mtk_gps_dl/status || true), $(is_off && echo "off ok" || echo "off BAD")"
	done
	radios_back
	echo "Now as in a sleep: GPS is open, the radio drivers go, then GPS closes"
	mnl 300 >/dev/null 2>&1 & job=$!
	sleep 4
	radios_out
	grep '^active_links' /sys/kernel/debug/mtk_gps_dl/status
	pkill -KILL -x mnltest || true
	wait $job || true
	sleep 1
	is_off && echo "last radio: off ok" || echo "last radio: off BAD"
	radios_back
	for ((i = 0; i < 30; i++)); do nmcli -t -f DEVICE,STATE dev | grep -q '^wlan0:connected' && break; sleep 1; done
	echo "Wi-Fi again after $i s"
elif [ "$CMD" = "sleep" ]; then
	auto="$(dirname "$(readlink -f "$0")")/../sleep/auto-test.sh"
	nap() { "$auto" --secs 20 --min-battery 12 --wait-inhibit 600 step baseline 2>&1 | grep -vE '^ *(\+|spm|hwv)' ; }
	deep() { dmesg | grep 'mt6897-sleep: stage' | tail -n 1 | grep -oE 'stage 3 .*released 0x[0-9a-f]+' || echo "NOT DEEP: $(dmesg | grep 'mt6897-sleep: stage' | tail -n 1)"; }
	mnl 4 >/dev/null 2>&1 || true
	is_off && echo "off ok before the sleep" || exit 1
	echo "=== Part closed ==="
	nap || { echo "the sleep with GPS closed failed, so no sleep with GPS open"; exit 1; }
	deep
	sleep 15
	echo "=== Part open ==="
	mnl 900 >"$LOG_DIR/sleep-client.log" 2>&1 & job=$!
	sleep 3
	grep '^active_links' /sys/kernel/debug/mtk_gps_dl/status
	nap || echo "the sleep with GPS open failed"
	deep
	# The hook takes Wi-Fi and Bluetooth out first, so GPS is the last radio
	RADIOS=0x0
	is_off && echo "off ok in the sleep" || true
	wait $job && echo "the client ended by itself" || echo "client: exit $?"
	grep 'the driver ended' "$LOG_DIR/sleep-client.log" || true
	rm -f "$LOG_DIR/sleep-client.log"
	RADIOS=0x9
	mnl 4 >/dev/null 2>&1 && is_off && echo "opens again after the sleep, off ok" || echo "after the sleep: BAD"
else
	echo "=== Step 3: Run mnltest (${SECS}s) ==="
	mnl "$SECS" || true
	is_off && echo "off ok" || true
fi

echo "=== Step 4: Post-run driver status ==="
cat /sys/kernel/debug/mtk_gps_dl/status

echo "=== Step 5: Kernel log lines added during test ==="
kernel_lines
echo "warnings: $(kernel_lines | grep -v ' audit: ' | grep -ciE 'WARNING|BUG:|Oops|SError|timed? ?out|failed|error' || true)"
