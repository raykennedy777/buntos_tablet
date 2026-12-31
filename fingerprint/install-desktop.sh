#!/bin/bash
# install-desktop.sh apply FOLDER | undo: the desktop programs that ask for a finger (patches/to-apply/0008 to 0011).
# Needs root. FOLDER has bunt-comp, bunt-shell, bunt-settings, buntos-faced and BASE: the checksums of the installed
# programs that they were built on. With other ones it stops, because it would drop the work of somebody else.
# The programs of before are in /var/lib/desktop-before-fingerprint. All but the face service count from the next login.
# ROOT=<folder> works in a copy, for a test.
set -euo pipefail
H=$(dirname "$(readlink -f "$0")"); R=${ROOT:-}; O=$R/var/lib/desktop-before-fingerprint
files=(usr/bin/bunt-comp usr/bin/bunt-shell usr/bin/bunt-settings usr/libexec/buntos/buntos-faced)
live() { [ -n "$R" ] || "$@"; }
swap() { install -m755 "$1" "$2.new"; sync "$2.new"; mv "$2.new" "$2"; }
case ${1:-} in
apply)
	for f in "${files[@]}"; do
		[ -x "$2/${f##*/}" ] || { echo "missing: ${f##*/}" >&2; exit 1; }
		if ldd "$2/${f##*/}" | grep "not found"; then exit 1; fi
	done
	if [ ! -d "$O" ]; then
		(cd "$R/" && sha256sum --quiet -c "$(readlink -f "$2/BASE")") || { echo "Other programs are installed. Build on those." >&2; exit 1; }
		mkdir -p "$O.new"; for f in "${files[@]}"; do cp -a "$R/$f" "$O.new/"; done; mv "$O.new" "$O"
	fi
	for f in "${files[@]:1}"; do swap "$2/${f##*/}" "$R/$f"; done
	sh "$H/../speed/install.sh" comp "$2/bunt-comp" ;;
undo)
	[ -d "$O" ] || { echo "nothing to put back in $O" >&2; exit 1; }
	for f in "${files[@]}"; do swap "$O/${f##*/}" "$R/$f"; done
	rm -r "$O" ;;
*) sed -n '2,7s/^# //p' "$0" >&2; exit 2 ;;
esac
live systemctl try-restart buntos-faced
(cd "$R/" && sha256sum "${files[@]}")
