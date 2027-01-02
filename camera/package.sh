#!/bin/bash
# In the chroot: the package from stage/. The signature of the IPA module covers the file, so nothing is stripped there
set -e; cd /home/ray/buntos-build/camera-apps; V=0.8.0-4+buntos1; P=$(mktemp -d)
mkdir -p $P/opt $P/etc/ld.so.conf.d $P/usr/share/wireplumber/wireplumber.conf.d $P/usr/share/doc/buntos-libcamera0.8 $P/DEBIAN
cp -a stage/opt/libcamera-0.8 $P/opt/; cd $P/opt/libcamera-0.8; find include lib/pkgconfig -delete; strip --strip-unneeded lib/*.so.*.*.* bin/cam; cd - >/dev/null
echo /opt/libcamera-0.8/lib >$P/etc/ld.so.conf.d/00-opt-libcamera-0.8.conf
install -m 644 rig/hide.conf $P/usr/share/wireplumber/wireplumber.conf.d/50-buntos-tb375fc-camera.conf
cp lc08/debian/copyright $P/usr/share/doc/buntos-libcamera0.8/; printf 'activate-noawait ldconfig\n' >$P/DEBIAN/triggers
D=$(mktemp -d); mkdir $D/debian; printf 'Source: x\n\nPackage: x\nArchitecture: arm64\n' >$D/debian/control
cd $D; DEP=$(dpkg-shlibdeps -O --ignore-missing-info -l$P/opt/libcamera-0.8/lib $(find $P/opt -type f \( -name '*.so*' ! -name '*.sign' -o -path '*/bin/cam' -o -name '*_proxy' \)) 2>/dev/null | sed -n 's/^shlibs:Depends=//p'); cd - >/dev/null
cat >$P/DEBIAN/control <<C
Package: buntos-libcamera0.8
Version: $V
Architecture: arm64
Maintainer: buntOS contributors
Section: libs
Priority: optional
Installed-Size: $(du -sk $P | cut -f1)
Depends: $DEP
Description: libcamera 0.8 that knows the cameras of the TB375FC, for PipeWire
 Lies next to buntos-libcamera (0.7), which the face recognition uses, and is
 found before the libcamera0.8 of Debian. The rear camera exposes longer and
 pictures are averaged when scaled down. Hides the raw device from PipeWire.
C
mkdir -p debs-out; chmod -R go-w $P; chmod 755 $P; dpkg-deb --root-owner-group --build $P debs-out/buntos-libcamera0.8_${V}_arm64.deb; rm -rf "$P" "$D"
dpkg-deb -f debs-out/*.deb Depends Installed-Size; dpkg-deb -c debs-out/*.deb | awk '{print $1,$6,$7,$8}' | grep -v '/$'
