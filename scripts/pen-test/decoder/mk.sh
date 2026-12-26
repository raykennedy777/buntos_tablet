set -e; K=$HOME/kbuild/tb375fc; O=$K/out-21; M="nice -n 15 make -C $K/linux-7.2.12-tb375fc O=$O ARCH=arm64 CC=gcc-14 LOCALVERSION=-21"
[ -f $O/.ok21 ] || { $M -s olddefconfig; diff $HOME/pen/config-21 $O/.config | grep '^[<>]' | grep -vE 'VERSION|RUSTC' || true; $M -s -j4 prepare0; touch $O/.ok21; }
cat $O/include/generated/utsrelease.h; cd $HOME/pen
for d in base mod; do $M M=$HOME/pen/$d W=1 KBUILD_MODPOST_WARN=1 modules 2>&1 | grep -v 'undefined!' | tail -15; strip -g $d/novatek-nvt-spi.ko; done
for f in base/novatek-nvt-spi.ko mod/novatek-nvt-spi.ko inst.ko; do modinfo -F vermagic $f; readelf -SW $f | awk -v f=$f '/ .gnu.linkonce.this_module/{print f, "struct module", $(NF-5)}'; nm -u $f | sort > $f.und; ls -l $f; done
diff base/novatek-nvt-spi.ko.und inst.ko.und && echo "base = installed symbols"; diff mod/novatek-nvt-spi.ko.und inst.ko.und || true
modinfo mod/novatek-nvt-spi.ko | grep -E 'parm|depends'
