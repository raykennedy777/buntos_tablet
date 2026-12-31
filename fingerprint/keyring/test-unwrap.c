// SPDX-License-Identifier: GPL-3.0-or-later
/* The commands of kmd.c with a pretend binder: "unwrap" gives 32 bytes once, or an error. */
#include <assert.h>
int printf(const char *, ...);
long random(void);
char *strcpy(char *, const char *);
#define write capture
#include "kmd.c"
#undef write

static char result[40001];
static int error, plain_len = 32, finished, aborted;
static long long sent[64];	/* what goes to KeyMint; an array as its length */
static int nsent;

static int put(long long v) { sent[nsent++ % 64] = v; return 0; }

ssize_t capture(int fd, const void *buf, size_t n)
{
	assert(fd == 1 && n < sizeof result);
	memcpy(result, buf, n);
	result[n] = 0;
	return n;
}

int AIBinder_prepareTransaction(AIBinder *b, AParcel **p) { *p = (AParcel *)&error; nsent = 0; return 0; }
int AIBinder_transact(AIBinder *b, uint32_t what, AParcel **in, AParcel **out_, uint32_t flags)
{
	finished += what == OP_FINISH;
	aborted += what == OP_ABORT;
	*out_ = (AParcel *)&error;
	return 0;
}
void AIBinder_decStrong(AIBinder *b) {}
void AParcel_delete(AParcel *p) {}
int AParcel_writeInt32(AParcel *p, int32_t v) { return put(v); }
int AParcel_writeInt64(AParcel *p, int64_t v) { return put(v); }
int AParcel_writeByteArray(AParcel *p, const int8_t *d, int32_t n) { return put(n); }
int AParcel_readInt32(const AParcel *p, int32_t *v) { return -1; }
int AParcel_readInt64(const AParcel *p, int64_t *v) { return -1; }
int AParcel_readStrongBinder(const AParcel *p, AIBinder **b) { return -1; }
int AParcel_readByteArray(const AParcel *p, void *ctx, _Bool (*get)(void *, int32_t, int8_t **))
{
	int8_t *to;

	if (!get(ctx, plain_len, &to))
		return -1;
	if (plain_len > 0)
		memset(to, 0xc3, plain_len);
	return 0;
}
int AParcel_readStatusHeader(const AParcel *p, AStatus **s) { *s = (AStatus *)&error; return 0; }
_Bool AStatus_isOk(const AStatus *s) { return !error; }
void AStatus_delete(AStatus *s) {}
int32_t AStatus_getServiceSpecificError(const AStatus *s) { return error; }

static char line[900];

static void unwrap(int token, int data)
{
	strcpy(line, "unwrap ");
	memset(line + 7, '0', 2 * token);
	line[7 + 2 * token] = ' ';
	memset(line + 8 + 2 * token, 'a', 2 * data);
	line[8 + 2 * (token + data)] = 0;
	command(line);
}

/* the token in the parcel of "finish": HardwareAuthToken, version 3 */
static void wire(void)
{
	static const long long want[] = { 256, -1, 1, 84, 0x0101010101010101, 0x0202020202020202, 0x0303030303030303,
					  2, 1, 12, 0x0405060708090a0b, 32, 0, -1 };

	operation = (AIBinder *)&error;
	strcpy(line, "unwrap 00" "0101010101010101" "0202020202020202" "0303030303030303" "00000002" "0405060708090a0b");
	memset(line + strlen(line), 'e', 64);
	line[7 + 138] = ' ';
	memset(line + 7 + 139, 'a', 512);
	line[7 + 139 + 512] = 0;
	command(line);
	assert(!strncmp(result, "value ", 6) && nsent == sizeof want / sizeof *want && !memcmp(sent, want, sizeof want));
}

int main(void)
{
	wire();
	finished = 0;
	unwrap(69, 256);
	assert(!strcmp(result, "error 6 -1\n") && !finished);	/* no operation */
	operation = (AIBinder *)&error;
	unwrap(69, 256);
	assert(finished == 1 && !operation && strlen(result) == 6 + 64 + 1 && !strncmp(result, "value c3c3", 10));
	assert(!memcmp(cert, blob + sizeof blob - 32, 32));		/* wiped: both zero */
	assert(!text[0] && !text[6]);
	unwrap(69, 256);
	assert(!strcmp(result, "error 6 -1\n"));			/* each match opens once */
	operation = (AIBinder *)&error;
	error = -26;
	unwrap(69, 256);
	assert(!strcmp(result, "error 2 -26\n") && !operation);
	error = 0;
	for (int i = 0; i < 4; i++) {					/* wrong sizes end the operation too */
		operation = (AIBinder *)&error;
		aborted = 0;
		unwrap(i == 0 ? 68 : i == 1 ? 70 : 69, i == 2 ? 255 : i == 3 ? 257 : 256);
		assert(!strncmp(result, "error ", 6) && !operation && aborted == 1);
	}
	for (int i = -1; i < 40; i += 8) {
		operation = (AIBinder *)&error;
		plain_len = i;
		unwrap(69, 256);
		assert(!strncmp(result, "error ", 6) || i == 32);
	}
	for (int i = 0; i < 100000; i++) {
		static const char *const verbs[] = { "unwrap ", "finish ", "begin ", "new ", "abort", "" };
		int n;

		strcpy(line, verbs[random() % 6]);
		for (n = strlen(line); n < random() % 600; n++)
			line[n] = "0123456789abcdef  xg-"[random() % 21];
		line[n] = 0;
		command(line);
		assert(strncmp(result, "value", 5));
	}
	printf("test-unwrap: ok\n");
	return 0;
}
