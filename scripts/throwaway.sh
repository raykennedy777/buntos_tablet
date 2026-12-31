#!/bin/bash
# throwaway.sh "command": run it as root in a copy of the build chroot (~/buntos-build/root) that is gone after it.
# This checkout is there at its own path, read-only. For tests that add users and change PAM files.
# The .deb files in ~/buntos-build/throwaway-debs are unpacked in it first. It has no network and sees no
# process and no service of the tablet. Needs sudo; without a terminal, SUDO_FILE is a file with the password.
W=$HOME/buntos-build; P=$(dirname "$(dirname "$(readlink -f "$0")")")
S='W=$1; P=$2; shift 2; set -e
mount --make-rprivate /; T=/run/throwaway; mkdir -p $T; mount -t tmpfs -o size=1G tmpfs $T; mkdir $T/{up,work,root}
mount -t overlay overlay -o lowerdir=$W/root,upperdir=$T/up,workdir=$T/work $T/root; R=$T/root
mount -t proc proc $R/proc; mount -t tmpfs -o mode=755 tmpfs $R/dev; mkdir $R/dev/{pts,shm}
for n in null zero full random urandom tty; do touch $R/dev/$n; mount --bind /dev/$n $R/dev/$n; done
mount -t devpts -o newinstance,ptmxmode=666,mode=620,gid=5 devpts $R/dev/pts; ln -s pts/ptmx $R/dev/ptmx; ln -s /proc/self/fd $R/dev/fd
mount -t tmpfs tmpfs $R/run; mount -t tmpfs -o mode=1777 tmpfs $R/tmp
for d in $W/throwaway-debs/*.deb; do [ -e $d ] && dpkg-deb -x $d $R; done
mkdir -p $R$P; mount --bind $P $R$P; mount -o remount,bind,ro $R$P; touch $R/etc/fp-throwaway
exec chroot $R /usr/bin/env -C "$P" -i HOME=/root PATH=/usr/sbin:/usr/bin:/sbin:/bin LANG=C.UTF-8 bash -c "$*"'
R="unshare --mount --pid --fork --kill-child --ipc --uts --net bash -c"
if [ -n "$SUDO_FILE" ]; then sudo -S -p '' $R "$S" _ $W $P "$@" < "$SUDO_FILE"; else sudo $R "$S" _ $W $P "$@"; fi
