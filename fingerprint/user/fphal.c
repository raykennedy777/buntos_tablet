// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * Runs the stock Goodix fingerprint HAL. It reads commands from stdin and writes
 * events to stdout, one per line. It ends when stdin closes.
 *
 *   auth             -> match FID | nomatch
 *   auth N           -> match FID TOKEN | nomatch   only with KEYRING, see ../keyring
 *   enroll           -> progress FID REMAINING | enrolled FID
 *   list             -> list N FID...
 *   remove FID       -> removed
 *   auth-id          -> auth-id N                   only with KEYRING: the ID of all stored fingers, 0: unknown
 *   cancel           -> (nothing)
 *   enroll-done      -> (nothing)
 *   all commands     -> ok | error CODE; and during a scan: acquired INFO | hal-error CODE
 */
#include "bionic.h"

#define HAL "/vendor/lib64/hw/gf_fingerprint.default.so"
#define TEMPLATES "/data/vendor_de/0/fpdata"
#define GATEKEEPER "/vendor/bin/hw/android.hardware.gatekeeper-service.beanpod"
#define GK_PRELOAD "/system/lib64/libfpshim.so:/system/lib64/libgkhat.so"
#define ENROLL_SECONDS 60

/* fingerprint_device_t of this HAL, by offset */
struct device {
	uint8_t head[0x80];
	int (*set_notify)(struct device *, void (*)(const int32_t *));
	uint64_t (*pre_enroll)(struct device *);
	int (*post_enroll)(struct device *);
	int (*enroll)(struct device *, const uint8_t *hat, uint32_t gid, uint32_t seconds);
	uint64_t (*get_authenticator_id)(struct device *);
	void *invalidate_authenticator_id;
	int (*cancel)(struct device *);
	int (*enumerate)(struct device *);
	int (*remove)(struct device *, const uint32_t *fids, uint32_t count);
	int (*set_active_group)(struct device *, uint32_t gid, const char *path);
	int (*authenticate)(struct device *, uint64_t operation, uint32_t gid);
};
_Static_assert(offsetof(struct device, authenticate) == 0xd0, "HAL layout");

struct module {
	uint32_t tag;
	uint16_t version, hal_version;
	const char *id, *name, *author;
	struct { int (*open)(const struct module *, const char *, struct device **); } *methods;
};

enum { MSG_ERROR = -1, MSG_ACQUIRED = 1, MSG_ENROLLING = 3, MSG_REMOVED = 4,
       MSG_AUTHENTICATED = 5, MSG_ENUMERATED = 6, MSG_CHALLENGE = 7 };

static volatile uint64_t challenge;

static void out(const char *fmt, ...)
{
	char b[256];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	write(1, b, n);
}

#if defined KEYRING_PROBE || defined KEYRING
/* Only the probe and the keyring build have a private token channel. fingerprint_notify
 * drops the group ID. The 69 bytes follow the finger ID at offset 12. */
#ifdef KEYRING
static volatile uint64_t operation;	/* of this scan; 0: no token */
#endif

static void matched(const int32_t *d)
{
	const uint8_t *token = (const uint8_t *)(d + 1);
	const char digits[] = "0123456789abcdef";
	char hex[139];

#ifdef KEYRING
	if (!operation) {
		out("match %u\n", d[0]);
		return;
	}
#endif
	for (int i = 0; i < 69; i++) {
		hex[2 * i] = digits[token[i] >> 4];
		hex[2 * i + 1] = digits[token[i] & 15];
	}
	hex[138] = 0;
	out("match %u %s\n", d[0], hex);
}
#else
static void matched(const int32_t *d)
{
	out("match %u\n", d[0]);
}
#endif

static void notify(const int32_t *m)
{
	const int32_t *d = m + 2;	/* the union starts at 8 */
	/* The union can contain an authentication token. Never log its words. */
	switch (m[0]) {
	case MSG_ERROR:
		out("hal-error %d\n", d[0]);
		break;
	case MSG_ACQUIRED:
		out("acquired %d\n", d[0]);
		break;
	case MSG_ENROLLING:
		out(d[1] ? "progress %u %d\n" : "enrolled %u\n", d[0], d[1]);
		break;
	case MSG_REMOVED:
		out("removed\n");
		break;
	case MSG_AUTHENTICATED:
		if (d[0])
			matched(d);
		else
			out("nomatch\n");
		break;
	case MSG_ENUMERATED:
		out("list %d %u %u %u %u %u\n", d[0], d[1], d[2], d[3], d[4], d[5]);
		break;
	case MSG_CHALLENGE:
		memcpy((void *)&challenge, d, 8);
		break;
	}
}

