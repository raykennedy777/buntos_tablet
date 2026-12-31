// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * A finger instead of the password, for sudo, su, the administrator windows (polkit) and the face
 * service. fpd owns the sensor and decides; the desktop shows what the touch approves. See "approve" in fpd.
 *
 *   sudo | su | polkit | face   before the line of the face and the password
 *   typed                       after common-auth accepted a password: fpd forgets the wrong fingers
 *
 * What it returns, and what the PAM file must do with it:
 *   PAM_SUCCESS            done    an own finger
 *   PAM_IGNORE             ignore  no finger is possible here: go on as if this module was not there
 *   PAM_AUTHINFO_UNAVAIL   1       the user has a finger but wants or needs the password: skip the line of the face.
 *                                  If it was typed here, it is in PAM_AUTHTOK, and pam_unix checks that
 *   PAM_AUTH_ERR           die     the user pressed Ctrl-C
 *   all others             ignore
 *
 * No threads: they would live on inside sudo. In a terminal it waits for the sensor and the keyboard together.
 */
#include "../keyring/fpkey.h"
#include <fcntl.h>
#include <security/pam_ext.h>
#include <security/pam_modules.h>
#include <signal.h>
#include <syslog.h>
#include <termios.h>

#define ANSWER_MS 1000		/* the first answer of fpd */
#ifndef FINGER_MS
#define FINGER_MS 60000		/* in a terminal; then only the password */
#define ALONE_MS 30000		/* without a terminal or a window, for example the command of an agent */
#endif
#define TYPE_MS 300000		/* the whole question */
#ifndef PANEL_MS
#define PANEL_MS 125000		/* somebody types the password in the panel; fpd allows 120 s */
#endif

static volatile sig_atomic_t caught;

static void on_signal(int sig)
{
	caught = sig;
}

/*
 * Did this program start with NAME in its environment, and not empty? getenv() is no help: inside sudo it
 * gives the environment for the command, without the names that sudo removes. 1 also if nobody can tell.
 */
static int started_with(const char *name)
{
	size_t want = strlen(name), at = 0;	/* how many characters of NAME= fit until now; -1: another name */
	int fd = open("/proc/self/environ", O_RDONLY | O_CLOEXEC), n;
	char buf[4096];

	if (fd < 0)
		return 1;
	while ((n = read(fd, buf, sizeof buf)) > 0) {
		for (int i = 0; i < n; i++) {
			if (at == want + 1 && buf[i]) {
				close(fd);
				return 1;
			}
			if (!buf[i])
				at = 0;
			else if (at != (size_t)-1)
				at = buf[i] == (at < want ? name[at] : '=') ? at + 1 : (size_t)-1;
		}
	}
	close(fd);
	return n < 0;
}

/*
 * Does the caller of sudo bring the password itself? -S reads it from stdin, -A from a program, and
 * who sets a prompt waits for exactly that text. In doubt the answer is yes: then all is as before.
 */
static int brings_password(void)
{
	static char buf[4096];
	int fd = open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC), n, value = 0;

	if (started_with("SUDO_PROMPT"))
		return 1;
	n = fd < 0 ? -1 : read(fd, buf, sizeof buf - 1);
	if (fd >= 0)
		close(fd);
	if (n < 1)
		return 1;
	buf[n] = 0;
	for (const char *a = buf + strlen(buf) + 1; a < buf + n; a += strlen(a) + 1) {
		if (value) {
			value = 0;
			continue;
		}
		if (a[0] != '-') {
			if (strchr(a, '='))
				continue;	/* NAME=value before the command */
			return 0;
		}
		if (!a[1] || !strcmp(a, "--"))
			return 0;
		if (a[1] == '-') {		/* getopt takes each beginning of a long name */
			if (!strncmp(a, "--st", 4) || !strncmp(a, "--a", 3) || !strncmp(a, "--n", 3) || !strncmp(a, "--pro", 5))
				return 1;
			value = !strchr(a, '=') && (!strncmp(a, "--us", 4) || !strncmp(a, "--g", 3) || !strncmp(a, "--ho", 4) ||
				!strncmp(a, "--chr", 5) || !strncmp(a, "--chd", 5) || !strncmp(a, "--c", 3) || !strncmp(a, "--o", 3) ||
				!strncmp(a, "--r", 3) || !strncmp(a, "--t", 3)) && strncmp(a, "--rese", 6) && strncmp(a, "--remo", 6);
			continue;
		}
		for (const char *o = a + 1; *o; o++) {
			if (strchr("SAnp", *o))
				return 1;
			if (strchr("CDghRrtTUu", *o)) {
				value = !o[1];
				break;
			}
		}
	}
	return 0;
}

static int remote(pam_handle_t *pam)
{
	static const char *const names[] = { "SSH_CONNECTION", "SSH_CLIENT", "SSH_TTY" };
	const void *host = 0;

	if (pam_get_item(pam, PAM_RHOST, &host) == PAM_SUCCESS && host && *(const char *)host && strcmp(host, "localhost"))
		return 1;
	for (int i = 0; i < 3; i++)
		if (started_with(names[i]))
			return 1;
	return 0;
}

