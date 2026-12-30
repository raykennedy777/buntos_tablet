#!/bin/bash
# load.sh new | back: the video decoder module with kernel patches 0442 and 0443, or the installed one. Root. Installs nothing: a restart also goes back
set -u
KO=${KO:-/home/ray/buntos-build/vdec-refuse/build-c10/mt6897-vdec.ko}
case ${1:-} in new|back) ;; *) sed -n 2p "$0"; exit 2 ;; esac
grep -qx On /sys/class/drm/card*-DSI-*/dpms || { echo "the built-in screen is off: not now"; exit 1; }
if fuser -s /dev/video0; then echo "a program uses the decoder, close its video first:"; fuser -v /dev/video0; exit 1; fi
if [ "$1" = new ]; then
	[ "$(modinfo -F vermagic "$KO" | cut -d' ' -f1)" = "$(uname -r)" ] || { echo "built for another kernel"; exit 1; }
fi
sync
rmmod mt6897_vdec || exit 1
if [ "$1" = new ]; then insmod "$KO" || { echo "did not load, the installed one comes back"; modprobe mt6897_vdec; }; else modprobe mt6897_vdec; fi
udevadm settle; ls -l /dev/video0
dmesg | grep mt6897-vdec | tail -3
