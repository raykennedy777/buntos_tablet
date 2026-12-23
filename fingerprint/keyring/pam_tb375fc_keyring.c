// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * PAM side of fpkeyd, for /etc/pam.d/greetd. It never decides about a login: each
 * path returns PAM_IGNORE, and greetd.pam gives it the control [default=ignore].
 *
 *   take   after the claim of a finger match: sets PAM_AUTHTOK for pam_gnome_keyring.
 *          Must come after the claim and before pam_gnome_keyring.
 *   seal   after common-auth accepted a password: lets fpkeyd renew its record.
 */
#include "fpkey.h"
#include <security/pam_ext.h>
#include <security/pam_modules.h>
#include <syslog.h>

#define TAKE_MS 4000
#define SEAL_MS 1500

static int take(pam_handle_t *pam, int fd, const char *user)
{
	char line[MAX_LINE + 1], password[MAX_PASSWORD + 1];
	const void *old = 0;
	int ok = 0;

	if (pam_get_item(pam, PAM_AUTHTOK, &old) != PAM_SUCCESS || old)
		return 0;
	if (snprintf(line, sizeof line, "take %s\n", user) >= (int)sizeof line || put_line(fd, line))
		return -1;
	if (get_line(fd, line, sizeof line, now_ms() + TAKE_MS) > 0 && !strncmp(line, "secret ", 7) &&
	    password_from_hex(password, line + 7) > 0)
		ok = pam_set_item(pam, PAM_AUTHTOK, password) == PAM_SUCCESS;
	explicit_bzero(line, sizeof line);
	explicit_bzero(password, sizeof password);
	return ok ? 0 : -1;
}

static void seal(pam_handle_t *pam, int fd, const char *user)
{
	char line[MAX_LINE + 1];
	const void *password = 0;
	int64_t end = now_ms() + SEAL_MS;
	size_t n;

	if (pam_get_item(pam, PAM_AUTHTOK, &password) != PAM_SUCCESS || !password)
		return;
	/* without a record that needs it, the password does not leave this process */
	if (snprintf(line, sizeof line, "wants %s\n", user) >= (int)sizeof line || put_line(fd, line) ||
	    get_line(fd, line, sizeof line, end) < 0 || strcmp(line, "yes"))
		return;
	n = strlen(password);
	if (!n || n > MAX_PASSWORD ||
	    snprintf(line, sizeof line, "refresh %s ", user) + 2 * n + 2 > sizeof line)
		return;
	to_hex(line + strlen(line), password, n);
	strcat(line, "\n");
	if (!put_line(fd, line))
		get_line(fd, line, sizeof line, end);
	explicit_bzero(line, sizeof line);
}

int pam_sm_authenticate(pam_handle_t *pam, int flags, int argc, const char **argv)
{
	const char *user = 0;
	int fd;

	(void)flags;
	if (argc != 1 || pam_get_user(pam, &user, 0) != PAM_SUCCESS || !user || !*user || strpbrk(user, " \n"))
		return PAM_IGNORE;
	fd = dial(KEY_SOCKET);
	if (fd < 0)
		return PAM_IGNORE;	/* not enabled or not running: as before */
	if (!strcmp(argv[0], "take") && take(pam, fd, user))
		pam_syslog(pam, LOG_NOTICE, "no keyring password from the finger; see: sudo tb375fc-fp keyring status");
	else if (!strcmp(argv[0], "seal"))
		seal(pam, fd, user);
	close(fd);
	return PAM_IGNORE;
}

int pam_sm_setcred(pam_handle_t *pam, int flags, int argc, const char **argv)
{
	(void)pam, (void)flags, (void)argc, (void)argv;
	return PAM_IGNORE;
}
