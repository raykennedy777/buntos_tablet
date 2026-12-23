#!/bin/bash
# Run only with the owner present and fpd stopped. No changes to the installed
# runtime. All three bind mounts disappear with this private mount namespace.
set -eu
case ${3-} in '') set -- "$@" probe.py --attended ;; save|open|refused) set -- "$1" "$2" check.py "$3" ;; *) set -- ;; esac
if [ "$#" != 4 ] || [ "$1" != --attended ] || [ "$EUID" != 0 ]; then
    echo "Requires root, --attended and the prepared extra directory; then nothing, save, open or refused." >&2
    exit 1
fi
cd "$(dirname "$(readlink -f "$0")")"
exec unshare --mount --propagation private /bin/bash -eu -c '
    D=$1
    R=/var/lib/tb375fc-fp/root
    T=$(mktemp -d /run/fp-probe.XXXXXXXX)
    trap '\''rm -rf "$T"'\'' EXIT
    for part in system/lib64 vendor/lib64 vendor/bin; do
        mkdir -p "$T/$part"
        cp -a "$R/$part/." "$T/$part/"
        cp -a --no-preserve=ownership --update=none-fail "$D/$part/." "$T/$part/"
        mount --bind "$T/$part" "$R/$part"
        mount -o remount,bind,ro "$R/$part"
    done
    /usr/bin/python3 -I "$2" "$3"
' _ "$2" "$3" "$4"
