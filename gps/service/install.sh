#!/bin/bash
# GPS for apps (docs/research/location-service.md). Root. It needs geoclue-2.0, and gps/build-mnltest.sh before it.
#   install.sh install     files, user, socket. Location stays off until the user turns it on
#   install.sh undo        takes all away again, also the satellite data
#   install.sh stage DIR   only the files, in a folder, without root
# The vendor files come from the tablet's own partition by way of ~/buntos-build. They never go into git.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=${GPS_ROOT:-/home/ray/buntos-build/gps/mnlroot}
LIB=/usr/lib/tb375fc-gps

files() {
	local d=$1
	(cd "$HERE/files" && find . -type f -printf '%P\n') | while read -r f; do install -Dm644 "$HERE/files/$f" "$d/$f"; done
	for f in tb375fc-gps tb375fc-location-apps; do install -Dm755 "$HERE/$f" "$d/usr/libexec/buntos/$f"; done
	for f in system/bin/linker64 system/bin/gpsmnl; do install -Dm755 "$SRC/$f" "$d$LIB/$f"; done
	for f in system/lib64/{libc,libm,libdl,libc++}.so vendor/lib64/mt6897/libmnl.so vendor/etc/MNL_Config.xml; do install -Dm644 "$SRC/$f" "$d$LIB/$f"; done
}
reload() {
	systemctl daemon-reload
	udevadm control --reload
	glib-compile-schemas /usr/share/glib-2.0/schemas
	busctl call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus ReloadConfig
}

case "${1:-}" in
stage) files "${2:?folder}" ;;
install)
	getent group geoclue >/dev/null || { echo "install geoclue-2.0 first" >&2; exit 1; }
	files ""
	systemd-sysusers /usr/lib/sysusers.d/tb375fc-gps.conf
	reload
	[ ! -e /dev/gpsdl0 ] || udevadm trigger --settle /dev/gpsdl0
	systemctl enable --now tb375fc-gps.socket
	systemctl try-restart geoclue.service
	;;
undo)
	systemctl disable --now tb375fc-gps.socket || true
	systemctl stop tb375fc-gps.service || true
	(cd "$HERE/files" && find . -type f -printf '/%P\n') | while read -r f; do rm -f "$f"; done
	systemctl stop tb375fc-location-apps.service || true
	rm -f /usr/libexec/buntos/tb375fc-gps /usr/libexec/buntos/tb375fc-location-apps
	rm -rf /usr/lib/tb375fc-gps /var/lib/tb375fc-gps
	rmdir --ignore-fail-on-non-empty /usr/lib/systemd/system/geoclue.service.d 2>/dev/null || true
	! getent passwd tb375fc-gps >/dev/null || userdel tb375fc-gps
	reload
	systemctl try-restart geoclue.service
	;;
*) sed -n 2,6p "$0"; exit 2 ;;
esac
