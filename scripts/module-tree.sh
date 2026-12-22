#!/bin/bash
# module-tree.sh <n>: prepare a build folder for modules of kernel 7.2.12-tb375fc-<n>, in
# ~/buntos-build/kbuild/tb375fc/out-<n>. LOCALVERSION alone does not change the version of a module.
set -e
[[ $1 =~ ^[0-9]+$ ]] || { sed -n '2,3s/^# //p' "$0"; exit 1; }
[ -n "$IN_CHROOT" ] || exec "$(dirname "$(readlink -f "$0")")/build-chroot.sh" "IN_CHROOT=1 $(readlink -f "$0") $1"
K=$HOME/kbuild/tb375fc
[ -d "$K/out-$1" ] || cp -a --reflink=auto "$K/out" "$K/out-$1"
make -s -C "$K/linux-7.2.12-tb375fc" O="$K/out-$1" ARCH=arm64 CC=gcc-14 LOCALVERSION="-$1" modules_prepare
grep -o '"7.*"' "$K/out-$1/include/generated/utsrelease.h"
