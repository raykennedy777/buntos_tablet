# Builds mt6897-vdec.ko for the running kernel -22, in the build chroot: a = as installed, b = with 0442, c10 = with 0443 too (T=c10 builds only that)
set -e
K=$HOME/kbuild/tb375fc; O=$K/out-22; W=$HOME/vdec-refuse; V=drivers/media/platform/mediatek/mt6897-vdec
M="nice -n 15 make -C $K/linux-7.2.12-tb375fc O=$O ARCH=arm64 CC=gcc-14 LOCALVERSION=-22"
if [ ! -d $O ]; then
	cp -a --reflink=auto $K/out-21 $O; cp $W/config-22 $O/.config
	$M -s olddefconfig; diff $W/config-22 $O/.config | grep '^[<>]' | grep -vE 'VERSION|RUSTC' || true
	$M -s -j3 prepare0
fi
cat $O/include/generated/utsrelease.h
for t in ${T:-a b}; do
	B=$W/build-$t; rm -rf $B; mkdir -p $B/inc
	cp $W/$t/$V/* $B/; cp -r $W/$t/include/linux $B/inc/
	printf 'obj-m := mt6897-vdec.o\nLINUXINCLUDE := -I$(src)/inc $(LINUXINCLUDE)\n' > $B/Kbuild
	echo "== $t"; $M -j3 M=$B W=1 KBUILD_MODPOST_WARN=1 modules 2>&1 | grep -v 'undefined!' | tail -15
	strip -g $B/mt6897-vdec.ko; modinfo -F vermagic $B/mt6897-vdec.ko
	readelf -SW $B/mt6897-vdec.ko | awk '/ .gnu.linkonce.this_module/{print "struct module", $(NF-5)}'
	nm -u $B/mt6897-vdec.ko | awk '{print $2}' | sort > $B/undef
done
