#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# screen-power-test.sh floor|still: as root on the tablet, on a kernel with patches 0370 to 0372 (docs/issues/screen-on-power.md).
#   floor   lowers memory clock and core voltage step by step, loads the memory, stops at the first late frame, then measures each good step
#   still   measures a still picture at 60 and at 30 Hz
# Needs measure-power.sh in the same folder and scripts/tablet-lock.sh. No video may play. All switches go back to "off" at the end.
cd "$(dirname "$0")" || exit 1
F=/sys/bus/platform/devices/1c00f000.system-controller P=/sys/module/mediatek_drm/parameters
[ -w "$F/floor" ] && [ -r $P/underruns ] && [ -x measure-power.sh ] || { echo "this kernel or folder does not have what the test needs"; exit 2; }
fuser /dev/video0 >/dev/null 2>&1 && { echo "a program decodes video: stop"; exit 1; }
trap 'echo hold >$F/floor; echo 0 >$P/idle_hz; echo "floor $(<$F/floor), idle_hz $(<$P/idle_hz), late frames $(<$P/underruns)"' EXIT
trap 'exit 130' INT TERM HUP
# The count is made in the interrupt of a frame, and a still picture has none: wait for 3 frames of the built-in screen
frames() { python3 -c 'import fcntl,glob,os,struct
c = glob.glob("/sys/class/drm/card*-DSI-1")[0].split("/")[-1].split("-")[0]
fcntl.ioctl(os.open("/dev/dri/" + c, os.O_RDWR), 0xC018643A, bytearray(struct.pack("IIQQ", 1, 3, 0, 0)))'; }
late() { frames || exit 1; cat $P/underruns; }
case $1 in
floor)
	good=
	for f in "5 8" "4 7" "3 6" "3 5" "3 4" "3 3"; do
		u=$(late) || exit 1; echo "$f" >$F/floor || { echo "floor $f: the kernel refused it"; break; }
		sleep 2
		# Four programs that copy memory, next to the picture
		for i in 1 2 3 4; do timeout 8 dd if=/dev/zero of=/dev/null bs=64M status=none & done; wait
		n=$(($(late) - u)); echo "floor $f: level $(<$F/level), $n late frames"
		[ $n = 0 ] || { echo hold >$F/floor; break; }
		good="$f"
	done
	[ -n "$good" ] || exit 1
	for f in "3 6" "$good"; do
		./measure-power.sh ab 25 2 "floor $f" "echo $f >$F/floor" "echo hold >$F/floor" | tail -2
		[ "$f" != "$good" ] || break
	done ;;
still)
	for hz in 60 30; do
		c=$(<$P/idle_changes)
		./measure-power.sh ab 25 2 "still picture at $hz Hz" "echo $hz >$P/idle_hz" "echo 0 >$P/idle_hz" | tail -2
		echo "changes of the rate: $(($(<$P/idle_changes) - c)), later tries: $(<$P/idle_retries)"
	done ;;
*) sed -n 3,7p "$0"; exit 2 ;;
esac
