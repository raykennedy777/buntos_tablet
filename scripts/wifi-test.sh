#!/bin/bash
# wifi-test.sh: as root on the tablet: tests for the two Wi-Fi faults (docs/research/mt6897-wifi.md, "Tests").
# Wi-Fi goes off and on in each test, so start it with -d (detached) over SSH and read the log later.
#   install <folder>	the five modules of kernel patches 0350 to 0356 into updates/ of the running kernel. Active after the
#			next "loop", "own" or restart
#   uninstall		take them out, with the boot switch
#   boot-serial on|off	serial_cal at each start
#   [-d] loop <n> both|serial|nobt	load the radios <n> times as a start does, and count the bad ones. A bad one goes
#			through three repairs, one after the other: Bluetooth off, reset of the Wi-Fi chip, reload of Wi-Fi
#   [-d] own [<prep>:<mask> ...]	awake: Wi-Fi in firmware own for 4 s, and the wake-up signal of the radios in that time
#   [-d] sleep <prep> <mask> [<s>]	one sleep at stage 3 with Wi-Fi in firmware own, Bluetooth unloaded. Battery only
#   boots		for each start in the journal: timeouts of the authentication and the two calibrations
#   log			the results
R=${SYSROOT:-} S=$R/sys V=$R/var/lib/wifi-test REL=${RELEASE:-$(uname -r)}
UP=$R/lib/modules/$REL/updates/wifi-test CONF=$R/etc/modprobe.d/wifi-test.conf
WF=$S/module/mt7921soc/parameters BT=buntos-bluetooth.service
SPM=$S/kernel/debug/spmlog/state STAGE=$S/module/mt6897_sleep/parameters/stage
WAIT=${WAIT:-45}
KMSG=${KMSG:-/dev/kmsg}
MODS=(mtk-connsys mt792x-lib mt7921-common mt7921soc btmtkbeif)

die() { echo "wifi-test: $*" >&2; exit 1; }
say() { echo "$(date '+%F %T') $*" | tee -a "$V/log"; }
usage() { sed -n '2,16s/^# \{0,1\}//p' "$0"; exit 1; }
mark() { M="wifi-test $$ $1"; echo "$M" >"$KMSG"; }
since() { dmesg | awk -v m="$M" 'n { print } index($0, m) { n = 1 }'; }
timeouts() { since | grep -c 'wlan0: authentication with .* timed out'; }
address() { ip -4 -o addr show dev wlan0 2>/dev/null | grep -q inet; }
new() { [ -e "$S/module/mtk_connsys/parameters/serial_cal" ]; }

# connected <s>: true as soon as wlan0 has an address
connected() {
	local i
	for ((i = 0; i < $1; i++)); do
		address && return 0
		sleep 1
	done
	return 1
}

unload() {
	modprobe -r btmtkbeif mt7921soc
	[ ! -d "$S/module/mt7921soc" ] && [ ! -d "$S/module/btmtkbeif" ] || die "a radio driver stayed loaded"
	sleep 2
}

# load <mode>: in the order and at the times of a start
load() {
	modprobe mtk_connsys || die "mtk_connsys does not load"
	new || die "the modules of patch 0350 are not loaded: \"install\" first"
	if [ "$1" = serial ]; then echo 1; else echo 0; fi >"$S/module/mtk_connsys/parameters/serial_cal"
	modprobe mt7921soc || die "mt7921soc does not load"
	[ "$1" = nobt ] || systemctl restart --no-block $BT
}

back() {
	[ ! -e "$WF/sleep_fw_own" ] || echo 0 >"$WF/sleep_fw_own"
	[ ! -e "$WF/sleep_prep" ] || for p in sleep_prep sleep_wake_mask sleep_report; do echo 0 >"$WF/$p"; done
	[ ! -e "$STAGE" ] || echo 1 >"$STAGE"
	modprobe mt7921soc
	nmcli radio wifi on
	systemctl restart --no-block $BT
}

