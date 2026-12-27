#!/bin/bash
# Root. The battery level on the screen when a charger is plugged in during a sleep (docs/issues/power.md): install it, or put
# the files before it back. install.sh install <folder with bunt-comp, bunt-lock and charge-sleep> | undo
# charge-sleep works at the next sleep. bunt-comp and bunt-lock need a new login: speed/install.sh restart closes all apps.
# In between nothing shows, and the tablet sleeps on. ROOT=<folder> works in a copy, for a test.
set -e
H=$(dirname "$(readlink -f "$0")")/../..; R=${ROOT:-}; O=$R/var/lib/charge-screen-old; J=usr/libexec/buntos/charge-sleep
swap() { cp "$1" "$2.new"; chmod 755 "$2.new"; [ -n "$R" ] || chown root:root "$2.new"; mv "$2.new" "$2"; }
case $1 in
install)
	for f in bunt-comp bunt-lock charge-sleep; do [ -s "$2/$f" ] || { echo "missing: $2/$f"; exit 1; }; done
	mkdir -p "$O"; for f in usr/bin/bunt-comp usr/bin/bunt-lock $J; do [ -e "$O/${f##*/}" ] || cp -a "$R/$f" "$O/"; done
	sh "$H/speed/install.sh" comp "$2/bunt-comp"
	swap "$2/bunt-lock" "$R/usr/bin/bunt-lock"; swap "$2/charge-sleep" "$R/$J";;
undo)
	[ -e "$O/charge-sleep" ] || { echo "nothing to put back in $O"; exit 1; }
	swap "$O/charge-sleep" "$R/$J"; swap "$O/bunt-lock" "$R/usr/bin/bunt-lock"; swap "$O/bunt-comp" "$R/usr/bin/bunt-comp"
	echo "the old files are back; bunt-comp and bunt-lock start with the next login";;
*) sed -n 2,5p "$0"; exit 1;;
esac
