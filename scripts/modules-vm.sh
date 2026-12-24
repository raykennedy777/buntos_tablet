#!/bin/bash
# modules-vm.sh <n>: in the build VM, build our own modules for kernel 7.2.12-tb375fc-<n>, against the kernel
# tree that made it. The last kernel build must be <n>. Results: ~/buntos-build/modules-<n>/*.ko, without debug information.
# Better than a build on the tablet: right configuration, right compiler, and an unknown symbol stops the build.
set -e -o pipefail
[[ $1 =~ ^[0-9]+$ ]] || { sed -n '2,4s/^# //p' "$0"; exit 1; }
R=$(dirname "$(dirname "$(readlink -f "$0")")"); B=~/buntos-build/tb375fc; K=$B/linux-7.2.12-tb375fc KO=$B/out REL=7.2.12-tb375fc-$1
[ "$(cat $KO/include/config/kernel.release)" = "$REL" ] || { echo "the last kernel build is $(cat $KO/include/config/kernel.release), not $REL" >&2; exit 1; }
O=~/buntos-build/modules-$1; rm -rf "$O"; mkdir -p "$O/build"
size() { readelf -SW "$1" | awk '/ .gnu.linkonce.this_module/ { print $(NF-5) }'; }
want=$(size "$(find $B/modules/lib/modules/$REL -name zram.ko)")
X=
for m in fingerprint/kernel/{ffa,hw,isee,gf} sleep/{spmlog,stocksleep,clkoff,idmap,lpmset} scripts/reset-test/{ufshold,wdtreset,restartlog}; do
	[ -d "$R/$m" ] || continue
	D=$O/build/$(basename $m); cp -r "$R/$m" "$D"
	[ ! -f "$D/tb375fc_fp_hw.dtso" ] || gcc-14 -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp -I$K/include \
		-I$K/arch/arm64/boot/dts/mediatek "$D/tb375fc_fp_hw.dtso" | dtc -q -I dts -O dtb -o "$D/fp.dtbo" -
	make -C $K O=$KO ARCH=arm64 LOCALVERSION=-$1 M="$D" KBUILD_EXTRA_SYMBOLS="$X" -j6 modules >"$D.log" 2>&1 || { tail -20 "$D.log"; exit 1; }
	[ ! -s "$D/Module.symvers" ] || X="$X $D/Module.symvers"
	for f in "$D"/*.ko; do
		strip -g -o "$O/${f##*/}" "$f"
		[ "$(modinfo -F vermagic "$f" | cut -d' ' -f1)" = "$REL" ] && [ "$(size "$O/${f##*/}")" = "$want" ] || { echo "$f does not fit $REL" >&2; exit 1; }
	done
done
cd "$O"; sha256sum *.ko | tee SHA256SUMS
