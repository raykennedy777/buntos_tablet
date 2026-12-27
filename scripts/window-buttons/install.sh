#!/bin/bash
# Root, on the tablet. Coloured window buttons for Foot and for Electron apps (docs/issues/desktop.md, "Some apps have grey window buttons").
# install.sh install <folder with foot, libbuntos-electron-buttons.so and icons/buntOS-buttons> | undo
# Foot counts for each new window, the Electron part from the next login. ROOT=<folder> works in a copy, for a test.
set -euo pipefail
R=${ROOT:-}; O=$R/var/lib/desktop-before-window-buttons; M=$R/usr/lib/aarch64-linux-gnu/gtk-3.0/modules
L=libbuntos-electron-buttons.so; I=$R/usr/share/icons/buntOS-buttons; X=$R/usr/libexec/buntos/session
swap() { install -m "$3" "$1" "$2.new"; sync "$2.new"; mv "$2.new" "$2"; }
case ${1:-} in
install)
	for f in foot "$L" icons/buntOS-buttons/index.theme; do [ -s "$2/$f" ] || { echo "missing: $f"; exit 1; }; done
	if ldd "$2/foot" | grep "not found"; then exit 1; fi
	mkdir -p "$O" "$M"; for f in "$R/usr/bin/foot" "$X"; do [ -e "$O/${f##*/}" ] || cp -a "$f" "$O/"; done
	swap "$2/foot" "$R/usr/bin/foot" 755
	swap "$2/$L" "$M/$L" 644
	rm -rf "$I"; cp -r --no-preserve=all "$2/icons/buntOS-buttons" "$I"; chmod -R u=rwX,go=rX "$I"
	if ! grep -q buntos-electron-buttons "$X"; then
		T=$(mktemp); trap 'rm -f "$T"' EXIT
		sed '/^export XCURSOR_SIZE=/a # Coloured window buttons in Electron apps: a GTK 3 module gives them the icon theme buntOS-buttons\nexport GTK_MODULES="${GTK_MODULES:+$GTK_MODULES:}buntos-electron-buttons"' "$X" >"$T"
		[ "$(diff "$X" "$T" | grep -c '^>')" = 2 ] && [ "$(diff "$X" "$T" | grep -c '^<')" = 0 ] && sh -n "$T"
		swap "$T" "$X" 755
	fi
	diff "$O/session" "$X" || true; sha256sum "$R/usr/bin/foot" "$M/$L";;
undo)
	for f in foot session; do [ -e "$O/$f" ] || { echo "nothing to put back in $O"; exit 1; }; done
	swap "$O/foot" "$R/usr/bin/foot" 755; swap "$O/session" "$X" 755
	rm -rf "$I" "${M:?}/$L"; rmdir "$M" 2>/dev/null || true
	echo "the old Foot is back for new windows, the old Electron buttons from the next login";;
*) sed -n 2,5p "$0"; exit 1;;
esac
