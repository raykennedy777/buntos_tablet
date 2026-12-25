#!/bin/bash
# Root, on the tablet: the new auto-brightness service, faster light readings, and two tiles in the control centre.
#   install.sh install <folder source/bsp/lenovo-tb375fc/mkosi.extra> [user] | undo [user]
# Nothing closes, no restart. The switch itself stays as it is: the user turns it on.
# ROOT=<folder> works in a copy, for a test.
set -euo pipefail
R=${ROOT:-} O=$R/var/lib/auto-brightness-old
FILES="usr/libexec/buntos/auto-brightness usr/lib/modprobe.d/tb375fc-scp.conf"
POLL=/sys/module/tb375fc_scp/parameters/poll_ms
LAYOUT="['wifi:medium', 'focus:medium', 'bluetooth:medium', 'stay-awake:medium', 'dark-mode:small', 'low-power:small', 'screenshot:small', 'lock-screen:small', 'auto-brightness:medium', 'auto-rotate:medium', 'display:wide', 'sound:wide']"
as_user() { runuser -u "$user" -- env HOME="$(getent passwd "$user" | cut -d: -f6)" XDG_RUNTIME_DIR="/run/user/$(id -u "$user")" DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$(id -u "$user")/bus" "$@"; } # with the HOME of root the settings are lost
put() { cp "$1" "$2.new"; chmod "$3" "$2.new"; [ -n "$R" ] || chown root:root "$2.new"; mv "$2.new" "$2"; }
case ${1:-} in
install)
	src=${2:?folder}; user=${3:-ray}
	for f in $FILES; do [ -s "$src/$f" ] || { echo "missing: $src/$f"; exit 1; }; done
	python3 -c 'import ast,sys; ast.parse(open(sys.argv[1]).read())' "$src/usr/libexec/buntos/auto-brightness"
	mkdir -p "$O"
	for f in $FILES; do [ -e "$O/${f##*/}" ] || cp -a "$R/$f" "$O/"; done
	put "$src/usr/libexec/buntos/auto-brightness" "$R/usr/libexec/buntos/auto-brightness" 755
	put "$src/usr/lib/modprobe.d/tb375fc-scp.conf" "$R/usr/lib/modprobe.d/tb375fc-scp.conf" 644
	[ -n "$R" ] && exit
	echo 1000 > $POLL
	# only a layout that nobody changed
	[ "$(as_user gsettings get org.buntos.shell control-center-layout)" = "$(sed "s/'auto-brightness:medium', 'auto-rotate:medium', //" <<<"$LAYOUT")" ] &&
		as_user gsettings set org.buntos.shell control-center-layout "$LAYOUT" && touch "$O/layout"
	as_user systemctl --user try-restart buntos-auto-brightness
	echo "installed" ;;
undo)
	user=${2:-ray}
	[ -e "$O/auto-brightness" ] || { echo "nothing to put back in $O"; exit 1; }
	put "$O/auto-brightness" "$R/usr/libexec/buntos/auto-brightness" 755
	put "$O/tb375fc-scp.conf" "$R/usr/lib/modprobe.d/tb375fc-scp.conf" 644
	[ -n "$R" ] && exit
	echo 5000 > $POLL
	if [ -e "$O/layout" ]; then as_user gsettings reset org.buntos.shell control-center-layout; rm "$O/layout"; fi
	as_user systemctl --user try-restart buntos-auto-brightness
	echo "the old files are back" ;;
*) sed -n 2,5p "$0"; exit 1 ;;
esac
