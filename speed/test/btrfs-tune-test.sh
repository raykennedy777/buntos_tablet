#!/bin/sh
# Test of btrfs-tune.sh in a temporary folder. As root and with btrfs-progs it also mounts a small btrfs image with the
# subvolumes of BuntOS and checks the options in /proc/self/mounts; without them it says that it skips this part.
set -e
B=$(dirname "$(readlink -f "$0")")/../btrfs-tune.sh; T=$(mktemp -d); l=
clean() { umount "$T/m/home" "$T/m" 2>/dev/null || true; [ -z "$l" ] || losetup -d "$l"; rm -rf "$T"; }
trap clean EXIT
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; exit 1; fi; }
list() { (cd "$1" && find . \( -type f -o -type l \) -printf '%p %m %l\n' | sort; find . -type f | sort | xargs cat | cksum); }
export ROOT="$T/r"; u=$ROOT/etc/systemd/system/buntos-btrfs-tune.service; s=$ROOT/usr/local/sbin/buntos-btrfs-tune
mkdir -p "$ROOT/etc"
printf '# my file\nUUID=1-2\t/\tbtrfs\tdefaults,subvol=x\t0 1\nLABEL=h /home btrfs relatime,compress=lzo 0 0\n/dev/sdz1 /mnt ext4 nofail 0 2' > "$ROOT/etc/fstab"
list "$ROOT" > "$T/before"
if "$B" undo > "$T/out" 2>&1; then exit 1; fi; ok "undo without an install fails" "grep -q 'nothing to undo' $T/out"
"$B" check > "$T/out"; ok "check shows the fstab lines and changes nothing" "grep -q UUID=1-2 $T/out && grep -q LABEL=h $T/out && ! grep -q sdz1 $T/out && list $ROOT | cmp - $T/before"
"$B" install > /dev/null; list "$ROOT" > "$T/one"; "$B" install > /dev/null
ok "a second install changes nothing" "list $ROOT | cmp - $T/one"
ok "unit, link and helper are there" "[ -e $ROOT/etc/systemd/system/multi-user.target.wants/buntos-btrfs-tune.service ] && [ -x $s ] && sh -n $s"
if command -v systemd-analyze > /dev/null; then
	sed "s|/usr/local/sbin/|$ROOT/usr/local/sbin/|" "$u" > "$T/t.service"
	ok "systemd accepts the unit" "[ -z \"\$(systemd-analyze verify --man=no $T/t.service 2>&1 | grep -F t.service)\" ]"
else echo "skip systemd-analyze is missing"; fi
"$B" undo > /dev/null; ok "undo leaves only what was there" "list $ROOT | cmp - $T/before"
echo mine > "$u"; if "$B" install > /dev/null 2>&1; then exit 1; fi; if "$B" undo > /dev/null 2>&1; then exit 1; fi
ok "a unit of somebody else stays" "grep -qx mine $u && [ ! -e $s ]"

if [ "$(id -u)" != 0 ] || ! command -v mkfs.btrfs > /dev/null; then echo "skip the mount test needs root and btrfs-progs"; echo "all passed"; exit 0; fi
truncate -s 256M "$T/i"; mkfs.btrfs -q "$T/i"; mkdir "$T/m"; l=$(losetup -f --show "$T/i")
mount "$l" "$T/m"; btrfs -q subvolume create "$T/m/buntos-full"; btrfs -q subvolume create "$T/m/@home"; mkdir "$T/m/buntos-full/home"; umount "$T/m"
export ROOT="$T/m"
both() { umount "$T/m/home" "$T/m" 2>/dev/null || true; mount -o "${1}subvol=buntos-full" "$l" "$T/m"; mount -o "${1}subvol=@home" "$l" "$T/m/home"; }
has() { [ "$(grep -c "^$l $T/m$1 btrfs.*[ ,]$2[ ,]" /proc/self/mounts)" = "${3:-1}" ]; }
both ""
"$B" check > "$T/out"; ok "check finds what is missing on both" "[ \$(grep -c 'missing: noatime,compress=zstd:1' $T/out) = 2 ]"
ok "fresh mount: relatime, and discard=async by itself if the device can" "has '' relatime && { has '' discard=async || [ \$(cat /sys/block/${l#/dev/}/queue/discard_max_bytes) = 0 ]; }"
# A wrong fstab must not leak into the remount.
echo "/dev/nonsense $T/m btrfs subvol=other,compress=lzo,commit=99 0 0" > "$T/fstab"
LIBMOUNT_FSTAB="$T/fstab" "$B" apply > "$T/out"
ok "apply sets both options on / and /home" "has '' noatime && has /home noatime && has '' compress=zstd:1 && has /home compress=zstd:1"
ok "and keeps subvol and rw, and takes nothing from fstab" "has '' subvol=/buntos-full && has /home subvol=/@home && has '' rw && has '' commit=99 0"
"$B" apply > "$T/out"; ok "a second apply does nothing" "[ ! -s $T/out ]"
"$B" check > "$T/out"; ok "check finds nothing missing" "[ \$(grep -c 'missing: nothing' $T/out) = 2 ]"
mount -o remount,atime,relatime,compress=no "$T/m"; mount -o remount,atime,relatime "$T/m/home"
ok "the undo commands bring back the old options" "has '' relatime && has /home relatime && has '' compress=zstd:1 0"
both compress-force=zstd:3,; "$B" apply > /dev/null
ok "a compress option that is there stays" "has '' compress-force=zstd:3 && has /home compress-force=zstd:3 && has /home noatime"
both ro,; "$B" apply > "$T/out"; ok "a read-only mount stays as it is" "has '' ro && has '' relatime && [ \$(grep -c read-only $T/out) = 2 ]"
umount "$T/m/home"; ok "no /home of its own: apply still works" "$B apply > /dev/null"
echo "all passed"
