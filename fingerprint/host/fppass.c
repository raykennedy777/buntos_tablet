// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * fppass ACCOUNT SECONDS [hold]: fpd starts it with the connection of a client as stdin. It reads one
 * line, the password, and asks PAM if it belongs to ACCOUNT. Then it ends, and the
 * password with it: fpd itself never sees it. SECONDS is how long somebody may need to type it.
 * With "hold", fpkeyd gets a right password for the finger that comes next (../keyring/fpkey.h).
 *
 * Exit: 0 right, 1 wrong, 2 no password came, 3 PAM cannot tell.
 */
#include "../keyring/fpkey.h"
#include <security/pam_appl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>

#define SERVICE "tb375fc-fp"	/* host/password.pam: the password only, never a finger or a face */
#define PAM_SECONDS 20

/* answers only the question for the password */
static int converse(int n, const struct pam_message **ask, struct pam_response **answer, void *password)
{
	struct pam_response *r = n > 0 && n <= PAM_MAX_NUM_MSG ? calloc(n, sizeof *r) : 0;

	if (!r)
		return PAM_CONV_ERR;
	for (int i = 0; i < n; i++) {
		if (ask[i]->msg_style == PAM_PROMPT_ECHO_OFF)
			r[i].resp = strdup(password);
		else if (ask[i]->msg_style == PAM_PROMPT_ECHO_ON)
			goto no;
	}
	*answer = r;
	return PAM_SUCCESS;
no:
	for (int i = 0; i < n; i++) {
		if (r[i].resp)
			explicit_bzero(r[i].resp, strlen(r[i].resp));
		free(r[i].resp);
	}
	free(r);
	return PAM_CONV_ERR;
}

static void hold(const char *user, const char *password)
{
	char line[MAX_LINE + 1];
	int fd = dial(KEY_SOCKET);

	if (fd < 0)
		return;
	if (snprintf(line, sizeof line, "hold %.255s ", user) > 0) {
		to_hex(line + strlen(line), password, strlen(password));
		strcat(line, "\n");
		if (!put_line(fd, line))
			get_line(fd, line, sizeof line, now_ms() + 2000);
		explicit_bzero(line, sizeof line);
	}
	close(fd);
}

int main(int argc, char **argv)
{
	static char password[MAX_PASSWORD + 2];
	struct pam_conv conv = { converse, password };
	struct rlimit none = { 0, 0 };
	pam_handle_t *pam = 0;
	int n, ret, seconds = argc > 2 ? atoi(argv[2]) : 0;

	if (seconds < 1 || seconds > 300)
		return 3;
	alarm(seconds + PAM_SECONDS);
	if (setrlimit(RLIMIT_CORE, &none) || prctl(PR_SET_DUMPABLE, 0))
		return 3;
	if (access("/etc/pam.d/" SERVICE, R_OK)) {	/* PAM would use "other", with all of common-auth */
		fprintf(stderr, "fppass: no /etc/pam.d/" SERVICE "\n");
		return 3;
	}
	mlockall(MCL_CURRENT | MCL_FUTURE);
	n = get_line(0, password, MAX_PASSWORD + 1, now_ms() + seconds * 1000);
	if (n < 0)
		return 2;
	if (!n || strlen(password) != (size_t)n)
		return 1;
	ret = pam_start(SERVICE, argv[1], &conv, &pam);
	if (ret == PAM_SUCCESS)
		ret = pam_authenticate(pam, PAM_DISALLOW_NULL_AUTHTOK | PAM_SILENT);
	if (ret == PAM_SUCCESS)
		ret = pam_acct_mgmt(pam, PAM_SILENT);	/* a locked or old account */
	if (ret == PAM_SUCCESS && argc > 3 && !strcmp(argv[3], "hold"))
		hold(argv[1], password);
	explicit_bzero(password, sizeof password);
	if (pam)
		pam_end(pam, ret);
	switch (ret) {
	case PAM_SUCCESS:
		return 0;
	case PAM_AUTH_ERR: case PAM_CRED_INSUFFICIENT: case PAM_USER_UNKNOWN: case PAM_MAXTRIES:
		return 1;
	}
	fprintf(stderr, "fppass: PAM error %d\n", ret);
	return 3;
}
