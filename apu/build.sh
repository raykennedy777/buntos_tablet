#!/bin/bash
# build.sh [warm|driver|sim]...: the NPU modules for the running kernel, on the tablet, without sudo. Loads nothing. Output: ~/buntos-build/apu/out
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd) W=$HOME/buntos-build A=$HOME/buntos-build/apu REL=$(uname -r)
LV=${REL#7.2.12-tb375fc}
mkdir -p "$A/out"
# Own kernel output folder, with the config of the running kernel. It is made ready again after a new kernel
[ -d "$A/kout" ] || cp -a --reflink=auto "$W/gps/kout" "$A/kout"
grep -q "\"$REL\"" "$A/kout/include/generated/utsrelease.h" || {
	echo "making $A/kout ready for $REL"; zcat /proc/config.gz >"$A/kout/.config"
	nice -n 15 "$W/k5/userchroot.sh" "
		set -e; m='make -s -j2 -C '\$HOME'/kbuild/tb375fc/linux-7.2.12-tb375fc O='\$HOME'/apu/kout ARCH=arm64 CC=gcc-14 LOCALVERSION=$LV'
		\$m olddefconfig; \$m prepare0"
	zcat /proc/config.gz | diff - "$A/kout/.config" || echo "the config differs, see above"
}
one() {	# folder, module
	rm -rf "${A:?}/$1"; cp -a "$here/$1" "$A/$1"
	[ "$1" != sim ] || cp "$here"/driver/{mdw.c,apu.h,mdw_uapi.h} "$A/sim/"
	nice -n 15 "$W/k5/userchroot.sh" "
		set -e -o pipefail
		make -s -j2 -C \$HOME/kbuild/tb375fc/linux-7.2.12-tb375fc O=\$HOME/apu/kout ARCH=arm64 CC=gcc-14 LOCALVERSION=$LV M=\$HOME/apu/$1 W=1 KBUILD_MODPOST_WARN=1 modules 2>&1 |
			{ grep -vE 'WARNING: modpost: .*(undefined!|unresolved symbol warnings)' || true; }
		cp \$HOME/apu/$1/$2.ko \$HOME/apu/out/; strip -g \$HOME/apu/out/$2.ko
		modinfo -F vermagic \$HOME/apu/out/$2.ko
		size() { readelf -SW \$1 | awk '/ \\.gnu\\.linkonce\\.this_module /{print \$(NF-5)}'; }
		[ \"\$(size \$HOME/apu/out/$2.ko)\" = \"\$(size \$HOME/k${LV#-}/modules$LV/spmlog.ko)\" ] || { echo 'struct module has a wrong size'; exit 1; }
		nm -u \$HOME/apu/out/$2.ko | awk '{print \$2}' > \$HOME/apu/out/needs-$2
	"
	awk '
		NR == FNR { if ($1 != "") need["__ksymtab_" $1] = $1; next }
		NF == 3 && ($3 in need) { delete need[$3] }
		END { bad = 0; for (k in need) { print "not exported by this kernel: " need[k]; bad = 1 }; exit bad }
	' "$A/out/needs-$2" /proc/kallsyms
	ls -l "$A/out/$2.ko"
}
[ $# -gt 0 ] || set -- warm driver
for p in "$@"; do case $p in warm) one warm apuwarm ;; driver) one driver mtk_apu ;; sim) one sim fake_apu ;; *) sed -n 2p "$0"; exit 2 ;; esac; done
