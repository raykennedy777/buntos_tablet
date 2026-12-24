#!/bin/bash
# test.sh: bt-after-wifi against a simulated /sys. Needs no tablet and no root.
A=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; n=0 bad=0
command -v timeout >/dev/null || { printf '#!/bin/sh\nshift; exec "$@"\n' >$W/timeout; chmod +x $W/timeout; PATH=$PATH:$W; }
printf '#!/bin/sh\ncat %s\n' $W/radio >$W/nmcli; chmod +x $W/nmcli; export SYSROOT=$W NMCLI=$W/nmcli STEP=0.02
# t <name> <expected output: "" or "no login"> <waited: no|yes>
t() { s=$(python3 -c 'import time;print(time.time())'); o=$(sh "$A/bt-after-wifi"); w=$(python3 -c "import time;print('yes' if time.time()-$s>.3 else 'no')"); n=$((n + 1))
	if [ "${o%% in*}|$w" = "$2|$3" ]; then echo "ok   $1"; else bad=$((bad + 1)); echo "FAIL $1: '$o' waited $w"; fi; }
echo enabled >$W/radio; t "no Wi-Fi driver" "" no
mkdir -p $W/sys/module/mt7921soc; t "no interface: waits, then goes on" "no Wi-Fi login" yes
mkdir -p $W/sys/class/net/wlan0; echo up >$W/sys/class/net/wlan0/operstate; t "logged in" "" no
echo down >$W/sys/class/net/wlan0/operstate; (sleep .5; echo up >$W/sys/class/net/wlan0/operstate) & t "logs in later" "" yes; wait
echo down >$W/sys/class/net/wlan0/operstate; echo disabled >$W/radio; t "Wi-Fi switched off" "" no
echo "$n checks, $bad failed"; [ $bad = 0 ]
