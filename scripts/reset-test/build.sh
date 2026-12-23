#!/bin/bash
# Build wdtreset.ko in the build chroot, as sleep/build.sh does. Result: ~/buntos-build/out/wdtreset/
set -e
cd "$(dirname "$(readlink -f "$0")")"
[ -n "$IN_CHROOT" ] || exec ../build-chroot.sh "IN_CHROOT=1 N='$N' $PWD/build.sh"
K=$HOME/kbuild/tb375fc; O=$HOME/out${N:+-$N}/wdtreset; mkdir -p "${O%/*}"
rm -rf "$O"; cp -r wdtreset "$O"
make -s -C $K/linux-7.2.12-tb375fc O=$K/out${N:+-$N} ARCH=arm64 CC=gcc-14 LOCALVERSION=-${N:-2} M=$O KBUILD_MODPOST_WARN=1 modules 2>&1 | grep -v 'modpost: ".*undefined' || true
echo "wdtreset $(modinfo -F vermagic $O/wdtreset.ko)"
nm -u $O/wdtreset.ko
