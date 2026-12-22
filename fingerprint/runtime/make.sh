#!/bin/bash
# make.sh [NAME]: collect the Android files that the fingerprint reader needs, from this tablet's
# own slot A partitions, into ~/buntos-build/NAME (default: teeiroot). It only reads them. The
# files belong to Lenovo, Goodix and Microtrust: keep them out of git.
set -e
H=$(dirname "$(readlink -f "$0")"); N=${1:-teeiroot}
if [ -z "$IN_CHROOT" ]; then
	I=$HOME/buntos-build/img; mkdir -p $I; [ ! -e $HOME/buntos-build/$N ] || { echo "$N exists" >&2; exit 1; }
	s() { if [ -n "$SUDO_FILE" ]; then sudo -S -p '' "$@" < "$SUDO_FILE"; else sudo "$@"; fi; }
	# vendor_a in the partition "super": start and length in sectors (firmware 16.0.20.091)
	[ -s $I/vendor.img ] || s dd if=/dev/disk/by-partlabel/super skip=11563008 count=2276304 bs=512 status=none > $I/vendor.img
	[ -s $I/vendor_boot_a.img ] || s dd if=/dev/disk/by-partlabel/vendor_boot_a bs=1M status=none > $I/vendor_boot_a.img
	$H/../../scripts/build-chroot.sh root "command -v fsck.erofs >/dev/null || apt-get install -y -qq erofs-utils >/dev/null 2>&1"
	exec $H/../../scripts/build-chroot.sh "IN_CHROOT=1 $H/make.sh $N"
fi
R=$HOME/$N; T=$(mktemp -d -p $HOME); trap 'chmod -R u+w $T; rm -rf $T' EXIT; mkdir $T/boot $T/rd; V=$T/vendor
fsck.erofs -d1 --no-preserve --extract=$V $HOME/img/vendor.img > /dev/null
# Bionic comes from the recovery ramdisk in vendor_boot_a
python3 -I $H/vendor_boot.py $HOME/img/vendor_boot_a.img $T/boot > /dev/null
(cd $T/rd; lz4 -dcq $T/boot/rd0 | cpio -idm --quiet 2>/dev/null) || true
S=$T/rd/system/lib64; [ -e $S/libc.so ]
mkdir -p $R/{system/{bin,lib64},vendor/{bin/hw,lib64/hw,etc/init,thh},data/vendor,dev,proc,sys}
cp -L $T/rd/system/bin/linker64 $R/system/bin/; cp -p $S/ld-android.so $R/system/lib64/
cp $V/bin/teei_daemon $R/vendor/bin/; cp $V/bin/hw/android.hardware.gatekeeper-service.beanpod $R/vendor/bin/hw/
cp $V/lib64/hw/gf_fingerprint.default.so $R/vendor/lib64/hw/; cp $V/etc/init/microtrust.rc $R/vendor/etc/init/; cp -r $V/thh/ta $R/vendor/thh/
chmod 755 $R/vendor/bin/teei_daemon $R/vendor/bin/hw/* $R/system/bin/*
python3 -I $H/libs.py $R $S $V/lib64 $R/vendor/bin/teei_daemon $R/vendor/bin/hw/* $R/vendor/lib64/hw/*