static void tell(int tty, const char *text)
{
	ssize_t r = write(tty, text, strlen(text));	/* if the terminal is gone, the next read says so */

	(void)r;
}

/* One word of fpd. 1 match, 0 go on, -1 the finger is over */
static int event(int fd, char *line, size_t cap)
{
	if (get_line(fd, line, cap, now_ms() + ANSWER_MS) < 0)
		return -1;
	if (!strcmp(line, "match"))
		return 1;
	if (!strcmp(line, "typing"))
		return 2;
	return !strcmp(line, "scan") || !strcmp(line, "nomatch") || !strncmp(line, "acquired ", 9) ? 0 : -1;
}

/* The finger or a line from the terminal, what comes first */
static int in_terminal(pam_handle_t *pam, int fd, int tty, const char *user, const char *name)
{
	static const int signals[] = { SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGTSTP };
	struct sigaction act = { .sa_handler = on_signal }, old[5];
	struct termios normal, quiet;
	sigset_t block, wait, mask;
	char password[MAX_PASSWORD + 2], line[64], prompt[400];
	size_t n = 0;
	int ret = PAM_AUTHINFO_UNAVAIL, sig = 0, typed = 0;
	int64_t start = now_ms();

	if (tcgetattr(tty, &normal))
		return ret;
	/* "password for USER" stays in it: programs look for that text */
	snprintf(prompt, sizeof prompt, "[%s] password for %.255s, or touch the fingerprint reader: ", name, user);
	caught = 0;
	sigemptyset(&block);
	for (int i = 0; i < 4; i++)
		sigaddset(&block, signals[i]);
	sigprocmask(SIG_BLOCK, &block, &mask);
	wait = mask;
	for (int i = 0; i < 4; i++)
		sigdelset(&wait, signals[i]);		/* sudo holds back Ctrl-C while it checks */
	for (int i = 0; i < 5; i++) {
		act.sa_handler = signals[i] == SIGTSTP ? SIG_IGN : on_signal;
		sigaction(signals[i], &act, &old[i]);
	}
	quiet = normal;
	quiet.c_lflag &= ~(ECHO | ECHOE | ECHOK | ECHONL);
	quiet.c_lflag |= ICANON | ISIG;
	tcsetattr(tty, TCSAFLUSH, &quiet);
	tell(tty, prompt);

	while (!typed && ret != PAM_SUCCESS) {
		struct pollfd p[2] = { { .fd = tty, .events = POLLIN }, { .fd = fd, .events = POLLIN } };
		int64_t left = start + (fd >= 0 ? FINGER_MS : TYPE_MS) - now_ms();
		struct timespec t = { left > 0 ? left / 1000 : 0, left > 0 ? left % 1000 * 1000000 : 0 };
		int got = ppoll(p, 2, &t, &wait);

		if (caught)
			break;
		if (got < 0 && errno != EINTR)
			break;
		if (got == 0 && fd < 0) {
			caught = SIGINT;	/* nobody is there */
			break;
		}
		if (got == 0) {
			close(fd);
			fd = -1;
			snprintf(prompt, sizeof prompt, "\n[%s] password for %.255s: ", name, user);
			tell(tty, prompt);
			continue;
		}
		if (got < 0)
			continue;
		if (p[0].revents) {		/* first: who presses Enter wants the password */
			ssize_t r = read(tty, password + n, sizeof password - 1 - n);

			if (r <= 0) {		/* Ctrl-D, or the terminal is gone */
				caught = r < 0 && errno == EINTR ? caught : SIGINT;
				if (caught)
					break;
				continue;
			}
			n += r;
			if (password[n - 1] == '\n' || n == sizeof password - 1) {
				password[n - 1] = 0;
				typed = 1;
			}
			continue;
		}
		if (fd >= 0 && p[1].revents) {
			int e = event(fd, line, sizeof line);

			if (e == 2) {		/* the password goes into the panel: that alone allows nothing */
				start = now_ms() + PANEL_MS - FINGER_MS;
			} else if (e > 0) {
				ret = PAM_SUCCESS;
			} else if (e < 0) {
				close(fd);
				fd = -1;
				snprintf(prompt, sizeof prompt, "\n%s[%s] password for %.255s: ",
					 !strcmp(line, "blocked") ? "Too many wrong fingers.\n" : "", name, user);
				tell(tty, prompt);
			} else if (!strcmp(line, "nomatch")) {
				tell(tty, "\nThis finger does not match.\n");
				tell(tty, prompt);
			}
		}
	}
	if (fd >= 0)
		close(fd);
	tell(tty, "\n");
	sig = caught;
	/* a password that was only half typed must not go to the shell */
	tcsetattr(tty, TCSAFLUSH, &normal);
	for (int i = 0; i < 5; i++)
		sigaction(signals[i], &old[i], 0);
	sigprocmask(SIG_SETMASK, &mask, 0);
	if (typed && pam_set_item(pam, PAM_AUTHTOK, password) != PAM_SUCCESS)
		ret = PAM_AUTH_ERR;
	explicit_bzero(password, sizeof password);
	if (sig && ret != PAM_SUCCESS) {
		kill(getpid(), sig);
		if (!strcmp(name, "sudo") && sig != SIGINT)
			kill(getpid(), SIGINT);	/* sudo asks again after other signals */
		ret = PAM_AUTH_ERR;
	}
	return ret;
}

