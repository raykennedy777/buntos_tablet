#!/bin/bash
# install.sh install | undo | state: the decoder and coprocessor modules that let the memory slow down during a video (docs/issues/screen-on-power.md).
# Root, on the tablet, no video and no camera in use. No restart. For kernel -21 only: the next kernel has the change as a patch.
set -eu
NEW=${NEW:-/home/ray/buntos-build/video-power/build-tree} K=7.2.12-tb375fc-21 OLD=/var/lib/video-power/before
M=/usr/lib/modules/$K/kernel/drivers
declare -A AT=([mt6897-vcp]=soc/mediatek [mt6897-vdec]=media/platform/mediatek/mt6897-vdec)
ALL="mt6897_vdec mt6897_camsv mt6897_seninf mt6897_vcp"
state() {
	for m in "${!AT[@]}"; do
		f=$M/${AT[$m]}/$m.ko; [ ! -e "$OLD/$m.ko" ] || cmp -s "$OLD/$m.ko" "$f" && w=old || w=new
		[ -e "$OLD/$m.ko" ] || w=old
		echo "$m: file $w, $(sha256sum "$f" | cut -c1-12), $([ -d /sys/module/${m//-/_} ] && echo loaded || echo NOT LOADED)"
	done
	[ -e /sys/module/mt6897_vdec/parameters/big_picture ] && echo "runs: new" || echo "runs: old"
}
idle() { n=$(find /dev -maxdepth 1 -name 'video*' -o -maxdepth 1 -name 'media[0-9]*' -o -maxdepth 1 -name 'v4l-subdev*'); ! fuser -s $n || { echo "a program uses the decoder or the camera, close it first:"; fuser -v $n; exit 1; }; }
again() {
	depmod "$K"
	[ "$(uname -r)" = "$K" ] || { echo "not the running kernel: used from its next start"; return; }
	for m in $ALL; do [ ! -d /sys/module/$m ] || rmmod $m; done
	modprobe mt6897_vcp; modprobe mt6897_vdec; modprobe mt6897_seninf; modprobe mt6897_camsv; udevadm settle
}
case ${1:-} in
install)
	for m in "${!AT[@]}"; do [ "$(modinfo -F vermagic "$NEW/$m.ko" | cut -d' ' -f1)" = "$K" ] || { echo "$m is not for $K"; exit 1; }; done
	idle; mkdir -p "$OLD"
	for m in "${!AT[@]}"; do [ -e "$OLD/$m.ko" ] || cp -p "$M/${AT[$m]}/$m.ko" "$OLD/"; done
	for m in "${!AT[@]}"; do install -m 644 "$NEW/$m.ko" "$M/${AT[$m]}/$m.ko.new"; mv "$M/${AT[$m]}/$m.ko.new" "$M/${AT[$m]}/$m.ko"; done
	sync; again; state ;;
undo)
	idle; for m in "${!AT[@]}"; do install -m 644 "$OLD/$m.ko" "$M/${AT[$m]}/$m.ko"; done
	sync; again; state ;;
state) state ;;
*) sed -n 2,3p "$0"; exit 2 ;;
esac
