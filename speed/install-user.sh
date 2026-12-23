#!/bin/sh
# No root. install-user.sh install | undo. All parts take effect at the next login. HOME=<folder> for a test.
#   the app drawer fades without a change of size (patch 0006 does the same in the source; then remove this part)
#   files-ready.timer loads Files once after each login
#   files-stay.service keeps Files loaded without a window, for about 45 MB. After an update of Files: nautilus -q
set -e
H=$(dirname "$(readlink -f "$0")"); C=$HOME/.config/gtk-4.0/gtk.css; U=$HOME/.config/systemd/user; M='/* app drawer: fade only */'
D=$HOME/.local/share/dbus-1/services/org.gnome.Nautilus.service
ours() { grep -q 'NAUTILUS_PERSIST=1' "$D" 2>/dev/null; }
undo() {
	if [ -e "$C" ]; then grep -vF "$M" "$C" > "$C.new" || true; cat "$C.new" > "$C"; rm "$C.new"; fi
	rm -f "$U/files-ready.service" "$U/files-ready.timer" "$U/timers.target.wants/files-ready.timer"
	if ours; then rm "$D"; fi
}
case $1 in
install)
	if [ -e "$D" ] && ! ours; then echo "$D is not from this script; nothing changed"; exit 1; fi
	undo; mkdir -p "$(dirname "$C")" "$U/timers.target.wants" "$(dirname "$D")"
	echo "$M window.bunt-launcher .launcher-panel { transform: none; transition: opacity 140ms ease-out; }" >> "$C"
	cp "$H/files-ready.service" "$H/files-ready.timer" "$U/"
	ln -s ../files-ready.timer "$U/timers.target.wants/files-ready.timer"
	cp "$H/files-stay.service" "$D";;
undo) undo;;
*) sed -n 2,5p "$0"; exit 1;;
esac
