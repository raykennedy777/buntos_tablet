#!/bin/bash
# build.sh: the APU test modules for the running kernel, on the tablet, without sudo. Loads nothing. Output: ~/buntos-build/apu/out
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd) W=$HOME/buntos-build A=$HOME/buntos-build/apu REL=$(uname -r)
LV=${REL#7.2.12-tb375fc}
mkdir -p "$A/out"
# Own kernel output folder: the first time a copy of the one of GPS, which has the config of this kernel
[ -d "$A/kout" ] || cp -a --reflink=auto "$W/gps/kout" "$A/kout"
grep -q "\"$REL\"" "$A/kout/include/generated/utsrelease.h" || { echo "$A/kout is not for $REL: delete it, and make gps/kout again with gps/build.sh"; exit 1; }
rm -rf "$A/warm"; cp -a "$here/warm" "$A/warm"
"$W/k5/userchroot.sh" "
	set -e
	make -s -C \$HOME/kbuild/tb375fc/linux-7.2.12-tb375fc O=\$HOME/apu/kout ARCH=arm64 CC=gcc-14 LOCALVERSION=$LV M=\$HOME/apu/warm W=1 KBUILD_MODPOST_WARN=1 modules
	cp \$HOME/apu/warm/apuwarm.ko \$HOME/apu/out/; strip -g \$HOME/apu/out/apuwarm.ko
	modinfo -F vermagic \$HOME/apu/out/apuwarm.ko
	size() { readelf -SW \$1 | awk '/ \\.gnu\\.linkonce\\.this_module /{print \$(NF-5)}'; }
	[ \"\$(size \$HOME/apu/out/apuwarm.ko)\" = \"\$(size \$HOME/k21/modules-21/spmlog.ko)\" ] || { echo 'struct module has a wrong size'; exit 1; }
	nm -u \$HOME/apu/out/apuwarm.ko | awk '{print \$2}' > \$HOME/apu/out/needs
"
bad=0
while read -r s; do grep -q " __ksymtab_$s\$" /proc/kallsyms || { echo "not exported by this kernel: $s"; bad=1; }; done < "$A/out/needs"
[ $bad = 0 ] && ls -l "$A/out/apuwarm.ko"
