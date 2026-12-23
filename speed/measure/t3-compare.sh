#!/bin/bash
# t3-compare.sh [old|new ...]: frame rate of T3 Code on console 3 with two builds of bunt-comp, order old new new old.
# OLD=<bunt-comp> NEW=<bunt-comp> SUDO_FILE=<file with the password>. About 100 s, the desktop is hidden, so ask first.
M=$(dirname "$(readlink -f "$0")"); F=$SUDO_FILE; cd $M
sudo -S -p '' true <$F 2>/dev/null; sudo -n true || { echo "no root"; exit 1; }
H=$(mktemp -d /tmp/t3ab.XXXX); trap 'sudo -n bash $M/second-console.sh stop </dev/null; pkill -f remote-debugging-port=9334; sleep 1; rm -rf $H' EXIT
declare -A B=([old]=${OLD:-/var/lib/bunt-comp-patch/previous} [new]=${NEW:-/usr/bin/bunt-comp})
for v in ${@:-old new new old}; do
	mkdir -p $H/bin-$v; cp -n ${B[$v]} $H/bin-$v/bunt-comp
	sudo -n bash $M/second-console.sh start $H/bin-$v/bunt-comp 45 </dev/null >$H/start 2>&1; r=$(tail -1 $H/start); p=${r% *}; d=${r#* }
	case $d in wayland-*) ;; *) echo "$v: no display ($r)"; sudo -n bash $M/second-console.sh stop </dev/null; continue;; esac
	WAYLAND_DISPLAY=$d sh $M/t3-second.sh $H/home 9334 >$H/t3.log 2>&1 &
	for i in $(seq 60); do curl -s localhost:9334/json 2>/dev/null | grep -q '"page"' && break; sleep .25; done; sleep 3
	echo "$v $(CDP_PORT=9334 timeout 25 python3 t3-frames.py 2 $p 2>&1 | tail -1)"
	pkill -f remote-debugging-port=9334; sleep .5; sudo -n bash $M/second-console.sh stop </dev/null; sleep 1
done