#ifndef KEYRING_PROBE
/* The fingerprint TA accepts a new finger only with a token from the Gatekeeper */
static int get_token(uint64_t ch, uint8_t *hat)
{
	char env[32];
	char *argv[] = { GATEKEEPER, 0 };
	char *envp[] = { "LD_PRELOAD=" GK_PRELOAD, env, 0 };
	int p[2], pid, st, n = 0, r;

	snprintf(env, sizeof env, "GK_CHALLENGE=%llx", (unsigned long long)ch);
	if (pipe(p))
		return -1;
	pid = fork();
	if (!pid) {
		int null = open("/dev/null", O_RDONLY);

		dup2(null, 0);
		dup2(2, 1);
		close(p[0]);
		if (p[1] != 3) {
			dup2(p[1], 3);
			close(p[1]);
		}
		execve(argv[0], argv, envp);
		_exit(127);
	}
	close(p[1]);
	while (n < 69 && (r = read(p[0], hat + n, 69 - n)) > 0)
		n += r;
	close(p[0]);
	waitpid(pid, &st, 0);
	return n == 69 && !st ? 0 : -1;
}

static int enroll(struct device *dev)
{
	uint8_t hat[69];
	uint64_t ch;
	int i;

	challenge = 0;
	ch = dev->pre_enroll(dev);
	for (i = 0; !ch && i < 300; i++) {	/* this HAL gives it in a message */
		usleep(10000);
		ch = challenge;
	}
	if (!ch || get_token(ch, hat))
		return -1;
	return dev->enroll(dev, hat, 0, ENROLL_SECONDS);
}
#endif

static void command(struct device *dev, const char *c)
{
	int ret;

#ifdef KEYRING_PROBE
	if (!strncmp(c, "auth ", 5)) {
		char *end;
		uint64_t op = strtoull(c + 5, &end, 10);

		ret = op && !*end ? dev->authenticate(dev, op, 0) : -22;
	} else if (!strcmp(c, "cancel")) {
		ret = dev->cancel(dev);
	} else {
		ret = -22;
	}
#else
#ifdef KEYRING
	operation = !strncmp(c, "auth ", 5) ? strtoull(c + 5, 0, 10) : 0;
	if (operation)
		ret = dev->authenticate(dev, operation, 0);
	else
#endif
	if (!strcmp(c, "auth")) {
		ret = dev->authenticate(dev, 0, 0);
#ifdef KEYRING
	} else if (!strcmp(c, "auth-id")) {	/* the HAL asks the secure world, without a scan */
		out("auth-id %llu\n", (unsigned long long)dev->get_authenticator_id(dev));
		ret = 0;
#endif
	} else if (!strcmp(c, "enroll")) {
		ret = enroll(dev);
	} else if (!strcmp(c, "enroll-done")) {
		ret = dev->post_enroll(dev);
	} else if (!strcmp(c, "list")) {
		ret = dev->enumerate(dev);
	} else if (!strcmp(c, "cancel")) {
		ret = dev->cancel(dev);
	} else if (!strncmp(c, "remove ", 7)) {
		uint32_t fid = strtoull(c + 7, 0, 10);

		ret = fid ? dev->remove(dev, &fid, 1) : -22;
	} else {
		ret = -22;
	}
#endif
	if (ret)
		out("error %d\n", ret);
	else
		out("ok\n");
}

int main(void)
{
	void *lib = dlopen(HAL, RTLD_NOW);
	const struct module *mod = lib ? dlsym(lib, "HMI") : 0;
	struct device *dev = 0;
	char buf[128];
	int n = 0, r, i;

#ifdef KEYRING_PROBE
	if (isatty(1))
		return 1;
#endif
	if (!mod) {
		out("fatal %s\n", dlerror());
		return 1;
	}
	r = mod->methods->open(mod, mod->id, &dev);
	if (r || !dev) {
		out("fatal open %d\n", r);
		return 1;
	}
	if ((r = dev->set_notify(dev, notify)) || (r = dev->set_active_group(dev, 0, TEMPLATES))) {
		out("fatal init %d\n", r);
		return 1;
	}
	out("ready\n");
	while (n < (int)sizeof buf && (r = read(0, buf + n, sizeof buf - n)) > 0) {
		n += r;
		for (i = 0; i < n; i++) {
			if (buf[i] != '\n')
				continue;
			buf[i] = 0;
			command(dev, buf);
			n -= i + 1;
			__builtin_memmove(buf, buf + i + 1, n);
			i = -1;
		}
	}
	dev->cancel(dev);
	return 0;
}

#if !__STDC_HOSTED__
struct structors { void (**preinit)(void), (**init)(void), (**fini)(void); size_t n[3]; };
void __libc_init(void *, void (*)(void), int (*)(void), const struct structors *) __attribute__((noreturn));

__attribute__((used, noreturn)) static void start(void *raw)
{
	static const struct structors none;

	__libc_init(raw, 0, main, &none);
}
asm(".globl _start\n_start: mov x29, #0\nmov x30, #0\nmov x0, sp\nb start\n");
#endif
