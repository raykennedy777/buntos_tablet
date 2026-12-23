// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File format, numbers little endian:
 *   0 "TBFPKEY1" | 8 state | 9 zero[3] | 12 uid | 16 auth | 24 account[32] | 56 key length | 58 zero[2]
 *   60 key | wrapped[256] | iv[12] | box[514] | tag[16]        only in state REC_OK
 * The tag also covers everything before the iv.
 */
#include "record.h"
#include <fcntl.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <sys/stat.h>

static const char magic[] = "TBFPKEY1";

static void put(uint8_t *p, uint64_t v, int n)
{
	for (int i = 0; i < n; i++)
		p[i] = v >> (8 * i);
}

static uint64_t get(const uint8_t *p, int n)
{
	uint64_t v = 0;

	for (int i = 0; i < n; i++)
		v |= (uint64_t)p[i] << (8 * i);
	return v;
}

int rec_parse(struct record *r, const uint8_t *p, size_t n)
{
	size_t want = REC_HEAD;

	memset(r, 0, sizeof *r);
	if (n < REC_HEAD || memcmp(p, magic, 8) || get(p + 9, 3) || get(p + 58, 2))
		return -1;
	r->state = p[8];
	r->uid = get(p + 12, 4);
	r->auth = get(p + 16, 8);
	memcpy(r->account, p + 24, 32);
	r->key_len = get(p + 56, 2);
	if (r->state == REC_OK && r->key_len && r->key_len <= KEY_BLOB_MAX)
		want += r->key_len + WRAPPED + 12 + PADDED + 16;
	else if ((r->state != REC_RENEW && r->state != REC_OFF) || r->key_len)
		return -1;
	if (n != want || !r->auth)
		return -1;
	if (r->state != REC_OK)
		return 0;
	p += REC_HEAD;
	memcpy(r->key, p, r->key_len);
	p += r->key_len;
	memcpy(r->wrapped, p, WRAPPED);
	memcpy(r->iv, p + WRAPPED, 12);
	memcpy(r->box, p + WRAPPED + 12, PADDED);
	memcpy(r->tag, p + WRAPPED + 12 + PADDED, 16);
	return 0;
}

static size_t covered(const struct record *r, uint8_t *p)
{
	size_t k = r->state == REC_OK ? r->key_len : 0;

	memset(p, 0, REC_HEAD);
	memcpy(p, magic, 8);
	p[8] = r->state;
	put(p + 12, r->uid, 4);
	put(p + 16, r->auth, 8);
	memcpy(p + 24, r->account, 32);
	put(p + 56, k, 2);
	if (!k)
		return REC_HEAD;
	memcpy(p + REC_HEAD, r->key, k);
	memcpy(p + REC_HEAD + k, r->wrapped, WRAPPED);
	return REC_HEAD + k + WRAPPED;
}

size_t rec_build(const struct record *r, uint8_t out[REC_MAX])
{
	size_t n = covered(r, out);

	if (r->state != REC_OK)
		return n;
	memcpy(out + n, r->iv, 12);
	memcpy(out + n + 12, r->box, PADDED);
	memcpy(out + n + 12 + PADDED, r->tag, 16);
	return n + 12 + PADDED + 16;
}

static int wrap(const uint8_t *cert, size_t len, const uint8_t key[32], uint8_t out[WRAPPED])
{
	const uint8_t *p = cert;
	X509 *x = d2i_X509(0, &p, len);
	EVP_PKEY *pub = x ? X509_get0_pubkey(x) : 0;
	EVP_PKEY_CTX *c = 0;
	size_t n = WRAPPED;
	int ok = pub && EVP_PKEY_is_a(pub, "RSA") && EVP_PKEY_get_bits(pub) == 8 * WRAPPED &&
		(c = EVP_PKEY_CTX_new(pub, 0)) && EVP_PKEY_encrypt_init(c) > 0 &&
		EVP_PKEY_CTX_set_rsa_padding(c, RSA_PKCS1_OAEP_PADDING) > 0 &&
		EVP_PKEY_CTX_set_rsa_oaep_md(c, EVP_sha256()) > 0 &&
		EVP_PKEY_CTX_set_rsa_mgf1_md(c, EVP_sha256()) > 0 &&
		EVP_PKEY_encrypt(c, out, &n, key, 32) > 0 && n == WRAPPED;

	EVP_PKEY_CTX_free(c);
	X509_free(x);
	return ok ? 0 : -1;
}

