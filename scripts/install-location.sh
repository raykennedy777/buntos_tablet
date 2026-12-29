#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Settings > Location and the menu of the location icon: desktop packages and the GPS service, on the tablet as root. Needs the user's yes.
# install-location.sh install <folder with the four packages and SHA256SUMS> | undo
# Closes nothing. The desktop part runs from the next login.
set -euo pipefail; export LC_ALL=C.UTF-8
H=$(dirname "$(readlink -f "$0")")/..; B=/var/lib/desktop-before-location G=/var/lib/bunt-comp-patch
SES=/usr/libexec/buntos/greeter-session LINE='[ -e /dev/dri/renderD128 ] && export GSK_RENDERER=gl'
case ${1:-} in
install)
	cd "$(readlink -f "$2")"; sha256sum -c --quiet SHA256SUMS
	debs=(./buntos-{agent,desktop,face,foot}_*_arm64.deb); [ ${#debs[@]} = 4 ]
	mkdir -p $B
	[ -s $B/files.tar ] || { dpkg -L buntos-{agent,desktop,face,foot} | grep '^/' | sort -u | while read -r f; do [ ! -f "$f" ] || echo "$f"; done | tar -cPf $B/files.tar.new -T -; mv $B/files.tar.new $B/files.tar; }
	echo "saved: $(tar -tPf $B/files.tar | wc -l) files"
	plan=$(apt-get -s install --no-remove "${debs[@]}" </dev/null); grep -q '^4 upgraded, 0 newly installed, 0 to remove' <<<"$plan" || { echo "$plan"; exit 1; }
	# The guard puts the compositor of today back if the new one does not stay up at the next start
	cp -a /usr/bin/bunt-comp $G/stock.new; mv $G/stock.new $G/stock
	DEBIAN_FRONTEND=noninteractive apt-get install -y --no-remove -o Dpkg::Options::=--force-confold "${debs[@]}" </dev/null
	grep -qxF "$LINE" $SES || { sed "s|^export XDG_SESSION_TYPE=wayland\$|&\n$(sed 's/[&|]/\\&/g' <<<"$LINE")|" $SES >$SES.new; chmod 755 $SES.new; mv $SES.new $SES; }
	grep -qxF "$LINE" $SES; sh -n $SES; echo "ok: greeter-session"
	install -m755 "$H/compositor-guard/guard" $G/guard; install -m644 "$H/compositor-guard/bunt-comp-guard.service" /etc/systemd/system/
	systemctl daemon-reload; systemctl enable bunt-comp-guard.service
	bash "$H/gps/service/install.sh" install </dev/null; echo "ok: GPS service"
	echo "Log out and in: then the new desktop runs";;
undo)
	tar -xPf $B/files.tar; glib-compile-schemas /usr/share/glib-2.0/schemas; systemctl daemon-reload
	rm -f /usr/lib/systemd/system/geoclue.service.d/60-tb375fc-location-apps.conf /usr/lib/firefox-esr/tb375fc-location.cfg
	sed -i '/general\.config\./d' /etc/firefox-esr/tb375fc-gps.js
	systemctl stop tb375fc-location-apps.service 2>/dev/null || true; systemctl daemon-reload
	echo "the old files are back; they start with the next login. GPS itself stays installed";;
*) sed -n 4,5p "$0"; exit 1;;
esac
