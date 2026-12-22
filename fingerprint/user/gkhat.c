// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * Preloaded into the stock Gatekeeper service. The service hands its binder object
 * to AServiceManager_addService(). This calls that object in the same process: it
 * enrols a password once, verifies it for the challenge in $GK_CHALLENGE, writes
 * the 69 byte hardware auth token to fd 3, and ends the process.
 */
#include "bionic.h"

typedef struct AIBinder AIBinder;
typedef struct AParcel AParcel;
typedef struct AStatus AStatus;
int AIBinder_prepareTransaction(AIBinder *, AParcel **);
int AIBinder_transact(AIBinder *, uint32_t, AParcel **, AParcel **, uint32_t);
int AParcel_writeInt32(AParcel *, int32_t);
int AParcel_writeInt64(AParcel *, int64_t);
int AParcel_writeByteArray(AParcel *, const int8_t *, int32_t);
int AParcel_readInt32(const AParcel *, int32_t *);
int AParcel_readInt64(const AParcel *, int64_t *);
int AParcel_readByteArray(const AParcel *, void *, _Bool (*)(void *, int32_t, int8_t **));
int AParcel_readStatusHeader(const AParcel *, AStatus **);
_Bool AStatus_isOk(const AStatus *);
int32_t AStatus_getServiceSpecificError(const AStatus *);

#define DIR "/data/vendor/thh/"
#define PW_LEN 16
enum { GK_ENROLL = 3, GK_VERIFY = 4 };

struct bytes { int8_t *p; int cap, len; };

static _Bool alloc(void *ctx, int32_t len, int8_t **out)
{
	struct bytes *b = ctx;

	if (len < 0 || len > b->cap)
		return 0;
	b->len = len;
	*out = b->p;
	return 1;
}

static void say(const char *what, int v)
{
	char b[128];

	write(2, b, snprintf(b, sizeof b, "gkhat: %s %d\n", what, v));
}

static int load(const char *path, void *buf, int cap)
{
	int fd = open(path, O_RDONLY), n;

	if (fd < 0)
		return -1;
	n = read(fd, buf, cap);
	close(fd);
	return n;
}

static int save(const char *path, const void *buf, int len)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600), n;

	if (fd < 0)
		return -1;
	n = write(fd, buf, len);
	fsync(fd);
	close(fd);
	return n == len ? 0 : -1;
}

static AParcel *call(AIBinder *b, uint32_t code, AParcel *in)
{
	AParcel *out = 0;
	AStatus *st = 0;
	int ret = AIBinder_transact(b, code, &in, &out, 0);

	if (ret || !out) {
		say("transact failed", ret);
		return 0;
	}
	if (AParcel_readStatusHeader(out, &st) || !AStatus_isOk(st)) {
		say("service error", st ? AStatus_getServiceSpecificError(st) : -1);
		return 0;
	}
	return out;
}

static int enroll(AIBinder *b, const int8_t *pw, struct bytes *handle)
{
	int32_t present = 0, size, status = -1, x;
	int64_t sid;
	AParcel *p;

	if (AIBinder_prepareTransaction(b, &p))
		return -1;
	AParcel_writeInt32(p, 0);			/* uid */
	AParcel_writeByteArray(p, (int8_t *)"", 0);	/* no current handle */
	AParcel_writeByteArray(p, (int8_t *)"", 0);	/* no current password */
	AParcel_writeByteArray(p, pw, PW_LEN);
	p = call(b, GK_ENROLL, p);
	if (!p || AParcel_readInt32(p, &present) || present != 1 ||
	    AParcel_readInt32(p, &size) || AParcel_readInt32(p, &status) ||
	    AParcel_readInt32(p, &x) || AParcel_readInt64(p, &sid) ||
	    AParcel_readByteArray(p, handle, alloc))
		return -1;
	say("enroll status", status);
	return status;
}

static int verify(AIBinder *b, uint64_t challenge, const int8_t *pw, struct bytes *handle, uint8_t *hat)
{
	int32_t present = 0, size, status = -1, timeout, type;
	int64_t f[3], ms;
	struct bytes mac = { (int8_t *)hat + 37, 32, 0 };
	AParcel *p;

	if (AIBinder_prepareTransaction(b, &p))
		return -1;
	AParcel_writeInt32(p, 0);
	AParcel_writeInt64(p, challenge);
	AParcel_writeByteArray(p, handle->p, handle->len);
	AParcel_writeByteArray(p, pw, PW_LEN);
	p = call(b, GK_VERIFY, p);
	if (!p || AParcel_readInt32(p, &present) || present != 1 ||
	    AParcel_readInt32(p, &size) || AParcel_readInt32(p, &status) ||
	    AParcel_readInt32(p, &timeout))
		return -1;
	say("verify status", status);
	if (status)
		return status;
	if (AParcel_readInt32(p, &present) || present != 1 || AParcel_readInt32(p, &size) ||
	    AParcel_readInt64(p, &f[0]) || AParcel_readInt64(p, &f[1]) ||
	    AParcel_readInt64(p, &f[2]) || AParcel_readInt32(p, &type) ||
	    AParcel_readInt32(p, &present) || present != 1 || AParcel_readInt32(p, &size) ||
	    AParcel_readInt64(p, &ms) || AParcel_readByteArray(p, &mac, alloc) || mac.len != 32)
		return -1;
	/* the first three numbers are little endian, the type and the time big endian */
	hat[0] = 0;
	memcpy(hat + 1, f, 24);
	type = __builtin_bswap32(type);
	ms = __builtin_bswap64(ms);
	memcpy(hat + 25, &type, 4);
	memcpy(hat + 29, &ms, 8);
	return 0;
}

int AServiceManager_addService(AIBinder *b, const char *name)
{
	int8_t pw[PW_LEN], blob[512];
	struct bytes handle = { blob, sizeof blob, 0 };
	const char *c = getenv("GK_CHALLENGE");
	uint8_t hat[69];
	uint64_t challenge = c ? strtoull(c, 0, 16) : 0;
	int tries;

	for (tries = 0; tries < 2; tries++) {
		handle.len = tries ? 0 : load(DIR "gk_handle", blob, sizeof blob);
		if (handle.len <= 0 || load(DIR "gk_password", pw, PW_LEN) != PW_LEN) {
			if (load("/dev/urandom", pw, PW_LEN) != PW_LEN ||
			    enroll(b, pw, &handle) ||
			    save(DIR "gk_password", pw, PW_LEN) ||
			    save(DIR "gk_handle", blob, handle.len))
				_exit(1);
		}
		if (!verify(b, challenge, pw, &handle, hat))
			_exit(write(3, hat, sizeof hat) == sizeof hat ? 0 : 1);
	}
	_exit(1);
}
