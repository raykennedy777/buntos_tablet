#!/bin/sh
# install.sh [undo]: put the permanent deep sleep in place, or remove it. Root. It works from the next start on.
# It needs scripts/display-power/sleep-hook, which is installed since 2026-12-24.
set -e
A=$(dirname "$(readlink -f "$0")") H=/usr/lib/systemd/system-sleep L=/usr/local/libexec U=tb375fc-deep-sleep
if [ "$1" = undo ]; then
	systemctl disable $U.service 2>/dev/null || true
	rm -f $H/$U $L/$U $L/tb375fc-release-power /etc/systemd/system/$U.service
	[ ! -e /var/lib/deep-sleep/radio-off-test ] || mv /var/lib/deep-sleep/radio-off-test $H/radio-off-test
	systemctl daemon-reload
	echo "Removed. Restart to take the switches back."
	exit
fi
[ -x $H/tb375fc-display-power ] || { echo "install scripts/display-power/sleep-hook first" >&2; exit 1; }
mkdir -p /var/lib/deep-sleep
# INFRA, 26 MHz and VCORE off too. Delete the file to go without them
touch /var/lib/deep-sleep/infra
install -D -m755 "$A/deep-sleep" $L/$U
install -m755 "$A/../../scripts/display-power/release-power" $L/tb375fc-release-power
install -m644 "$A/$U.service" /etc/systemd/system/$U.service
# The test hook does the same work, and the hooks run at the same time
[ ! -e $H/radio-off-test ] || mv $H/radio-off-test /var/lib/deep-sleep/radio-off-test
printf '#!/bin/sh\nexec %s "$1"\n' $L/$U > $H/$U
chmod 755 $H/$U
systemctl daemon-reload
systemctl enable $U.service
echo "Installed. It works from the next start on."
