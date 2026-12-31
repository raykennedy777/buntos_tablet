/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Shared by fpkeyd (the service), fpkey (the command) and the PAM module.
 * They talk over a socket that only root can reach. One request per line:
 *
 *   from fpd     begin USER          -> challenge N | no REASON     a scan for the login screen
 *                link USER           -> challenge N | no REASON     a scan for "enable"
 *                finish TOKEN        (no answer)                    the match of that scan
 *                prove USER          -> challenge N | no REASON     a scan that allows a new finger: the opened
 *                                                                   password is held for it
 *                first USER          (no answer)                    USER has no finger and logs in with the password now
 *                enrolled USER AUTH  (no answer)                    USER has a new finger; AUTH is the new authenticator ID.
 *                                                                   A held password of USER is sealed for it
 *                enrolled            (no answer)                    the same without an ID: all links end
 *                forget              (no answer)                    the held password is no longer necessary
 *   from fppass  hold USER HEX       -> ok | no                     the password that allows a new finger
 *   from PAM     take USER           -> secret HEX | no REASON      once, after the match
 *                wants USER          -> yes | no                    is there a record to renew?
 *                refresh USER HEX    -> ok                          the password that PAM accepted
 *   from fpkey   enable USER HEX     -> touch, touch, done | failed TEXT
 *                disable USER, status USER -> TEXT
 *
 * A KeyMint operation belongs to the connection that began it and ends with it.
 */
#ifndef FPKEY_H
#define FPKEY_H
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define MAX_PASSWORD 512
#define MAX_LINE (2 * MAX_PASSWORD + 300)

#ifdef FPKEY_TEST
/* Only the test programs. install.sh refuses a program that has this text in it. */
#define FPKEY_TEST_MARK "FPKEY_TEST build, never install"
__attribute__((used)) static const char fpkey_test_mark[] = FPKEY_TEST_MARK;
static inline const char *test_path(const char *name)
{
	static char p[4][108];
	static int i;
	const char *dir = getenv("FPKEY_TEST_DIR");

	i = (i + 1) % 4;
	snprintf(p[i], sizeof p[i], "%s/%s", dir ? dir : "/nonexistent", name);
	return p[i];
}
#define KEY_SOCKET test_path("key-socket")
#define FPD_SOCKET test_path("fpd-socket")
#else
#define KEY_SOCKET "/run/tb375fc-fp-keyring/socket"
#define FPD_SOCKET "/run/tb375fc-fp/socket"
#endif

static inline int64_t now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_BOOTTIME, &t);	/* a sleep counts */
	return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

/* writes 2 * n characters and a zero */
static inline void to_hex(char *to, const void *from, size_t n)
{
	const uint8_t *p = from;

	for (size_t i = 0; i < n; i++) {
		to[2 * i] = "0123456789abcdef"[p[i] >> 4];
		to[2 * i + 1] = "0123456789abcdef"[p[i] & 15];
	}
	to[2 * n] = 0;
}

static inline int hex_digit(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* the whole word must be hex; returns the number of bytes or -1 */
static inline int from_hex(void *to, size_t cap, const char *s)
{
	size_t n = strlen(s);

	if (n % 2 || n / 2 > cap)
		return -1;
	for (size_t i = 0; i < n / 2; i++) {
		int a = hex_digit(s[2 * i]), b = hex_digit(s[2 * i + 1]);

		if (a < 0 || b < 0)
			return -1;
		((uint8_t *)to)[i] = a << 4 | b;
	}
	return n / 2;
}

/* a password as text: 1 to 512 bytes, no zero and no line end */
static inline int password_from_hex(char *to, const char *hex)
{
	int n = from_hex(to, MAX_PASSWORD, hex);

	if (n < 1 || memchr(to, 0, n) || memchr(to, '\n', n))
		return -1;
	to[n] = 0;
	return n;
}

/* The other side of each socket must be the same user as we are: root. */
static inline int same_user(int fd)
{
	struct ucred c;
	socklen_t n = sizeof c;

	return !getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &c, &n) && c.uid == geteuid();
}

static inline int dial(const char *path)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	int fd;

	if (strlen(path) >= sizeof a.sun_path)
		return -1;
	strcpy(a.sun_path, path);
	fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (fd >= 0 && (connect(fd, (struct sockaddr *)&a, sizeof a) || !same_user(fd))) {
		close(fd);
		return -1;
	}
	return fd;
}

/* reads one line without its end; byte by byte, so nothing of the next line is lost */
static inline int get_line(int fd, char *to, size_t cap, int64_t deadline)
{
	size_t n = 0;

	while (n < cap) {
		struct pollfd p = { .fd = fd, .events = POLLIN };
		int64_t left = deadline - now_ms();
		ssize_t r;

		if (left <= 0)
			return -1;
		if (poll(&p, 1, left > 60000 ? 60000 : (int)left) <= 0)
			continue;
		r = read(fd, to + n, 1);
		if (r < 0 && (errno == EAGAIN || errno == EINTR))
			continue;
		if (r <= 0)
			return -1;
		if (to[n] == '\n') {
			to[n] = 0;
			return n;
		}
		n++;
	}
	return -1;
}

static inline int put_line(int fd, const char *line)
{
	size_t n = strlen(line);

	return send(fd, line, n, MSG_NOSIGNAL) == (ssize_t)n ? 0 : -1;
}
#endif
