#!/bin/sh
# Faster start and login. install.sh install [part...] | undo [part...] | check. Root. Acts at the next restart.
#   sensors     the sensor hub driver no longer holds up all services
#   partitions  each new user manager ignores the partitions of Android
#   flatpak     a fixed line in place of a program at each login
#   manager     the user manager is ready before the login (test a login with the password and with a finger after it)
#   readahead   the files of the login screen and the desktop are read while the drivers load (install it with the desktop open)
#   rcu         shorter waits in the kernel during the first 40 s
#   display     display and GPU driver load earlier (last, after a good start with the others)
# Without a part: the first three. Only new files in /etc, so "undo" puts all back. In the recovery menu a snapshot does it too.
# ROOT=<folder> works in a copy, for a test.
set -e
H=$(dirname "$(readlink -f "$0")") R=${ROOT:-}; c=${1:-}; [ $# = 0 ] || shift
E=$R/etc S=$R/etc/systemd/system
[ -n "$R" ] || [ "$c" = check ] || [ "$(id -u)" = 0 ] || { echo "needs root" >&2; exit 1; }
mask() { mkdir -p "$(dirname "$1")"; [ ! -e "$1" ] || [ -L "$1" ] || { echo "$1 is not ours, nothing changed" >&2; exit 1; }; ln -sfn /dev/null "$1"; }
unmask() { [ "$(readlink "$1")" != /dev/null ] || rm "$1"; }
# What the programs of the login screen and the desktop have open, without files of a user and without LLVM (160 MB, hardly used). The bunt programs: see the service
list() {
	{
		for p in bunt-comp bunt-shell fcitx5 xdg-desktop-portal pipewire wireplumber gnome-keyring-daemon systemd; do
			for q in $(pgrep "^$(printf %.15s $p)"); do cat "/proc/$q/maps" 2>/dev/null || true; done
		done | sed -nE 's#^([^ ]+ +){5}(/(usr|opt/mesa|var/cache)/.*)$#\2#p'
		printf '%s\n' /usr/bin/greetd /usr/libexec/xdg-desktop-portal
	} | grep -v 'libLLVM\|libz3\|/bunt-\|(deleted)$' | sort -u | while read -r f; do [ ! -f "$f" ] || echo "$f"; done
}
do_install() {
	case $1 in
	sensors) install -D -m644 "$H/tb375fc-sensors.service" "$S/tb375fc-sensors.service"
		mkdir -p "$S/sysinit.target.wants"; ln -sfn ../tb375fc-sensors.service "$S/sysinit.target.wants/tb375fc-sensors.service"
		mask "$E/modules-load.d/tb375fc-scp.conf";;
	partitions) install -D -m644 "$H/99-tb375fc-quiet-partitions.rules" "$E/udev/rules.d/99-tb375fc-quiet-partitions.rules";;
	flatpak) install -D -m644 "$H/60-flatpak.conf" "$E/environment.d/60-flatpak.conf"
		mask "$E/systemd/user-environment-generators/60-flatpak";;
	manager) install -D -m644 "$H/early-user.conf" "$S/user@1000.service.d/early.conf"
		install -D -m644 "$H/tb375fc-default-target.sh" "$E/profile.d/tb375fc-default-target.sh"
		install -D -m644 "$H/files-login.timer" "$E/systemd/user/tb375fc-files-login.timer"
		install -D -m644 "$H/files-login.conf" "$E/systemd/user/files-ready.service.d/early.conf"
		mkdir -p "$E/systemd/user/default.target.wants"
		ln -sfn ../tb375fc-files-login.timer "$E/systemd/user/default.target.wants/tb375fc-files-login.timer"
		install -D -m644 "$H/tb375fc-early-user.timer" "$S/tb375fc-early-user.timer"
		mkdir -p "$S/timers.target.wants" "$S/multi-user.target.wants"
		ln -sfn ../tb375fc-early-user.timer "$S/timers.target.wants/tb375fc-early-user.timer"
		# The one of the login screen starts next to the display driver, not after it
		ln -sfn /usr/lib/systemd/system/user@.service "$S/multi-user.target.wants/user@$(id -u _greetd).service";;
	readahead) mkdir -p "$S/sysinit.target.wants"; list > "$E/tb375fc-readahead.list"
		install -D -m644 "$H/tb375fc-readahead.service" "$S/tb375fc-readahead.service"
		ln -sfn ../tb375fc-readahead.service "$S/sysinit.target.wants/tb375fc-readahead.service";;
	rcu) mkdir -p "$S/sysinit.target.wants"; install -D -m644 "$H/tb375fc-rcu.service" "$S/tb375fc-rcu.service"
		ln -sfn ../tb375fc-rcu.service "$S/sysinit.target.wants/tb375fc-rcu.service";;
	display) for u in display gpu; do install -D -m644 "$H/early-display.conf" "$S/buntos-$u.service.d/early.conf"; done;;
	*) echo "no part $1" >&2; exit 1;;
	esac; echo "installed: $1"
}
do_undo() {
	case $1 in
	sensors) unmask "$E/modules-load.d/tb375fc-scp.conf"; rm -f "$S/sysinit.target.wants/tb375fc-sensors.service" "$S/tb375fc-sensors.service";;
	partitions) rm -f "$E/udev/rules.d/99-tb375fc-quiet-partitions.rules";;
	flatpak) unmask "$E/systemd/user-environment-generators/60-flatpak"; rm -f "$E/environment.d/60-flatpak.conf";;
	manager) rm -f "$S/timers.target.wants/tb375fc-early-user.timer" "$S/tb375fc-early-user.timer" "$E/profile.d/tb375fc-default-target.sh" \
			"$S/user@1000.service.d/early.conf" "$S/multi-user.target.wants/user@$(id -u _greetd).service"
		rm -f "$E/systemd/user/default.target.wants/tb375fc-files-login.timer" "$E/systemd/user/tb375fc-files-login.timer" \
			"$E/systemd/user/files-ready.service.d/early.conf"
		rmdir "$S/user@1000.service.d" "$E/systemd/user/files-ready.service.d" 2>/dev/null || true;;
	readahead) rm -f "$S/sysinit.target.wants/tb375fc-readahead.service" "$S/tb375fc-readahead.service" "$E/tb375fc-readahead.list";;
	rcu) rm -f "$S/sysinit.target.wants/tb375fc-rcu.service" "$S/tb375fc-rcu.service";;
	display) for u in display gpu; do rm -f "$S/buntos-$u.service.d/early.conf"; rmdir "$S/buntos-$u.service.d" 2>/dev/null || true; done;;
	*) echo "no part $1" >&2; exit 1;;
	esac; echo "removed: $1"
}
case $c in
install) for p in ${*:-sensors partitions flatpak}; do do_install "$p"; done;;
undo) for p in ${*:-display rcu readahead manager flatpak partitions sensors}; do do_undo "$p"; done;;
check)	for f in modules-load.d/tb375fc-scp.conf systemd/system/tb375fc-sensors.service udev/rules.d/99-tb375fc-quiet-partitions.rules \
		environment.d/60-flatpak.conf systemd/user-environment-generators/60-flatpak systemd/system/user@1000.service.d/early.conf tb375fc-readahead.list systemd/system/tb375fc-rcu.service systemd/system/buntos-display.service.d/early.conf; do
		if [ -e "$E/$f" ] || [ -L "$E/$f" ]; then echo "there: /etc/$f"; else echo "not there: /etc/$f"; fi; done
	exit;;
*) sed -n 2,9p "$0"; exit 1;;
esac
[ -n "$R" ] || systemctl daemon-reload
