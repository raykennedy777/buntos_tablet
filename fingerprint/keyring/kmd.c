// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * Preloaded into the stock KeyMint service. The service hands its binder object to
 * AServiceManager_addService(). This keeps the process there and drives the object:
 * commands on stdin, one answer line each on stdout. It ends when stdin closes.
 *
 *   new ID            -> key BLOB CERT    ID is the fingerprint authenticator ID
 *   begin BLOB        -> challenge N      N goes into the scan
 *   finish TOKEN DATA TEST -> same        compare with the 32-byte test value
 *   unwrap TOKEN DATA -> value HEX        only in the build for fpkeyd (KEYRING)
 *   window ID SECONDS -> key BLOB CERT    only in the build for the tests: a match opens it for SECONDS
 *   open TOKEN BLOB DATA TEST -> same     the same build: "begin" and "finish" on such a key. TOKEN -: none
 *   abort             -> ok
 *   all commands      -> error WHERE CODE KeyMint error, or -1
 *
 * ID and N are decimal, the rest is hex. Never send this output to a log.
 */
#include "bionic.h"

typedef struct AIBinder AIBinder;
typedef struct AParcel AParcel;
typedef struct AStatus AStatus;
int AIBinder_prepareTransaction(AIBinder *, AParcel **);
int AIBinder_transact(AIBinder *, uint32_t, AParcel **, AParcel **, uint32_t);
void AIBinder_decStrong(AIBinder *);
void AParcel_delete(AParcel *);
int AParcel_writeInt32(AParcel *, int32_t);
int AParcel_writeInt64(AParcel *, int64_t);
int AParcel_writeByteArray(AParcel *, const int8_t *, int32_t);
int AParcel_readInt32(const AParcel *, int32_t *);
int AParcel_readInt64(const AParcel *, int64_t *);
int AParcel_readByteArray(const AParcel *, void *, _Bool (*)(void *, int32_t, int8_t **));
int AParcel_readStrongBinder(const AParcel *, AIBinder **);
int AParcel_readStatusHeader(const AParcel *, AStatus **);
_Bool AStatus_isOk(const AStatus *);
void AStatus_delete(AStatus *);
int32_t AStatus_getServiceSpecificError(const AStatus *);

/* IKeyMintDevice and IKeyMintOperation, version 3 */
enum { KM_GENERATE_KEY = 3, KM_BEGIN = 10, OP_FINISH = 3, OP_ABORT = 4 };
enum { ENUM = 1 << 28, ENUM_REP = 2 << 28, UINT = 3 << 28, ULONG = 5 << 28, DATE = 6 << 28,
       ULONG_REP = (int)(10u << 28) };
enum { TAG_PURPOSE = ENUM_REP | 1, TAG_ALGORITHM = ENUM | 2, TAG_KEY_SIZE = UINT | 3,
       TAG_DIGEST = ENUM_REP | 5, TAG_PADDING = ENUM_REP | 6, TAG_RSA_EXPONENT = ULONG | 200,
       TAG_OAEP_MGF_DIGEST = ENUM_REP | 203, TAG_NOT_BEFORE = DATE | 1008, TAG_NOT_AFTER = DATE | 1009,
       TAG_USER_SECURE_ID = ULONG_REP | 502, TAG_USER_AUTH_TYPE = ENUM | 504,
       TAG_NO_AUTH_REQUIRED = (7 << 28) | 503, TAG_AUTH_TIMEOUT = UINT | 505 };
/* members of the union KeyParameterValue */
enum { V_ALGORITHM = 1, V_PADDING = 3, V_DIGEST = 4, V_PURPOSE = 7, V_AUTH_TYPE = 8, V_BOOL = 10,
       V_INT = 11, V_LONG = 12, V_DATE = 13, V_BLOB = 14 };
enum { RSA = 1, OAEP = 2, SHA256 = 4, DECRYPT = 1, IN_THE_TEE = 1, FINGERPRINT = 2 };

#define TOKEN 69
#define KEY_BYTES 256

struct param { int32_t tag, member; int64_t value; };
struct bytes { int8_t *p; int cap, len; };

static AIBinder *device, *operation;
static int where, code;		/* of the last failure */
static int8_t blob[8192], cert[8192], data[8192];
static char text[40000];

static void out(int len)
{
	int n = 0, r;

	while (n < len && (r = write(1, text + n, len - n)) > 0)
		n += r;
	memset(text, 0, sizeof text);
}

static int hex(char *to, const int8_t *p, int n)
{
	int i;

	for (i = 0; i < n; i++) {
		to[2 * i] = "0123456789abcdef"[(p[i] >> 4) & 15];
		to[2 * i + 1] = "0123456789abcdef"[p[i] & 15];
	}
	return 2 * n;
}

