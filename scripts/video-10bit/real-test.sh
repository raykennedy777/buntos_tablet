#!/bin/bash
# real-test.sh [work folder]: after load.sh new, the real decoder against software: refusal, each frame of 10-bit and 8-bit streams, speed.
# Screen on, no video open. No root, installs nothing: only its own ffmpeg uses the new VA-API driver. About 00:01:00
# DRI=/usr/lib/aarch64-linux-gnu/dri tests the installed driver, not the one in the work folder
W=${1:-$HOME/buntos-build/vdec-refuse}; H=$(cd "$(dirname "$0")" && pwd); cd "$W" || exit 1
export LIBVA_DRIVERS_PATH=${DRI:-$W/dri} LIBVA_MESSAGING_LEVEL=1; T=$W/result; mkdir -p "$T"; bad=0
grep -qx On /sys/class/drm/card*-DSI-*/dpms || { echo "the built-in screen is off: not now"; exit 1; }
fuser -s /dev/video0 && { echo "a program uses the decoder"; exit 1; }
echo "== refusal: 4:2:2, and then H.264 on the same handle"; python3 "$H/refuse-test.py" refused.h265 eight.h264 || bad=1
hw() { timeout 30 ffmpeg -nostdin -hwaccel vaapi -hwaccel_device /dev/dri/renderD128 -hwaccel_output_format vaapi "$@"; }
sums() { grep -v '^#' | awk '{print $NF}'; }
for f in streams/*10-* s10/*_10-* streams/{hevc-1080,h264-high-1080,vp9-720,av1-svt-720,av1-tiles,av1-grain,vp9-hidden}.*; do
	n=$(basename "$f"); x=nv12; [[ $n != *10-* ]] || x=p010le
	hw -v error -i "$f" -vf hwdownload,format=$x -fps_mode passthrough -f framemd5 - 2>"$T/err" | sums >"$T/hw"
	dec=(); [[ $n != *grain* ]] || dec=(-c:v libdav1d -filmgrain 0)	# the hardware leaves the added grain of AV1 out
	ffmpeg -nostdin -v error "${dec[@]}" -i "$f" -pix_fmt $x -fps_mode passthrough -f framemd5 - | sums >"$T/sw"
	all=$(wc -l <"$T/sw"); same=$(paste -d' ' "$T/sw" "$T/hw" | awk '$1==$2{n++} END{print n+0}')
	[ "$all" = "$same" ] && [ ! -s "$T/err" ] || { bad=1; head -3 "$T/err"; }
	echo "$n: $same of $all frames the same"
done
for f in streams/hevc10-real.mkv streams/hevc10-2160.mp4 s10/{vp9,av1}_10-2160.*; do
	echo "== speed, $(basename "$f"): hardware, then software"
	hw -benchmark -i "$f" -f null - 2>&1 | grep -ao "bench: utime.*" | head -1
	ffmpeg -nostdin -benchmark -i "$f" -f null - 2>&1 | grep -ao "bench: utime.*" | head -1
done
dmesg | grep mt6897-vdec | tail -4
[ $bad = 0 ] && echo GOOD || { echo "NOT GOOD"; exit 1; }
