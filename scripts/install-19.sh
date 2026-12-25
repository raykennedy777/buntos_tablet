#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Kernel -19 with the programs that belong to it (sleep with a dock): bunt-comp, bunt-greeter, bunt-lock, charge-sleep. On the tablet as root.
# install-19.sh install <folder: kernel package, modules-19/, d19/, install-kernel.sh> | undo	(undo: the programs only; the kernel: recovery menu)
# The programs count from the next restart. Needs the user's yes.
set -euo pipefail
OLD=/var/lib/comp-old/before-19
declare -A P=([bunt-comp]=/usr/bin/bunt-comp [bunt-greeter]=/usr/bin/bunt-greeter [bunt-lock]=/usr/bin/bunt-lock [charge-sleep]=/usr/libexec/buntos/charge-sleep)
put() { for f in "${!P[@]}"; do install -m755 "$1/$f" "${P[$f]}.new"; mv "${P[$f]}.new" "${P[$f]}"; echo "ok: ${P[$f]}"; done; cp -a /usr/bin/bunt-comp /var/lib/bunt-comp-patch/stock; }
case ${1:-} in
install)
	d=$(readlink -f "$2"); (cd "$d/d19"; sha256sum -c --quiet SHA256SUMS)
	for f in "${!P[@]}"; do [ -x "${P[$f]}" ] || { echo "missing on the tablet: ${P[$f]}"; exit 1; }; done
	for f in bunt-comp bunt-greeter bunt-lock; do ! ldd "$d/d19/$f" | grep "not found" || exit 1; done
	python3 -m py_compile "$d/d19/charge-sleep" 2>/dev/null || bash -n "$d/d19/charge-sleep"; rm -rf "$d/d19/__pycache__"
	bash "$d/install-kernel.sh" 19 "$d"
	[ -d $OLD ] || { mkdir -p $OLD.tmp; for f in "${!P[@]}"; do cp -a "${P[$f]}" $OLD.tmp/$f; done; mv $OLD.tmp $OLD; }
	put "$d/d19"; sync; echo "ready: restart with the user there";;
undo) put $OLD; sync; echo "ready: restart";;
*) sed -n 3,5p "$0"; exit 1;;
esac
