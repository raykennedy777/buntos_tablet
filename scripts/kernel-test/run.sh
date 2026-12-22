#!/bin/bash
# Boot a tablet kernel in QEMU, make and remove cgroups under load, and count dangling h_load_next pointers.
# usage, in the build VM, after build.sh and before build-test.sh: run.sh <LOCALVERSION, e.g. -2>
# A kernel with the bug prints stale=6 or similar; a fixed one prints stale=0 on every HCHECK line.
set -euo pipefail
OUT=${OUT:-~/buntos-build/tb375fc/out}  # kernel build folder to test
here=$(cd "$(dirname "$0")" && pwd); B=~/buntos-build/tb375fc; W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p $W/mod $W/root/{bin,proc,sys,dev}; cp $here/hcheck.c $here/Makefile $W/mod/
make -C $B/linux-7.2.12-tb375fc O=$OUT ARCH=arm64 LOCALVERSION="$1" M=$W/mod modules >$W/mk.log 2>&1 || { tail $W/mk.log; exit 1; }
cp /bin/busybox $W/root/bin/; cp $here/init $W/root/init; chmod +x $W/root/init; cp $W/mod/hcheck.ko $W/root/
(cd $W/root; find . | cpio -o -H newc 2>/dev/null | gzip) > $W/i.gz
A=$(sed -n 's/^\([0-9a-f]*\) . task_groups$/\1/p' $OUT/System.map)
timeout 90 qemu-system-aarch64 -machine virt,gic-version=max -cpu host -accel kvm -smp 6 -m 1G -kernel $OUT/arch/arm64/boot/Image -initrd $W/i.gz \
  -append "console=ttyAMA0 nokaslr panic=1 loglevel=4 tg=$A" -display none -nic none -no-reboot -serial file:$W/ser </dev/null || true
grep -aE "KERNEL|HCHECK|OOPSES|TESTEND|Unable to handle|pc :" $W/ser
grep -aq TESTEND $W/ser && ! grep -aE "HCHECK" $W/ser | grep -qv "stale=0"
