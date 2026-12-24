#!/bin/sh
# Faster start and login. install.sh install [part...] | undo [part...] | check. Root. Acts at the next restart.
#   sensors     the sensor hub driver no longer holds up all services
#   partitions  systemd ignores the partitions of Android
#   flatpak     a fixed line in place of a program at each login
#   display     display and GPU driver load earlier (last, after a good start with the other three)
# Without a part: the first three. Only new files in /etc, so "undo" puts all back. In the recovery menu a snapshot does it too.
# ROOT=<folder> works in a copy, for a test.
set -e
H=$(dirname "$(readlink -f "$0")") R=${ROOT:-}; c=${1:-}; [ $# = 0 ] || shift
E=$R/etc S=$R/etc/systemd/system
[ -n "$R" ] || [ "$c" = check ] || [ "$(id -u)" = 0 ] || { echo "needs root" >&2; exit 1; }
mask() { mkdir -p "$(dirname "$1")"; [ ! -e "$1" ] || [ -L "$1" ] || { echo "$1 is not ours, nothing changed" >&2; exit 1; }; ln -sfn /dev/null "$1"; }
unmask() { [ "$(readlink "$1")" != /dev/null ] || rm "$1"; }
do_install() {
	case $1 in
	sensors) install -D -m644 "$H/tb375fc-sensors.service" "$S/tb375fc-sensors.service"
		mkdir -p "$S/sysinit.target.wants"; ln -sfn ../tb375fc-sensors.service "$S/sysinit.target.wants/tb375fc-sensors.service"
		mask "$E/modules-load.d/tb375fc-scp.conf";;
	partitions) install -D -m644 "$H/99-tb375fc-quiet-partitions.rules" "$E/udev/rules.d/99-tb375fc-quiet-partitions.rules";;
	flatpak) install -D -m644 "$H/60-flatpak.conf" "$E/environment.d/60-flatpak.conf"
		mask "$E/systemd/user-environment-generators/60-flatpak";;
	display) for u in display gpu; do install -D -m644 "$H/early-display.conf" "$S/buntos-$u.service.d/early.conf"; done;;
	*) echo "no part $1" >&2; exit 1;;
	esac; echo "installed: $1"
}
do_undo() {
	case $1 in
	sensors) unmask "$E/modules-load.d/tb375fc-scp.conf"; rm -f "$S/sysinit.target.wants/tb375fc-sensors.service" "$S/tb375fc-sensors.service";;
	partitions) rm -f "$E/udev/rules.d/99-tb375fc-quiet-partitions.rules";;
	flatpak) unmask "$E/systemd/user-environment-generators/60-flatpak"; rm -f "$E/environment.d/60-flatpak.conf";;
	display) for u in display gpu; do rm -f "$S/buntos-$u.service.d/early.conf"; rmdir "$S/buntos-$u.service.d" 2>/dev/null || true; done;;
	*) echo "no part $1" >&2; exit 1;;
	esac; echo "removed: $1"
}
case $c in
install) for p in ${*:-sensors partitions flatpak}; do do_install "$p"; done;;
undo) for p in ${*:-display flatpak partitions sensors}; do do_undo "$p"; done;;
check)	for f in modules-load.d/tb375fc-scp.conf systemd/system/tb375fc-sensors.service udev/rules.d/99-tb375fc-quiet-partitions.rules \
		environment.d/60-flatpak.conf systemd/user-environment-generators/60-flatpak systemd/system/buntos-display.service.d/early.conf; do
		if [ -e "$E/$f" ] || [ -L "$E/$f" ]; then echo "there: /etc/$f"; else echo "not there: /etc/$f"; fi; done
	exit;;
*) sed -n 2,9p "$0"; exit 1;;
esac
[ -n "$R" ] || systemctl daemon-reload
