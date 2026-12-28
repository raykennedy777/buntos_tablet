#!/bin/bash
# run.sh [seconds] | run.sh stock 'ARGUMENTS OF npu'...: tests mdw.c in a virtual machine on the tablet, against the simulated NPU of fake.c. No sudo, and nothing is loaded
# on the tablet itself. "stock" runs the stock libraries (apu/user/make.sh) there: the commands are checked and shown, but have no result. Needs QEMU, unpacked (not installed) in ~/buntos-build/apu/qemu/root, and the package of the kernel in kdeb/.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd) W=$HOME/buntos-build Q=$HOME/buntos-build/apu/qemu REL=$(uname -r) S=${1:-20}
"$here/../build.sh" sim
if [ ! -f "$Q/Image-$REL" ]; then	# the kernel in boot.img is packed with lz4 (old format)
	"$W/k5/userchroot.sh" "command -v lz4 >/dev/null" || { echo "lz4 is missing in the build chroot"; exit 1; }
	n=$(od -An -t u4 -j 8 -N 4 "$Q/kdeb/usr/lib/buntos/boot/$REL/boot-dev.img" | tr -d ' ')
	tail -c +4097 "$Q/kdeb/usr/lib/buntos/boot/$REL/boot-dev.img" | head -c "$n" > "$Q/Image.lz4"
	"$W/k5/userchroot.sh" "lz4 -dqf \$HOME/apu/qemu/Image.lz4 \$HOME/apu/qemu/Image-$REL"
	rm "$Q/Image.lz4"
fi
"$W/k5/userchroot.sh" "gcc-14 -O2 -Wall -Wextra -Wno-unused-parameter -static -pthread -I\$HOME/apu/sim -o \$HOME/apu/out/simtest \$HOME/apu/sim/test.c"
rm -rf "$Q/ram"; mkdir -p "$Q/ram"/{bin,proc,sys,dev}
cp /usr/bin/busybox "$W/apu/out/simtest" "$Q/ram/bin/"; cp "$W/apu/out/fake_apu.ko" "$Q/ram/"
for m in system_heap 9pnet 9pnet_virtio netfs 9p; do cp "$(find /lib/modules/"$REL" -name $m.ko)" "$Q/ram/"; done
[ "${1:-}" != stock ] || printf '%s\n' "${@:2}" > "$Q/ram/list"
echo "${ENV:-LOG=4}" > "$Q/ram/env"
cat > "$Q/ram/init" <<'I'
#!/bin/busybox sh
/bin/busybox --install -s /bin; export PATH=/bin
mount -t proc p /proc; mount -t sysfs s /sys; mount -t devtmpfs d /dev
insmod /system_heap.ko
# Control before the module is loaded: this kernel complains about its own first cache (kmem_cache_node), so only new complaints count
for f in /sys/kernel/slab/*/validate; do echo 1 > $f; done
echo "control, without the module: $(dmesg | grep -oE 'BUG [a-z_0-9-]+' | sort -u | tr '\n' ' ')"
dmesg -c >/dev/null
if [ "$what" = stock ]; then
	for m in netfs 9pnet 9pnet_virtio 9p; do insmod /$m.ko; done
	mkdir /a; mount -t 9p -o trans=virtio,version=9p2000.L,msize=512000,ro android /a || exit
	insmod /fake_apu.ko stock=1
	mount --bind /proc /a/proc; mount --bind /sys /a/sys; mount --bind /dev /a/dev; mount -t tmpfs t /a/tmp
	export LD_LIBRARY_PATH=/system/lib64:/vendor/lib64 $(cat /env)
	while read -r l; do echo "=== npu $l"; dmesg -c >/dev/null; chroot /a /system/bin/npu $l 2>&1 | grep -v linkerconfig; dmesg | grep -E "fake|mtk_apu" | cut -c1-330 | head -${show:-40}; done < /list
	echo "memory $(cat /sys/module/fake_apu/parameters/mem_used) MB, faults $(cat /sys/module/fake_apu/parameters/faults), wrong $(cat /sys/module/fake_apu/parameters/bad)"
	rmmod fake_apu; dmesg | grep -A25 -E 'BUG|WARNING|Oops' && echo "THE KERNEL COMPLAINS"
	echo "END OF THE TEST"; poweroff -f
fi
for i in 1 2; do		# also the second load must work
	insmod /fake_apu.ko && simtest $what; echo "exit $?"
	rmmod fake_apu && echo "unloaded"
	[ "$what" = fixed ] || break
done
for f in /sys/kernel/slab/*/validate; do case $f in */kmem_cache_node/*) ;; *) echo 1 > $f ;; esac; done
dmesg | grep "fake: end"
dmesg | grep -A25 -E 'BUG|WARNING|Oops|refcount_t|hung_task|Redzone|Poison' && echo "THE KERNEL COMPLAINS"
echo "END OF THE TEST, taint $(cat /proc/sys/kernel/tainted) (4096: a module from outside)"
poweroff -f
I
chmod +x "$Q/ram/init"
(cd "$Q/ram" && find . | busybox cpio -o -H newc 2>/dev/null | gzip -1) > "$Q/ram.gz"
# The kernel restarts without the device tree of the bootloader: a copy that takes the tree of QEMU. nop in place of the call that joins the trees
[ -f "$Q/Image-qemu-$REL" ] || python3 -I - "$Q/Image-$REL" "$Q/Image-qemu-$REL" <<'P'
import sys, struct
d = bytearray(open(sys.argv[1], 'rb').read()); o = 0x2714e64	# setup_machine_fdt() of kernel -21
assert d[o + 4:o + 12] == bytes.fromhex('f30300aa000200b4'), 'another kernel: find the place again'
d[o:o + 4] = struct.pack('<I', 0xd503201f); open(sys.argv[2], 'wb').write(d)
P
vm() {	# fixed or seconds
	LD_LIBRARY_PATH=$Q/root/usr/lib/aarch64-linux-gnu timeout 300 nice -n 15 "$Q/root/usr/bin/qemu-system-aarch64" -L "$Q/root/usr/share/qemu" \
		-M virt,gic-version=3 -cpu cortex-a76 -accel tcg,thread=multi -smp 2 -m 1024 -nographic -nic none -no-reboot -kernel "$Q/Image-qemu-$REL" \
		-initrd "$Q/ram.gz" -append "console=ttyAMA0 loglevel=3 log_buf_len=16M slub_debug=FZPU panic=-1 what=$1 ${3:-}" "${@:4}" </dev/null > "$Q/log-$2" 2>&1 || true
	grep -q "END OF THE TEST" "$Q/log-$2" || echo "THE MACHINE DID NOT COME TO THE END"  >> "$Q/log-$2"
}
if [ "${1:-}" = stock ]; then	# ENV: more variables, such as "LOG=3 MTKNN_...". SHOW=lines of the kernel log for each program
	vm stock stock "show=${SHOW:-40}" -virtfs "local,path=$W/apu/root,mount_tag=android,security_model=none,readonly=on"
	grep -vE '^\[ +0\.' "$Q/log-stock"; exit
fi
vm fixed fixed & vm "$S" random & vm chaos chaos & wait
for l in fixed random chaos; do echo "== $l"; grep -vE '^\[ +0\.' "$Q/log-$l" | tail -60; done
! grep -lE "DID NOT COME|COMPLAINS|[1-9][0-9]* failed$|exit [1-9]" "$Q"/log-{fixed,random,chaos}
