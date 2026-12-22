# Separate from build.sh and install.sh. Nothing here goes into the login service.
HAL_DIR = ../user
CFLAGS = -O2 -Wall -Werror -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables -I$(HAL_DIR) -DKEYRING_PROBE
LDFLAGS = -nostdlib -Wl,-z,noexecstack -Wl,-z,max-page-size=4096 -Wl,--hash-style=both -Wl,--allow-shlib-undefined
BIONIC ?= $(HOME)/buntos-build/teeiroot/system/lib64
OUT ?= $(HOME)/buntos-build/out/keyring

all: $(OUT)/libkmd.so $(OUT)/libkmshim.so $(OUT)/fp-probe

$(OUT):
	mkdir -p $@

$(OUT)/libkmd.so: kmd.c $(HAL_DIR)/bionic.h | $(OUT)
	$(CC) $(CFLAGS) -fPIC -shared $(LDFLAGS) -Wl,-soname,$(@F) -o $@ $< -L$(BIONIC) -l:libc.so -l:libbinder_ndk.so

$(OUT)/libkmshim.so: $(HAL_DIR)/shim.c $(HAL_DIR)/bionic.h | $(OUT)
	$(CC) $(CFLAGS) -fPIC -shared $(LDFLAGS) -Wl,-soname,$(@F) -o $@ $< -L$(BIONIC) -l:libc.so -l:libdl.so

$(OUT)/fp-probe: $(HAL_DIR)/fphal.c $(HAL_DIR)/bionic.h | $(OUT)
	$(CC) $(CFLAGS) -fPIE -pie $(LDFLAGS) -Wl,--dynamic-linker=/system/bin/linker64 -o $@ $< -L$(BIONIC) -l:libc.so -l:libdl.so

.PHONY: check
TESTFLAGS = -I$(HAL_DIR) -Wall -Werror -O2 -ffunction-sections -Wl,--gc-sections
check: | $(OUT)
	$(CC) $(TESTFLAGS) test-policy.c -o $(OUT)/test-policy
	$(CC) $(TESTFLAGS) test-sensor.c -o $(OUT)/test-normal
	$(CC) $(TESTFLAGS) -DKEYRING_PROBE test-sensor.c -o $(OUT)/test-probe
	$(OUT)/test-policy
	$(OUT)/test-normal
	$(OUT)/test-probe
	python3 test_probe.py
