#!/bin/bash
# Build the modules in the build chroot. Results: ~/buntos-build/out/<module>/<module>.ko
set -e
cd "$(dirname "$(readlink -f "$0")")"
[ -n "$IN_CHROOT" ] || exec ../scripts/build-chroot.sh "IN_CHROOT=1 $PWD/build.sh"
K=$HOME/kbuild/tb375fc; mkdir -p $HOME/out
for m in spmlog stocksleep plloff; do
	O=$HOME/out/$m; rm -rf $O; cp -r $m $O
	make -s -C $K/linux-7.2.12-tb375fc O=$K/out ARCH=arm64 CC=gcc-14 LOCALVERSION=${LOCALVERSION:--2} M=$O KBUILD_MODPOST_WARN=1 modules 2>&1 | grep -v 'modpost: ".*undefined' || true
	echo "$m $(modinfo -F vermagic $O/$m.ko)"
	# Modpost has no symbol list here, so name what the module needs from the kernel
	nm -u $O/$m.ko | awk '{ print $2 }' > $O/needs
done