static int digit(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* reads one hex word, returns its length in bytes or -1 */
static int unhex(const char **from, int8_t *to, int cap)
{
	const char *s = *from;
	int n = 0, a, b;

	while (*s == ' ')
		s++;
	for (; *s && *s != ' '; s += 2) {
		a = digit(s[0]);
		b = a < 0 ? -1 : digit(s[1]);
		if (b < 0 || n == cap)
			return -1;
		to[n++] = a << 4 | b;
	}
	*from = s;
	return n;
}

static _Bool alloc(void *ctx, int32_t len, int8_t **to)
{
	struct bytes *b = ctx;

	b->len = 0;
	if (len < 0) {		/* null */
		*to = 0;
		return 1;
	}
	if (len > b->cap)
		return 0;
	b->len = len;
	*to = b->p;
	return 1;
}

static int fail(int at, int c)
{
	where = at;
	code = c;
	return -1;
}

static AParcel *call(AIBinder *b, uint32_t what, AParcel *in)
{
	AParcel *reply = 0;
	AStatus *st = 0;
	int ret = AIBinder_transact(b, what, &in, &reply, 0);

	if (ret || !reply) {
		fail(1, ret);
		return 0;
	}
	ret = AParcel_readStatusHeader(reply, &st);
	if (ret || !st || !AStatus_isOk(st)) {
		fail(2, ret || !st ? -1 : AStatus_getServiceSpecificError(st));
		if (st)
			AStatus_delete(st);
		AParcel_delete(reply);
		return 0;
	}
	AStatus_delete(st);
	return reply;
}

static void put_params(AParcel *p, const struct param *q, int n)
{
	int i, wide;

	AParcel_writeInt32(p, n);
	for (i = 0; i < n; i++) {
		wide = q[i].member == V_LONG || q[i].member == V_DATE;
		AParcel_writeInt32(p, 1);
		AParcel_writeInt32(p, wide ? 24 : 20);
		AParcel_writeInt32(p, q[i].tag);
		AParcel_writeInt32(p, 1);
		AParcel_writeInt32(p, q[i].member);
		if (wide)
			AParcel_writeInt64(p, q[i].value);
		else
			AParcel_writeInt32(p, q[i].value);
	}
}

/* reads the start of a parcelable that must be there */
static int object(const AParcel *p)
{
	int32_t present, size;

	return AParcel_readInt32(p, &present) || present != 1 || AParcel_readInt32(p, &size);
}

static int get_param(const AParcel *p, struct param *q)
{
	int32_t present, small = 0;
	struct bytes b = { data, sizeof data, 0 };

	q->value = 0;
	if (object(p) || AParcel_readInt32(p, &q->tag) || AParcel_readInt32(p, &present) ||
	    present != 1 || AParcel_readInt32(p, &q->member))
		return -1;
	if (q->member == V_BLOB)
		return AParcel_readByteArray(p, &b, alloc);
	if (q->member == V_LONG || q->member == V_DATE)
		return AParcel_readInt64(p, &q->value);
	if (AParcel_readInt32(p, &small))
		return -1;
	q->value = small;
	return 0;
}

/* Reject additional IDs, another authentication window than asked for (0: none) or a software-only check. */
struct policy { int id, type, timed, window; };

static int check(struct policy *got, const struct param *q, int level, int64_t id)
{
	switch (q->tag) {
	case TAG_NO_AUTH_REQUIRED:
		return -1;
	case TAG_AUTH_TIMEOUT:
		if (!got->window || got->timed || level != IN_THE_TEE || q->member != V_INT || q->value != got->window)
			return -1;
		got->timed = 1;
		return 0;
	case TAG_USER_SECURE_ID:
		if (got->id || level != IN_THE_TEE || q->member != V_LONG || q->value != id)
			return -1;
		got->id = 1;
		return 0;
	case TAG_USER_AUTH_TYPE:
		if (got->type || level != IN_THE_TEE || q->member != V_AUTH_TYPE || q->value != FINGERPRINT)
			return -1;
		got->type = 1;
		return 0;
	default:
		return 0;
	}
}

/* window: seconds that a match opens the key. 0: each use needs its own match */
static int new_key(int64_t id, int window, struct bytes *key, struct bytes *crt)
{
	const struct param want[] = {
		{ TAG_ALGORITHM, V_ALGORITHM, RSA }, { TAG_KEY_SIZE, V_INT, 8 * KEY_BYTES },
		{ TAG_RSA_EXPONENT, V_LONG, 65537 }, { TAG_PURPOSE, V_PURPOSE, DECRYPT },
		{ TAG_PADDING, V_PADDING, OAEP }, { TAG_DIGEST, V_DIGEST, SHA256 },
		{ TAG_OAEP_MGF_DIGEST, V_DIGEST, SHA256 },
		{ TAG_USER_SECURE_ID, V_LONG, id }, { TAG_USER_AUTH_TYPE, V_AUTH_TYPE, FINGERPRINT },
		{ TAG_NOT_BEFORE, V_DATE, 0 }, { TAG_NOT_AFTER, V_DATE, 253402300799000 },
		{ TAG_AUTH_TIMEOUT, V_INT, window },	/* the last one: left out without a window */
	};
	int32_t lists, level, n, i;
	struct policy got = { .window = window };
	struct param q;
	AParcel *p;

	if (AIBinder_prepareTransaction(device, &p))
		return fail(3, -1);
	put_params(p, want, sizeof want / sizeof *want - !window);
	AParcel_writeInt32(p, 0);		/* no attestation key */
	p = call(device, KM_GENERATE_KEY, p);
	if (!p)
		return -1;
	if (object(p) || AParcel_readByteArray(p, key, alloc) || AParcel_readInt32(p, &lists) ||
	    lists < 1 || lists > 16)
		goto bad;
	while (lists-- > 0) {
		if (object(p) || AParcel_readInt32(p, &level) || AParcel_readInt32(p, &n) ||
		    n < 0 || n > 1024)
			goto bad;
		for (i = 0; i < n; i++) {
			if (get_param(p, &q) || check(&got, &q, level, id))
				goto bad;
		}
	}
	if (AParcel_readInt32(p, &n) || n < 1 || object(p) || AParcel_readByteArray(p, crt, alloc))
		goto bad;
	AParcel_delete(p);
	/* the secure world itself must enforce the match */
	return got.id && got.type && got.timed == !!window && key->len && crt->len ? 0 : fail(5, -1);
bad:
	AParcel_delete(p);
	return fail(4, -1);
}

static void drop_operation(void)
{
	AParcel *p;

	if (!operation)
		return;
	if (!AIBinder_prepareTransaction(operation, &p) && (p = call(operation, OP_ABORT, p)))
		AParcel_delete(p);
	AIBinder_decStrong(operation);
	operation = 0;
}

/* the signed token of a match, or none */
static void put_token(AParcel *p, const uint8_t *token)
{
	int64_t f[3], ms;
	int32_t type;

	AParcel_writeInt32(p, !!token);
	if (!token)
		return;
	memcpy(f, token + 1, 24);
	memcpy(&type, token + 25, 4);
	memcpy(&ms, token + 29, 8);
	AParcel_writeInt32(p, 84);
	AParcel_writeInt64(p, f[0]);		/* challenge, user, authenticator */
	AParcel_writeInt64(p, f[1]);
	AParcel_writeInt64(p, f[2]);
	AParcel_writeInt32(p, __builtin_bswap32(type));
	AParcel_writeInt32(p, 1);
	AParcel_writeInt32(p, 12);
	AParcel_writeInt64(p, __builtin_bswap64(ms));
	AParcel_writeByteArray(p, (const int8_t *)token + 37, 32);
}

/* token: only for a key with a window. For the others it comes with "finish" */
static int begin(const struct bytes *key, const uint8_t *token, int64_t *challenge)
{
	const struct param use[] = {
		{ TAG_PADDING, V_PADDING, OAEP }, { TAG_DIGEST, V_DIGEST, SHA256 },
		{ TAG_OAEP_MGF_DIGEST, V_DIGEST, SHA256 },
	};
	struct param q;
	int32_t n;
	AParcel *p;

	drop_operation();
	if (AIBinder_prepareTransaction(device, &p))
		return fail(3, -1);
	AParcel_writeInt32(p, DECRYPT);
	AParcel_writeByteArray(p, key->p, key->len);
	put_params(p, use, sizeof use / sizeof *use);
	put_token(p, token);
	p = call(device, KM_BEGIN, p);
	if (!p)
		return -1;
	if (object(p) || AParcel_readInt64(p, challenge) || AParcel_readInt32(p, &n) ||
	    n < 0 || n > 1024)
		goto bad;
	while (n-- > 0)
		if (get_param(p, &q))
			goto bad;
	if (AParcel_readStrongBinder(p, &operation) || !operation)
		goto bad;
	AParcel_delete(p);
	return 0;
bad:
	AParcel_delete(p);
	return fail(4, -1);
}

static int finish(const uint8_t *token, const struct bytes *in, struct bytes *plain)
{
	AIBinder *op = operation;
	AParcel *p;
	int ret;

	if (!op)
		return fail(6, -1);
	operation = 0;				/* a try ends it, also a bad one */
	if (AIBinder_prepareTransaction(op, &p)) {
		AIBinder_decStrong(op);
		return fail(3, -1);
	}
	AParcel_writeByteArray(p, in->p, in->len);
	AParcel_writeByteArray(p, 0, -1);	/* no signature */
	put_token(p, token);
	AParcel_writeInt32(p, 0);		/* no timestamp token */
	AParcel_writeByteArray(p, 0, -1);	/* no confirmation token */
	p = call(op, OP_FINISH, p);
	AIBinder_decStrong(op);
	if (!p)
		return -1;
	ret = AParcel_readByteArray(p, plain, alloc);
	AParcel_delete(p);
	return ret ? fail(4, ret) : 0;
}

static int show_key(const struct bytes *key, const struct bytes *crt)
{
	int n = 4;

	memcpy(text, "key ", 4);
	n += hex(text + n, key->p, key->len);
	text[n++] = ' ';
	n += hex(text + n, crt->p, crt->len);
	text[n++] = '\n';
	return n;
}

static void command(const char *c)
{
	struct bytes b = { blob, sizeof blob, 0 }, x = { cert, sizeof cert, 0 };
	int8_t token[TOKEN], test[32];
	int64_t challenge;
	char *end;
	int n = -1;

	where = 7;				/* a bad command */
	code = -1;
	if (!strncmp(c, "new ", 4)) {
		uint64_t id = strtoull(c + 4, &end, 10);

		if (id && !*end && !new_key(id, 0, &b, &x))
			n = show_key(&b, &x);
	} else if (!strncmp(c, "begin ", 6)) {
		c += 6;
		b.len = unhex(&c, blob, sizeof blob);
		if (b.len > 0 && !*c && !begin(&b, 0, &challenge) && challenge)
			n = snprintf(text, sizeof text, "challenge %llu\n", (unsigned long long)challenge);
	} else if (!strncmp(c, "finish ", 7)) {
		c += 7;
		if (unhex(&c, token, TOKEN) == TOKEN && !token[0] &&
		    (b.len = unhex(&c, blob, sizeof blob)) == KEY_BYTES &&
		    unhex(&c, test, sizeof test) == sizeof test && !*c &&
		    !finish((uint8_t *)token, &b, &x) && x.len == sizeof test &&
		    !memcmp(test, cert, sizeof test))
			n = snprintf(text, sizeof text, "same\n");
		drop_operation();
		memset(cert, 0, sizeof cert);
#ifdef KEYRING
	} else if (!strncmp(c, "unwrap ", 7)) {
		c += 7;
		if (unhex(&c, token, TOKEN) == TOKEN && !token[0] &&
		    (b.len = unhex(&c, blob, sizeof blob)) == KEY_BYTES && !*c &&
		    !finish((uint8_t *)token, &b, &x) && x.len == sizeof test) {
			memcpy(text, "value ", 6);
			n = 6 + hex(text + 6, cert, x.len);
			text[n++] = '\n';
		}
		drop_operation();
		memset(cert, 0, sizeof cert);
#endif
#ifdef KEYRING_PROBE
	} else if (!strncmp(c, "window ", 7)) {
		uint64_t id = strtoull(c + 7, &end, 10), seconds = *end == ' ' ? strtoull(end + 1, &end, 10) : 0;

		if (id && seconds && seconds <= 60 && !*end && !new_key(id, seconds, &b, &x))
			n = show_key(&b, &x);
	} else if (!strncmp(c, "open ", 5)) {
		struct bytes in = { data, sizeof data, 0 };
		int none = c[5] == '-';

		c += 5 + none;
		if ((none || (unhex(&c, token, TOKEN) == TOKEN && !token[0])) &&
		    (b.len = unhex(&c, blob, sizeof blob)) > 0 &&
		    !begin(&b, none ? 0 : (uint8_t *)token, &challenge) &&
		    (in.len = unhex(&c, data, sizeof data)) == KEY_BYTES &&
		    unhex(&c, test, sizeof test) == sizeof test && !*c &&
		    !finish(0, &in, &x) && x.len == sizeof test && !memcmp(test, cert, sizeof test))
			n = snprintf(text, sizeof text, "same\n");
		drop_operation();
		memset(cert, 0, sizeof cert);
#endif
	} else if (!strcmp(c, "abort")) {
		drop_operation();
		n = snprintf(text, sizeof text, "ok\n");
	}
	if (n < 0)
		n = snprintf(text, sizeof text, "error %d %d\n", where, code);
	out(n);
}

int AServiceManager_addService(AIBinder *b, const char *name)
{
	static char buf[40000];
	int n = 0, r, i;

	if (isatty(1))
		_exit(1);
	device = b;		/* the first service is IKeyMintDevice */
	out(snprintf(text, sizeof text, "ready\n"));
	while (n < (int)sizeof buf && (r = read(0, buf + n, sizeof buf - n)) > 0) {
		n += r;
		for (i = 0; i < n; i++) {
			if (buf[i] != '\n')
				continue;
			buf[i] = 0;
			command(buf);
			n -= i + 1;
			__builtin_memmove(buf, buf + i + 1, n);
			i = -1;
		}
	}
	drop_operation();
	_exit(0);
}
