// SPDX-License-Identifier: GPL-3.0-or-later
/* Compile three times. The normal build must never send a token, even for a valid match,
 * and the keyring build only for a scan that had a number. */
#include <assert.h>
#define main sensor_main
#define write capture
#include "fphal.c"
#undef main

static char result[256];
#ifdef KEYRING
static uint64_t expected;
#endif

ssize_t capture(int fd, const void *buf, size_t n)
{
	assert(fd == 1 && n < sizeof result);
	memcpy(result, buf, n);
	result[n] = 0;
	return n;
}

static int auth(struct device *dev, uint64_t op, uint32_t group)
{
#ifdef KEYRING
	assert(op == expected);
#else
	assert(op == UINT64_MAX);
#endif
	assert(group == 0);
	return 0;
}

int main(void)
{
	struct device dev = { .authenticate = auth };
	int32_t msg[24] = { MSG_AUTHENTICATED, 0, 7, 0 };

	/* The public callback has only a 32-bit finger ID before the token. */
	memset(msg + 3, 0xab, 69);
	notify(msg);
#ifdef KEYRING_PROBE
	assert(strlen(result) == 8 + 138 + 1 && !strncmp(result, "match 7 ", 8));
	for (int i = 0; i < 69; i++)
		assert(!strncmp(result + 8 + i * 2, "ab", 2));
	command(&dev, "auth 18446744073709551615");
	assert(!strcmp(result, "ok\n"));
	command(&dev, "enroll");
	assert(!strcmp(result, "error -22\n"));
	command(&dev, "auth 0");
#elif defined KEYRING
	assert(!strcmp(result, "match 7\n"));		/* no scan had a number yet */
	expected = UINT64_MAX;
	command(&dev, "auth 18446744073709551615");
	assert(!strcmp(result, "ok\n"));
	notify(msg);
	assert(strlen(result) == 8 + 138 + 1 && !strncmp(result, "match 7 abab", 12));
	expected = 0;
	command(&dev, "auth");
	assert(!strcmp(result, "ok\n"));
	notify(msg);
	assert(!strcmp(result, "match 7\n"));
	command(&dev, "auth 0");
#else
	assert(!strcmp(result, "match 7\n"));
	command(&dev, "auth 123");
#endif
	assert(!strcmp(result, "error -22\n"));
	msg[2] = 0;
	notify(msg);
	assert(!strcmp(result, "nomatch\n"));
	return 0;
}
