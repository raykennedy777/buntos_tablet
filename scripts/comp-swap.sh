#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Replaces only the compositor on the tablet. As root: comp-swap.sh <new bunt-comp> <name for the old one>
# The old file goes to /var/lib/comp-old/bunt-comp-<name>. The new one starts with the next login.
set -euo pipefail
new=$1 old=/var/lib/comp-old/bunt-comp-$2 bin=/usr/bin/bunt-comp
[ -x "$new" ] || { echo "$new is not a program"; exit 1; }
if ldd "$new" | grep "not found"; then exit 1; fi
if cmp -s "$new" $bin; then echo "already installed"; exit 0; fi
[ ! -e "$old" ] || cmp -s $bin "$old" || { echo "$old exists and is a different file"; exit 1; }
mkdir -p /var/lib/comp-old
cp -a $bin "$old"
# A new file in its place: the running compositor keeps the old one
install -m 755 "$new" $bin.new
sync $bin.new
mv $bin.new $bin
md5sum $bin "$old"
