#!/bin/bash
# window.sh --attended OUT: run window.py with the test build of kmd.c and the new sensor program.
# Only with the owner present, and with tb375fc-fp and tb375fc-keyring stopped. It works over the
# installed keyring link. No change to it: the two files are there only for this process.
set -eu
O=${2-}
if [ "$#" != 2 ] || [ "$1" != --attended ] || [ "$EUID" != 0 ] || [ ! -s "$O/libkmd.so" ] || [ ! -s "$O/login/fphal" ]; then
    echo "Requires root, --attended and the output folder of make all login." >&2
    exit 1
fi
cd "$(dirname "$(readlink -f "$0")")"
exec unshare --mount --propagation private /bin/bash -eu -c '
    R=/var/lib/tb375fc-fp/root
    T=$(mktemp -d /run/fp-window.XXXXXXXX)
    trap '\''umount "$R/system/lib64/libkmd.so" "$R/vendor/bin/fphal" 2>/dev/null; rm -rf "$T"'\'' EXIT
    install -m755 "$1/libkmd.so" "$1/login/fphal" "$T/"
    chmod 755 "$T"
    mount --bind "$T/libkmd.so" "$R/system/lib64/libkmd.so"
    mount --bind "$T/fphal" "$R/vendor/bin/fphal"
    /usr/bin/python3 -I window.py
' _ "$O"
