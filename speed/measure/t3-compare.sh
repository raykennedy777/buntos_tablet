#!/bin/bash
# t3-compare.sh [<build>:<desktop>:<windows> ...]: scroll of T3 Code on console 3 with two builds of bunt-comp.
# build: old or new. desktop: bare, shell (bunt-shell runs) or noblur (shell, blur off). windows: extra windows below T3 Code.
# OLD=<bunt-comp> NEW=<bunt-comp> SUDO_FILE=<file with the password>. About 14 s for each run. The desktop is hidden, so ask first.
# The first run only warms T3 Code up: with a new profile it draws no frames. Do not start this with `timeout`: sudo asks again.
M=$(dirname "$(readlink -f "$0")"); F=$SUDO_FILE; cd $M; export M
OLD=$(readlink -f "${OLD:-/var/lib/bunt-comp-patch/previous}"); NEW=$(readlink -f "${NEW:-/usr/bin/bunt-comp}")
sudo -S -p '' true <$F 2>/dev/null; sudo -n true </dev/null || { echo "no root"; exit 1; }
H=$(mktemp -d /tmp/t3ab.XXXX); clean() { pkill -f remote-debugging-port=9334; pkill -f "$H/win.py"; }
con() { sudo -n bash $M/second-console.sh "$@" </dev/null; }
trap 'clean; con stop; sleep 1; rm -rf $H' EXIT
cp second-console.toml $H/bare.toml
sed 's/^startup = .*/startup = [["bunt-shell"]]/' $H/bare.toml >$H/shell.toml
{ cat $H/shell.toml; printf '\n[effects]\nblur = false\n'; } >$H/noblur.toml
cat >$H/win.py <<'P'
import gi,sys; gi.require_version("Gtk","4.0"); from gi.repository import Gtk
a=Gtk.Application(application_id="org.test.w"+sys.argv[1])
def f(a):
    w=Gtk.ApplicationWindow(application=a,title="test "+sys.argv[1],default_width=900,default_height=600)
    w.set_child(Gtk.Label(label="window "+sys.argv[1])); w.present()
a.connect("activate",f); a.run([])
P
[ $# -gt 0 ] || set -- old:shell:3 new:shell:3 new:shell:3 old:shell:3
for s in new:bare:0 "$@"; do IFS=: read v t w <<<"$s"; b=$NEW; [ $v = old ] && b=$OLD
	con start $b 60 $H/$t.toml >$H/start 2>&1; r=$(tail -1 $H/start); p=${r% *}; d=${r#* }
	case $d in wayland-*) ;; *) echo "$s: no display ($r)"; con stop >/dev/null; continue;; esac
	sleep 2; for i in $(seq $w); do WAYLAND_DISPLAY=$d python3 $H/win.py $i >/dev/null 2>&1 & sleep .3; done; sleep 1
	WAYLAND_DISPLAY=$d sh $M/t3-second.sh $H/home 9334 >$H/t3.log 2>&1 &
	for i in $(seq 60); do curl -s localhost:9334/json 2>/dev/null | grep -q '"page"' && break; sleep .25; done; sleep 3
	l=$(timeout 25 python3 scroll.py 3 $p 2>&1 | tail -1); [ -n "$warm" ] && echo "$v [$t, $w windows]: $l"; warm=1
	clean; sleep .5; con stop >/dev/null; sleep .7
done
