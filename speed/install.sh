#!/bin/sh
# Root. Install the new input-boost and the new bunt-comp, or put the old ones back.
# install.sh boost <input-boost> | comp <bunt-comp> | undo-boost | undo-comp
# ROOT=<folder> works in a copy, for a test.
# "comp" takes effect at the next start of the desktop. compositor-guard then puts the stock file back if it does not stay up.
set -e
H=$(dirname "$(readlink -f "$0")"); R=${ROOT:-}; P=$R/var/lib/bunt-comp-patch; O=$R/var/lib/input-boost-old
sys() { [ -n "$R" ] || systemctl "$@"; }
swap() { cp "$1" "$2.new"; chmod 755 "$2.new"; chown root:root "$2.new" 2>/dev/null || [ -n "$R" ]; mv "$2.new" "$2"; }
case $1 in
boost)
	mkdir -p "$O"
	[ -e "$O/input-boost" ] || cp -a "$R/usr/local/sbin/input-boost" "$R/etc/systemd/system/input-boost.service" "$O/"
	swap "$2" "$R/usr/local/sbin/input-boost"; cp "$H/input-boost.service" "$R/etc/systemd/system/"
	sys daemon-reload; sys restart input-boost; sys is-active input-boost;;
undo-boost)
	swap "$O/input-boost" "$R/usr/local/sbin/input-boost"; cp "$O/input-boost.service" "$R/etc/systemd/system/"
	sys daemon-reload; sys restart input-boost; sys is-active input-boost;;
comp)
	[ -e "$P/stock" ] || { echo "no stock copy in $P"; exit 1; }
	cp -a "$R/usr/bin/bunt-comp" "$P/previous"
	cp "$H/../compositor-guard/guard" "$P/guard"; chmod 755 "$P/guard"
	cp "$H/../compositor-guard/bunt-comp-guard.service" "$R/etc/systemd/system/"
	sys daemon-reload; sys enable bunt-comp-guard.service
	swap "$2" "$R/usr/bin/bunt-comp"; echo "installed; it starts with the next start of the desktop";;
undo-comp) swap "$P/previous" "$R/usr/bin/bunt-comp"; echo "the previous file is back; it starts with the next start of the desktop";;
*) sed -n 2,5p "$0"; exit 1;;
esac
