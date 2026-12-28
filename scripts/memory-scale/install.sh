#!/bin/sh
# As root on the tablet: install.sh install | undo. Works from the next start on, after its first deep sleep. docs/issues/screen-on-power.md
set -e
H=$(dirname "$(readlink -f "$0")") N=tb375fc-memory-scale HOOK=/usr/lib/systemd/system-sleep/tb375fc-memory-scale
case $1 in
install) install -D -m755 "$H/$N" /usr/local/libexec/$N; install -m644 "$H/$N.service" /etc/systemd/system/
	printf '#!/bin/sh\nexec /usr/local/libexec/%s "$1"\n' $N >$HOOK; chmod 755 $HOOK
	systemctl daemon-reload; systemctl enable --now $N.service; journalctl -u $N -n 1 -o cat --no-pager ;;
undo) systemctl disable --now $N.service || true; rm -rf $HOOK /etc/systemd/system/$N.service /usr/local/libexec/$N /var/lib/$N; systemctl daemon-reload ;;
*) sed -n 2p "$0"; exit 2 ;;
esac
