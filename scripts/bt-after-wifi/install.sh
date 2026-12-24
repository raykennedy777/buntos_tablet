#!/bin/sh
# install.sh [undo]: Bluetooth starts after the Wi-Fi login, at a start and after a deep sleep. Root. No restart needed.
set -e
A=$(dirname "$(readlink -f "$0")") P=/usr/local/libexec/tb375fc-bt-after-wifi D=/etc/systemd/system/buntos-bluetooth.service.d
if [ "$1" = undo ]; then
	rm -f $P $D/after-wifi.conf; rmdir $D 2>/dev/null || true
	systemctl daemon-reload; echo "Removed."; exit
fi
install -D -m755 "$A/bt-after-wifi" $P
mkdir -p $D
printf '[Service]\nExecStartPre=%s\n' $P >$D/after-wifi.conf
systemctl daemon-reload
echo "Installed."
