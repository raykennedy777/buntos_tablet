#!/bin/bash
# porch.sh "<arguments of porch>" ["<arguments>" ...]: root on the tablet. Runs porch on the second console, once for each
# argument, and goes back to the desktop. Beside this file: porch, second-console.sh, second-console.toml.
D=$(dirname "$(readlink -f "$0")") H=/run/porch-holder
printf '#!/bin/sh\nexec sleep 600\n' >$H; chmod 755 $H
bash "$D/second-console.sh" start $H "${LIMIT:-110}" >/dev/null || exit 1
trap 'bash "$D/second-console.sh" stop' EXIT
[ "$(cat /sys/class/tty/tty0/active)" = tty3 ] || { echo "console 3 is not active"; exit 1; }
sleep 1
for a in "$@"; do echo "== $a"; timeout -s TERM "${LIMIT:-110}" "$D/porch" $a; echo "exit $?"; done
dmesg | tail -5 | cut -c1-200
