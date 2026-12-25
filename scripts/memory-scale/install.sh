#!/bin/sh
# As root on the tablet: install.sh install | undo. Works at once and after each start. docs/issues/screen-on-power.md
set -e
H=$(dirname "$(readlink -f "$0")") N=tb375fc-memory-scale
case $1 in
install) install -D -m755 "$H/$N" /usr/local/libexec/$N; install -m644 "$H/$N.service" /etc/systemd/system/
	systemctl daemon-reload; systemctl enable --now $N.service; journalctl -u $N -n 1 -o cat --no-pager ;;
undo) systemctl disable --now $N.service || true; rm -rf /etc/systemd/system/$N.service /usr/local/libexec/$N /var/lib/$N; systemctl daemon-reload ;;
*) sed -n 2p "$0"; exit 2 ;;
esac
