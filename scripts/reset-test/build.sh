#!/bin/bash
# Build the test modules in the build chroot, as sleep/build.sh does. Results: ~/buntos-build/out/<module>/
set -e
cd "$(dirname "$(readlink -f "$0")")"
[ -n "$IN_CHROOT" ] || exec ../build-chroot.sh "IN_CHROOT=1 N='$N' $PWD/build.sh"
K=$HOME/kbuild/tb375fc; OUT=$HOME/out${N:+-$N}; mkdir -p "$OUT"
for m in ufshold wdtreset restartlog; do
	O=$OUT/$m; rm -rf "$O"; cp -r $m "$O"
	make -s -C $K/linux-7.2.12-tb375fc O=$K/out${N:+-$N} ARCH=arm64 CC=gcc-14 LOCALVERSION=-${N:-2} M=$O KBUILD_MODPOST_WARN=1 modules 2>&1 | grep -v 'modpost: ".*undefined' || true
	echo "$m $(modinfo -F vermagic $O/$m.ko)"
	nm -u $O/$m.ko | awk '{ print $2 }' > $O/needs
done