repair() {
	local phy
	modprobe -r btmtkbeif
	nmcli -w 20 device connect wlan0 >/dev/null 2>&1
	connected 2 && { echo "Bluetooth off"; return; }
	for phy in "$S"/kernel/debug/ieee80211/phy*/mt76/chip_reset; do echo 1 >"$phy"; done
	sleep 10
	nmcli -w 20 device connect wlan0 >/dev/null 2>&1
	connected 2 && { echo "chip reset"; return; }
	unload
	load nobt
	sleep 5
	nmcli -w 20 device connect wlan0 >/dev/null 2>&1
	connected 2 && { echo "reload"; return; }
	echo "nothing"
}

loop() {
	local n=$1 mode=$2 i t0 s k r bad=0 other=0 overlap=0 cal
	[ "$n" -gt 0 ] 2>/dev/null || usage
	case $mode in both | serial | nobt) ;; *) usage ;; esac
	[ "$(systemctl is-active buntos-wifi-boot-kick.service)" != activating ] || die "wait 75 s after the start"
	[ "$(nmcli -t radio wifi)" = enabled ] || die "Wi-Fi is off"
	trap back EXIT
	say "loop $mode, $n times"
	for ((i = 1; i <= n; i++)); do
		unload
		mark "$mode $i"
		t0=$SECONDS
		load "$mode"
		connected "$WAIT" && s=$((SECONDS - t0)) || s=none
		# The calibration of Bluetooth can end after the address is there
		sleep 3
		k=$(timeouts)
		cal=$(since | sed -n 's/.*\(radio [03]\) calibrated in \([0-9]* ms\), \(alone\|overlap\).*/\1 \2 \3/p' | paste -sd, -)
		case $cal in *overlap*) overlap=$((overlap + 1)) ;; esac
		r=good
		if [ "$k" -ge 3 ]; then r=bad; elif [ $s = none ]; then r=other; elif [ "$k" -gt 0 ]; then r="good after a timeout"; fi
		since | grep -q 'the calibration failed' && r="$r, calibration failed"
		case $r in
		bad*) bad=$((bad + 1)) r="$r, repaired by: $(repair)" ;;
		other*) other=$((other + 1)) ;;
		esac
		say "$mode $i: address ${s} s, timeouts $k, ${cal:-no calibration line}: $r"
	done
	say "loop $mode: $bad bad, $other without address for another reason, $overlap with overlap, of $n"
}

# "1" while the radios ask for the system (bit 5 of SPM register 0x800)
signal() {
	case $(awk '/^\[/ { n = /^\[now/ } n && $1 == "spm" && $2 == "800" { print $3; exit }' "$SPM") in
	??????[2367abefABEF]?) echo 1 ;;
	????????) echo 0 ;;
	*) echo '?' ;;
	esac
}

spmlog() {
	[ -d "$S/module/spmlog" ] || insmod "$R/var/lib/sleep-log/$REL/spmlog.ko" || die "spmlog does not load"
}

