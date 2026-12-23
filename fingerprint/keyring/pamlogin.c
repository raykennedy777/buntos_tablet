// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * pamlogin SERVICE USER COMMAND: a login as greetd does it, for test_pam.py. The answer to a
 * password prompt is the first line of stdin. Prints the results, then runs COMMAND as USER.
 */
#include <grp.h>
#include <pwd.h>
#include <security/pam_appl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static char answer[600];
static int prompts;

static int talk(int n, const struct pam_message **m, struct pam_response **r, void *data)
{
	(void)data;
	*r = calloc(n, sizeof **r);
	for (int i = 0; *r && i < n; i++) {
		if (m[i]->msg_style != PAM_PROMPT_ECHO_OFF)
			continue;
		prompts++;
		(*r)[i].resp = strdup(answer);
	}
	return *r ? PAM_SUCCESS : PAM_BUF_ERR;
}

int main(int argc, char **argv)
{
	struct pam_conv conv = { talk, 0 };
	struct passwd *u;
	pam_handle_t *pam;
	const void *left = 0;
	char env[300];
	int ret, account = -1, cred = -1, session = -1, status;

	if (argc != 4 || !fgets(answer, sizeof answer, stdin) || pam_start(argv[1], argv[2], &conv, &pam))
		return 2;
	answer[strcspn(answer, "\n")] = 0;
	ret = pam_authenticate(pam, 0);
	if (!ret)
		account = pam_acct_mgmt(pam, 0);
	if (!account)
		cred = pam_setcred(pam, PAM_ESTABLISH_CRED);
	u = getpwnam(argv[2]);
	if (!cred && u) {
		snprintf(env, sizeof env, "XDG_RUNTIME_DIR=/run/user/%u", u->pw_uid);
		pam_putenv(pam, env);
		snprintf(env, sizeof env, "HOME=%s", u->pw_dir);
		pam_putenv(pam, env);
		session = pam_open_session(pam, 0);
	}
	/* an application cannot read this item; it must also be gone after the stack */
	printf("auth %d account %d cred %d session %d prompts %d item %d\n", ret, account, cred, session, prompts,
	       pam_get_item(pam, PAM_AUTHTOK, &left) == PAM_SUCCESS && left);
	fflush(stdout);
	if (session || !u)
		return pam_end(pam, ret), 1;
	if (!fork()) {
		if (initgroups(argv[2], u->pw_gid) || setgid(u->pw_gid) || setuid(u->pw_uid) || chdir("/"))
			_exit(3);
		execle("/bin/sh", "sh", "-c", argv[3], (char *)0, pam_getenvlist(pam));
		_exit(3);
	}
	wait(&status);
	pam_close_session(pam, 0);
	pam_setcred(pam, PAM_DELETE_CRED);
	pam_end(pam, 0);
	return WEXITSTATUS(status);
}
