#!/bin/bash
# Build the modules in the build chroot. Results: ~/buntos-build/out/<module>/<module>.ko
# For another kernel: scripts/module-tree.sh <n>, then N=<n> sleep/build.sh. Results: out-<n>/
set -e
cd "$(dirname "$(readlink -f "$0")")"
[ -n "$IN_CHROOT" ] || exec ../scripts/build-chroot.sh "IN_CHROOT=1 N='$N' $PWD/build.sh"
K=$HOME/kbuild/tb375fc; OUT=$HOME/out${N:+-$N}; mkdir -p $OUT
for m in spmlog stocksleep clkoff dvfsstate; do
	O=$OUT/$m; rm -rf $O; cp -r $m $O
	make -s -C $K/linux-7.2.12-tb375fc O=$K/out${N:+-$N} ARCH=arm64 CC=gcc-14 LOCALVERSION=-${N:-2} M=$O KBUILD_MODPOST_WARN=1 modules 2>&1 | grep -v 'modpost: ".*undefined' || true
	echo "$m $(modinfo -F vermagic $O/$m.ko)"
	# Modpost has no symbol list here, so name what the module needs from the kernel
	nm -u $O/$m.ko | awk '{ print $2 }' > $O/needs
done
