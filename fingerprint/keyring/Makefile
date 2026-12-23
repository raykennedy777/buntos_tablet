# Separate from build.sh and install.sh.
#   all    the attended probe (Android side)
#   login  the keyring link for the login screen: Android side in out/login, host side next to it
#   check  tests with a pretend secure world. Its programs (out/test) are not for installation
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

# --- the keyring link
HOSTFLAGS = -O2 -g -Wall -Wextra -Werror -fstack-protector-strong -D_FORTIFY_SOURCE=2
KEYRING = $(filter-out -DKEYRING_PROBE,$(CFLAGS)) -DKEYRING
L = $(OUT)/login
T = $(OUT)/test

login: $(L)/libkmd.so $(L)/fphal host
host: $(L)/fpkeyd $(L)/fpkey $(L)/pam_tb375fc_keyring.so

$(L) $(T):
	mkdir -p $@

$(L)/libkmd.so: kmd.c $(HAL_DIR)/bionic.h | $(L)
	$(CC) $(KEYRING) -fPIC -shared $(LDFLAGS) -Wl,-soname,$(@F) -o $@ $< -L$(BIONIC) -l:libc.so -l:libbinder_ndk.so

$(L)/fphal: $(HAL_DIR)/fphal.c $(HAL_DIR)/bionic.h | $(L)
	$(CC) $(KEYRING) -fPIE -pie $(LDFLAGS) -Wl,--dynamic-linker=/system/bin/linker64 -o $@ $< -L$(BIONIC) -l:libc.so -l:libdl.so

$(L)/fpkeyd: fpkeyd.c record.c record.h fpkey.h | $(L)
	$(CC) $(HOSTFLAGS) -o $@ fpkeyd.c record.c -lcrypto -lcrypt

$(L)/fpkey: fpkey.c fpkey.h | $(L)
	$(CC) $(HOSTFLAGS) -o $@ fpkey.c

$(L)/pam_tb375fc_keyring.so: pam_tb375fc_keyring.c fpkey.h | $(L)
	$(CC) $(HOSTFLAGS) -fPIC -shared -Wl,-z,defs -o $@ pam_tb375fc_keyring.c -lpam

$(T)/fpkeyd: fpkeyd.c record.c record.h fpkey.h | $(T)
	$(CC) $(HOSTFLAGS) $(SAN) -DFPKEY_TEST -o $@ fpkeyd.c record.c -lcrypto -lcrypt

$(T)/fpkey: fpkey.c fpkey.h | $(T)
	$(CC) $(HOSTFLAGS) $(SAN) -DFPKEY_TEST -o $@ fpkey.c

$(T)/pam_tb375fc_keyring.so: pam_tb375fc_keyring.c fpkey.h | $(T)
	$(CC) $(HOSTFLAGS) -DFPKEY_TEST -fPIC -shared -Wl,-z,defs -o $@ pam_tb375fc_keyring.c -lpam

$(T)/pamlogin: pamlogin.c | $(T)
	$(CC) $(HOSTFLAGS) -o $@ $< -lpam

.PHONY: all login host check check-sensor check-keyring check-pam
check: check-sensor check-keyring
TESTFLAGS = -I$(HAL_DIR) -Wall -Werror -O2 -ffunction-sections -Wl,--gc-sections
check-sensor: | $(OUT)
	$(CC) $(TESTFLAGS) test-policy.c -o $(OUT)/test-policy
	$(CC) $(TESTFLAGS) test-sensor.c -o $(OUT)/test-normal
	$(CC) $(TESTFLAGS) -DKEYRING_PROBE test-sensor.c -o $(OUT)/test-probe
	$(CC) $(TESTFLAGS) -DKEYRING test-sensor.c -o $(OUT)/test-login
	$(OUT)/test-policy
	$(OUT)/test-normal
	$(OUT)/test-probe
	$(OUT)/test-login
	python3 test_probe.py

# SAN='-fsanitize=address,undefined' for a run with the sanitizers
SANITIZE = -fsanitize=address,undefined -fno-sanitize-recover=all
check-keyring: $(T)/fpkeyd $(T)/fpkey
	$(CC) -O1 -g -Wall -Wextra -Werror $(SANITIZE) test-record.c record.c -o $(T)/test-record -lcrypto
	$(T)/test-record
	$(CC) -O1 -g -Wall -Wextra -Werror $(SANITIZE) -DKEYRING -I$(HAL_DIR) -Wno-unused-parameter -Wno-builtin-declaration-mismatch \
		-ffunction-sections -Wl,--gc-sections test-unwrap.c -o $(T)/test-unwrap
	$(T)/test-unwrap
	FPKEY_PROGRAMS=$(T) python3 test_keyring.py

# The real PAM stack with a real gnome-keyring-daemon. It adds users: only in a throwaway system
check-pam: $(T)/fpkeyd $(T)/fpkey $(T)/pam_tb375fc_keyring.so $(T)/pamlogin
	FPKEY_PROGRAMS=$(T) python3 test_pam.py
