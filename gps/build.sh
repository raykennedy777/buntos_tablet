#!/bin/bash
# Build tb375fc_gps_hw.ko and mtk_gps_dl.ko for the running kernel (7.2.12-tb375fc-21)
# inside ~/buntos-build/gps/ without modifying any shared build trees.
set -euo pipefail

REPO_DIR="$(cd "$(dirname "$0")/.." && pwd)"
W="$HOME/buntos-build"
G="$W/gps"
KREL="$(uname -r)"
LOCALVER="${KREL#7.2.12-tb375fc}"

mkdir -p "$G/hw" "$G/driver" "$G/out"

if [ ! -f "$G/kout/include/generated/utsrelease.h" ] || \
   ! grep -q "\"$KREL\"" "$G/kout/include/generated/utsrelease.h"; then
	echo "Preparing isolated kernel build output for $KREL in $G/kout ..."
	zcat /proc/config.gz > "$G/config$LOCALVER"
	"$W/k5/userchroot.sh" "
		set -e
		K=\$HOME/kbuild/tb375fc
		O=\$HOME/gps/kout
		[ -d \$O ] || cp -a --reflink=auto \$K/out \$O
		cp \$HOME/gps/config$LOCALVER \$O/.config
		make -s -C \$K/linux-7.2.12-tb375fc O=\$O ARCH=arm64 CC=gcc-14 LOCALVERSION=$LOCALVER olddefconfig
		make -s -j6 -C \$K/linux-7.2.12-tb375fc O=\$O ARCH=arm64 CC=gcc-14 LOCALVERSION=$LOCALVER prepare0
	"
fi

rm -rf "$G/hw" "$G/driver"
cp -a "$REPO_DIR/gps/hw" "$G/hw"
cp -a "$REPO_DIR/gps/driver" "$G/driver"

"$W/k5/userchroot.sh" "
	set -e
	K=\$HOME/kbuild/tb375fc/linux-7.2.12-tb375fc
	O=\$HOME/gps/kout

	echo '=== Compiling GPS DT overlay ==='
	cpp -nostdinc -undef -x assembler-with-cpp \$HOME/gps/hw/tb375fc_gps_hw.dtso | \
		dtc -@ -I dts -O dtb -o \$HOME/gps/hw/gps.dtbo -

	echo '=== Building tb375fc_gps_hw.ko ==='
	make -C \$K O=\$O ARCH=arm64 CC=gcc-14 LOCALVERSION=$LOCALVER \
		M=\$HOME/gps/hw W=1 KBUILD_MODPOST_WARN=1 modules

	echo '=== Building mtk_gps_dl.ko ==='
	make -C \$K O=\$O ARCH=arm64 CC=gcc-14 LOCALVERSION=$LOCALVER \
		M=\$HOME/gps/driver W=1 KBUILD_MODPOST_WARN=1 modules

	cp \$HOME/gps/hw/tb375fc_gps_hw.ko \$HOME/gps/out/
	cp \$HOME/gps/driver/mtk_gps_dl.ko \$HOME/gps/out/
	strip -g \$HOME/gps/out/tb375fc_gps_hw.ko \$HOME/gps/out/mtk_gps_dl.ko

	echo '=== Module metadata & struct module size check ==='
	for m in \$HOME/gps/out/tb375fc_gps_hw.ko \$HOME/gps/out/mtk_gps_dl.ko; do
		echo \"-- \$(basename \$m) --\"
		modinfo -F vermagic \$m
		readelf -SW \$m | awk '/ \\.gnu\\.linkonce\\.this_module /{print \"  struct module size:\", \$(NF-5)}'
	done
	REF=\$HOME/k21/modules-21/spmlog.ko
	if [ -f \$REF ]; then
		readelf -SW \$REF | awk '/ \\.gnu\\.linkonce\\.this_module /{print \"  ref spmlog.ko size:\", \$(NF-5)}'
	fi
"

echo "=== Checking every unresolved symbol against /proc/kallsyms ==="
MISSING=0
for m in "$G/out/tb375fc_gps_hw.ko" "$G/out/mtk_gps_dl.ko"; do
	echo "-- $(basename "$m") --"
	if ! awk '
		NR == FNR { if ($2 != "") need[$2] = 1; next }
		$2 ~ /^[TtRrDdBbWw]$/ && ($3 in need) { delete need[$3] }
		END {
			bad = 0
			for (s in need) { print "  MISSING SYMBOL: " s; bad = 1 }
			exit bad
		}
	' <("$W/k5/userchroot.sh" "nm -u \$HOME/gps/out/$(basename "$m")") /proc/kallsyms; then
		MISSING=1
	fi
done

if [ "$MISSING" -ne 0 ]; then
	echo "ERROR: unresolved symbols missing from /proc/kallsyms!" >&2
	exit 1
fi
echo "OK: all unresolved symbols verified in /proc/kallsyms."
ls -lh "$G/out/tb375fc_gps_hw.ko" "$G/out/mtk_gps_dl.ko"
