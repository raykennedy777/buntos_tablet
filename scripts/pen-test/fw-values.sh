#!/bin/bash
# What does the chip that decodes the pen see? About 00:01:30, no restart. Run as the normal user in a terminal of the desktop: it asks for the sudo password.
# It loads the images of fw-patch.py one after the other. Each reports another value in the pressure field: const (control), count (rejected words), good (pressure of
# accepted words), w1-hi, w1-lo, w2-hi, w2-lo (the raw words). They go only into the RAM of the touch controller. At the end the installed firmware comes back. If that
# fails: a restart also brings it back. The results hold parts of the ID of the pen: not for git.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
images=$HOME/pen-test/fw-values fw=$HOME/pen-test/fw-active path=/sys/module/firmware_class/parameters/path
dev=$(echo /sys/bus/spi/drivers/novatek-nvt-spi/spi*) param=/sys/module/novatek_nvt_spi/parameters/pen_fixed_pressure
[ "$(id -u)" != 0 ] || { echo "Run this as the normal user." >&2; exit 1; }
[ -e "$dev/pen_mode" ] || { echo "This kernel has no patch 0420." >&2; exit 1; }
mkdir -p "$fw/lenovo/tb375fc"
python3 -B -I "$here/fw-patch.py" /lib/firmware/lenovo/tb375fc/novatek_ts_fw_boe.bin "$images"
cp "$images/const.bin" "$fw/lenovo/tb375fc/novatek_ts_fw_boe.bin"
[ -z "$(tr -d '\n' < $path)" ] || { echo "$path is in use." >&2; exit 1; }
sudo -v
load() { # <folder or nothing>: loads the firmware
	sudo bash -s -- "$dev" "$path" "${1-}" <<'R'
if [ -n "$3" ]; then printf %s "$3" > "$2"; else echo > "$2"; fi
echo default > "$1/pen_mode"
R
}
back() { trap - EXIT; echo "== Installed firmware back"; load || echo "It did not load. Restart the tablet to get touch back." >&2; }
trap back EXIT
trap 'exit 1' INT TERM HUP
sudo sh -c "cd '$dev' && chgrp input pen_mode pen_probe pen_log '$param' && chmod g+rw pen_mode pen_probe '$param' && chmod g+r pen_log"
echo "== First test image"
load "$fw"
python3 -I "$here/rec.py" --open --images "$images" --active "$fw/lenovo/tb375fc/novatek_ts_fw_boe.bin" const count good w1-hi w1-lo w2-hi w2-lo
