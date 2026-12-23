#!/bin/sh
# Mount options for the btrfs of / and /home: compress=zstd:1 and noatime. btrfs-tune.sh check | install | apply | undo
# check needs no root and changes nothing. install and undo need root and only change files; they print the commands
# that act at once. ROOT=<folder> works in a copy, for a test (apply then remounts <folder> and <folder>/home).
#   install  a boot service, buntos-btrfs-tune.service, and a copy of this script that it runs with "apply"
#   apply    remounts / and /home with the options that are missing. A compress option of yours stays as it is.
#   undo     removes both files. The options stay until the next start.
# Not in /etc/fstab: BuntOS has none. The initramfs mounts / and /home (rootflags=subvol=... for both) before systemd
# runs. A line for / would only be read by systemd-remount-fs, a line for /home by nobody, and a bad line can stop the
# start. If this service fails, the tablet starts as before. An fstab that is there stays as it is; this runs after it.
# After "apt-guard rollback" the root is the snapshot: from before the install, it has no service and no options.
# What it gives (the gain in speed is small; it is about space and writes to the flash):
#   compress=zstd:1  acts on the whole file system, for new writes only. BuntOS does not compress its image, so old
#                    files stay as they are until apt or an app writes them again. Do not run "btrfs filesystem
#                    defragment" for them: that ends the sharing with the snapshots and needs the space twice.
#                    Test on a PC: GTK, Mesa and LLVM take 95 MB in place of 201 MB, and a cold read of them took
#                    1.6 times as long on a very fast disk. Not measured on the tablet, where the UFS is slower.
#   noatime          acts on one mount, so / and /home each need it. Without it, the first read of a file after a
#                    change, and one read a day, write the inode again, and the snapshots keep the old block
#                    (test: 12 MB of metadata for one read of 30000 small files after a snapshot; 0 with noatime).
#                    Cost: the cleaning of /var/tmp (30 days) no longer sees that a file was only read.
#   discard=async    is not set here. It is the default of btrfs on flash since Linux 6.2, and the tablet has it.
set -e
R=${ROOT:-}; N=buntos-btrfs-tune; B=$R/usr/local/sbin/$N; D=$R/etc/systemd/system; U=$D/$N.service
L=$D/multi-user.target.wants/$N.service; M='Made by speed/btrfs-tune.sh'
root() { [ -n "$R" ] || [ "$(id -u)" = 0 ] || { echo "needs root" >&2; exit 1; }; }
opts() { findmnt -n -t btrfs -o OPTIONS --mountpoint "$1" | tail -n 1; }
missing() {
	w=
	case ,$1, in *,noatime,*) ;; *) w=noatime;; esac
	case ,$1, in *,compress*|*,nodatacow,*) ;; *) w=${w:+$w,}compress=zstd:1;; esac
	echo "$w"
}
case $1 in
check)
	for m in / /home; do
		o=$(opts "$R$m")
		if [ -z "$o" ]; then echo "$m: not a btrfs mount of its own"; continue; fi
		w=$(missing "$o"); echo "$m: $o"; echo "  missing: ${w:-nothing}"
		case ,$o, in *,discard*) ;; *) echo "  no discard: the weekly fstrim.timer does that work, if it is on";; esac
	done
	f=$(grep -sE '^[[:space:]]*[^#[:space:]]+[[:space:]]+/(home)?[[:space:]]' "$R/etc/fstab" || true)
	echo "/etc/fstab: ${f:-no line for / or /home}"
	if [ -e "$U" ]; then echo "service: installed"; else echo "service: not installed"; fi
	[ -n "$R" ] || [ ! -e "$U" ] || systemctl show -p ActiveState -p Result $N.service;;
install)
	root
	for f in "$B" "$U"; do
		[ ! -e "$f" ] || grep -qF "$M" "$f" || { echo "$f is not from this script, nothing changed" >&2; exit 1; }
	done
	mkdir -p "$(dirname "$B")" "$(dirname "$L")"
	{ sed 1q "$0"; echo "# $M, a copy. Undo: btrfs-tune.sh undo"; sed 1d "$0"; } > "$B.new"; chmod 755 "$B.new"; mv "$B.new" "$B"
	# No sandbox options here: they give the service its own mounts, and noatime would not reach the real ones.
	cat > "$U.new" <<-E
		# $M. Undo: btrfs-tune.sh undo
		[Unit]
		Description=Mount options for btrfs (compress, noatime)
		After=local-fs.target systemd-remount-fs.service buntos-home.service

		[Service]
		Type=oneshot
		RemainAfterExit=yes
		ExecStart=/usr/local/sbin/$N apply

		[Install]
		WantedBy=multi-user.target
	E
	chmod 644 "$U.new"; mv "$U.new" "$U"; ln -sfn ../$N.service "$L"
	echo "installed; it starts with the next start of the tablet. At once:"
	echo "  systemctl daemon-reload && systemctl start $N.service && btrfs-tune.sh check";;
apply)
	root; e=0
	for m in / /home; do
		o=$(opts "$R$m"); w=$(missing "$o")
		case ,$o, in ,,) continue;; *,ro,*) echo "$m is read-only, left alone"; continue;; esac
		[ -n "$w" ] || continue
		# Keep the options of the mount as it is now; do not take any from fstab.
		if mount --options-source mtab -o "remount,$w" "$R$m"; then echo "$m: added $w"; else e=1; fi
	done
	exit $e;;
undo)
	root
	[ -e "$U" ] || [ -e "$B" ] || { echo "nothing to undo: no $U" >&2; exit 1; }
	for f in "$B" "$U"; do
		[ ! -e "$f" ] || grep -qF "$M" "$f" || { echo "$f is not from this script, nothing changed" >&2; exit 1; }
	done
	rm -f "$L" "$U" "$B"
	echo "undone; the options stay until the next start, and compressed files stay readable. To end the options at once:"
	echo "  systemctl daemon-reload; mount -o remount,atime,relatime,compress=no /; mount -o remount,atime,relatime /home";;
*) sed -n 2,22p "$0"; exit 1;;
esac
