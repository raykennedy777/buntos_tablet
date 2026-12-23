// SPDX-License-Identifier: GPL-3.0-or-later
/* sudo tb375fc-fp keyring enable|disable|status: see README.md */
#include "fpkey.h"
#include <pwd.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <termios.h>

static struct termios normal;
static volatile sig_atomic_t hidden;

static void restore(int sig)
{
	if (hidden)
		tcsetattr(0, TCSAFLUSH, &normal);
	if (sig)
		_exit(1);
}

/* reads the password to P; without a terminal, from a pipe */
static int prompt(char *p, const char *user)
{
	struct termios t;
	size_t n = 0;
	ssize_t r;

	if (!tcgetattr(0, &normal)) {
		t = normal;
		t.c_lflag &= ~(ECHO | ECHOE | ECHOK | ECHONL);
		hidden = 1;
		signal(SIGINT, restore);
		signal(SIGTERM, restore);
		tcsetattr(0, TCSAFLUSH, &t);
		printf("Login password of %s: ", user);
		fflush(stdout);
	}
	while (n <= MAX_PASSWORD && (r = read(0, p + n, 1)) == 1 && p[n] != '\n')
		n++;
	if (hidden) {
		restore(0);
		hidden = 0;
		puts("");
	}
	if (!n || n > MAX_PASSWORD)
		return -1;
	p[n] = 0;
	return 0;
}

static int text(const char *s)
{
	puts(s);
	return 1;
}

/* one scan with the number of fpkeyd */
static int touch(const char *user)
{
	char line[300];
	int fd = dial(FPD_SOCKET), ret = 1;

	if (fd < 0)
		return text("The fingerprint service does not run.");
	snprintf(line, sizeof line, "link %.255s\n", user);
	if (!put_line(fd, line)) {
		while (get_line(fd, line, sizeof line, now_ms() + 60000) >= 0) {
			if (!strcmp(line, "match")) {
				ret = 0;
				break;
			}
			if (!strcmp(line, "scan"))
				puts("Touch the sensor in the power button.");
			else if (!strcmp(line, "nomatch"))
				puts("No match. Lift the finger and touch again.");
			else if (strncmp(line, "acquired", 8)) {
				puts(!strcmp(line, "none") ? "No finger is stored. Run: sudo tb375fc-fp enroll" :
				     !strcmp(line, "blocked") ? "Too many wrong fingers. Log in or unlock with the password first." :
				     !strcmp(line, "busy") ? "Another program uses the sensor." :
				     "The sensor or KeyMint does not answer.");
				break;
			}
			fflush(stdout);
		}
	}
	close(fd);
	return ret;
}

static int enable(int fd, const char *user)
{
	static char password[MAX_PASSWORD + 1], line[MAX_LINE + 1];
	int touches = 0;

	if (prompt(password, user))
		return text("No password, or too long.");
	snprintf(line, sizeof line, "enable %.255s ", user);
	to_hex(line + strlen(line), password, strlen(password));
	strcat(line, "\n");
	explicit_bzero(password, sizeof password);
	put_line(fd, line);
	explicit_bzero(line, sizeof line);
	while (get_line(fd, line, sizeof line, now_ms() + 60000) >= 0) {
		if (!strcmp(line, "done"))
			return !text("Enabled. A finger at the login screen now also opens the keyring.\n"
				     "The password works as before.");
		if (strcmp(line, "touch"))
			return text(!strncmp(line, "failed ", 7) ? line + 7 : line);
		puts(touches++ ? "Now once more, as a test. Lift the finger first." : "Two touches are necessary.");
		if (touch(user))
			return 1;
	}
	return text("The keyring service does not answer. Nothing was stored.");
}

int main(int argc, char **argv)
{
	struct rlimit none = { 0, 0 };
	const char *op = argc > 1 ? argv[1] : "", *user = getenv("SUDO_USER");
	struct passwd *me = getpwuid(getuid());
	char line[MAX_LINE + 1];
	int fd;

	setrlimit(RLIMIT_CORE, &none);
	prctl(PR_SET_DUMPABLE, 0);
	mlockall(MCL_CURRENT | MCL_FUTURE);
	if (!user && me)
		user = me->pw_name;
	if (argc != 2 || !user || (strcmp(op, "enable") && strcmp(op, "disable") && strcmp(op, "status"))) {
		fputs("sudo tb375fc-fp keyring enable   a finger at the login screen also opens the keyring\n"
		      "sudo tb375fc-fp keyring disable  forget the password again\n"
		      "sudo tb375fc-fp keyring status\n", stderr);
		return 2;
	}
	fd = dial(KEY_SOCKET);
	if (fd < 0)
		return text(errno == EACCES ? "This needs sudo." : "The keyring service does not run.");
	if (*op == 'e')
		return enable(fd, user);
	snprintf(line, sizeof line, "%s %.255s\n", op, user);
	if (put_line(fd, line) || get_line(fd, line, sizeof line, now_ms() + 40000) < 0)
		return text("The keyring service does not answer.");
	puts(line);
	return strncmp(line, "On", 2) && !(*op == 'd' && !strcmp(line, "Off."));
}
