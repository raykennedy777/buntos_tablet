#!/bin/bash
# Root, on the tablet. Install bunt-comp, bunt-shell and bunt-settings with the trackpad and touch screen gestures, and the
# settings schema that the shell and Settings need with them.
# install-gestures.sh install <folder with the programs and org.buntos.shell.gschema.xml> | restart [seconds] | undo
# "install" and "undo" count from the next login. "restart" logs out in 5 s or after the given time (closes all apps); the guard then puts the
# stock bunt-comp back if the new one does not stay up. ROOT=<folder> works in a copy, for a test.
set -euo pipefail
H=$(dirname "$(readlink -f "$0")")/..; R=${ROOT:-}; O=$R/var/lib/desktop-before-gestures; P="comp shell settings"
S=$R/usr/share/glib-2.0/schemas; X=org.buntos.shell.gschema.xml
swap() { install -m "$3" "$1" "$2.new"; sync "$2.new"; mv "$2.new" "$2"; }
case ${1:-} in
install)
	for p in $P; do [ -x "$2/bunt-$p" ] || { echo "missing: bunt-$p"; exit 1; }; if ldd "$2/bunt-$p" | grep "not found"; then exit 1; fi; done
	T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; cp "$S"/*.xml "$S"/*.override "$T/"; cp "$2/$X" "$T/"
	glib-compile-schemas --strict "$T"
	mkdir -p "$O"; for f in "$S/$X" $(for p in $P; do echo "$R/usr/bin/bunt-$p"; done); do [ -e "$O/${f##*/}" ] || cp -a "$f" "$O/"; done
	# The schema first: old programs work with it, new ones do not work without it
	swap "$2/$X" "$S/$X" 644; glib-compile-schemas "$S"
	sh "$H/speed/install.sh" comp "$2/bunt-comp"
	for p in shell settings; do swap "$2/bunt-$p" "$R/usr/bin/bunt-$p" 755; done
	(cd "$R/usr/bin" && sha256sum bunt-comp bunt-shell bunt-settings);;
restart) systemd-run --unit=bunt-gestures-restart --collect --on-active="${2:-5}" sh "$(readlink -f "$H/speed/install.sh")" restart;;
undo)
	for f in $X bunt-comp bunt-shell bunt-settings; do [ -e "$O/$f" ] || { echo "nothing to put back in $O"; exit 1; }; done
	for p in $P; do swap "$O/bunt-$p" "$R/usr/bin/bunt-$p" 755; done
	swap "$O/$X" "$S/$X" 644; glib-compile-schemas "$S"; echo "the old programs are back from the next login";;
*) sed -n 2,7p "$0"; exit 1;;
esac
