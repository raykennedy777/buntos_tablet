#!/bin/sh
# Test input-boost without a tablet: fake cpufreq and devfreq files, and a pipe as the keyboard.
# Usage: speed/test/input-boost-test.sh   (needs gcc; about 8 seconds; changes nothing outside a temporary folder)
set -eu
here=$(dirname "$(readlink -f "$0")"); d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
cat >"$d/test.c" <<'C'
#define _GNU_SOURCE
#include <stdarg.h>
#include <sys/ioctl.h>
#include <unistd.h>
/* A regular file keeps the end of a longer old value, a sysfs file does not */
#define pwrite(fd, b, n, off) (ftruncate(fd, 0) ? -1 : pwrite(fd, b, n, off))
#define ioctl fake_ioctl
static int fake_ioctl(int fd, unsigned long req, ...);
#define main input_boost
#include SOURCE
#undef main
#include <sys/stat.h>
#include <sys/wait.h>

/* Each device has keys and is no touch screen */
static int fake_ioctl(int fd, unsigned long req, ...)
{
	va_list a;

	(void)fd;
	va_start(a, req);
	if (_IOC_NR(req) == 0x20)
		*va_arg(a, unsigned long *) = 1UL << EV_KEY;
	va_end(a);
	return 0;
}

static int failed;

static void write_file(const char *name, long v)
{
	char p[256];
	FILE *f;

	snprintf(p, sizeof(p), ROOT "/%s", name);
	f = fopen(p, "w");
	fprintf(f, "%ld\n", v);
	fclose(f);
}

static long read_file(const char *name)
{
	char p[256];
	long v = -1;
	FILE *f;

	snprintf(p, sizeof(p), ROOT "/%s", name);
	f = fopen(p, "r");
	if (fscanf(f, "%ld", &v) != 1)
		v = -1;
	fclose(f);
	return v;
}

static void max(long p0, long p4, long p7)
{
	write_file("policy0/scaling_max_freq", p0);
	write_file("policy4/scaling_max_freq", p4);
	write_file("policy7/scaling_max_freq", p7);
}

static void send(int fd, int type, int code, int value)
{
	struct input_event e = { .type = type, .code = code, .value = value };
	struct timespec t;

	clock_gettime(CLOCK_REALTIME, &t);
	e.input_event_sec = t.tv_sec;
	e.input_event_usec = t.tv_nsec / 1000;
	if (write(fd, &e, sizeof(e)) != sizeof(e))
		perror("write");
	usleep(100000);
}

static void press(int fd, int code, int value)
{
	send(fd, EV_KEY, code, value);
}

static void expect(const char *what, long p0, long p4, long p7, long mhz)
{
	long got[4] = { read_file("policy0/scaling_min_freq"), read_file("policy4/scaling_min_freq"),
			read_file("policy7/scaling_min_freq"), read_file("gpu/min_freq") / 1000000 };
	int ok = got[0] == p0 && got[1] == p4 && got[2] == p7 && got[3] == mhz;

	printf("%s %s: %ld %ld %ld kHz, GPU %ld MHz\n", ok ? "ok  " : "FAIL", what, got[0], got[1], got[2], got[3]);
	failed |= !ok;
}

