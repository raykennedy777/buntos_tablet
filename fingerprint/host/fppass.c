// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * fppass ACCOUNT: fpd starts it with the connection of a client as stdin. It reads one
 * line, the password, and asks PAM if it belongs to ACCOUNT. Then it ends, and the
 * password with it: fpd itself never sees it.
 *
 * Exit: 0 right, 1 wrong, 2 no password came, 3 PAM cannot tell.
 */
#include "../keyring/fpkey.h"
#include <security/pam_appl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>

#define SERVICE "tb375fc-fp"	/* host/password.pam: the password only, never a finger or a face */
#define LINE_MS 10000
#define ALL_SECONDS 30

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

int main(int argc, char **argv)
{
	static char password[MAX_PASSWORD + 2];
	struct pam_conv conv = { converse, password };
	struct rlimit none = { 0, 0 };
	pam_handle_t *pam = 0;
	int n, ret;

	alarm(ALL_SECONDS);
	if (argc != 2 || setrlimit(RLIMIT_CORE, &none) || prctl(PR_SET_DUMPABLE, 0))
		return 3;
	if (access("/etc/pam.d/" SERVICE, R_OK)) {	/* PAM would use "other", with all of common-auth */
		fprintf(stderr, "fppass: no /etc/pam.d/" SERVICE "\n");
		return 3;
	}
	mlockall(MCL_CURRENT | MCL_FUTURE);
	n = get_line(0, password, MAX_PASSWORD + 1, now_ms() + LINE_MS);
	if (n < 0)
		return 2;
	if (!n || strlen(password) != (size_t)n)
		return 1;
	ret = pam_start(SERVICE, argv[1], &conv, &pam);
	if (ret == PAM_SUCCESS)
		ret = pam_authenticate(pam, PAM_DISALLOW_NULL_AUTHTOK | PAM_SILENT);
	if (ret == PAM_SUCCESS)
		ret = pam_acct_mgmt(pam, PAM_SILENT);	/* a locked or old account */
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
