#!/bin/bash
# Root. Run a test build of bunt-comp on console 3, on the real screens, while the user's desktop waits on console 1.
# second-console.sh start <bunt-comp> <seconds> [comp.toml] | stop
# It goes back to console 1 by itself after <seconds>, also when the test build hangs.
U=comp-test; R=/run/$U
chvt() { python3 -c "import fcntl,os; fcntl.ioctl(os.open('/dev/tty0',os.O_RDWR),0x5606,$1)"; }	# VT_ACTIVATE
active() { cat /sys/class/tty/tty0/active; }
# Switch first, while the test build can still give the console back; a switch can get lost, so repeat it
back() {
	for i in $(seq 40); do
		[ "$(active)" = tty1 ] && break
		[ $i = 15 ] && systemctl kill -s KILL $U 2>/dev/null
		[ $((i % 5)) = 1 ] && chvt 1
		sleep .1
	done
	systemctl stop $U 2>/dev/null
	# only the sessions of console 3
	for s in $(loginctl list-sessions --no-legend | awk '/ tty3 /{print $1}'); do loginctl kill-session -s KILL $s; done
	for i in 1 2 3 4 5; do sleep .3; [ "$(active)" = tty1 ] && break; chvt 1; done
	systemctl unmask -q --runtime getty@tty3 autovt@tty3 2>/dev/null
	systemctl stop $U-watch.timer 2>/dev/null; systemctl reset-failed $U 2>/dev/null; echo "active: $(active)"
}
case $1 in
stop) back;;
start)
	[ "$(active)" = tty1 ] || { echo "console 1 is not active"; exit 1; }
	mkdir -p $R/config/buntos; cp ${4:-$(dirname "$(readlink -f "$0")")/second-console.toml} $R/comp.toml
	# same pointer settings, no monitor positions; nothing is written to the user's own settings
	cp /home/ray/.config/buntos/comp-state.toml $R/config/buntos/ 2>/dev/null; chown -R ray $R
	systemctl stop $U-watch.timer 2>/dev/null; systemctl reset-failed $U-watch 2>/dev/null
	# a login prompt on console 3 hangs up the console when it restarts, and that ends the test build
	systemctl mask -q --runtime --now getty@tty3 autovt@tty3 2>/dev/null
	systemd-run -q --unit=$U-watch --on-active=$3 --timer-property=AccuracySec=500ms /bin/bash "$(readlink -f "$0")" stop || exit 1
	systemd-run -q --unit=$U --uid=ray -p PAMName=login -p TTYPath=/dev/tty3 -p TTYReset=yes -p StandardInput=tty-force -p StandardOutput=journal -p StandardError=journal \
		-E XDG_SESSION_TYPE=wayland -E XDG_SESSION_CLASS=user -E XDG_SEAT=seat0 -E XDG_VTNR=3 -E XDG_CONFIG_HOME=$R/config -E BUNT_COMP_CONFIG=$R/comp.toml -E XDG_CURRENT_DESKTOP=buntOS:GNOME -E RUST_LOG=${LOG:-info} \
		dbus-run-session "$2" || { back; exit 1; }
	chvt 3
	for i in $(seq 40); do sleep .1; p=$(pgrep -x bunt-comp -n); [ -n "$p" ] && D=$(journalctl _PID=$p -n 80 -o cat --no-pager | grep -oE 'wayland-[0-9]+' | tail -1); [ -n "$D" ] && break; done
	echo "$p $D";;
esac
