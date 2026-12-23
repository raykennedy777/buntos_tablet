#!/bin/bash
# Root. Install a build of bunt-comp, bunt-shell and bunt-settings with its pen rule and comp.toml, or put the old state back.
# desktop-install.sh install <folder with the programs> <source folder> | undo
# Takes effect at the next login. Then: speed/install.sh restart (closes all apps, runs the guard for bunt-comp).
# The first copy of each file is kept in /var/lib/bunt-desktop-old. ROOT=<folder> works in a copy, for a test.
set -e
H=$(dirname "$(readlink -f "$0")")/..; R=${ROOT:-}; O=$R/var/lib/bunt-desktop-old
RULE=usr/lib/udev/rules.d/70-buntos-tb375fc-internal-input.rules
swap() { cp "$1" "$2.new"; chmod "$3" "$2.new"; [ -n "$R" ] || chown root:root "$2.new"; mv "$2.new" "$2"; }
keep() { [ -e "$O/$(basename "$1")" ] || cp -a "$R/$1" "$O/"; }
case $1 in
install)
	for f in "$2"/bunt-{comp,shell,settings} "$3/comp/data/comp.toml" "$3/bsp/lenovo-tb375fc/mkosi.extra/$RULE"; do [ -s "$f" ] || { echo "missing: $f"; exit 1; }; done
	mkdir -p "$O"; for f in usr/bin/bunt-comp usr/bin/bunt-shell usr/bin/bunt-settings $RULE; do keep $f; done
	sh "$H/speed/install.sh" comp "$2/bunt-comp"
	for p in shell settings; do swap "$2/bunt-$p" "$R/usr/bin/bunt-$p" 755; done
	swap "$3/bsp/lenovo-tb375fc/mkosi.extra/$RULE" "$R/$RULE" 644
	# comp.toml replaces all built-in defaults, so it must come from the same source as bunt-comp
	mkdir -p "$R/etc/buntos"; swap "$3/comp/data/comp.toml" "$R/etc/buntos/comp.toml" 644
	sh "$H/spotlight/install.sh" install
	[ -n "$R" ] || { udevadm control --reload; udevadm trigger --action=change --subsystem-match=input; };;
undo)
	[ -e "$O/bunt-shell" ] || { echo "nothing to put back in $O"; exit 1; }
	for p in comp shell settings; do swap "$O/bunt-$p" "$R/usr/bin/bunt-$p" 755; done
	swap "$O/$(basename $RULE)" "$R/$RULE" 644; rm -f "$R/etc/buntos/comp.toml"
	[ -n "$R" ] || udevadm control --reload
	echo "the old files are back; they start with the next login";;
*) sed -n 2,5p "$0"; exit 1;;
esac
