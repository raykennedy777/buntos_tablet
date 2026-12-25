#!/bin/bash
# In the build VM: Mesa for the tablet without LLVM. Only software drawing (llvmpipe) needs LLVM, not the GPU.
# mesa-nollvm.sh <folder with mesa-26.3.0-rc3.tar.xz>, about 00:05:00. Result in <folder>/pkg/opt/mesa. LLVM is needed for the build itself.
# Test: LD_LIBRARY_PATH=<lib> GBM_BACKENDS_PATH=<lib>/gbm <program>. Numbers: docs/issues/desktop.md, "Apps open slowly".
set -e
image=$(docker images --format '{{.Repository}}:{{.Tag}}' | grep -m1 ^buntos-mesa-build:)
exec docker run --rm -i -v "$(readlink -f "$1"):/work" "$image" bash <<'X'
set -e; cd /work; rm -rf src pkg tools; mkdir src; tar --no-same-owner --strip-components=1 -C src -xf mesa-26.3.0-rc3.tar.xz; cd src
meson setup b1 --prefix=/work/tools --buildtype=release -Dgallium-drivers= -Dvulkan-drivers= -Dplatforms= -Dglx=disabled -Dgbm=disabled -Degl=disabled -Dgles1=disabled -Dgles2=disabled -Dopengl=false -Dllvm=enabled -Dmesa-clc=enabled -Dinstall-mesa-clc=true -Dprecomp-compiler=enabled -Dinstall-precomp-compiler=true -Dtools=panfrost -Dvideo-codecs= -Dvalgrind=disabled -Dlibunwind=disabled
nice ninja -C b1 -j6 && ninja -C b1 install >/dev/null; ls /work/tools/bin
export PATH=/work/tools/bin:$PATH
meson setup b2 --prefix=/opt/mesa --libdir=lib --buildtype=release -Dgallium-drivers=panfrost,softpipe -Dvulkan-drivers=panfrost -Dplatforms=wayland -Dglx=disabled -Dgbm=enabled -Degl=enabled -Dgles2=enabled -Dglvnd=enabled -Dllvm=disabled -Dmesa-clc=system -Dprecomp-compiler=system -Dvideo-codecs= -Dvalgrind=disabled -Dlibunwind=disabled
nice ninja -C b2 -j6; meson install -C b2 --destdir /work/pkg --strip >/dev/null; ls -la /work/pkg/opt/mesa/lib; ldd /work/pkg/opt/mesa/lib/libgallium*.so
X
