#!/bin/bash
# Pen test on the tablet, about 00:01:30: run.sh, as the normal user, in a terminal of the desktop. It asks once for the sudo password, if
# the kernel has patch 0420: the group "input" may then use the test files of the touch driver until the next restart.
# Then follow the page in the browser: draw for 00:01:12 without a stop. It finds the pressure in the RAM of the controller.
# Results: ~/pen-test/results/<time>/, summary.txt first. They hold parts of the ID of the pen: not for git.
#   run.sh                            the RAM scan
#   run.sh default none on-1 fixed    is the pressure real in each pen_mode of patch 0420 (fixed: a fixed pressure of 2048), about 00:01:30
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
[ "$(id -u)" != 0 ] || { echo "Run this as the normal user." >&2; exit 1; }
dev=$(echo /sys/bus/spi/drivers/novatek-nvt-spi/spi*) param=/sys/module/novatek_nvt_spi/parameters/pen_fixed_pressure
if [ -e "$dev/pen_mode" ]; then
	sudo sh -c "cd '$dev' && chgrp input pen_mode pen_probe pen_log '$param' && chmod g+rw pen_mode pen_probe '$param' && chmod g+r pen_log"
else
	echo "This kernel has no patch 0420: one round, without a change of the mode."
fi
exec python3 -I "$here/rec.py" --open "$@"
