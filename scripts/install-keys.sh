#!/bin/bash
# Root, on the tablet. Install bunt-comp, bunt-shell and bunt-settings with the brightness keys and the Back key as Escape.
# install-keys.sh install <folder with the programs> | restart | undo
# "install" and "undo" count from the next login. "restart" logs out in 5 s (closes all apps); the guard then puts the
# stock bunt-comp back if the new one does not stay up. ROOT=<folder> works in a copy, for a test.
set -euo pipefail
H=$(dirname "$(readlink -f "$0")")/..; R=${ROOT:-}; O=$R/var/lib/desktop-before-keys; P="comp shell settings"
swap() { install -m 755 "$1" "$2.new"; sync "$2.new"; mv "$2.new" "$2"; }
case ${1:-} in
install)
	for p in $P; do [ -x "$2/bunt-$p" ] || { echo "missing: bunt-$p"; exit 1; }; if ldd "$2/bunt-$p" | grep "not found"; then exit 1; fi; done
	mkdir -p "$O"; for p in $P; do [ -e "$O/bunt-$p" ] || cp -a "$R/usr/bin/bunt-$p" "$O/"; done
	sh "$H/speed/install.sh" comp "$2/bunt-comp"
	for p in shell settings; do swap "$2/bunt-$p" "$R/usr/bin/bunt-$p"; done
	(cd "$R/usr/bin" && sha256sum bunt-comp bunt-shell bunt-settings);;
restart) systemd-run --unit=bunt-keys-restart --collect --on-active=5 sh "$(readlink -f "$H/speed/install.sh")" restart;;
undo)
	for p in $P; do [ -e "$O/bunt-$p" ] || { echo "nothing to put back in $O"; exit 1; }; done
	for p in $P; do swap "$O/bunt-$p" "$R/usr/bin/bunt-$p"; done; echo "the old programs are back from the next login";;
*) sed -n 2,6p "$0"; exit 1;;
esac
