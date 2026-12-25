#!/bin/bash
# wifi-pages.sh: as root on the tablet: the page counts of the Wi-Fi DMA scheduler (docs/issues/kernel.md, "Wi-Fi stops sending").
#   show		pages in use for each group, and the queue map. A healthy driver is near 0 in each group when idle
#   voice [<n>]	send <n> (100) small frames as voice (DSCP EF) to the router and show the counts before and after.
#			The fault: group 0 goes up by about <n> and stays there, group 2 goes down. At 512 nothing is sent any more
#   map one|vendor	all queues to group 0 (the cure of patch 0395), or the map before it. Until the next start of the firmware
# "show" and "voice" change no setting. "voice" with 400 or more stops a driver without the cure: Wi-Fi is back after about 20 s.
D=$(echo "${SYSROOT:-}"/sys/kernel/debug/ieee80211/phy*/mt76)
[ -w "$D/regidx" ] || { echo "no mt76 debugfs, or not root" >&2; exit 1; }
rr() { echo "$1" >"$D/regidx" && printf '%d' "$(cat "$D/regval")"; }
wr() { echo "$1" >"$D/regidx" && echo "$2" >"$D/regval"; }
used() {	# 12 bits with a sign; the reserved pages are above them
	local v=$(($(rr "$1") & 0xfff))
	echo $((v > 2047 ? v - 4096 : v))
}
counts() { echo "pages in use: group 0: $(used 0x7c026140), 1: $(used 0x7c026144), 2: $(used 0x7c026148), commands: $(used 0x7c02617c)"; }
map() { printf 'queue map: %08x %08x %08x %08x\n' "$(rr 0x7c026060)" "$(rr 0x7c026064)" "$(rr 0x7c026068)" "$(rr 0x7c02606c)"; }
case $1 in
show) counts; map ;;
voice)
	n=${2:-100}
	[[ $n =~ ^[0-9]+$ ]] || { echo "not a number: $n" >&2; exit 2; }
	gw=$(ip -4 route show default dev wlan0 | awk '{ print $3; exit }')
	[ -n "$gw" ] || { echo "Wi-Fi is not connected" >&2; exit 1; }
	map; counts
	# UDP to the discard port, 100 a second, then a question to the DNS server of the router: does Wi-Fi still send?
	python3 -I - "$gw" "$n" <<'P' || echo "Wi-Fi gives no answer"
import socket, sys, time
gw, n = sys.argv[1], int(sys.argv[2])
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.IPPROTO_IP, socket.IP_TOS, 0xb8)
for _ in range(n):
    try:
        s.sendto(b"x" * 32, (gw, 9))
    except ConnectionRefusedError:
        pass
    time.sleep(0.01)
q = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
q.settimeout(1)
for _ in range(3):
    q.sendto(b"\x12\x34\1\0\0\1\0\0\0\0\0\0\0\0\2\0\1", (gw, 53))
    try:
        q.recv(2048)
        print(f"{n} voice frames sent, Wi-Fi answers")
        break
    except OSError:
        pass
else:
    sys.exit(1)
P
	sleep 1
	counts ;;
map)
	case $2 in
	one) m=(0 0 0 0) ;;
	vendor) m=(0x21112000 0x21112000 0x11111000 0x11111000) ;;
	*) echo "map one|vendor" >&2; exit 2 ;;
	esac
	for i in 0 1 2 3; do wr "$(printf 0x%x $((0x7c026060 + 4 * i)))" "${m[i]}"; done
	map ;;
*) sed -n '2,8s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
