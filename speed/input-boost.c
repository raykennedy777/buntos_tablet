// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * input-boost: raise the CPU minimum clocks for a short time after a key, a
 * button or the start of a touch, then put the old values back.
 *
 * The schedutil governor needs many milliseconds to see a new load, and the
 * scheduler starts new work on the small cores. Opening an application then runs
 * its first half at low clocks. This kernel has no uclamp, so the minimum clock
 * is the only control. An idle CPU still enters its idle states.
 *
 * Pointer motion and finger motion do not boost: they arrive all the time and a
 * window does not open on them.
 *
 * Usage: input-boost [-t hold_ms] policy=kHz...
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

#define MAX_POLICY 8
#define BITS(n) (((n) + 8 * sizeof(long)) / (8 * sizeof(long)))
#define TEST(a, b) (((a)[(b) / (8 * sizeof(long))] >> ((b) % (8 * sizeof(long)))) & 1)

enum { TAG_TIMER = -1, TAG_INOTIFY = -2, TAG_SIGNAL = -3 };

static struct { int fd; char low[16], high[16]; } pol[MAX_POLICY];
static int npol, boosted, ep;

static void set_floor(int up)
{
	if (boosted == up)
		return;
	for (int i = 0; i < npol; i++) {
		const char *v = up ? pol[i].high : pol[i].low;
		if (pwrite(pol[i].fd, v, strlen(v), 0) < 0)
			perror("scaling_min_freq");
	}
	boosted = up;
}

static void watch(int fd, int tag)
{
	struct epoll_event e = { .events = EPOLLIN, .data.fd = tag };

	if (epoll_ctl(ep, EPOLL_CTL_ADD, fd, &e) < 0)
		perror("epoll_ctl");
}

static void add_device(const char *name)
{
	unsigned long ev[BITS(EV_MAX)] = { 0 }, mask[BITS(KEY_MAX)];
	char path[280];
	int fd;

	if (strncmp(name, "event", 5))
		return;
	snprintf(path, sizeof(path), "/dev/input/%s", name);
	fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return;
	if (ioctl(fd, EVIOCGBIT(0, sizeof(ev)), ev) < 0 || !TEST(ev, EV_KEY)) {
		close(fd);
		return;
	}
	/* Let the kernel drop everything but keys, so motion never wakes this process */
	for (int t = 1; t < EV_MAX; t++) {
		struct input_mask m = { .type = t, .codes_size = sizeof(mask),
					.codes_ptr = (unsigned long)mask };
		if (t == EV_KEY)
			continue;
		memset(mask, 0, sizeof(mask));
		ioctl(fd, EVIOCSMASK, &m);
	}
	watch(fd, fd);
}

int main(int argc, char **argv)
{
	struct itimerspec hold = { 0 };
	int opt, ms = 1500, timer, ino, sig;
	struct epoll_event e;
	struct dirent *d;
	sigset_t set;
	DIR *dir;

	while ((opt = getopt(argc, argv, "t:")) != -1) {
		if (opt != 't' || (ms = atoi(optarg)) < 1)
			return 2;
	}
	for (; optind < argc && npol < MAX_POLICY; optind++, npol++) {
		int policy, khz;
		char path[96];
		ssize_t n;

		if (sscanf(argv[optind], "%d=%d", &policy, &khz) != 2)
			return 2;
		snprintf(path, sizeof(path),
			 "/sys/devices/system/cpu/cpufreq/policy%d/cpuinfo_min_freq", policy);
		pol[npol].fd = open(path, O_RDONLY | O_CLOEXEC);
		n = pol[npol].fd < 0 ? -1 : read(pol[npol].fd, pol[npol].low, 15);
		if (n <= 0) {
			perror(path);
			return 1;
		}
		close(pol[npol].fd);
		snprintf(path, sizeof(path),
			 "/sys/devices/system/cpu/cpufreq/policy%d/scaling_min_freq", policy);
		pol[npol].fd = open(path, O_WRONLY | O_CLOEXEC);
		if (pol[npol].fd < 0) {
			perror(path);
			return 1;
		}
		snprintf(pol[npol].high, sizeof(pol[npol].high), "%d", khz);
	}
	if (!npol)
		return 2;
	hold.it_value.tv_sec = ms / 1000;
	hold.it_value.tv_nsec = ms % 1000 * 1000000L;

	ep = epoll_create1(EPOLL_CLOEXEC);
	timer = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
	ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	sigemptyset(&set);
	sigaddset(&set, SIGTERM);
	sigaddset(&set, SIGINT);
	sigprocmask(SIG_BLOCK, &set, NULL);
	sig = signalfd(-1, &set, SFD_CLOEXEC);
	if (ep < 0 || timer < 0 || ino < 0 || sig < 0)
		return 1;
	/* A new node gets its permissions a moment after it appears */
	inotify_add_watch(ino, "/dev/input", IN_CREATE | IN_ATTRIB);
	watch(timer, TAG_TIMER);
	watch(ino, TAG_INOTIFY);
	watch(sig, TAG_SIGNAL);

	dir = opendir("/dev/input");
	while (dir && (d = readdir(dir)))
		add_device(d->d_name);
	if (dir)
		closedir(dir);

	/* A crash of an earlier run can leave the floor up */
	boosted = 1;
	set_floor(0);

	for (;;) {
		if (epoll_wait(ep, &e, 1, -1) < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (e.data.fd == TAG_SIGNAL) {
			break;
		} else if (e.data.fd == TAG_TIMER) {
			unsigned long long n;

			if (read(timer, &n, sizeof(n)) > 0)
				set_floor(0);
		} else if (e.data.fd == TAG_INOTIFY) {
			char buf[4096] __attribute__((aligned(8)));
			ssize_t n = read(ino, buf, sizeof(buf));

			for (char *p = buf; n > 0 && p < buf + n;) {
				struct inotify_event *i = (void *)p;

				if (i->len && (i->mask & IN_CREATE))
					add_device(i->name);
				p += sizeof(*i) + i->len;
			}
		} else {
			struct input_event ie[64];
			ssize_t n = read(e.data.fd, ie, sizeof(ie));

			if (n < 0 && errno != EAGAIN) {
				close(e.data.fd);	/* unplugged */
				continue;
			}
			for (int i = 0; n > 0 && i < (int)(n / sizeof(*ie)); i++) {
				if (ie[i].type != EV_KEY || ie[i].value == 2)
					continue;
				set_floor(1);
				timerfd_settime(timer, 0, &hold, NULL);
				break;
			}
		}
	}
	set_floor(0);
	return 0;
}
