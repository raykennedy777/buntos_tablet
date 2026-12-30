#!/bin/bash
# install.sh [undo]: the video decoder module (0442, 0443) and the VA-API driver for HEVC with 10 bits, together. Root, screen on, no video open. Then restart the browsers
set -euo pipefail
W=${W:-/home/ray/buntos-build/vdec-refuse}; K=$(uname -r); old=/var/lib/video-10bit/before-$K
ko=/usr/lib/modules/$K/kernel/drivers/media/platform/mediatek/mt6897-vdec/mt6897-vdec.ko; va=/usr/lib/aarch64-linux-gnu/dri/mt6897_vdec_drv_video.so
stop() { echo "$1: nothing changed"; exit 1; }
put() { install -m 644 "$1" "$2.new"; sync "$2.new"; mv "$2.new" "$2"; }	# a running browser keeps the old file
grep -qx On /sys/class/drm/card*-DSI-*/dpms || stop "the built-in screen is off"
! fuser -s /dev/video0 || stop "a program uses the decoder, close its video first"
if [ "${1:-}" = undo ]; then
	[ -s "$old/mt6897-vdec.ko" ] && [ -s "$old/va.so" ] || stop "no old files in $old"
	nko=$old/mt6897-vdec.ko nva=$old/va.so
else
	nko=$W/build-c10/mt6897-vdec.ko nva=$W/dri/panthor_drv_video.so
	[ "$(modinfo -F vermagic "$nko" | cut -d' ' -f1)" = "$K" ] || stop "the module is for another kernel"
	if [ ! -e "$old" ]; then
		[ "$(md5sum < "$va" | cut -c1-8)" = 3c0467ed ] || stop "another VA-API driver is installed"
		mkdir -p "$old.new"; cp -p "$ko" "$old.new/"; cp -p "$va" "$old.new/va.so"; sync; mv "$old.new" "$old"
	fi
fi
deps() { grep "/mt6897-vdec.ko:" "/usr/lib/modules/$K/modules.dep" | tr ' ' '\n' | sort; }
was=$(deps); put "$nko" "$ko"; depmod "$K"; rmmod mt6897_vdec
# depmod reads the symbols of the module: the list must be the same as before
if [ "$(deps)" != "$was" ] || ! modprobe mt6897_vdec; then
	put "$old/mt6897-vdec.ko" "$ko"; depmod "$K"; modprobe mt6897_vdec; echo "the new module does not load: the old files are back"; exit 1
fi
put "$nva" "$va"; sync; udevadm settle
ls -l /dev/video0; sha256sum "$ko" "$va"; dmesg | grep mt6897-vdec | tail -1; echo "done: now close and open the browsers"
