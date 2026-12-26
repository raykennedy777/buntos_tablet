#!/bin/bash
# Test the touch driver with the pen decoder, without a restart and without an installation: load-driver.sh [back], in a terminal of the
# desktop. It asks for the sudo password. Touch and pen are off for about 2 s. "back", or a restart, brings the installed driver.
# Compare without a new load: echo 0 | sudo tee /sys/module/novatek_nvt_spi/parameters/pen_decode (1 = decoded pressure)
set -euo pipefail
ko=${KO:-$HOME/buntos-build/pen/mod2/novatek-nvt-spi.ko}
[ "${1-}" = back ] && ko=
[ -z "$ko" ] || [ -f "$ko" ] || { echo "No module at $ko (docs/build.md, section 8)." >&2; exit 1; }
sudo bash -s -- "$ko" <<'R'
ready() { # both input devices are there, and the firmware is loaded: the driver is bound
	for _ in $(seq 50); do
		if grep -q 'Novatek NT36532 Stylus' /proc/bus/input/devices && [ -e /sys/bus/spi/drivers/novatek-nvt-spi/spi0.0 ]; then
			udevadm settle -t 5 || true	# else the recorder may not read the new device yet
			return 0
		fi
		sleep .1
	done
	return 1
}
trap '' INT HUP TERM
if [ -n "$1" ]; then
	grep -aq "vermagic=$(uname -r) " "$1" || { echo "The module is for another kernel. Nothing changed." >&2; exit 1; }
fi
rmmod novatek_nvt_spi || { echo "The driver is in use. Nothing changed." >&2; exit 1; }
if [ -n "$1" ]; then
	if insmod "$1" && ready; then echo "The test driver runs."; exit 0; fi
	echo "The test driver did not start. The installed one comes back." >&2
	rmmod novatek_nvt_spi 2>/dev/null
fi
modprobe novatek_nvt_spi && ready && echo "The installed driver runs." && [ -z "$1" ] && exit 0
dmesg | tail -15 >&2
exit 1
R