/* The finger only. With PIPE, a line or the end there means: the window has the password, or it closed.
 * The line stays there for pam_unix */
static int alone(int fd, int pipe, int ms)
{
	int64_t end = now_ms() + ms;
	char line[64];

	for (;;) {
		struct pollfd p[2] = { { .fd = fd, .events = POLLIN }, { .fd = pipe, .events = POLLIN } };
		int64_t left = end - now_ms();
		int got = left > 0 ? poll(p, 2, left) : 0, e;

		if (got < 0 && errno == EINTR)
			continue;
		if (got > 0 && p[1].revents & POLLIN && recv(pipe, line, 1, MSG_PEEK) == 1 && *line == '\n' &&
		    recv(pipe, line, 1, 0) == 1)
			return PAM_IGNORE;	/* OK without a password: the face can answer, or the question comes */
		if (got <= 0 || p[1].revents)
			return PAM_AUTHINFO_UNAVAIL;
		e = event(fd, line, sizeof line);
		if (e == 2)
			end = now_ms() + PANEL_MS;
		else if (e)
			return e > 0 ? PAM_SUCCESS : PAM_AUTHINFO_UNAVAIL;
	}
}

int pam_sm_authenticate(pam_handle_t *pam, int flags, int argc, const char **argv)
{
	const char *user = 0, *what = argc == 1 ? argv[0] : "";
	int sudo = !strcmp(what, "sudo"), su = !strcmp(what, "su"), polkit = !strcmp(what, "polkit");
	char line[400];
	int fd, tty = -1, ret = PAM_IGNORE;

	(void)flags;
	if (pam_get_user(pam, &user, 0) != PAM_SUCCESS || !user || !*user || strpbrk(user, " \n"))
		return PAM_IGNORE;
	if (!strcmp(what, "typed")) {
		fd = dial(FPD_SOCKET);
		if (fd >= 0 && snprintf(line, sizeof line, "typed %s\n", user) < (int)sizeof line && !put_line(fd, line))
			get_line(fd, line, sizeof line, now_ms() + ANSWER_MS);
		if (fd >= 0)
			close(fd);
		return PAM_IGNORE;
	}
	if ((!sudo && !su && !polkit && strcmp(what, "face")) || remote(pam) || (sudo && brings_password()))
		return PAM_IGNORE;
	if (sudo || su) {
		tty = open("/dev/tty", O_RDWR | O_NOCTTY | O_CLOEXEC);
		if (tty >= 0 && tcgetpgrp(tty) != getpgrp()) {	/* in the background: it must not take the keyboard */
			close(tty);
			tty = -1;
		}
		if (su && (tty < 0 || !isatty(0)))	/* su reads stdin */
			goto out;
	}
	fd = dial(FPD_SOCKET);
	if (fd < 0)
		goto out;
	if (snprintf(line, sizeof line, "approve %s %s%s\n", user, what, sudo && tty < 0 ? " alone" : "") >= (int)sizeof line || put_line(fd, line) ||
	    get_line(fd, line, sizeof line, now_ms() + ANSWER_MS) < 0 || !strcmp(line, "none") || !strcmp(line, "denied") ||
	    !strcmp(line, "error")) {
		close(fd);
		if (polkit && strcmp(line, "none"))	/* the window waits for a finger: no face without OK */
			ret = PAM_AUTHINFO_UNAVAIL;
		goto out;
	}
	if (strncmp(line, "ask ", 4)) {			/* blocked, away, busy */
		if (!strcmp(line, "blocked") && !polkit)
			pam_error(pam, "Too many wrong fingers: only the password works now.");
		close(fd);
		ret = PAM_AUTHINFO_UNAVAIL;
	} else if (tty >= 0) {
		ret = in_terminal(pam, fd, tty, user, what);
	} else {
		if (polkit)				/* the window finds its request by the number */
			pam_info(pam, "Touch the fingerprint reader, or type the password. (finger %.20s)", line + 4);
		else if (sudo)				/* not pam_info: that goes to stdout */
			pam_error(pam, "The desktop asks for this command: touch the fingerprint reader there, or use the password. Waiting for 30 seconds.");
		ret = alone(fd, polkit ? 0 : -1, polkit ? TYPE_MS : ALONE_MS);
		close(fd);
	}
out:
	if (tty >= 0)
		close(tty);
	return ret;
}

int pam_sm_setcred(pam_handle_t *pam, int flags, int argc, const char **argv)
{
	(void)pam, (void)flags, (void)argc, (void)argv;
	return PAM_SUCCESS;	/* PAM_IGNORE after "done" would be an error of pam_setcred */
}
