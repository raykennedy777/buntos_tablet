#!/bin/bash
# In the build VM: start the images of a finished kernel package in QEMU, up to a root on btrfs, and load its modules.
# usage: package.sh <kernel package .deb> <dev|release> <System.map of that image> [folder with our own modules]
# The image is the one of the package. One function changes in a copy of it: tb375fc_merge_lk(), which wants the device tree of
# the tablet's bootloader, takes QEMU's device tree instead. Its own start-up files must load btrfs and find the root.
set -euo pipefail
[ $# -ge 3 ] || { sed -n '2,5s/^# //p' "$0"; exit 1; }
export PATH=$PATH:/usr/sbin; W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; own=${4:-}
dpkg-deb -x "$1" $W/p; rel=$(ls $W/p/usr/lib/modules); img=$W/p/usr/lib/buntos/boot/$rel/boot-$2.img
unpack_bootimg --boot_img $img --out $W/u >/dev/null; lz4 -dqf $W/u/kernel $W/Image
python3 -I - $W/Image "$3" <<'P'
import struct,sys
f,m=sys.argv[1:]; s={}
for l in open(m):
    a,t,n=l.split()[:3]; s[n]=int(a,16)
base=s['_text']; at=s.get('tb375fc_merge_lk.constprop.0') or s['tb375fc_merge_lk']; buf=s['tb375fc_fdt']; cp=s['__pi_memcpy']
b=bytearray(open(f,'rb').read()); o=at-base; q=lambda a:struct.unpack_from('<I',b,a-base)[0]
# the function starts with PACIASP or STP, and setup_arch has a BL to it
assert q(at)==0xd503233f or q(at)>>22==0x2a6,hex(q(at))
assert any((w>>26)==0x25 and i+(((w&0x3ffffff)^0x2000000)-0x2000000)*4==at for i in range(s['setup_arch'],s['setup_arch']+0x1000,4) for w in [q(i)])
pg=(buf>>12)-((at+4)>>12); off=(cp-(at+20))>>2
code=[0xaa0003e1,                                               # mov x1, x0
      0x90000000|(pg&3)<<29|((pg>>2)&0x7ffff)<<5,                # adrp x0, tb375fc_fdt
      0x91000000|(buf&0xfff)<<10,                                # add x0, x0, :lo12:tb375fc_fdt
      0xb9400422, 0x5ac00842,                                    # ldr w2, [x1, #4]; rev w2, w2
      0x14000000|(off&0x3ffffff)]                                # b memcpy
struct.pack_into('<6I',b,o,*code); open(f,'wb').write(b)
P
R=$W/r/buntos-full; mkdir -p $R/{sbin,bin,proc,sys,dev,run,tmp,home,own,usr/lib,lib} $W/r/@home
cp -a $W/p/usr/lib/modules $R/lib/; cp /bin/busybox $R/bin/; [ -z "$own" ] || cp "$own"/*.ko $R/own/; depmod -b $R $rel
cp "$(dirname "$0")/package-init" $R/sbin/init; chmod 755 $R/sbin/init
truncate -s 2G $W/d; echo 'start=2048, name=buntos' | sfdisk -q --label gpt $W/d; truncate -s 2046M $W/fs
mkfs.btrfs -q --rootdir $W/r --subvol buntos-full --subvol @home $W/fs; dd if=$W/fs of=$W/d bs=1M seek=1 conv=notrunc,sparse status=none
Q="qemu-system-aarch64 -machine virt,gic-version=max -cpu host -accel kvm -smp ${SMP:-6} -m 3G"
A="console=ttyAMA0 panic=1 loglevel=5 root=PARTLABEL=buntos rootfstype=btrfs rootflags=subvol=buntos-full rw buntos.wait=5 buntos.recovery=0"
D="-drive if=none,id=d,file=$W/d,format=raw -device virtio-blk-pci,drive=d -display none -nic none -no-reboot"
$Q $D -machine dumpdtb=$W/q.dtb 2>/dev/null; dtc -q -I dtb -O dtb -o $W/s.dtb $W/q.dtb	# without the 1 MB of padding
timeout ${T:-100} $Q $D -append "$A" -kernel $W/Image -dtb $W/s.dtb -serial file:$W/ser </dev/null & pid=$!
while kill -0 $pid 2>/dev/null; do sleep 1; ! grep -aq "staying in the initramfs" $W/ser || kill $pid; done; wait $pid 2>/dev/null || true
cp $W/ser "${LOG:-/dev/null}"
grep -aE "^(ROOT|MODULES|REFUSED|OWN|OOPSES|TESTEND)|failed to validate|BTF mismatch|modules \(|root: |Kernel panic" $W/ser | sort -u | head -60
grep -aq "^ROOT $rel" $W/ser && grep -aq "^TESTEND" $W/ser && grep -aq "^OOPSES 0" $W/ser && grep -aq "^REFUSED 0" $W/ser && ! grep -aqE "failed to validate|BTF mismatch" $W/ser && echo "PASS $rel $2"
