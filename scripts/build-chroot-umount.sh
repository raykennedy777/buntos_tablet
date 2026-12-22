#!/bin/bash
# Release the mounts of in.sh. Run this before you move or delete ~/buntos-build.
W=$HOME/buntos-build; for m in $(awk -v r="$W/root" 'index($2, r "/") == 1 {print $2}' /proc/mounts | sort -r); do sudo umount $m; done
grep -c "$W/root" /proc/mounts
