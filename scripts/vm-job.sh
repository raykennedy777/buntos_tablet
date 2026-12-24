#!/bin/bash
# vm-job.sh <job> '<command>': on the Mac, run a command in the build VM with a private, writable view of the kernel
# tree and its build output (overlay on ~/buntos-build/tb375fc, same path, so nothing builds again without need).
# Jobs do not see each other's changes, and the real tree stays as it is. Stdin goes to the command.
#   vm-job.sh camera 'patch -p1 -d $K' <my.patch
#   vm-job.sh camera '$MK drivers/media/i2c/ov13b10.ko'	(also: a folder/, a .o, a .dtb, or M=<folder> modules)
# $K source, $KO output, $J private folder of the job, $MK make with the right arguments. One command at a time per job.
# Not for a full kernel build (vmlinux, all modules): the disk of the VM is too small for more than one.
# Start again from a clean tree: vm-job.sh <job> --reset
[[ $1 =~ ^[a-z0-9-]+$ && -n $2 ]] || { sed -n '2,10s/^# \{0,1\}//p' "$0"; exit 1; }
exec limactl shell --workdir /home/raykennedy.guest buntos-dev bash -c '
B=$HOME/buntos-build/tb375fc J=$HOME/buntos-build/jobs/$1
mkdir -p "$J/up" "$J/work"; exec 9>"$J/lock"; flock 9
if [ "$2" = --reset ]; then sudo rm -rf "$J/up" "$J/work"; echo "$1 is clean"; exit; fi
[ "$(df --output=avail -BG "$HOME" | tail -1 | tr -dc 0-9)" -ge 4 ] || { echo "less than 4 GB free in the VM" >&2; exit 1; }
exec sudo unshare -m bash -c "
mount --make-rprivate / && mount -t overlay overlay -o lowerdir=$B,upperdir=$J/up,workdir=$J/work $B || exit 1
exec setpriv --reuid=$(id -u) --regid=$(id -g) --init-groups env HOME=$HOME USER=$USER PATH=$PATH:/usr/sbin J=$J K=$B/linux-7.2.12-tb375fc KO=$B/out \
	MK=\"make -C $B/linux-7.2.12-tb375fc O=$B/out ARCH=arm64 LOCALVERSION=-$(cat "$B/kernel-build") -j3\" nice bash -c \"\$1\"" x "$2"
' x "$1" "$2"
