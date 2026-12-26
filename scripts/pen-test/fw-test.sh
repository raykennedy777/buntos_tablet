#!/bin/bash
# Pen test with another touch firmware, about 00:01:00, no restart. Run as the normal user in a terminal of the desktop: it asks for the sudo password.
# fw-test.sh [folder]: the folder holds lenovo/tb375fc/novatek_ts_fw_boe.bin, default ~/pen-test/fw-0b (version 0x0b, not in git). It goes only into the RAM of the
# touch controller. At the end the installed firmware comes back. If that fails: a restart also brings it back.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
fw=$(realpath "${1:-$HOME/pen-test/fw-0b}") path=/sys/module/firmware_class/parameters/path
dev=$(echo /sys/bus/spi/drivers/novatek-nvt-spi/spi*) param=/sys/module/novatek_nvt_spi/parameters/pen_fixed_pressure
known=d02d74d40f2b920790e5bce89bebf4a391ff11af082e9fab996a7e26a0fa8b34
[ "$(id -u)" != 0 ] || { echo "Run this as the normal user." >&2; exit 1; }
[ -e "$dev/pen_mode" ] || { echo "This kernel has no patch 0420." >&2; exit 1; }
echo "$known  $fw/lenovo/tb375fc/novatek_ts_fw_boe.bin" | sha256sum -c --quiet
[ -z "$(tr -d '\n' < $path)" ] || { echo "$path is in use." >&2; exit 1; }
sudo -v
load() { # <folder or nothing>: loads the firmware and prints the version that the driver reports
	sudo bash -s -- "$dev" "$path" "${1-}" <<'R'
c=/proc/dynamic_debug/control
[ ! -e $c ] || echo 'module novatek_nvt_spi +p' > $c
if [ -n "$3" ]; then printf %s "$3" > "$2"; else echo > "$2"; fi
since=$(date '+%F %T')
echo default > "$1/pen_mode"; r=$?
sleep 0.5
journalctl -k --no-pager -o cat --since "$since" | grep -iE 'version 0x|firmware 0x|failed|bad ' | tail -4
[ ! -e $c ] || echo 'module novatek_nvt_spi -p' > $c
exit $r
R
}
back() { trap - EXIT; echo "== Installed firmware back"; load || echo "It did not load. Restart the tablet to get touch back." >&2; }
trap back EXIT
trap 'exit 1' INT TERM HUP
sudo sh -c "cd '$dev' && chgrp input pen_mode pen_probe pen_log '$param' && chmod g+rw pen_mode pen_probe '$param' && chmod g+r pen_log"
echo "== Test firmware"
load "$fw" | tee ~/pen-test/fw-test.txt
python3 -I "$here/rec.py" --open default none
