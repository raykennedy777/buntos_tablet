#!/bin/sh
# No root. install-user.sh install | undo. Both parts take effect at the next login. HOME=<folder> for a test.
#   the app drawer fades without a change of size (patch 0007 does the same in the source; then remove this part)
#   files-ready.timer loads Files once after each login
set -e
H=$(dirname "$(readlink -f "$0")"); C=$HOME/.config/gtk-4.0/gtk.css; U=$HOME/.config/systemd/user; M='/* app drawer: fade only */'
undo() {
	if [ -e "$C" ]; then grep -vF "$M" "$C" > "$C.new" || true; cat "$C.new" > "$C"; rm "$C.new"; fi
	rm -f "$U/files-ready.service" "$U/files-ready.timer" "$U/timers.target.wants/files-ready.timer"
}
case $1 in
install)
	undo; mkdir -p "$(dirname "$C")" "$U/timers.target.wants"
	echo "$M window.bunt-launcher .launcher-panel { transform: none; transition: opacity 140ms ease-out; }" >> "$C"
	cp "$H/files-ready.service" "$H/files-ready.timer" "$U/"
	ln -s ../files-ready.timer "$U/timers.target.wants/files-ready.timer";;
undo) undo;;
*) sed -n 2,4p "$0"; exit 1;;
esac
