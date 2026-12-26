# SPDX-License-Identifier: GPL-2.0-only
# Standalone bionic binary linking against Android libc/libdl/libm
CFLAGS = -O2 -Wall -Wextra -Wno-builtin-declaration-mismatch -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables
LDFLAGS = -nostdlib -Wl,-z,noexecstack -Wl,-z,max-page-size=4096 -Wl,--hash-style=both -Wl,--allow-shlib-undefined

all: mnltest

mnltest: mnltest.c bionic.h
	$(CC) $(CFLAGS) -fPIE -pie $(LDFLAGS) -Wl,--dynamic-linker=/system/bin/linker64 -o $@ mnltest.c -L$(BIONIC) -l:libc.so -l:libdl.so -l:libm.so

clean:
	rm -f mnltest
