// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * LD_PRELOAD library for the Android programs of the fingerprint reader. It gives
 * them what Android would: properties, a log, and a binder driver that is only
 * present enough for libbinder to start. No binder traffic leaves the process.
 */
#include "bionic.h"

static const char *const props[][2] = {
	{ "ro.hardware", "mt6897" },
	{ "ro.board.platform", "mt6897" },
	{ "ro.product.device", "TB375FC" },
	{ "ro.product.model", "TB375FC" },
	{ "ro.product.name", "TB375FC" },
	{ "ro.product.brand", "Lenovo" },
	{ "ro.product.manufacturer", "LENOVO" },
	{ "ro.product.board", "P98300DA2" },
	{ "ro.product.vendor.device", "TB375FC" },
	{ "ro.product.vendor.model", "TB375FC" },
	{ "ro.product.vendor.brand", "Lenovo" },
	{ "ro.product.vendor.manufacturer", "LENOVO" },
	{ "ro.build.version.release", "14" },
	{ "ro.build.version.sdk", "34" },
	{ "ro.build.type", "user" },
	{ "ro.build.tags", "release-keys" },
	{ "ro.debuggable", "0" },
	{ "ro.secure", "1" },
	{ "servicemanager.ready", "true" },
	{ "ro.vendor.build.version.release", "14" },
	{ "ro.vendor.build.version.sdk", "34" },
	{ "ro.crypto.state", "unencrypted" },
	{ "ro.crypto.type", "none" },
	{ "vendor.soter.teei.crypto.state", "unencrypted" },
	{ "vold.decrypt", "trigger_restart_framework" },
	{ "vold.post_fs_data_done", "1" },
	{ "ro.property_service.version", "2" },
	{ "sys.boot_completed", "1" },
	{ "vendor.soter.teei.logini", "start" },
#ifdef KEYRING_PROBE
	{ "vendor.soter.teei.init", "start" },
	/* Match the properties used by the disposable Gatekeeper trial. */
	{ "ro.build.version.security_patch", "2024-09-05" },
	{ "ro.vendor.build.security_patch", "2024-09-05" },
#endif
	{ "init.svc.servicemanager", "running" },
	{ 0, 0 },
};

static void line(int prio, const char *tag, const char *msg)
{
	char b[1200];
	int n = snprintf(b, sizeof b, "%d %s: %s\n", prio, tag ? tag : "", msg ? msg : "");

	if (n > (int)sizeof b - 1)
		n = sizeof b - 1;
	if (n > 1 && b[n - 2] == '\n')
		n--;
	write(2, b, n);
}

/* properties: a property is a row of the table */
const void *__system_property_find(const char *name)
{
	int i;

	for (i = 0; name && props[i][0]; i++)
		if (!strcmp(props[i][0], name))
			return props[i];
	return 0;
}

int __system_property_get(const char *name, char *value)
{
	const char *const *p = __system_property_find(name);
	const char *v = p ? p[1] : "";

	memcpy(value, v, strlen(v) + 1);
	return strlen(v);
}

void __system_property_read_callback(const void *pi, void (*cb)(void *, const char *, const char *, uint32_t), void *cookie)
{
	const char *const *p = pi;

	cb(cookie, p[0], p[1], 0);
}

int __system_property_set(const char *key, const char *value) { return 0; }
int property_set(const char *key, const char *value) { return 0; }

int property_get(const char *key, char *value, const char *def)
{
	int n = __system_property_get(key, value);

	if (n || !def)
		return n;
	n = strlen(def);
	if (n > 91)
		n = 91;
	memcpy(value, def, n);
	value[n] = 0;
	return n;
}

/* log */
int __android_log_write(int prio, const char *tag, const char *msg)
{
	line(prio, tag, msg);
	return 1;
}

int __android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap)
{
	char m[1024];

	vsnprintf(m, sizeof m, fmt, ap);
	line(prio, tag, m);
	return 1;
}

int __android_log_print(int prio, const char *tag, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	__android_log_vprint(prio, tag, fmt, ap);
	va_end(ap);
	return 1;
}

int __android_log_buf_write(int id, int prio, const char *tag, const char *msg)
{
	return __android_log_write(prio, tag, msg);
}

int __android_log_buf_print(int id, int prio, const char *tag, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	__android_log_vprint(prio, tag, fmt, ap);
	va_end(ap);
	return 1;
}

/* binder: /dev/binder of the chroot is a zero device; this answers its ioctls */
int ioctl(int fd, int req, ...)
{
	static int (*real)(int, int, ...);
	va_list ap;
	void *arg;

	va_start(ap, req);
	arg = va_arg(ap, void *);
	va_end(ap);
	if (((req >> 8) & 0xff) == 'b') {
		if ((req & 0xff) == 9)		/* BINDER_VERSION */
			*(int *)arg = 8;
		return 0;
	}
	if (!real)
		real = dlsym((void *)-1L, "ioctl");	/* RTLD_NEXT */
	return real(fd, req, arg);
}

/* libgoodixfingerprint.so wants to register a binder service when it loads */
void _Z15registerServicev(void) {}

/* The TEE daemon becomes Android's user 1000. Here that is a person, so it gets
 * the user $FP_UID instead. */
static int own_id(int nr, int id)
{
	const char *e = getenv("FP_UID");

	return syscall(nr, e && id == 1000 ? (int)strtoull(e, 0, 10) : id);
}

int setgid(unsigned int id) { return own_id(144, id); }
int setuid(unsigned int id) { return own_id(146, id); }

/*
 * libgf_hal.so asks to be traced by its parent, to keep debuggers away. The parent
 * here is not a tracer, so the first signal (SIGCHLD) would stop the HAL for good.
 */
long ptrace(int request, ...)
{
	(void)request;
	return 0;
}
