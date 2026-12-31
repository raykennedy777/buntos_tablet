// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * fpkeyd: seals the login password of a user with a KeyMint key that needs a fresh
 * finger match for each use, and opens it in the match that logs the user in.
 * Requests: fpkey.h. File: record.c. Design and limits: README.md.
 *
 * One request at a time. Each wait for KeyMint has a limit, and the clients have
 * shorter ones: without an answer in time the login goes on without the keyring.
 */
#include "record.h"
#include <crypt.h>
#include <dirent.h>
#include <fcntl.h>
#include <grp.h>
#include <openssl/evp.h>
#include <pwd.h>
#include <shadow.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/stat.h>

#ifdef FPKEY_TEST
#define RECORDS test_path("records")
#define ACCOUNTS test_path("shadow")
static int test_number(const char *name, int normal)
{
	const char *v = getenv(name);

	return v ? atoi(v) : normal;
}
#define HOLD_MS test_number("FPKEY_TEST_HOLD", 10000)
#define FINGER_MS test_number("FPKEY_TEST_FINGER", 600000)
#define DOWN_MS test_number("FPKEY_TEST_DOWN", 60000)
#else
#define RECORDS "/var/lib/tb375fc-fp/keyring"
#define ROOT "/var/lib/tb375fc-fp/root"
#define KEYMINT "/vendor/bin/hw/android.hardware.security.keymint@3.0-service.beanpod"
#define HOLD_MS 10000	/* from the match to the PAM module; fpd gives its claim as long */
#define FINGER_MS 600000	/* from a password to the new finger that it is for */
#define DOWN_MS 60000	/* leave KeyMint alone after it hung */
#endif
#define PARK_MS 3000	/* a "take" that came before the match was handled */
#define IDLE_MS 5000	/* a client that sends no request */
#define FIRST_MS 10000	/* from "first" to the PAM module of the same login */
#define LINK_MS 180000

enum { KM_SHORT = 3000, KM_KEY = 30000 };
enum { KM_DOWN = 1, KM_WRONG = 2, NOT_AUTHENTICATED = -26, INVALID_KEY = -33, NEEDS_UPGRADE = -62 };
#define TOKEN 69

struct client {
	int fd;			/* -1: free */
	int64_t until;		/* 0: no limit */
	int waits;		/* a parked "take" of this user */
	uint32_t uid;
	size_t len;
	char buf[MAX_LINE + 1];
};

static struct client clients[8];
/* the scan that is on */
static struct { enum { NONE, LOGIN, LINK, PROVE } kind; struct client *owner; uint64_t challenge; struct record rec; } op;
/* "enable" that is on */
static struct { struct client *owner; int stage; uint32_t uid; char password[MAX_PASSWORD + 1]; struct record rec; } link_;
/* the opened password, for one "take" */
static struct opened { uint32_t uid; int64_t until; char password[MAX_PASSWORD + 1]; } ready;
/* the password of a user who is about to add a finger */
static struct opened held;
/* who logs in without having a finger */
static struct { uint32_t uid; int64_t until; } first;

static struct { int in, out; pid_t pid; int64_t down_until; } km = { -1, -1, 0, 0 };
static char ask[2 * KEY_BLOB_MAX + 1024], reply[4 * KEY_BLOB_MAX + 64];

