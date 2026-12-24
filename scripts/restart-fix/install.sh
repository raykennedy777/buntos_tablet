#!/bin/sh
# install.sh [undo]: put restart-fix in place, or remove it. Root.
set -e
D=/usr/lib/systemd/system-shutdown C=/etc/systemd/system.conf.d/10-tb375fc-reboot-watchdog.conf
if [ "$1" = undo ]; then
	rm -f $D/restart-fix $C; rmdir $D 2>/dev/null || true; systemctl daemon-reload; echo "Removed."; exit
fi
install -D -m755 "$(dirname "$(readlink -f "$0")")/restart-fix" $D/restart-fix
rm -f $D/reset-test	# the test version of this hook
mkdir -p ${C%/*}
printf '# A hang in the last step of a shutdown ends by a reset after 30 s, not 10 minutes (scripts/restart-fix)\n[Manager]\nRebootWatchdogSec=30s\n' > $C
systemctl daemon-reload
echo "Installed. It works from the next restart on."