own() {
	local f=$S/kernel/debug/mt7921soc/sleep_test c line i r
	[ $# -gt 0 ] || set -- 0:0 1:0 2:0 4:0 8:0 16:0 31:0 0:0x2100c 0:0x2100d 31:0x2100c
	trap back EXIT
	spmlog
	# Bluetooth holds the same signal
	unload
	modprobe mt7921soc
	sleep 8
	[ -e "$f" ] || die "no $f: \"install\" first"
	nmcli radio wifi off
	ip link set wlan0 down
	sleep 1
	echo 1 >"$WF/sleep_report"
	say "own: signal with driver own: $(signal)"
	for c; do
		echo "${c%:*}" >"$WF/sleep_prep"
		echo "${c#*:}" >"$WF/sleep_wake_mask"
		mark "own $c"
		(echo 4000 >"$f") 2>/dev/null &
		line=
		sleep 0.7
		for i in 1 2 3 4 5 6; do line=$line$(signal); sleep 0.5; done
		wait $! && r=ok || r=failed
		say "own prep ${c%:*} mask ${c#*:}: signal $line, $r"
		since | grep 'WF:' >>"$V/log"
		sleep 1
	done
}

stage3() {
	local a r
	a=$(dirname "$(dirname "$(readlink -f "$0")")")/sleep/auto-test.sh
	[ "$(cat "$S/class/power_supply/mt6375-charger/online")" = 0 ] || die "take the charger off"
	[ ! -e "$R/run/deep-sleep/ready" ] || die "stop the deep sleep first: mv /run/deep-sleep/ready /run/deep-sleep/ready.off"
	[ "$(systemctl is-active arm-deep)" != active ] && [ ! -e "$R/run/radio-off-test" ] || die "arm-deep unloads the radios"
	trap back EXIT
	new || die "\"install\" first, then \"own\""
	modprobe -r btmtkbeif
	echo 1 >"$WF/sleep_fw_own"
	echo 1 >"$WF/sleep_report"
	echo "$1" >"$WF/sleep_prep"
	echo "$2" >"$WF/sleep_wake_mask"
	echo 3 >"$STAGE"
	mark "sleep $1 $2"
	"${AUTO:-$a}" --secs "${3:-15}" step baseline && r=pass || r=FAIL
	say "sleep at stage 3, prep $1 mask $2, ${3:-15} s: $r"
	since | grep 'WF:' >>"$V/log"
}

install_() {
	local m
	for m in "${MODS[@]}"; do
		[ -e "$1/$m.ko" ] || die "no $1/$m.ko"
		case $(modinfo -F vermagic "$1/$m.ko") in "$REL "*) ;; *) die "$m.ko is not for $REL" ;; esac
	done
	mkdir -p "$UP"
	for m in "${MODS[@]}"; do cp "$1/$m.ko" "$UP/" || die "no space?"; done
	depmod "$REL"
	for m in "${MODS[@]}"; do
		case $(modinfo -n "$m") in */updates/wifi-test/*) ;; *) uninstall; die "depmod does not take $m from updates/" ;; esac
	done
	say "installed for $REL"
}

uninstall() {
	rm -rf "$UP"
	rm -f "$CONF"
	depmod "$REL"
	say "uninstalled for $REL. The old drivers are back after a restart"
}

boots() {
	local b
	for b in $(journalctl --list-boots --no-pager -q | awk '{ print $1 }'); do
		journalctl -k -b "$b" --no-pager -q -o short-iso | awk -v b="$b" '
			/Linux version/ { t = $1; v = $6 }
			/wlan0: authentication with .* timed out/ { n++ }
			/wlan0: associated/ && !a { a = 1; k = n + 0 }
			/radio [03] calibrated in/ && c < 2 { c++; sub(/.*radio/, "radio"); l = l "  " $0 }
			END { printf "%s %s %s: %d timeouts%s%s\n", b, t, v, n, a ? ", " k " before the first connection" : ", never connected", l }'
	done
}

[ "$(id -u)" = 0 ] || [ -n "$R" ] || die "run it as root"
mkdir -p "$V"
if [ "$1" = -d ]; then
	shift
	systemd-run --quiet --collect --unit=wifi-test "$(readlink -f "$0")" "$@" && echo "runs as wifi-test.service, see: $0 log"
	exit
fi
c=$1
shift
case $c in
install) [ $# = 1 ] || usage; install_ "$1" ;;
uninstall) uninstall ;;
boot-serial)
	case $1 in on) echo "options mtk_connsys serial_cal=1" >"$CONF" ;; off) rm -f "$CONF" ;; *) usage ;; esac
	say "serial_cal at the start: $1" ;;
loop) [ $# = 2 ] || usage; loop "$@" ;;
own) own "$@" ;;
sleep) [ $# -ge 2 ] || usage; stage3 "$@" ;;
boots) boots ;;
log) cat "$V/log" ;;
*) usage ;;
esac
