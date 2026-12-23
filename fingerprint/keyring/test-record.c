// SPDX-License-Identifier: GPL-3.0-or-later
/* The file format of record.c: round trip, damage at each byte, and the rules for the file. */
#include "record.h"
#include <assert.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <sys/stat.h>

static EVP_PKEY *priv;

static size_t certificate(uint8_t *out, size_t cap, int bits)
{
	EVP_PKEY *k = EVP_RSA_gen(bits);
	X509 *x = X509_new();
	uint8_t *p = out;
	int n;

	ASN1_INTEGER_set(X509_get_serialNumber(x), 1);
	X509_gmtime_adj(X509_getm_notBefore(x), 0);
	X509_gmtime_adj(X509_getm_notAfter(x), 60);
	X509_set_pubkey(x, k);
	assert(X509_sign(x, k, EVP_sha256()));
	n = i2d_X509(x, 0);
	assert(n > 0 && (size_t)n <= cap && i2d_X509(x, &p) == n);
	X509_free(x);
	if (bits == 2048 && !priv)
		priv = k;
	else
		EVP_PKEY_free(k);
	return n;
}

static void unwrap(const struct record *r, uint8_t key[32])
{
	EVP_PKEY_CTX *c = EVP_PKEY_CTX_new(priv, 0);
	uint8_t out[WRAPPED];
	size_t n = sizeof out;

	assert(EVP_PKEY_decrypt_init(c) > 0);
	EVP_PKEY_CTX_set_rsa_padding(c, RSA_PKCS1_OAEP_PADDING);
	EVP_PKEY_CTX_set_rsa_oaep_md(c, EVP_sha256());
	EVP_PKEY_CTX_set_rsa_mgf1_md(c, EVP_sha256());
	assert(EVP_PKEY_decrypt(c, out, &n, r->wrapped, WRAPPED) > 0 && n == 32);
	memcpy(key, out, 32);
	EVP_PKEY_CTX_free(c);
}

int main(void)
{
	static struct record a, b;
	static uint8_t cert[4096], small[4096], file[REC_MAX + 1], bad[REC_MAX + 1];
	char password[MAX_PASSWORD + 1], longest[MAX_PASSWORD + 2], dir[] = "/tmp/test-record.XXXXXX", path[64], other[64];
	const char *why;
	uint8_t key[32];
	size_t len = certificate(cert, sizeof cert, 2048), weak = certificate(small, sizeof small, 1024), n;
	int fd;

	/* round trip, also with the longest password */
	a = (struct record){ .state = REC_OK, .uid = 1000, .auth = UINT64_MAX, .key_len = 700 };
	memset(a.key, 0x5a, a.key_len);
	memset(a.account, 7, 32);
	memset(longest, 'x', sizeof longest);
	longest[MAX_PASSWORD] = 0;
	assert(!rec_seal(&a, cert, len, longest));
	unwrap(&a, key);
	assert(!rec_open(&a, key, password) && !strcmp(password, longest));
	assert(!rec_seal(&a, cert, len, "hunter2 \303\244"));
	unwrap(&a, key);
	n = rec_build(&a, file);
	assert(n <= REC_MAX && !memmem(file, n, "hunter2", 7) && !memmem(file, n, key, 32));
	assert(!rec_parse(&b, file, n) && !memcmp(&a, &b, sizeof a));
	assert(!rec_open(&b, key, password) && !strcmp(password, "hunter2 \303\244"));

	/* refused input */
	assert(rec_seal(&b, small, weak, "p") && rec_seal(&b, cert, len - 1, "p") && rec_seal(&b, cert, 0, "p"));
	assert(rec_seal(&b, cert, len, ""));
	longest[MAX_PASSWORD] = 'x';
	assert(rec_seal(&b, cert, len, strndupa(longest, MAX_PASSWORD + 1)));

	/* each length and each changed byte: no parse, or no password, and never a crash */
	for (size_t i = 0; i <= n + 1; i++) {
		uint8_t *exact = malloc(i ? i : 1);	/* so that the sanitizer sees a read past the end */

		memcpy(exact, file, i < n ? i : n);
		if (i > n)
			exact[n] = 0;
		assert(i == n || rec_parse(&b, exact, i));
		free(exact);
	}
	for (size_t i = 0; i < n; i++) {
		memcpy(bad, file, n);
		bad[i] ^= 1 << (i % 8);
		strcpy(password, "unchanged");
		assert(rec_parse(&b, bad, n) || rec_open(&b, key, password));
		assert(!strcmp(password, "unchanged"));
	}
	key[5] ^= 1;
	assert(rec_open(&a, key, password));
	key[5] ^= 1;
	srandom(1);
	for (int i = 0; i < 20000; i++) {
		size_t l = random() % 200;

		for (size_t j = 0; j < l; j++)
			bad[j] = random();
		if (l > 9 && i % 2)
			memcpy(bad, "TBFPKEY1\1\0\0", 12);
		assert(rec_parse(&b, bad, l));
	}

	/* without a secret */
	b = a;
	b.state = REC_OFF;
	n = rec_build(&b, file);
	assert(n == REC_HEAD && !rec_parse(&b, file, n) && b.state == REC_OFF && b.auth == a.auth && !b.key_len);
	assert(rec_open(&b, key, password));

	/* files */
	assert(mkdtemp(dir));
	snprintf(path, sizeof path, "%s/1000", dir);
	snprintf(other, sizeof other, "%s/x", dir);
	assert(rec_load(dir, 1000, &b, &why) == REC_ABSENT);
	assert(!rec_save(dir, &a) && !rec_load(dir, 1000, &b, &why) && !memcmp(&a, &b, sizeof a));
	assert(!chmod(path, 0640) && rec_load(dir, 1000, &b, &why) == REC_UNUSABLE && !b.state);
	assert(!chmod(path, 0600) && !link(path, other) && rec_load(dir, 1000, &b, &why) == REC_UNUSABLE);
	assert(!unlink(path) && !symlink("x", path) && rec_load(dir, 1000, &b, &why) == REC_UNUSABLE);
	assert(!rec_save(dir, &a) && !rec_load(dir, 1000, &b, &why));	/* replaces the link, not its target */
	assert(!rename(path, other) && !unlink(other));
	assert(!mkfifo(path, 0600) && rec_load(dir, 1000, &b, &why) == REC_UNUSABLE && !unlink(path));
	a.uid = 1001;
	assert(!rec_save(dir, &a));
	snprintf(other, sizeof other, "%s/1001", dir);
	assert(!rename(other, path) && rec_load(dir, 1000, &b, &why) == REC_UNUSABLE);	/* of another user */
	fd = open(path, O_WRONLY | O_TRUNC);
	assert(fd >= 0 && !ftruncate(fd, REC_MAX + 1) && !close(fd));
	assert(rec_load(dir, 1000, &b, &why) == REC_UNUSABLE);
	assert(!chmod(dir, 0755) && rec_load(dir, 1000, &b, &why) == REC_UNUSABLE && rec_save(dir, &a));
	assert(!chmod(dir, 0700) && !rec_delete(dir, 1000) && !rec_delete(dir, 1000));
	assert(!rmdir(dir) && rec_load(dir, 1000, &b, &why) == REC_ABSENT && !rec_delete(dir, 1000));
	EVP_PKEY_free(priv);
	puts("test-record: ok");
	return 0;
}
