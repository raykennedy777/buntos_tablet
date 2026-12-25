#!/bin/sh
# As the user of the desktop, no root: install.sh install | undo. Works at once, no logout.
# undo: pick another power mode first, or the screen stays at 60 Hz until you change it in Settings.
set -e
H=$(dirname "$(readlink -f "$0")"); U=$HOME/.config/systemd/user
case $1 in
install)
	mkdir -p "$HOME/.local/bin" "$U"; install -m 755 "$H/saver-rate" "$HOME/.local/bin/"; install -m 644 "$H/saver-rate.service" "$U/"
	systemctl --user daemon-reload; systemctl --user enable --now saver-rate.service ;;
undo)
	systemctl --user disable --now saver-rate.service || true
	rm -f "$HOME/.local/bin/saver-rate" "$U/saver-rate.service" "$HOME/.local/state/saver-rate"; systemctl --user daemon-reload ;;
*) sed -n 2,3p "$0"; exit 2 ;;
esac
