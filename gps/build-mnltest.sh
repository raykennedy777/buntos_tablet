#!/bin/bash
# Build mnltest and gpsmnl, and stage a minimal isolated bionic root in ~/buntos-build/gps/mnlroot
# Never modifies ~/buntos-build/android or ~/buntos-build/teeiroot.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
W="$HOME/buntos-build"
OUT="$W/gps/user"
ROOT="$W/gps/mnlroot"

mkdir -p "$OUT"
cp "$HERE"/user/*.h "$HERE"/user/*.c "$HERE/user/Makefile" "$OUT/"

echo "=== Building mnltest and gpsmnl (bionic arm64 PIE) ==="
"$W/k5/userchroot.sh" "make -C \$HOME/gps/user CC=gcc-14 BIONIC=\$HOME/teeiroot/system/lib64 clean all"

echo "=== Staging isolated bionic root in $ROOT ==="
rm -rf "$ROOT"
mkdir -p "$ROOT/system/bin" "$ROOT/system/lib64" \
         "$ROOT/vendor/lib64/mt6897" "$ROOT/vendor/etc" \
         "$ROOT/data/vendor/gps" "$ROOT/dev"

cp "$W/teeiroot/system/bin/linker64" "$ROOT/system/bin/"
for lib in libc.so libm.so libdl.so libc++.so; do
	cp "$W/teeiroot/system/lib64/$lib" "$ROOT/system/lib64/"
done
cp "$W/android/vendor/lib64/mt6897/libmnl.so" "$ROOT/vendor/lib64/mt6897/"
cp "$W/android/vendor/etc/MNL_Config.xml" "$ROOT/vendor/etc/"
cp "$OUT/mnltest" "$OUT/gpsmnl" "$ROOT/system/bin/"
chmod 755 "$ROOT/system/bin/mnltest" "$ROOT/system/bin/gpsmnl" "$ROOT/system/bin/linker64"

echo "=== Built and staged cleanly ==="
ls -lh "$ROOT/system/bin/mnltest" "$ROOT/vendor/lib64/mt6897/libmnl.so"
