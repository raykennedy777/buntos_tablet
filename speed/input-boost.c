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
 * The GPU has the same problem: its governor looks every 50 ms and climbs in steps
 * of 25 %, so the first frames of a new window run at the lowest clock. -g raises
 * its minimum clock too. The compositor also writes this file while it draws slowly
 * (its frame floor), so this program only raises a lower value and only takes back
 * its own value.
 *
 * There are two levels. A key that only writes text gets the first CPU value and no
 * GPU boost. Each other press can open something: second CPU value and the GPU.
 *
 * While a mouse button or a finger on the screen stays down, the first CPU value
 * stays too, for at most HELD_MAX: a window resize is work for the whole drag.
 *
 * Power-saver mode (buntos-power-profile) lowers scaling_max_freq, and so does the
 * kernel when the chip is hot. A CPU value never goes above that limit, and while any
 * policy has one there is no GPU boost.
 *
 * Usage: input-boost [-t hold_ms] [-g devfreq_dir=MHz] policy=kHz[,kHz]...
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
#define HELD_MAX 15000	/* ms */
#ifndef CPUFREQ		/* speed/test/input-boost-test.sh sets its own */
#define CPUFREQ "/sys/devices/system/cpu/cpufreq"
#define INPUT_DIR "/dev/input"
#endif
#define BITS(n) (((n) + 8 * sizeof(long)) / (8 * sizeof(long)))
#define TEST(a, b) (((a)[(b) / (8 * sizeof(long))] >> ((b) % (8 * sizeof(long)))) & 1)

enum { TAG_TIMER = -1, TAG_INOTIFY = -2, TAG_SIGNAL = -3 };

static struct { int fd, max_fd; long hw_max, level[3]; } pol[MAX_POLICY];
static int npol, boosted, ep, held, extend;
static struct { int fd; long low, high; } gpu = { .fd = -1 };

static long get(int fd)
{
	char b[24] = "";

	return pread(fd, b, sizeof(b) - 1, 0) > 0 ? atol(b) : -1;
}

static int put(int fd, long value)
{
	char b[24];

	return pwrite(fd, b, snprintf(b, sizeof(b), "%ld", value), 0);
}

/* The clock limit of a policy now. Without an answer, assume that there is none */
static long limit(int i)
{
	long max = get(pol[i].max_fd);

	return max > 0 && max < pol[i].hw_max ? max : pol[i].hw_max;
}

static int capped(void)
{
	for (int i = 0; i < npol; i++)
		if (limit(i) < pol[i].hw_max)
			return 1;
	return 0;
}

static void set_gpu(int up)
{
	long now, want = up ? gpu.high : gpu.low;

	if (gpu.fd < 0 || (up && capped()))
		return;
	now = get(gpu.fd);
	if (up ? now >= want : now != gpu.high)
		return;
	if (put(gpu.fd, want) < 0)
		perror("min_freq");
}

static void set_level(int level)
{
	if (boosted == level)
		return;
	for (int i = 0; i < npol; i++) {
		long v = pol[i].level[level], max = limit(i);

		if (put(pol[i].fd, v < max ? v : max) < 0)
			perror("scaling_min_freq");
	}
	set_gpu(level == 2);
	boosted = level;
}

/* A button that can drag. A finger on a touchpad only moves the pointer: it does not count */
static int drags(int fd, int code)
{
	unsigned char prop[INPUT_PROP_CNT / 8 + 1] = { 0 };

	if (code != BTN_TOUCH)
		return code >= BTN_LEFT && code <= BTN_TASK;
	ioctl(fd, EVIOCGPROP(sizeof(prop)), prop);
	return prop[INPUT_PROP_DIRECT / 8] >> INPUT_PROP_DIRECT % 8 & 1;
}

/* A key that only writes text. Enter, Escape, Tab, arrows, modifiers and the rest can open something */
static int types_text(int code)
{
	return (code >= KEY_1 && code <= KEY_BACKSPACE) || (code >= KEY_Q && code <= KEY_RIGHTBRACE) ||
	       (code >= KEY_A && code <= KEY_GRAVE) || (code >= KEY_BACKSLASH && code <= KEY_SLASH) ||
	       code == KEY_SPACE;
}

