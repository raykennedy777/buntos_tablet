#!/bin/bash
# build.sh: on the Mac, compile rear_camera_id.ko for the kernel in the build VM and write it next to this script.
set -euo pipefail
cd "$(dirname "$0")"
tar c --no-xattrs --no-mac-metadata Makefile rear_camera_id.c | ../vm-job.sh camera '
rm -rf $J/rear-camera; mkdir $J/rear-camera; tar x -C $J/rear-camera
$MK M=$J/rear-camera W=1 modules >&2; cat $J/rear-camera/rear_camera_id.ko' >rear_camera_id.ko
ls -l "$PWD/rear_camera_id.ko"
