#!/bin/sh
# Compressed swap in RAM (zram), used before the swap file of BuntOS. zram-setup.sh install | undo | status
# install and undo need root and only change files. They print the commands that apply the change at once;
# without these it applies at the next start. ROOT=<folder> works in a copy, for a test.
#   install  /etc/systemd/zram-generator.conf (zstd, half of the RAM, 6 GiB at most) and
#            /etc/sysctl.d/90-buntos-zram.conf. Files that were there go to /var/lib/buntos-zram.
#            Needs the package systemd-zram-generator. This script never runs apt.
#   undo     puts the files back as they were. A zram swap in use stays until the next start. The package has its
#            own default (zram of 4 GiB at most, no look at the kernel), so remove the package too for no zram.
# Order: first a kernel with zram, then the package, then this. With the package alone, a kernel without zram can
# wait 90 s for /dev/zram0 at each start; the file from here makes no device on such a kernel.
# /swap/swapfile (swap-swapfile.swap) stays: it has a negative priority, so it is used when zram is full.
set -e
R=${ROOT:-}; S=$R/var/lib/buntos-zram; G=etc/systemd/zram-generator.conf; C=etc/sysctl.d/90-buntos-zram.conf
M='# Made by speed/zram-setup.sh. Undo: zram-setup.sh undo'
root() { [ -n "$R" ] || [ "$(id -u)" = 0 ] || { echo "needs root" >&2; exit 1; }; }
gen() { [ -x "$R/usr/lib/systemd/system-generators/zram-generator" ]; }
put() { mkdir -p "$(dirname "$R/$1")"; cat > "$R/$1.new"; chmod 644 "$R/$1.new"; mv "$R/$1.new" "$R/$1"; }
kernel() {
	k=$(uname -r); c=$({ zcat "$R/proc/config.gz" || cat "$R/boot/config-$k" || cat "$R/usr/lib/modules/$k/config"; } 2>/dev/null) || true
	if [ -z "$c" ]; then echo "WARNING: cannot read the kernel configuration, zram not checked"
	elif ! echo "$c" | grep -q '^CONFIG_ZRAM=[ym]'; then
		echo "WARNING: this kernel has no zram. There will be no zram swap, and vm.swappiness = 100 makes more use of the swap file."
	elif ! echo "$c" | grep -q '^CONFIG_ZRAM_BACKEND_ZSTD=y'; then echo "WARNING: zram of this kernel has no zstd. It will use its default compression."
	else echo "kernel: zram with zstd"; fi
	if grep -qs Y "$R/sys/module/zswap/parameters/enabled"; then echo "WARNING: zswap is on. It compresses the same pages before zram does."; fi
}
case $1 in
install)
	root
	gen || { echo "systemd-zram-generator is missing. Look first at what it changes: apt-get -s install systemd-zram-generator" >&2; exit 1; }
	kernel
	if [ ! -d "$S" ]; then
		rm -rf "$S.new"; mkdir -p "$S.new"
		for f in $G $C; do
			if [ -e "$R/$f" ] || [ -L "$R/$f" ]; then cp -a "$R/$f" "$S.new/"; fi
		done
		mv "$S.new" "$S"
	fi
	put $G <<-E
		$M
		# 1 if the running kernel has zram. A size of 0 makes no device, so an older kernel starts without a wait.
		set!zram = modprobe -q zram && echo 1 || echo 0

		[zram0]
		zram-size = min(ram / 2, 6144) * zram
		compression-algorithm = zstd
		swap-priority = 100
	E
	put $C <<-E
		$M
		# Swap in RAM is cheap: read single pages, use it early, and do not reclaim more after fragmentation.
		vm.page-cluster = 0
		vm.swappiness = 100
		vm.watermark_boost_factor = 0
	E
	echo "installed; it starts with the next start of the tablet. At once (moves swapped pages back if zram is in use):"
	echo "  systemctl daemon-reload && systemctl restart systemd-zram-setup@zram0.service && sysctl -p /$C";;
undo)
	root
	[ -d "$S" ] || { echo "nothing to undo: no $S" >&2; exit 1; }
	for f in $G $C; do
		b=$S/$(basename "$f")
		rm -f "$R/$f"
		if [ -e "$b" ] || [ -L "$b" ]; then mkdir -p "$(dirname "$R/$f")"; cp -a "$b" "$R/$f"; fi
	done
	rm -rf "$S"
	echo "undone; a zram swap in use and the vm.* values stay until the next start. To end the swap at once (needs free memory):"
	echo "  systemctl stop dev-zram0.swap && systemctl daemon-reload"
	if gen; then echo "The package is still there and makes its own zram at the next start. Without it: apt-get -s remove systemd-zram-generator"; fi;;
status)
	if [ -d "$S" ]; then echo "installed by this script"; else echo "not installed by this script"; fi
	if gen; then echo "package: systemd-zram-generator is there"; else echo "package: systemd-zram-generator is missing"; fi
	kernel
	for f in page-cluster swappiness watermark_boost_factor; do echo "vm.$f = $(cat "$R/proc/sys/vm/$f" 2>/dev/null || echo '?')"; done
	cat "$R/proc/swaps" 2>/dev/null || true
	z=$R/sys/block/zram0
	if [ -e "$z/mm_stat" ]; then
		echo "compression: $(cat "$z/comp_algorithm")"
		awk '{printf "zram0: %d MB of data in %d MB of RAM\n", $1 / 1048576, $3 / 1048576}' "$z/mm_stat"
	fi;;
*) sed -n 2,14p "$0"; exit 1;;
esac
