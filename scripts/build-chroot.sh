#!/bin/bash
# in.sh [root] "command": run in the Debian build chroot (~/buntos-build/root), with
# ~/buntos-build and this checkout of the repo at their own paths. Needs sudo; if sudo asks for a
# password without a terminal, set SUDO_FILE to a file that holds it.
W=$HOME/buntos-build; P=$(dirname "$(dirname "$(readlink -f "$0")")")
U=1000:1000; [ "$1" = root ] && { U=0:0; shift; }
S='W=$1; P=$2; U=$3; shift 3
b() { mkdir -p $W/root$2; mountpoint -q $W/root$2 || { mount --bind $1 $W/root$2; mount --make-private $W/root$2; }; }
mountpoint -q $W/root/proc || mount -t proc proc $W/root/proc
b /dev /dev; b $W $W; b $P $P; cp /etc/resolv.conf $W/root/etc/resolv.conf
exec chroot --userspec=$U $W/root /usr/bin/env -i HOME=$W PATH=/usr/sbin:/usr/bin:/sbin:/bin LANG=C.UTF-8 bash -c "$*"'
if [ -n "$SUDO_FILE" ]; then sudo -S -p '' bash -c "$S" _ $W $P $U "$@" < "$SUDO_FILE"
else sudo bash -c "$S" _ $W $P $U "$@"; fi