int rec_seal(struct record *r, const uint8_t *cert, size_t cert_len, const char *password)
{
	size_t len = strlen(password), n;
	uint8_t key[32], plain[PADDED] = {0}, *head = malloc(REC_MAX);
	EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
	int k, ok;

	ok = head && c && len && len <= MAX_PASSWORD && r->state == REC_OK && r->auth && r->key_len &&
	     r->key_len <= KEY_BLOB_MAX && RAND_priv_bytes(key, sizeof key) > 0 &&
	     RAND_bytes(r->iv, sizeof r->iv) > 0 && !wrap(cert, cert_len, key, r->wrapped);
	if (ok) {
		put(plain, len, 2);
		memcpy(plain + 2, password, len);
		n = covered(r, head);
		ok = EVP_EncryptInit_ex(c, EVP_aes_256_gcm(), 0, key, r->iv) > 0 &&
		     EVP_EncryptUpdate(c, 0, &k, head, n) > 0 &&
		     EVP_EncryptUpdate(c, r->box, &k, plain, PADDED) > 0 && k == PADDED &&
		     EVP_EncryptFinal_ex(c, r->box + PADDED, &k) > 0 && !k &&
		     EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, 16, r->tag) > 0;
	}
	explicit_bzero(key, sizeof key);
	explicit_bzero(plain, sizeof plain);
	EVP_CIPHER_CTX_free(c);
	free(head);
	return ok ? 0 : -1;
}

int rec_open(const struct record *r, const uint8_t key[32], char password[MAX_PASSWORD + 1])
{
	uint8_t plain[PADDED], tag[16], *head = malloc(REC_MAX);
	EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
	size_t n, len = 0;
	int k, ok = 0;

	memcpy(tag, r->tag, 16);
	if (head && c && r->state == REC_OK) {
		n = covered(r, head);
		ok = EVP_DecryptInit_ex(c, EVP_aes_256_gcm(), 0, key, r->iv) > 0 &&
		     EVP_DecryptUpdate(c, 0, &k, head, n) > 0 &&
		     EVP_DecryptUpdate(c, plain, &k, r->box, PADDED) > 0 && k == PADDED &&
		     EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, 16, tag) > 0 &&
		     EVP_DecryptFinal_ex(c, plain + PADDED, &k) > 0 && !k;
		len = ok ? get(plain, 2) : 0;
		ok = len && len <= MAX_PASSWORD;
	}
	if (ok) {
		memcpy(password, plain + 2, len);
		password[len] = 0;
	}
	explicit_bzero(plain, sizeof plain);
	EVP_CIPHER_CTX_free(c);
	free(head);
	return ok ? 0 : -1;
}

/* --- files */
static int open_dir(const char *dir)
{
	int fd = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	struct stat s;

	if (fd >= 0 && (fstat(fd, &s) || s.st_uid != geteuid() || (s.st_mode & 077))) {
		close(fd);
		errno = EPERM;
		return -1;
	}
	return fd;
}

int rec_load(const char *dir, uint32_t uid, struct record *r, const char **why)
{
	uint8_t *buf = 0;
	char name[16];
	struct stat s;
	int d, fd = -1, ret = REC_UNUSABLE;
	ssize_t n;

	memset(r, 0, sizeof *r);
	*why = "";
	snprintf(name, sizeof name, "%u", uid);
	d = open_dir(dir);
	if (d < 0) {
		*why = "wrong owner or mode of the directory";
		return errno == ENOENT ? REC_ABSENT : REC_UNUSABLE;
	}
	fd = openat(d, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		*why = "cannot open the file";
		if (errno == ENOENT)
			ret = REC_ABSENT;
	} else if (fstat(fd, &s) || !S_ISREG(s.st_mode) || s.st_uid != geteuid() ||
		   (s.st_mode & 077) || s.st_nlink != 1) {
		*why = "wrong owner, mode or type of the file";
	} else if (s.st_size > REC_MAX || !(buf = malloc(REC_MAX + 1)) ||
		   (n = read(fd, buf, REC_MAX + 1)) != s.st_size || rec_parse(r, buf, n) || r->uid != uid) {
		*why = "damaged file";
		memset(r, 0, sizeof *r);
	} else {
		ret = 0;
	}
	free(buf);
	if (fd >= 0)
		close(fd);
	close(d);
	return ret;
}

int rec_save(const char *dir, const struct record *r)
{
	uint8_t *buf = malloc(REC_MAX);
	size_t n = buf ? rec_build(r, buf) : 0;
	char name[16], tmp[24];
	int d, fd = -1, ret = -1;

	snprintf(name, sizeof name, "%u", r->uid);
	snprintf(tmp, sizeof tmp, "%s.new", name);
	d = open_dir(dir);
	if (d >= 0 && buf) {
		unlinkat(d, tmp, 0);
		fd = openat(d, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	}
	if (fd >= 0) {
		if (write(fd, buf, n) == (ssize_t)n && !fsync(fd) && !renameat(d, tmp, d, name))
			ret = fsync(d);
		else
			unlinkat(d, tmp, 0);
		close(fd);
	}
	if (d >= 0)
		close(d);
	free(buf);
	return ret;
}

int rec_delete(const char *dir, uint32_t uid)
{
	char name[16];
	int d = open_dir(dir), ret;

	if (d < 0)
		return errno == ENOENT ? 0 : -1;
	snprintf(name, sizeof name, "%u", uid);
	ret = unlinkat(d, name, 0) && errno != ENOENT ? -1 : fsync(d);
	close(d);
	return ret;
}
