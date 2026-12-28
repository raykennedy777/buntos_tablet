#!/bin/bash
# make.sh: the Android folder ~/buntos-build/apu/root for the stock NPU libraries, and our programs in it. Without sudo. It only reads
# ~/buntos-build/{android,teeiroot} (see fingerprint/runtime/make.sh for teeiroot). The stock files belong to MediaTek and Lenovo: not in git.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd) W=$HOME/buntos-build A=$HOME/buntos-build/apu R=$HOME/buntos-build/apu/root
rm -rf "$A/user"; mkdir -p "$A/user/apu" "$A/user/fingerprint" "$R"/{system/{bin,lib64},vendor/lib64,data/local/tmp,dev,proc,sys,tmp}
cp -r "$here" "$A/user/apu/user"; cp -r "$here/../../fingerprint/user" "$A/user/fingerprint/"
"$W/k5/userchroot.sh" "make -s -C \$HOME/apu/user/apu/user CC=gcc-14 BIONIC=\$HOME/teeiroot/system/lib64"
cp -L "$W/teeiroot/system/bin/linker64" "$R/system/bin/"
for l in ld-android libbase libc++ libc libcutils libdl liblog libm libutils libprocessgroup libcgrouprc; do cp -L "$W/teeiroot/system/lib64/$l.so" "$R/system/lib64/"; done
for l in libapu_mdw libapu_mdw_batch mt6897/libnir_neon_driver mt6897/libneuron_runtime mt6897/libneuron_runtime.7 mt6897/libneuron_adapter_mgvi; do cp -L "$W/android/vendor/lib64/$l.so" "$R/vendor/lib64/"; done
# The adapter stops without the libraries of the MVPU, also when it compiles for the MDLA only. libs.py brings what they need
cp -L "$W"/android/vendor/lib64/libmvpu*.so "$R/vendor/lib64/"
python3 -I "$here/../../fingerprint/runtime/libs.py" "$R" "$W/teeiroot/system/lib64" "$W/android/vendor/lib64" "$R"/vendor/lib64/*.so
cp "$A"/user/apu/user/*.so "$R/system/lib64/"; cp "$A/user/apu/user/npu" "$R/system/bin/"
echo "ready: $R"
