#!/bin/bash
# Build the recorder module spmlog.ko in the build chroot. Result: ~/buntos-build/out/spmlog
set -e
cd "$(dirname "$(readlink -f "$0")")"
[ -n "$IN_CHROOT" ] || exec ../scripts/build-chroot.sh "IN_CHROOT=1 $PWD/build.sh"
K=$HOME/kbuild/tb375fc; O=$HOME/out/spmlog
rm -rf $O; mkdir -p $HOME/out; cp -r spmlog $O
make -s -C $K/linux-7.2.12-tb375fc O=$K/out ARCH=arm64 CC=gcc-14 LOCALVERSION=${LOCALVERSION:--2} M=$O KBUILD_MODPOST_WARN=1 modules 2>&1 | grep -v 'modpost: ".*undefined' || true
modinfo -F vermagic $O/spmlog.ko
