#!/bin/bash
# Write slot _b only: stock dtbo, given boot image, stock vendor_boot. usage: flash.sh <boot.img> [--no-stock] [--activate]
set -u
D=/home/ray/tb375fc; st=$D/fw/full091/image; boot=$1; shift; stock=1; act=
for a; do case $a in --no-stock) stock=;; --activate) act=1;; esac; done
die(){ echo "STOP: $*"; exit 1; }
get(){ timeout 10 fastboot getvar "$1" 2>&1 | sed -n "s/^$1: *//p" | tr -d '\r'; }
sha(){ sha256sum "$1" | cut -d' ' -f1; }
[ "$(sha $st/vendor_boot.img)" = 672e30872d6005735487a1087a7b39882a5f4baac1fef8c9d3c9725b8022f55f ] || die vendor_boot hash
[ "$(sha $st/dtbo.img)" = 1e7468fd1330c54eeef807b77129f178968dfda2869536af6a4dd438d4dae89e ] || die dtbo hash
[ "$(head -c 8 "$boot")" = 'ANDROID!' ] && [ "$(stat -c %s "$boot")" -le 67108864 ] || die boot image
[ "$(cat "$boot.sha256")" = "$(sha "$boot")" ] || die "boot image hash"
[ "$(get current-slot)" = a ] || die "current slot is '$(get current-slot)', not a"
[ "$(get unlocked)" = yes ] || die "not unlocked"
fl(){ local o rc; o=$(timeout 900 fastboot --slot=b flash "$1" "$2" 2>&1); rc=$?; echo "$o" | grep -E 'Sending|Writing|FAILED|rror'; [ $rc = 0 ] && echo "$o" | grep -q "Writing '${1}_b'.*OKAY" || die "$1_b"; }
[ -n "$stock" ] && fl dtbo $st/dtbo.img
fl boot "$boot"
[ -n "$stock" ] && fl vendor_boot $st/vendor_boot.img
for v in slot-retry-count:b slot-unbootable:b slot-successful:b; do echo "$v=$(get $v)"; done
if [ -n "$act" ]; then fastboot --set-active=b 2>&1 | tee /dev/stderr | grep -q "slot to .b.*OKAY" || die set-active; fastboot reboot 2>&1 | tail -1; fi  # LK shows the old slot until it restarts
echo DONE
