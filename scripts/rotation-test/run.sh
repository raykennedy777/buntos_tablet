#!/bin/bash
# Test of the accelerometer driver without the tablet, on an arm64 Debian (build VM). It needs gcc, libgudev-1.0-dev and
# a deb-src line. From the Mac, with the driver of kernel patch 0310:
#   tar c scripts/rotation-test | scripts/vm-job.sh rotation 'tar x -C $J; $J/scripts/rotation-test/run.sh $K/drivers/iio/light/tb375fc_scp.c'
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); driver=$(realpath "$1"); work=$here/out
mkdir -p "$work/shim/linux/iio"; cd "$work"
[ -d proxy ] || { apt-get source --download-only iio-sensor-proxy >/dev/null; mkdir proxy; tar xf iio-sensor-proxy_*.orig.tar.* -C proxy --strip-components=1; }
grep -oE '^#include <linux/[^>]+>' "$driver" | sed 's/.*<\(.*\)>/\1/' | while read -r h; do echo '#include "shim.h"' >"shim/$h"; done
gcc -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-unused-variable -fsanitize=address,undefined \
	-DDRIVER="\"$driver\"" -I shim -I "$here" -I proxy/src $(pkg-config --cflags glib-2.0 gudev-1.0) \
	"$here/test.c" proxy/src/{orientation,accel-mount-matrix,accel-scale}.c -o test $(pkg-config --libs glib-2.0 gudev-1.0) -lm
ASAN_OPTIONS=detect_leaks=0 ./test	# the test itself frees nothing