int main(void)
{
	char gpu_arg[] = ROOT "/gpu=800";	/* the program cuts it at the = */
	char *args[] = { "input-boost", "-t", "500", "-g", gpu_arg, "0=1800000",
			 "4=2200000,2800000", "7=2200000,2800000", NULL };
	int kbd, status;
	pid_t pid;

	mkfifo(INPUT_DIR "/event0", 0600);
	kbd = open(INPUT_DIR "/event0", O_RDWR);
	/* A crash left the floor up */
	write_file("policy4/scaling_min_freq", 2800000);
	pid = fork();
	if (!pid)
		_exit(input_boost(8, args));
	usleep(200000);
	expect("start puts an old floor back", 480000, 400000, 400000, 265);

	press(kbd, KEY_ENTER, 1);
	expect("balanced, Enter", 1800000, 2800000, 2800000, 800);
	press(kbd, KEY_ENTER, 0);
	usleep(800000);
	expect("the end of the hold time", 480000, 400000, 400000, 265);
	press(kbd, KEY_A, 1);
	expect("balanced, a letter", 1800000, 2200000, 2200000, 265);
	press(kbd, KEY_A, 0);
	usleep(800000);

	max(1800000, 2400000, 2400000);
	press(kbd, KEY_ENTER, 1);
	expect("power-saver, Enter", 1800000, 2400000, 2400000, 265);
	press(kbd, KEY_ENTER, 1);
	expect("power-saver, Enter again", 1800000, 2400000, 2400000, 265);
	press(kbd, KEY_ENTER, 0);
	usleep(800000);
	expect("power-saver, after the hold time", 480000, 400000, 400000, 265);

	max(1000000, 1500000, 1500000);
	press(kbd, KEY_A, 1);
	expect("a limit below the first level", 1000000, 1500000, 1500000, 265);
	usleep(800000);

	max(2200000, 3200000, 3250000);
	press(kbd, KEY_ENTER, 1);
	expect("balanced again", 1800000, 2800000, 2800000, 800);
	max(1800000, 2400000, 2400000);
	usleep(800000);
	expect("limit set in the middle of a boost: all goes back", 480000, 400000, 400000, 265);

	max(2200000, 3200000, 3250000);
	press(kbd, BTN_LEFT, 1);
	expect("a mouse button", 1800000, 2800000, 2800000, 800);
	usleep(700000);
	expect("still held: first level, no GPU", 1800000, 2200000, 2200000, 265);
	press(kbd, BTN_LEFT, 0);
	usleep(800000);

	send(kbd, EV_REL, REL_WHEEL, -1);
	expect("the wheel: first CPU level and the GPU", 1800000, 2200000, 2200000, 800);
	usleep(300000);
	send(kbd, EV_REL, REL_WHEEL_HI_RES, 30);
	usleep(300000);
	expect("another step holds it", 1800000, 2200000, 2200000, 800);
	press(kbd, KEY_A, 1);
	expect("a letter right after it does not lower it", 1800000, 2200000, 2200000, 800);
	press(kbd, KEY_ENTER, 1);
	send(kbd, EV_REL, REL_WHEEL, 1);
	expect("the wheel does not lower the level of Enter", 1800000, 2800000, 2800000, 800);
	usleep(800000);
	expect("the end of the wheel", 480000, 400000, 400000, 265);
	send(kbd, EV_REL, REL_X, 5);
	expect("pointer motion does nothing", 480000, 400000, 400000, 265);
	max(1800000, 2400000, 2400000);
	send(kbd, EV_REL, REL_WHEEL, -1);
	expect("power-saver, the wheel: no GPU", 1800000, 2200000, 2200000, 265);
	usleep(800000);

	/* Hotplugged device created unreadable, then permissions granted via IN_ATTRIB */
	max(2200000, 3200000, 3250000);
	mkfifo(INPUT_DIR "/event1", 0000);
	usleep(100000);
	chmod(INPUT_DIR "/event1", 0600);
	usleep(100000);
	chmod(INPUT_DIR "/event1", 0600);	/* repeated IN_ATTRIB must not double-watch */
	usleep(100000);
	{
		int hot = open(INPUT_DIR "/event1", O_WRONLY | O_NONBLOCK);
		struct input_event batch[2] = {
			{ .type = EV_REL, .code = REL_WHEEL_HI_RES, .value = 30 },
			{ .type = EV_REL, .code = REL_WHEEL, .value = 1 },
		};
		struct timespec t;

		failed |= hot < 0;
		if (hot >= 0) {
			press(hot, KEY_ENTER, 1);
			expect("hotplug via IN_ATTRIB, Enter", 1800000, 2800000, 2800000, 800);
			usleep(800000);
			clock_gettime(CLOCK_REALTIME, &t);
			batch[0].input_event_sec = batch[1].input_event_sec = t.tv_sec;
			batch[0].input_event_usec = batch[1].input_event_usec = t.tv_nsec / 1000;
			if (write(hot, batch, sizeof(batch)) != (ssize_t)sizeof(batch))
				perror("write");
			usleep(100000);
			expect("batched wheel events", 1800000, 2200000, 2200000, 800);
			close(hot);
			usleep(800000);
			expect("after unplug and hold time", 480000, 400000, 400000, 265);
		}
	}

	kill(pid, SIGTERM);
	waitpid(pid, &status, 0);
	expect("stop", 480000, 400000, 400000, 265);
	failed |= status != 0;
	return failed;
}
C
mkdir -p "$d/gpu" "$d/input"
policy() { mkdir "$d/policy$1"; echo "$2" >"$d/policy$1/cpuinfo_min_freq"; echo "$2" >"$d/policy$1/scaling_min_freq"
	echo "$3" >"$d/policy$1/cpuinfo_max_freq"; echo "$3" >"$d/policy$1/scaling_max_freq"; }
policy 0 480000 2200000; policy 4 400000 3200000; policy 7 400000 3250000
echo 265000000 800000000 1400000000 >"$d/gpu/available_frequencies"; echo 265000000 >"$d/gpu/min_freq"
gcc -Wall -Wextra -O2 -o "$d/input-boost" "$here/../input-boost.c"
gcc -Wall -Wextra -Wno-unused-result -O1 -g -fsanitize=address,undefined -DSOURCE="\"$here/../input-boost.c\"" -DROOT="\"$d\"" \
	-DCPUFREQ="\"$d\"" -DINPUT_DIR="\"$d/input\"" -o "$d/test" "$d/test.c"
"$d/test" 2>"$d/err" || { cat "$d/err"; echo "input-boost: FAILED"; exit 1; }
[ ! -s "$d/err" ] || { cat "$d/err"; echo "input-boost: error messages"; exit 1; }
echo "input-boost: all passed"
