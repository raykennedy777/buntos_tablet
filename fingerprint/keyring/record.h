/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The sealed login password of one user. A random key K encrypts the password
 * (AES-256-GCM). The KeyMint key in the record encrypts K. So K alone, which the
 * KeyMint process sees, or the file alone, which a thief has, gives nothing.
 */
#ifndef RECORD_H
#define RECORD_H
#include "fpkey.h"

#define KEY_BLOB_MAX 8192
#define WRAPPED 256		/* RSA-2048 */
#define PADDED (2 + MAX_PASSWORD)	/* the file does not show the length */
#define REC_HEAD 60
#define REC_MAX (REC_HEAD + KEY_BLOB_MAX + WRAPPED + 12 + PADDED + 16)

enum rec_state {
	REC_OK = 1,
	REC_RENEW,	/* no secret inside: the next password login makes a new one */
	REC_OFF,	/* no secret inside: the fingers changed and nobody told the new ID. The owner must enable it again */
};

struct record {
	uint8_t state;
	uint32_t uid;
	uint64_t auth;		/* authenticator ID: changes when a finger is added */
	uint8_t account[32];	/* hash of the shadow field: changes with the password */
	uint16_t key_len;
	uint8_t key[KEY_BLOB_MAX], wrapped[WRAPPED], iv[12], box[PADDED], tag[16];
};

int rec_parse(struct record *, const uint8_t *, size_t);
size_t rec_build(const struct record *, uint8_t out[REC_MAX]);
/* The caller fills state, uid, auth, account and key. CERT is the X.509 of the KeyMint key. */
int rec_seal(struct record *, const uint8_t *cert, size_t cert_len, const char *password);
int rec_open(const struct record *, const uint8_t key[32], char password[MAX_PASSWORD + 1]);

enum { REC_ABSENT = -1, REC_UNUSABLE = -2 };
/* DIR must be a directory of this user with mode 700. WHY gets a fixed text. */
int rec_load(const char *dir, uint32_t uid, struct record *, const char **why);
int rec_save(const char *dir, const struct record *);
int rec_delete(const char *dir, uint32_t uid);
#endif
