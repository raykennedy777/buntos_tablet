#!/bin/bash
# Collect only the additions to the fingerprint chroot, from local build inputs.
# No sudo, partition reads or sensor access. Never put the output in the repo.
set -eu
umask 077
cd "$(dirname "$(readlink -f "$0")")"
B=$HOME/buntos-build
V=$B/android/vendor
K=android.hardware.security.keymint@3.0-service.beanpod
O=$B/out/keyring
if [ -e "$O/extra" ]; then
    echo "Move the previous out/keyring/extra aside before preparing another." >&2
    exit 1
fi
T=$(mktemp -d -p "$B")
trap 'chmod -R u+w "$T"; rm -rf "$T"' EXIT
D=$T/extra
mkdir -p "$D"/{system/lib64,vendor/lib64,vendor/bin/hw}
python3 -I ../runtime/vendor_boot.py "$B/img/vendor_boot_a.img" "$T" >/dev/null
# The recovery archive has trailing padding. Only the libraries are needed.
(cd "$T"; lz4 -dcq rd0 | cpio -idm --quiet 'system/lib64/*' 2>/dev/null) || true
test -s "$T/system/lib64/libcrypto.so"
# The runtime already supplies the empty libhardware.so for this HAL.
cp "$B/out/fingerprint/user/libhardware.so" "$T/system/lib64/"
report=$(python3 -I ../runtime/libs.py "$D" "$T/system/lib64" "$V/lib64" "$V/bin/hw/$K")
echo "$report"
[[ "$report" == *"missing {}" ]] || exit 1
rm "$D/system/lib64/libhardware.so"
for f in "$D"/*/lib64/*; do
    stock="$B/teeiroot/${f#"$D"/}"
    if [ -e "$stock" ]; then
        cmp -s "$stock" "$f" || { echo "Mismatched runtime library" >&2; exit 1; }
        rm "$f"
    fi
done
install -m755 "$V/bin/hw/$K" "$D/vendor/bin/hw/"
install -m755 "$O/fp-probe" "$D/vendor/bin/"
install -m755 "$O"/lib{kmshim,kmd}.so "$D/system/lib64/"
# Inside the chroot the unprivileged helpers must be able to traverse these.
chmod 755 "$D"/{system/lib64,vendor/lib64,vendor/bin,vendor/bin/hw}
chmod 644 "$D"/*/lib64/*.so
mv -T "$D" "$O/extra"
