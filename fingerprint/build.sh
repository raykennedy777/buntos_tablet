#!/bin/bash
# build.sh [modules|user|all]: build the fingerprint parts in the build chroot.
# Results go to ~/buntos-build/out/fingerprint. REL is the kernel that the modules are for.
set -e -o pipefail
cd "$(dirname "$(readlink -f "$0")")"
if [ -z "$IN_CHROOT" ]; then exec ../scripts/build-chroot.sh "IN_CHROOT=1 KTREE='$KTREE' KOUT='$KOUT' LOCALVERSION='$LOCALVERSION' $PWD/build.sh $*"; fi
B=$HOME; O=$B/out/fingerprint
K=${KTREE:-$B/kbuild/tb375fc/linux-7.2.12-tb375fc} KO=${KOUT:-$B/kbuild/tb375fc/out}
mkdir -p $O
modules() {
	rm -rf $O/kernel; cp -r kernel $O/kernel
	gcc-14 -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp -I$K/include -I$K/arch/arm64/boot/dts/mediatek \
		kernel/hw/tb375fc_fp_hw.dtso | dtc -q -I dts -O dtb -o $O/kernel/hw/fp.dtbo -	# no -@: a live overlay with symbols is refused
	for m in ffa hw isee gf; do
		# the kernel tree has no Module.symvers of the running kernel, so unresolved names are only warnings here
		make -s -C $K O=$KO ARCH=arm64 CC=gcc-14 LOCALVERSION=${LOCALVERSION:--2} M=$O/kernel/$m KBUILD_MODPOST_WARN=1 -j4 modules 2>&1 |
			grep -vE 'WARNING: modpost: ".*undefined|suppressed .* unresolved' || [ ${PIPESTATUS[0]} = 0 ]
	done
	find $O/kernel -name '*.ko' -exec modinfo -F vermagic {} + | sort | uniq -c
}
user() {
	rm -rf $O/user; cp -r user $O/user
	make -s -C $O/user CC=gcc-14 BIONIC=$B/teeiroot/system/lib64
	gcc-14 -O2 -Wall -Wextra -Werror -fstack-protector-strong -D_FORTIFY_SOURCE=2 -o $O/user/fppass host/fppass.c -lpam
	gcc-14 -O2 -Wall -Wextra -Werror -fstack-protector-strong -D_FORTIFY_SOURCE=2 -fPIC -shared -Wl,-z,defs -o $O/user/pam_tb375fc_fp.so host/pam_tb375fc_fp.c -lpam
	ls $O/user/*.so $O/user/{fphal,fppass}
}
case ${1:-all} in modules) modules ;; user) user ;; all) modules; user ;; *) echo "see the head of this file" >&2; exit 2 ;; esac
