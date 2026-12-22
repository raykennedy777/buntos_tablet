#!/bin/bash
# Turn the plain mkosi root into the layout the TB375FC boot images expect: subvolumes buntos-full and @home.
# usage: sudo rootprep.sh <buntos.root-arm64.raw> <kernel .deb> <firmware dir> <ssh pub key> <out.raw>
set -euo pipefail
raw=$1 deb=$2 fw=$3 key=$4 out=$5; m=$(mktemp -d); loop=
trap 'set +e; mountpoint -q $m && umount $m; [ -n "$loop" ] && losetup -d $loop; rmdir $m' EXIT
rel=$(dpkg-deb -c "$deb" | sed -n 's|.* \./usr/lib/buntos/boot/\([^/]*\)/boot-dev\.img$|\1|p'); [[ $rel == *-tb375fc-* ]]
cp --sparse=always "$raw" "$out"; truncate -s +2G "$out"; loop=$(losetup -f --show "$out")
mount -t btrfs -o subvolid=5 $loop $m; btrfs -q filesystem resize max $m
[[ -f $m/var/lib/dpkg/status ]]
btrfs subvolume list $m
btrfs -q subvolume snapshot $m $m/buntos-full; r=$m/buntos-full
find $m -mindepth 1 -maxdepth 1 ! -name buntos-full -print0 | while IFS= read -r -d '' p; do
  if [[ $(stat -c %i "$p") == 256 ]]; then btrfs -q subvolume delete "$p"; else rm -rf --one-file-system "$p"; fi; done
dpkg --root=$r --force-script-chrootless --force-architecture --no-triggers --log=/dev/null -i "$deb" >$m/../dpkg.$$ 2>&1 || { cat $m/../dpkg.$$; exit 1; }
rm -f $m/../dpkg.$$
u=$(dpkg-query --admindir=$r/var/lib/dpkg -W -f='${Package} ${Status}\n' | awk '$NF!="installed"&&$NF!="config-files"&&$NF!="not-installed"'); [[ -z $u ]] || { echo "unsettled: $u"; exit 1; }
[[ -s $r/usr/lib/modules/$rel/modules.dep ]]
for p in dev release; do [[ -s $r/usr/lib/buntos/boot/$rel/boot-$p.img ]]; done
install -d -m755 $r/usr/lib/firmware/lenovo/tb375fc
for f in novatek_ts_fw_boe novatek_ts_fw_tm aw883xx_acf_gyt aw883xx_acf_yc; do install -o0 -g0 -m644 $fw/$f.bin $r/usr/lib/firmware/lenovo/tb375fc/; done
install -o0 -g0 -m600 $fw/wifi-nvram.bin $r/usr/lib/firmware/lenovo/tb375fc/
install -d -m700 -o0 -g0 $r/root/.ssh; install -m600 -o0 -g0 "$key" $r/root/.ssh/authorized_keys
[[ -z $(ls -A $r/home 2>/dev/null) ]] || { echo "home not empty:"; ls -la $r/home; exit 1; }
install -d -m755 $r/home; btrfs -q subvolume create $m/@home; chmod 755 $m/@home
echo "kernel $rel"; ls -la $m; btrfs subvolume list $m; ls -l $r/usr/lib/firmware/lenovo/tb375fc; ls -l $r/usr/lib/firmware/arm/mali/arch11.8/ 2>/dev/null | head -4
btrfs filesystem sync $m; umount $m
btrfs check --readonly $loop 2>&1 | tail -4
losetup -d $loop; loop=