__attribute__((format(printf, 1, 2))) static void say(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

/* --- KeyMint: the stock service in the Android chroot, driven by kmd.c */
static void km_stop(void)
{
	if (km.in >= 0)
		close(km.in);
	if (km.out >= 0)
		close(km.out);
	km.in = km.out = -1;
	if (km.pid > 0)
		kill(km.pid, SIGKILL);	/* SIGCHLD is ignored: no wait, it may hang in the TEE driver */
	km.pid = 0;
}

static void km_child(void)
{
#ifdef FPKEY_TEST
	char *argv[] = { (char *)test_path("keymint"), 0 };

	prctl(PR_SET_PDEATHSIG, SIGKILL);
	execv(argv[0], argv);
#else
	char *argv[] = { (char *)KEYMINT, 0 };
	char *envp[] = { (char *)"LD_PRELOAD=/system/lib64/libkmshim.so:/system/lib64/libkmd.so", 0 };
	struct passwd *u = getpwnam("tb375fc-fp");

	if (!u || !u->pw_uid || chroot(ROOT) || chdir("/") || setgroups(0, 0) ||
	    setresgid(u->pw_gid, u->pw_gid, u->pw_gid) || setresuid(u->pw_uid, u->pw_uid, u->pw_uid))
		_exit(126);
	prctl(PR_SET_PDEATHSIG, SIGKILL);
	execve(argv[0], argv, envp);
#endif
	_exit(127);
}

/* sends ASK, if there is one, and reads one line to REPLY */
static int km_line(int ms)
{
	int64_t end = now_ms() + ms;
	size_t n = 0, len = strlen(ask);
	struct pollfd p = { .fd = km.out, .events = POLLIN };

	if (len && write(km.in, ask, len) != (ssize_t)len)
		return -1;
	while (n < sizeof reply - 1) {
		int64_t left = end - now_ms();
		ssize_t r;

		if (left <= 0 || (poll(&p, 1, left) < 0 && errno != EINTR))
			return -1;
		if (!(p.revents & (POLLIN | POLLHUP)))
			continue;
		r = read(km.out, reply + n, sizeof reply - 1 - n);
		if (r <= 0)
			return -1;
		n += r;
		if (reply[n - 1] == '\n') {
			reply[n - 1] = 0;
			return memchr(reply, '\n', n - 1) ? -1 : 0;
		}
	}
	return -1;
}

static int km_start(void)
{
	int in[2], out[2];

	if (pipe2(in, O_CLOEXEC))
		return -1;
	if (pipe2(out, O_CLOEXEC)) {
		close(in[0]);
		close(in[1]);
		return -1;
	}
	km.pid = fork();
	if (!km.pid) {
		int null = open("/dev/null", O_WRONLY);

		/* its log can hold parts of keys */
		if (dup2(in[0], 0) < 0 || dup2(out[1], 1) < 0 || null < 0 || dup2(null, 2) < 0)
			_exit(125);
		signal(SIGCHLD, SIG_DFL);
		signal(SIGPIPE, SIG_DFL);
		km_child();
	}
	close(in[0]);
	close(out[1]);
	km.in = in[1];
	km.out = out[0];
	ask[0] = 0;
	if (km.pid < 0 || km_line(4000) || strcmp(reply, "ready")) {
		km_stop();
		return -1;
	}
	return 0;
}

/*
 * Runs the request in ASK. Returns 0 with the answer in REPLY, the error of KeyMint
 * (negative), KM_WRONG for a refused request, or KM_DOWN.
 */
static int km_run(int ms)
{
	int where, code, ret = 0;
	char end;

	if (km.in < 0) {
		char keep[sizeof ask];

		if (now_ms() < km.down_until)
			return KM_DOWN;
		memcpy(keep, ask, sizeof ask);
		ret = km_start();
		memcpy(ask, keep, sizeof ask);
		if (ret) {
			say("KeyMint does not start");
			km.down_until = now_ms() + DOWN_MS;
			return KM_DOWN;
		}
	}
	if (km_line(ms)) {
		say("KeyMint does not answer");
		km_stop();
		km.down_until = now_ms() + DOWN_MS;
		ret = KM_DOWN;
	} else if (sscanf(reply, "error %d %d%c", &where, &code, &end) == 2) {
		ret = where == 2 && code < 0 ? code : KM_WRONG;
	}
	explicit_bzero(ask, sizeof ask);
	return ret;
}

static int km_begin(const struct record *r, uint64_t *challenge)
{
	int ret, n = sprintf(ask, "begin ");
	char *end;

	to_hex(ask + n, r->key, r->key_len);
	strcat(ask, "\n");
	ret = km_run(KM_SHORT);
	if (ret)
		return ret;
	if (strncmp(reply, "challenge ", 10) || reply[10] < '0' || reply[10] > '9')
		return KM_WRONG;
	errno = 0;
	*challenge = strtoull(reply + 10, &end, 10);
	return *challenge && !*end && !errno ? 0 : KM_WRONG;
}

static void km_abort(void)
{
	if (km.in < 0)
		return;
	strcpy(ask, "abort\n");
	km_run(KM_SHORT);
}

/* the token of the match opens K, and K opens the password */
static int km_open(const struct record *r, const uint8_t *token, char password[MAX_PASSWORD + 1])
{
	uint8_t key[32];
	int ret, n = sprintf(ask, "unwrap ");

	to_hex(ask + n, token, TOKEN);
	strcat(ask, " ");
	to_hex(ask + strlen(ask), r->wrapped, WRAPPED);
	strcat(ask, "\n");
	ret = km_run(KM_SHORT);
	if (!ret && (strncmp(reply, "value ", 6) || from_hex(key, 32, reply + 6) != 32 ||
		     rec_open(r, key, password)))
		ret = KM_WRONG;
	explicit_bzero(key, sizeof key);
	explicit_bzero(reply, sizeof reply);
	return ret;
}

/* a new key for this authenticator, and the password sealed with it */
static int km_seal(struct record *r, const char *password)
{
	static uint8_t cert[KEY_BLOB_MAX];
	char *key, *crt;
	int ret, n, c;

	sprintf(ask, "new %llu\n", (unsigned long long)r->auth);
	ret = km_run(KM_KEY);
	if (ret)
		return ret;
	key = !strncmp(reply, "key ", 4) ? reply + 4 : 0;
	crt = key ? strchr(key, ' ') : 0;
	if (!crt)
		return KM_WRONG;
	*crt++ = 0;
	n = from_hex(r->key, sizeof r->key, key);
	c = from_hex(cert, sizeof cert, crt);
	if (n < 1 || c < 1)
		return KM_WRONG;
	r->key_len = n;
	r->state = REC_OK;
	return rec_seal(r, cert, c, password) ? KM_WRONG : 0;
}

/* --- accounts */
/* Finds the user. HASH identifies the password now. With a PASSWORD, it must be the right one. */
static int account(const char *name, uint32_t *uid, uint8_t hash[32], const char *password)
{
	static struct crypt_data data;
	struct passwd *u = getpwnam(name);
	struct spwd *s = 0;
	int ok;

	if (!u)
		return -1;
	*uid = u->pw_uid;
#ifdef FPKEY_TEST
	FILE *f = fopen(ACCOUNTS, "re");

	while (f && (s = fgetspent(f)) && strcmp(s->sp_namp, name))
		;
	if (f)
		fclose(f);
#else
	s = getspnam(name);
	endspent();
#endif
	ok = s && s->sp_pwdp[0] &&
	     EVP_Digest(s->sp_pwdp, strlen(s->sp_pwdp), hash, 0, EVP_sha256(), 0) > 0;
	if (ok && password) {
		const char *got = crypt_r(password, s->sp_pwdp, &data);

		ok = got && got[0] != '*' && !strcmp(got, s->sp_pwdp);
		explicit_bzero(&data, sizeof data);
	}
	return ok ? 0 : -1;
}

/* keeps who and which fingers, forgets the secret */
static void retire(const struct record *old, enum rec_state state, const char *why)
{
	static struct record r;

	r = *old;
	r.state = state;
	r.key_len = 0;
	say("user %u: %s", r.uid, why);
	if (rec_save(RECORDS, &r))
		say("user %u: cannot write the record", r.uid);
}

/* --- requests */
static void drop(struct client *c)
{
	if (c->fd < 0)
		return;
	close(c->fd);
	c->fd = -1;
	explicit_bzero(c->buf, sizeof c->buf);
	c->len = 0;
	c->waits = 0;
	if (op.owner == c) {
		int login = op.kind != LINK || link_.stage == 2;

		op.kind = NONE;
		op.owner = 0;
		if (login)
			km_abort();
	}
	if (link_.owner == c)
		explicit_bzero(&link_, sizeof link_);
}

static void answer(struct client *c, const char *text)
{
	if (c->fd >= 0)
		put_line(c->fd, text);
}

static void link_end(const char *text)
{
	struct client *c = link_.owner;

	if (!c)
		return;
	answer(c, text);
	drop(c);
}

static void forget_ready(void)
{
	explicit_bzero(&ready, sizeof ready);
}

static void hold(uint32_t uid, const char *password)
{
	held.uid = uid;
	held.until = now_ms() + FINGER_MS;
	strcpy(held.password, password);
}

static void give(struct client *c, uint32_t uid)
{
	char line[2 * MAX_PASSWORD + 16];

	if (ready.until <= now_ms() || ready.uid != uid) {
		answer(c, "no secret\n");
	} else {
		strcpy(line, "secret ");
		to_hex(line + 7, ready.password, strlen(ready.password));
		strcat(line, "\n");
		answer(c, line);
		explicit_bzero(line, sizeof line);
		forget_ready();
	}
	drop(c);
}

static void give_parked(void)
{
	for (struct client *c = clients; c < clients + 8; c++)
		if (c->fd >= 0 && c->waits)
			give(c, c->uid);
}

/* a scan starts: its number comes from KeyMint, so that this one match can open the password */
static void begin(struct client *c, const char *name, int kind)
{
	int linking = kind == LINK;
	uint8_t hash[32];
	uint32_t uid;
	uint64_t n = 0;
	const char *why;
	char line[40];
	int ret;

	if (op.owner)
		drop(op.owner);		/* the newest scan wins */
	forget_ready();
	if (account(name, &uid, hash, 0))
		goto no;
	if (linking) {
		if (!link_.owner || link_.uid != uid)
			goto no;
		if (link_.stage == 1) {
			if (getrandom(&n, sizeof n, 0) != sizeof n || !n)
				goto no;
		} else if (km_begin(&link_.rec, &n)) {
			link_end("failed KeyMint does not start an operation.\n");
			goto no;
		}
	} else {
		ret = rec_load(RECORDS, uid, &op.rec, &why);
		if (ret == REC_UNUSABLE)
			say("user %u: the record is not used: %s", uid, why);
		if (ret || op.rec.state != REC_OK)
			goto no;
		if (memcmp(hash, op.rec.account, 32)) {
			say("user %u: the password changed: log in with it once", uid);
			goto no;
		}
		ret = km_begin(&op.rec, &n);
		if (ret == INVALID_KEY || ret == NEEDS_UPGRADE)
			retire(&op.rec, REC_RENEW, "KeyMint does not accept its key any more: log in with the password once");
		else if (ret)
			say("KeyMint does not start an operation (%d)", ret);
		if (ret)
			goto no;
	}
	op.kind = kind;
	op.owner = c;
	op.challenge = n;
	c->until = 0;		/* the login screen can wait for hours */
	snprintf(line, sizeof line, "challenge %llu\n", (unsigned long long)n);
	return answer(c, line);
no:
	answer(c, "no secret\n");
	drop(c);
}

/* Checks the public fields. Only KeyMint can check the signature. */
static int identity(const uint8_t *t, uint64_t challenge, uint64_t *auth)
{
	static const uint8_t zero[32];
	uint64_t got, user;

	memcpy(&got, t + 1, 8);
	memcpy(&user, t + 9, 8);
	memcpy(auth, t + 17, 8);
	return t[0] || got != challenge || !*auth || *auth == user || memcmp(t + 25, "\0\0\0\2", 4) ||
	       !memcmp(t + 29, zero, 8) || !memcmp(t + 37, zero, 32) ? -1 : 0;
}

static void linked(const uint8_t *token, uint64_t auth)
{
	static char password[MAX_PASSWORD + 1];
	int ret;

	if (!link_.owner)
		return km_abort();
	if (link_.stage == 1) {
		link_.rec.auth = auth;
		ret = km_seal(&link_.rec, link_.password);
		if (ret) {
			say("enable: no key (%d)", ret);
			return link_end("failed KeyMint did not make a key.\n");
		}
		link_.stage = 2;
		return answer(link_.owner, "touch\n");
	}
	ret = auth != link_.rec.auth ? KM_WRONG : km_open(&link_.rec, token, password);
	if (!ret && strcmp(password, link_.password))
		ret = KM_WRONG;
	explicit_bzero(password, sizeof password);
	if (ret)
		say("enable: the test failed (%d)", ret);
	else
		say("user %u: enabled", link_.uid);
	link_end(ret ? "failed The second touch did not open the password.\n" :
		 rec_save(RECORDS, &link_.rec) ? "failed Cannot write the record.\n" : "done\n");
}

static void finish(struct client *c, const char *hex)
{
	uint8_t token[TOKEN];
	uint64_t auth;
	int ret, kind = op.kind, good;

	if (op.owner != c || kind == NONE)
		return;
	good = from_hex(token, TOKEN, hex) == TOKEN && !identity(token, op.challenge, &auth);
	op.kind = NONE;
	op.owner = 0;
	if (!good) {
		say("the match does not belong to this scan");
		km_abort();
		if (kind == LINK)
			link_end("failed The reader gave no valid token.\n");
	} else if (kind == LINK) {
		linked(token, auth);
	} else if (auth != op.rec.auth) {
		km_abort();
		retire(&op.rec, REC_OFF, "the enrolled fingers changed: enable the keyring link again");
	} else {
		ret = km_open(&op.rec, token, ready.password);
		if (ret) {
			forget_ready();
			say("user %u: the match did not open the password (%d%s)", op.rec.uid, ret,
			    ret == NOT_AUTHENTICATED ? ", token refused" : "");
		} else if (kind == PROVE) {
			hold(op.rec.uid, ready.password);
			forget_ready();
		} else {
			ready.uid = op.rec.uid;
			ready.until = now_ms() + HOLD_MS;
		}
	}
	explicit_bzero(token, sizeof token);
	give_parked();
}

/* PAM accepted a password. Make a new record if the old one no longer fits. */
static void refresh(const char *name, const char *hex)
{
	static struct record r;
	char password[MAX_PASSWORD + 1];
	uint8_t hash[32];
	uint32_t uid;
	const char *why;
	int ret;

	if (password_from_hex(password, hex) < 1 || account(name, &uid, hash, password))
		goto out;
	ret = rec_load(RECORDS, uid, &r, &why);
	if (ret == REC_ABSENT && first.uid == uid && first.until > now_ms()) {
		hold(uid, password);
	} else if (!ret && r.state != REC_OFF && (r.state == REC_RENEW || memcmp(r.account, hash, 32))) {
		memcpy(r.account, hash, 32);
		ret = km_seal(&r, password);
		if (ret)
			retire(&r, REC_RENEW, "cannot seal the new password now: the next password login tries again");
		else if (rec_save(RECORDS, &r))
			say("user %u: cannot write the record", uid);
		else
			say("user %u: sealed the new password", uid);
	}
out:
	first.until = 0;
	explicit_bzero(password, sizeof password);
}

static void enable(struct client *c, const char *name, const char *hex)
{
	if (link_.owner)
		return answer(c, "failed Another \"enable\" is running.\n"), drop(c);
	if (password_from_hex(link_.password, hex) < 1 ||
	    account(name, &link_.uid, link_.rec.account, link_.password)) {
		explicit_bzero(&link_, sizeof link_);
		return answer(c, "failed The password is not right.\n"), drop(c);
	}
	link_.owner = c;
	link_.stage = 1;
	link_.rec.uid = link_.uid;
	c->until = now_ms() + LINK_MS;
	answer(c, "touch\n");
}

/*
 * A finger was added: KeyMint opens no old key any more. With the new authenticator ID, AUTH, the held
 * password gets a new key at once, and the other users need one login with the password. Without it, all are off.
 */
static void enrolled(const char *name, uint64_t auth)
{
	static struct record r;
	uint8_t hash[32];
	uint32_t uid;
	DIR *d = opendir(RECORDS);
	const char *why;
	struct dirent *e;
	char *end;

	forget_ready();
	link_end("failed A finger was added at the same time.\n");
	while (d && (e = readdir(d))) {
		unsigned long n = strtoul(e->d_name, &end, 10);

		if (end == e->d_name || *end || rec_load(RECORDS, n, &r, &why))
			continue;
		if (auth) {
			r.auth = auth;
			retire(&r, REC_RENEW, "a finger was added: log in with the password once");
		} else if (r.state != REC_OFF) {
			retire(&r, REC_OFF, "a finger was added: enable the keyring link again");
		}
	}
	if (d)
		closedir(d);
	if (auth && held.until > now_ms() && !account(name, &uid, hash, held.password) && uid == held.uid) {
		memset(&r, 0, sizeof r);
		r.uid = uid;
		r.auth = auth;
		memcpy(r.account, hash, 32);
		if (km_seal(&r, held.password))
			retire(&r, REC_RENEW, "cannot seal the password now: log in with the password once");
		else if (rec_save(RECORDS, &r))
			say("user %u: cannot write the record", uid);
		else
			say("user %u: sealed the password for the new finger", uid);
	}
	explicit_bzero(&held, sizeof held);
	say("the new finger is known%s", auth ? "" : ", but not its ID");
}

static const char *status(const char *name)
{
	static struct record r;
	uint8_t hash[32];
	uint32_t uid;
	const char *why;

	if (account(name, &uid, hash, 0))
		return "No such user, or no password.\n";
	switch (rec_load(RECORDS, uid, &r, &why)) {
	case REC_ABSENT:
		return "Off.\n";
	case REC_UNUSABLE:
		return "Off: the record is damaged. Run: sudo tb375fc-fp keyring enable\n";
	}
	if (r.state == REC_OFF)
		return "Off: the fingers changed after this was enabled. Run: sudo tb375fc-fp keyring enable\n";
	if (r.state == REC_RENEW || memcmp(r.account, hash, 32))
		return "Waiting: a finger was added, or the password or its key changed. Log in with the password once.\n";
	return now_ms() < km.down_until ? "On, but KeyMint does not answer now.\n" :
		"On: a finger at the login screen also opens the keyring.\n";
}

static void request(struct client *c, char *line)
{
	char *save, *verb = strtok_r(line, " ", &save), *name = strtok_r(0, " ", &save),
	     *more = strtok_r(0, " ", &save);
	uint8_t hash[32];
	uint32_t uid;
	static struct record r;
	const char *why;

	if (!verb || strtok_r(0, " ", &save))
		return drop(c);
	if (!strcmp(verb, "finish") && name && !more) {
		finish(c, name);
		return drop(c);
	}
	if (!strcmp(verb, "enrolled") && !name == !more) {
		char *end = 0;
		uint64_t auth = more ? strtoull(more, &end, 10) : 0;

		enrolled(name, end && !*end ? auth : 0);
		return drop(c);
	}
	if (!strcmp(verb, "forget") && !name) {
		explicit_bzero(&held, sizeof held);
		first.until = 0;
		return drop(c);
	}
	if (c == op.owner || c == link_.owner || c->waits || !name)
		return drop(c);
	if (!strcmp(verb, "enable") && more)
		return enable(c, name, more);
	if (!strcmp(verb, "refresh") && more) {
		answer(c, "ok\n");	/* the login does not wait for the new key */
		refresh(name, more);
		return drop(c);
	}
	if (!strcmp(verb, "hold") && more) {
		char password[MAX_PASSWORD + 1];
		int ok = password_from_hex(password, more) > 0 && !account(name, &uid, hash, password);

		if (ok)
			hold(uid, password);
		explicit_bzero(password, sizeof password);
		answer(c, ok ? "ok\n" : "no\n");
		return drop(c);
	}
	if (more)
		return drop(c);
	if (!strcmp(verb, "begin") || !strcmp(verb, "link") || !strcmp(verb, "prove"))
		return begin(c, name, *verb == 'l' ? LINK : *verb == 'p' ? PROVE : LOGIN);
	if (!strcmp(verb, "status")) {
		answer(c, status(name));
	} else if (!account(name, &uid, hash, 0)) {
		if (!strcmp(verb, "take")) {
			if (op.kind != LOGIN || op.rec.uid != uid)
				return give(c, uid);
			c->waits = 1;
			c->uid = uid;
			c->until = now_ms() + PARK_MS;
			return;
		}
		if (!strcmp(verb, "first")) {
			first.uid = uid;
			first.until = now_ms() + FIRST_MS;
		}
		if (!strcmp(verb, "wants")) {
			int ret = rec_load(RECORDS, uid, &r, &why);

			return answer(c, (ret == REC_ABSENT && first.uid == uid && first.until > now_ms()) ||
				      (!ret && r.state != REC_OFF && (r.state == REC_RENEW || memcmp(r.account, hash, 32))) ?
				      "yes\n" : "no\n");
		}
		if (!strcmp(verb, "disable")) {
			forget_ready();
			answer(c, rec_delete(RECORDS, uid) ? "Cannot delete the record.\n" : "Off.\n");
		}
	}
	drop(c);
}

static void readable(struct client *c)
{
	ssize_t n = recv(c->fd, c->buf + c->len, MAX_LINE - c->len, 0);
	char *end;

	if (n < 0 && (errno == EAGAIN || errno == EINTR))
		return;
	if (n <= 0)
		return drop(c);
	c->len += n;
	while (c->fd >= 0 && (end = memchr(c->buf, '\n', c->len))) {
		size_t used = end + 1 - c->buf;

		*end = 0;
		if (strlen(c->buf) != used - 1)
			return drop(c);
		request(c, c->buf);
		if (c->fd < 0)
			return;
		memmove(c->buf, c->buf + used, c->len - used);
		c->len -= used;
		explicit_bzero(c->buf + c->len, sizeof c->buf - c->len);
	}
	if (c->len == MAX_LINE)
		drop(c);
}

/* --- the service */
static void notify_systemd(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	const char *path = getenv("NOTIFY_SOCKET");
	int fd;

	if (!path || strlen(path) >= sizeof a.sun_path)
		return;
	strcpy(a.sun_path, path);
	if (a.sun_path[0] == '@')
		a.sun_path[0] = 0;
	fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return;
	if (sendto(fd, "READY=1", 7, MSG_NOSIGNAL, (struct sockaddr *)&a,
		   offsetof(struct sockaddr_un, sun_path) + strlen(path)) < 0)
		say("no answer to systemd");
	close(fd);
}

int main(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	struct rlimit none = { 0, 0 };
	int s, tries;

	umask(077);
	signal(SIGPIPE, SIG_IGN);
	signal(SIGCHLD, SIG_IGN);
	if (setrlimit(RLIMIT_CORE, &none) || prctl(PR_SET_DUMPABLE, 0))
		return 1;
#if defined __SANITIZE_ADDRESS__
	say("no mlock in this build");
#else
	if (mlockall(MCL_CURRENT | MCL_FUTURE))
		say("mlockall: %s", strerror(errno));
#endif
	for (struct client *c = clients; c < clients + 8; c++)
		c->fd = -1;
	if (mkdir(RECORDS, 0700) && errno != EEXIST)
		say("%s: %s", RECORDS, strerror(errno));
	strncpy(a.sun_path, KEY_SOCKET, sizeof a.sun_path - 1);
	unlink(a.sun_path);
	s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 8)) {
		say("socket: %s", strerror(errno));
		return 1;
	}
	/* At boot the TEE daemon may need a moment. fpd starts after us, so end this soon. */
	for (tries = 0; tries < 8 && km_start(); tries++)
		usleep(500000);
	say(km.in < 0 ? "KeyMint does not start; the login works without the keyring" : "KeyMint runs");
	notify_systemd();

	for (;;) {
		struct pollfd p[9] = { { .fd = s, .events = POLLIN } };
		int64_t now = now_ms(), next = ready.until ? ready.until : INT64_MAX;
		int i;

		if (held.until && held.until <= now)
			explicit_bzero(&held, sizeof held);
		if (held.until && held.until < next)
			next = held.until;
		for (i = 0; i < 8; i++) {
			struct client *c = clients + i;

			if (c->fd >= 0 && c->until && c->until <= now) {
				if (c->waits)
					answer(c, "no secret\n");
				if (c == link_.owner)
					answer(c, "failed Too slow.\n");
				drop(c);
			}
			p[i + 1].fd = c->fd;
			p[i + 1].events = POLLIN;
			if (c->fd >= 0 && c->until && c->until < next)
				next = c->until;
		}
		if (ready.until && ready.until <= now) {
			forget_ready();
			continue;
		}
		if (poll(p, 9, next == INT64_MAX ? -1 : (int)(next - now) + 1) < 0) {
			if (errno == EINTR)
				continue;
			return 1;
		}
		for (i = 0; i < 8; i++)
			if (p[i + 1].revents && clients[i].fd == p[i + 1].fd && p[i + 1].fd >= 0)
				readable(clients + i);
		if (p[0].revents & POLLIN) {
			int fd = accept4(s, 0, 0, SOCK_CLOEXEC | SOCK_NONBLOCK);

			for (i = 0; fd >= 0 && i < 8; i++) {
				if (clients[i].fd >= 0)
					continue;
				if (!same_user(fd))
					break;
				clients[i].fd = fd;
				clients[i].until = now_ms() + IDLE_MS;
				fd = -1;
			}
			if (fd >= 0)
				close(fd);
		}
	}
}
