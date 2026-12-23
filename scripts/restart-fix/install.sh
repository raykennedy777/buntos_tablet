#!/bin/sh
# install.sh [undo]: put restart-fix in place, or remove it. Root.
set -e
D=/usr/lib/systemd/system-shutdown
if [ "$1" = undo ]; then
	rm -f $D/restart-fix; rmdir $D 2>/dev/null || true; echo "Removed."; exit
fi
install -D -m755 "$(dirname "$(readlink -f "$0")")/restart-fix" $D/restart-fix
rm -f $D/reset-test	# the test version of this hook
echo "Installed. It works from the next restart on."
