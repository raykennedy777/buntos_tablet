set -e; K=$HOME/kbuild/tb375fc; O=$K/out-21; M="nice -n 15 make -C $K/linux-7.2.12-tb375fc O=$O ARCH=arm64 CC=gcc-14 LOCALVERSION=-21"
[ -f $O/.ok21 ] || { $M -s olddefconfig; diff $HOME/pen/config-21 $O/.config | grep '^[<>]' | grep -vE 'VERSION|RUSTC' || true; $M -s -j4 prepare0; touch $O/.ok21; }
cat $O/include/generated/utsrelease.h; cd $HOME/pen
for d in mod2; do $M M=$HOME/pen/$d W=1 KBUILD_MODPOST_WARN=1 modules 2>&1 | grep -v 'undefined!' | tail -15; strip -g $d/novatek-nvt-spi.ko; done
f=mod2/novatek-nvt-spi.ko; modinfo -F vermagic $f; nm -u $f | sort | diff - mod/novatek-nvt-spi.ko.und && echo "symbols as before"; readelf -SW $f | awk '/ .gnu.linkonce.this_module/{print "struct module", $(NF-5)}'
