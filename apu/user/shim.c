/* Loaded first into each Android program: messages of the libraries go to the terminal, and system properties come from the
 * environment: PROP="name=value,name=value". There is no Android log and no property service here. */
#include "../../fingerprint/user/bionic.h"

static void out(const char *tag, const char *text)
{
	char b[1200];
	int n = snprintf(b, sizeof(b), "[%s] %s\n", tag ? tag : "", text ? text : "");

	if (n > (int)sizeof(b) - 1)
		n = sizeof(b) - 1;
	write(2, b, n);
}
static int level(void) { const char *l = getenv("LOG"); return l ? (int)strtoull(l, NULL, 10) : 5; }	/* 3 debug, 4 info, 5 warning */
int __android_log_write(int p, const char *tag, const char *text) { if (p >= level()) out(tag, text); return 1; }
int __android_log_buf_write(int buf, int p, const char *tag, const char *text) { return __android_log_write(p, tag, text); }
int __android_log_vprint(int p, const char *tag, const char *f, va_list a)
{
	char b[1024];

	if (p >= level()) {
		vsnprintf(b, sizeof(b), f, a);
		out(tag, b);
	}
	return 1;
}
int __android_log_print(int p, const char *tag, const char *f, ...)
{
	va_list a;
	int r;

	va_start(a, f);
	r = __android_log_vprint(p, tag, f, a);
	va_end(a);
	return r;
}
int __android_log_is_loggable(int p, const char *tag, int def) { return p >= level(); }

struct prop { char name[96], value[92]; };
static struct prop found[64];
static int n_found;
const struct prop *__system_property_find(const char *name)
{
	const char *e = getenv("PROP");
	size_t n = strlen(name), i;

	if (getenv("SHOW_PROP"))
		out("property", name);

	for (; e && *e; ) {
		if (!strncmp(e, name, n) && e[n] == '=') {
			struct prop *p = &found[__atomic_fetch_add(&n_found, 1, __ATOMIC_RELAXED) % 64];

			memcpy(p->name, name, n < 95 ? n + 1 : 95);
			for (i = 0, e += n + 1; *e && *e != ',' && i < 91; )
				p->value[i++] = *e++;
			p->value[i] = 0;
			return p;
		}
		while (*e && *e++ != ',')
			;
	}
	return NULL;
}
int __system_property_get(const char *name, char *value)
{
	const struct prop *p = __system_property_find(name);

	value[0] = 0;
	if (p)
		memcpy(value, p->value, strlen(p->value) + 1);
	return p ? strlen(value) : 0;
}
void __system_property_read_callback(const struct prop *p, void (*f)(void *, const char *, const char *, uint32_t), void *x) { f(x, p->name, p->value, 1); }
