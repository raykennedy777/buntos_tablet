# BIONIC: a folder with the Android system libraries. make.sh calls this in the build chroot
CFLAGS = -O2 -mno-outline-atomics -Wall -Wno-builtin-declaration-mismatch -Wno-unused-result -fno-stack-protector -fno-asynchronous-unwind-tables -U_FORTIFY_SOURCE
LDFLAGS = -nostdlib -Wl,-z,noexecstack -Wl,-z,max-page-size=4096 -Wl,--hash-style=both -Wl,--allow-shlib-undefined
SO = $(CC) $(CFLAGS) -fPIC -shared $(LDFLAGS) -Wl,-soname,$@ -o $@
all: npu libshim.so libz.so libdmabufheap.so libnativewindow.so libion.so
npu: npu.c libshim.so
	$(CC) $(CFLAGS) -O3 -fPIE -pie $(LDFLAGS) -Wl,--no-as-needed -Wl,--dynamic-linker=/system/bin/linker64 -o $@ $^ -L$(BIONIC) -l:libc.so -l:libdl.so
libshim.so: shim.c	# -z global: also for the libraries that dlopen() loads
	$(SO) -Wl,-z,global $< -L$(BIONIC) -l:libc.so
libz.so: zlib.c	# zlib of Debian, for bionic
	$(SO) $< -Wl,-Bsymbolic -Wl,--whole-archive -l:libz.a -Wl,--no-whole-archive -L$(BIONIC) -l:libc.so
libnativewindow.so: nativewindow.c
	$(SO) $<
libion.so: ion.c
	$(SO) $<
libdmabufheap.so: empty.c
	$(SO) $<
