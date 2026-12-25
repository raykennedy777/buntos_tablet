#!/bin/bash
# The start-up sound at the built-in speakers as soft as before the amplifiers were raised (18 dB less). Only for the
# login screen's user. No package, no restart: it counts from the next start of the tablet.
# On the tablet: sudo scripts/login-chime.sh [undo]
# From the Mac:  scripts/tablet-root.sh <scripts/login-chime.sh
#   undo:        { echo 'set -- undo'; cat scripts/login-chime.sh; } | scripts/tablet-root.sh
# The text below is the same file as in `source`, bsp/lenovo-tb375fc/mkosi.extra. A new installation has it already.
set -e
F=/usr/lib/tmpfiles.d/buntos-tb375fc-startup-sound.conf W=/var/lib/greetd/.config/wireplumber
[ "$(id -u)" = 0 ] || { echo "Start it as root." >&2; exit 1; }
if [ "$1" = undo ]; then
	rm -f $F $W/wireplumber.conf.d/60-buntos-tb375fc-startup-sound.conf
	[ ! -d $W ] || find $W -depth -type d -empty -delete
	echo "Removed. The start-up sound plays at 55 % again from the next start."; exit
fi
cat >$F <<'EOF'
# SPDX-FileCopyrightText: 2026 buntOS contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The volume of the start-up sound at the built-in speakers. It plays at the volume of the login screen's user, so this
# writes a WirePlumber setting for that user only. The user's own session, and other outputs (USB, HDMI, Bluetooth),
# keep the default of 50-buntos-tb375fc-volume.conf, 55 % of the slider.
# The value is linear: 0.166375 (55 %) less 18 dB is 0.020945, 27.6 % of the slider. That is as loud as when the UCM
# file still lowered the amplifiers by 18 dB.
d /var/lib/greetd/.config 0700 _greetd _greetd -
d /var/lib/greetd/.config/wireplumber 0755 _greetd _greetd -
d /var/lib/greetd/.config/wireplumber/wireplumber.conf.d 0755 _greetd _greetd -
f+ /var/lib/greetd/.config/wireplumber/wireplumber.conf.d/60-buntos-tb375fc-startup-sound.conf 0644 _greetd _greetd - monitor.alsa.rules = [ { matches = [ { device.name = "alsa_card.platform-sound" } ] actions = { update-props = { device.routes.default-sink-volume = 0.020945 } } } ]
EOF
chmod 644 $F
systemd-tmpfiles --create $F
grep -q 0.020945 $W/wireplumber.conf.d/60-buntos-tb375fc-startup-sound.conf
echo "Installed. The start-up sound at the speakers plays at 27.6 % from the next start."