static int open_gpu(char *arg)
{
	char path[160], *eq = strrchr(arg, '='), list[4096] = "";
	int fd;

	if (!eq)
		return -1;
	*eq = 0;
	gpu.high = atol(eq + 1) * 1000000;
	snprintf(path, sizeof(path), "%s/available_frequencies", arg);
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0 || read(fd, list, sizeof(list) - 1) <= 0)
		return -1;
	close(fd);
	gpu.low = atol(list);	/* ascending */
	snprintf(path, sizeof(path), "%s/min_freq", arg);
	gpu.fd = open(path, O_RDWR | O_CLOEXEC);
	return gpu.fd < 0 || gpu.low <= 0 || gpu.high <= gpu.low ? -1 : 0;
}

static int open_attr(int policy, const char *name, int flags)
{
	char path[160];
	int fd;

	snprintf(path, sizeof(path), CPUFREQ "/policy%d/%s", policy, name);
	fd = open(path, flags | O_CLOEXEC);
	if (fd < 0)
		perror(path);
	return fd;
}

/* 0, or the exit status */
static int open_policy(const char *arg)
{
	int policy, khz, open_khz, got = sscanf(arg, "%d=%d,%d", &policy, &khz, &open_khz);
	int min_fd, hw_fd;

	if (got < 2)
		return 2;
	min_fd = open_attr(policy, "cpuinfo_min_freq", O_RDONLY);
	hw_fd = open_attr(policy, "cpuinfo_max_freq", O_RDONLY);
	pol[npol].max_fd = open_attr(policy, "scaling_max_freq", O_RDONLY);
	pol[npol].fd = open_attr(policy, "scaling_min_freq", O_WRONLY);
	if (min_fd < 0 || hw_fd < 0 || pol[npol].max_fd < 0 || pol[npol].fd < 0)
		return 1;
	pol[npol].hw_max = get(hw_fd);
	pol[npol].level[0] = get(min_fd);
	pol[npol].level[1] = khz;
	pol[npol].level[2] = got > 2 ? open_khz : khz;
	close(min_fd);
	close(hw_fd);
	return pol[npol].level[0] <= 0 || pol[npol].hw_max <= 0;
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
	char path[320];
	int fd;

	if (strncmp(name, "event", 5))
		return;
	snprintf(path, sizeof(path), INPUT_DIR "/%s", name);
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
	long opened = 0;
	struct epoll_event e;
	struct dirent *d;
	sigset_t set;
	DIR *dir;

	while ((opt = getopt(argc, argv, "t:g:")) != -1) {
		if (opt == 'g') {
			/* The CPU part is still useful without a GPU */
			if (open_gpu(optarg) < 0)
				fprintf(stderr, "no GPU boost: %s\n", optarg), gpu.fd = -1;
		} else if (opt != 't' || (ms = atoi(optarg)) < 1) {
			return 2;
		}
	}
	for (; optind < argc && npol < MAX_POLICY; optind++, npol++) {
		int err = open_policy(argv[optind]);

		if (err)
			return err;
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
	inotify_add_watch(ino, INPUT_DIR, IN_CREATE | IN_ATTRIB);
	watch(timer, TAG_TIMER);
	watch(ino, TAG_INOTIFY);
	watch(sig, TAG_SIGNAL);

	dir = opendir(INPUT_DIR);
	while (dir && (d = readdir(dir)))
		add_device(d->d_name);
	if (dir)
		closedir(dir);

	/* A crash of an earlier run can leave the floor up */
	boosted = 2;
	set_level(0);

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

			if (read(timer, &n, sizeof(n)) <= 0)
				continue;
			if (held && extend-- > 0) {
				set_level(1);
				timerfd_settime(timer, 0, &hold, NULL);
			} else {
				set_level(0);
			}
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
				if (drags(e.data.fd, ie[i].code)) {
					held = ie[i].value;
					extend = HELD_MAX / ms;
				}
				/* Typing keeps the timer running, so the high level ends here */
				if (!types_text(ie[i].code)) {
					opened = ie[i].input_event_sec;
					/* The compositor can have taken the GPU value back */
					set_level(2);
					set_gpu(1);
				} else if (boosted != 2 || ie[i].input_event_sec - opened > ms / 1000) {
					set_level(1);
				}
				timerfd_settime(timer, 0, &hold, NULL);
			}
		}
	}
	set_level(0);
	return 0;
}
