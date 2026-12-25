#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# screen-power-test.sh memory|still: as root on the tablet, on a kernel with patches 0370, 0372 and 0375 (docs/issues/screen-on-power.md).
#   memory  first starves the screen on purpose for 6 s (faults on the screen are right then) and stops if the counter of late frames
#           does not go up. Then it lowers the memory clock step by step under load, stops at the first late frame, and measures
#           level 7 and the lowest good one
#   still   measures a still picture at 60 and at 30 Hz
# Needs measure-power.sh in the same folder and scripts/tablet-lock.sh. No video may play. All switches go back to "off" at the end.
cd "$(dirname "$0")" || exit 1
F=/sys/module/mtk_dvfsrc/parameters P=/sys/module/mediatek_drm/parameters
[ -w $F/scale ] && [ -w $P/count_underruns ] && [ -x measure-power.sh ] || { echo "this kernel or folder does not have what the test needs"; exit 2; }
fuser /dev/video0 >/dev/null 2>&1 && { echo "a program decodes video: stop"; exit 1; }
cpu=$(<$F/scale_cpu) dram=$(<$F/scale_dram) hrt=$(<$F/scale_hrt)
trap 'echo 0 >$F/scale; echo $dram >$F/scale_dram; echo $cpu >$F/scale_cpu; echo $hrt >$F/scale_hrt; echo 0 >$P/idle_hz; echo 0 >$P/count_underruns; echo "scale $(<$F/scale), $(<$F/level), idle_hz $(<$P/idle_hz), late frames $(<$P/underruns)"' EXIT
trap 'exit 130' INT TERM HUP
# The count is made in the interrupt of a frame, and a still picture has none: wait for 3 frames of the built-in screen
frames() { python3 -c 'import fcntl,glob,os,struct
c = glob.glob("/sys/class/drm/card*-DSI-1")[0].split("/")[-1].split("-")[0]
fcntl.ioctl(os.open("/dev/dri/" + c, os.O_RDWR), 0xC018643A, bytearray(struct.pack("IIQQ", 1, 3, 0, 0)))'; }
late() { frames || exit 1; cat $P/underruns; }
case $1 in
memory)
	good=
	echo 1 >$P/count_underruns; frames; u=$(late) || exit 1
	# No request of the display, the lowest memory level, and eight programs that write memory
	echo 0 >$F/scale_cpu; echo 0 >$F/scale_hrt; echo 0 >$F/scale_dram; echo 2 >$F/scale || exit 1
	for i in 1 2 3 4 5 6 7 8; do timeout 6 dd if=/dev/zero of=/dev/null bs=32M status=none & done
	for i in $(seq 20); do frames; sleep .2; done; low=$(<$F/level); wait
	echo 0 >$F/scale; echo $hrt >$F/scale_hrt; n=$(($(late) - u)); echo "starved on purpose: \"$low\", $n late frames"
	[ $n -gt 0 ] || { echo "the counter did not go up. So a 0 proves nothing, and the test stops here"; exit 1; }
	# Without the request that follows the CPU clocks, or the load below would lift the level out of the test
	echo 0 >$F/scale_cpu
	for d in 7 6 5 4 3; do
		u=$(late) || exit 1; echo 0 >$F/scale; echo $d >$F/scale_dram; echo 2 >$F/scale || { echo "memory level $d: the kernel refused it"; break; }
		sleep 2; idle=$(<$F/level)
		# Four programs that write memory, next to the picture
		for i in 1 2 3 4; do timeout 8 dd if=/dev/zero of=/dev/null bs=64M status=none & done; sleep 4; busy=$(<$F/level); wait
		n=$(($(late) - u)); echo "lowest memory level $d: still \"$idle\", loaded \"$busy\", $n late frames"
		[ $n = 0 ] || { echo 0 >$F/scale; break; }
		good=$d
	done
	echo "$cpu" >$F/scale_cpu; echo 0 >$F/scale
	[ -n "$good" ] || exit 1
	for d in 7 "$good"; do
		./measure-power.sh ab 25 2 "memory level $d" "echo $d >$F/scale_dram; echo 2 >$F/scale" "echo 0 >$F/scale" | tail -2
		[ "$d" != "$good" ] || break
	done ;;
still)
	for hz in 60 30; do
		c=$(<$P/idle_changes)
		./measure-power.sh ab 25 2 "still picture at $hz Hz" "echo $hz >$P/idle_hz" "echo 0 >$P/idle_hz" | tail -2
		echo "changes of the rate: $(($(<$P/idle_changes) - c)), later tries: $(<$P/idle_retries)"
	done ;;
*) sed -n 3,7p "$0"; exit 2 ;;
esac
