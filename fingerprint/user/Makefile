# BIONIC is the system/lib64 directory of the recovery ramdisk (vendor_boot)
CFLAGS = -O2 -Wall -Wno-builtin-declaration-mismatch -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables
LDFLAGS = -nostdlib -Wl,-z,noexecstack -Wl,-z,max-page-size=4096 -Wl,--hash-style=both -Wl,--allow-shlib-undefined
# libgoodixfingerprint.so names these, and uses nothing from them
EMPTY = libion.so libhardware.so libvndksupport.so
all: libfpshim.so libgkhat.so fphal $(EMPTY)
$(EMPTY): empty.c
lib%.so:
	$(CC) $(CFLAGS) -fPIC -shared $(LDFLAGS) -Wl,-soname,$@ -o $@ $^ -L$(BIONIC) $(LIBS)
libfpshim.so: shim.c
libfpshim.so: LIBS = -l:libc.so -l:libdl.so
libgkhat.so: gkhat.c
libgkhat.so: LIBS = -l:libc.so -l:libbinder_ndk.so
fphal: fphal.c
	$(CC) $(CFLAGS) -fPIE -pie $(LDFLAGS) -Wl,--dynamic-linker=/system/bin/linker64 -o $@ $^ -L$(BIONIC) -l:libc.so -l:libdl.so
