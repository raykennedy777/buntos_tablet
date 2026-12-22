// SPDX-License-Identifier: GPL-3.0-or-later
/* Compile twice. The service must never send a token, even for a valid match. */
#include <assert.h>
#define main sensor_main
#define write capture
#include "fphal.c"
#undef main

static char result[256];

ssize_t capture(int fd, const void *buf, size_t n)
{
	assert(fd == 1 && n < sizeof result);
	memcpy(result, buf, n);
	result[n] = 0;
	return n;
}

static int auth(struct device *dev, uint64_t op, uint32_t group)
{
	assert(op == UINT64_MAX && group == 0);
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
