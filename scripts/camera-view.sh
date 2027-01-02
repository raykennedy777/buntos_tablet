#!/bin/bash
# camera-view.sh [front|rear]: the live picture of a camera in an mpv window. Close the window to stop the camera.
# For a check of a camera: normal apps cannot show these cameras yet (docs/status.md).
set -eu
case ${1:-front} in front) n=1 flip=--vf=hflip ;; rear) n=2 flip= ;; *) sed -n 2,3p "$0"; exit 2 ;; esac
D=$(mktemp -d "${XDG_RUNTIME_DIR:-/tmp}/camera-view.XXXXXX"); c=
trap 'if [ -n "$c" ]; then kill "$c" 2>/dev/null || true; wait "$c" 2>/dev/null || true; fi; rm -rf "$D"' EXIT
mkfifo "$D/f.rgba"
# cam opens the pipe again for each frame. This keeps it open in between, or mpv would see the end of the film
exec 9<>"$D/f.rgba"
/opt/libcamera/bin/cam -c "$n" --capture -s width=1280,height=720 --file="$D/f.rgba" >"$D/log" 2>&1 9>&- & c=$!
mpv --no-config --really-quiet --profile=low-latency --untimed --no-audio --force-window=yes --title="Camera (${1:-front})" $flip \
	--demuxer=rawvideo --demuxer-rawvideo-w=1280 --demuxer-rawvideo-h=720 --demuxer-rawvideo-mp-format=rgb0 \
	--demuxer-rawvideo-fps=30 "$D/f.rgba" 9>&- || { tail -5 "$D/log"; exit 1; }
