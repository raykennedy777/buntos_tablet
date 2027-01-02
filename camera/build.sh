#!/bin/bash
# in the chroot: build libcamera 0.8 to ~/camera-apps/stage/opt/libcamera-0.8
set -e; cd ~/camera-apps 2>/dev/null || cd /home/ray/buntos-build/camera-apps
[ -e b08/build.ninja ] || meson setup b08 lc08 --prefix=/opt/libcamera-0.8 --libdir=lib --libexecdir=libexec --buildtype=release \
	-Dpipelines=simple,uvcvideo -Dipas=softisp -Dcam=enabled -Dqcam=disabled -Dgstreamer=disabled -Dv4l2=disabled -Dpycamera=disabled \
	-Dlc-compliance=disabled -Ddocumentation=disabled -Dtest=false -Dtracing=disabled -Dandroid=disabled -Dudev=enabled -Dsoftisp-gpu=enabled >setup.log 2>&1 || { tail -20 setup.log; exit 1; }
nice -n 19 ninja -C b08 -j 5 >ninja.log 2>&1 || { grep -A12 -m3 -E "error|FAILED" ninja.log; exit 1; }
rm -rf stage; DESTDIR=$PWD/stage meson install -C b08 --no-rebuild >install.log; find stage -type f | grep -v include | head -30
