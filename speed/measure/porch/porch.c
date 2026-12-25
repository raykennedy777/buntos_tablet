// SPDX-License-Identifier: GPL-3.0-or-later
// porch.c: root, on the second console (porch.sh starts it). Shows a picture of its own at 120 Hz and changes only the
// vertical front porch of both DSI links, in the registers, while the picture runs. It measures each vblank interval, looks for
// underruns, and compares when both links enter the porch. It puts the registers back and leaves its picture on the screen.
//   porch regs | solo <lines> | rate <lines>... | flap <lines> <count> | early <lines> <flips> | pace <lines> <fps> <seconds> | cycle <seconds> <lines>... | stop <lines> | cancel <lines> | repair | gap | count <lines> | line <lines> <pause ms> <seconds> [us]
// "line" is the way of kernel patch 0380. The last number is the time between the write of the length and of the request; without it both go in one write.
// The registers only answer while the screen runs. This program is the DRM master the whole time, so nobody can turn it off.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <drm/drm_fourcc.h>

#define INTSTA 0x0c
#define MODE 0x14
#define VFP 0x28
#define EARLY 0x3c		// bit 0 on, bit 8 stop now, 30:16 fewest lines
#define STATE7 0x164		// bit 12: in the front porch
#define UNDERRUN (1u << 12)
#define MIN_LINES 26

static int fd;
static uint32_t crtc, conn, fbs[2], back;
static struct drm_mode_modeinfo mode;
static volatile uint32_t *dsi[2];
static uint32_t old_vfp[2], old_early[2];
static volatile sig_atomic_t stop_now;

static void die(const char *w) { perror(w); exit(1); }
static int io(unsigned long r, void *p) { int e; do e = ioctl(fd, r, p); while (e && (errno == EINTR || errno == EAGAIN) && !stop_now); return e; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void until(double ms)
{
	double left = ms - now();
	if (left > 0.3) usleep((left - 0.2) * 1000);
	while (now() < ms) ;
}
static uint32_t rd(int l, int o) { return dsi[l][o / 4]; }
static void both(int o, uint32_t v) { dsi[0][o / 4] = v; dsi[1][o / 4] = v; __sync_synchronize(); (void)rd(1, o); }

static void restore(void)
{
	static int done;
	if (done || !dsi[0]) return;
	done = 1;
	for (int l = 0; l < 2; l++) { dsi[l][EARLY / 4] = old_early[l]; dsi[l][VFP / 4] = old_vfp[l]; }
	__sync_synchronize();
	printf("back: porch %u %u, early stop %#x %#x\n", rd(0, VFP), rd(1, VFP), rd(0, EARLY), rd(1, EARLY));
}
static void on_signal(int s) { stop_now = 1; if (s == SIGALRM) { restore(); _exit(3); } }

// time in ms of the next vblank
static double vblank(void)
{
	union drm_wait_vblank v = { .request = { .type = _DRM_VBLANK_RELATIVE, .sequence = 1 } };
	if (io(DRM_IOCTL_WAIT_VBLANK, &v)) die("vblank");
	return now();
}
static void intervals(const char *name, int n)
{
	double a = vblank(), first = a, lo = 1e9, hi = 0;
	for (int i = 0; i < n && !stop_now; i++) { double b = vblank(); if (b - a < lo) lo = b - a; if (b - a > hi) hi = b - a; a = b; }
	printf("%-28s %7.3f Hz, interval %.2f to %.2f ms, underrun %d %d\n", name, n * 1e3 / (a - first), lo, hi,
	       !!(rd(0, INTSTA) & UNDERRUN), !!(rd(1, INTSTA) & UNDERRUN));
}
// the difference between the links when they enter the porch, in us
static void skew(void)
{
	double t[2] = { 0, 0 }; double end = now() + 80; uint32_t was[2] = { rd(0, STATE7), rd(1, STATE7) };
	while (now() < end && !(t[0] && t[1]))
		for (int l = 0; l < 2; l++) { uint32_t s = rd(l, STATE7); if (!t[l] && (s & 0x1000) && !(was[l] & 0x1000)) t[l] = now(); was[l] = s; }
	if (t[0] && t[1]) printf("links enter the porch %.1f us apart\n", (t[1] - t[0]) * 1e3);
	else printf("porch bit not seen: %#x %#x\n", rd(0, STATE7), rd(1, STATE7));
}
// The start of the next front porch, from the line that the DSI sends now
static double sync_line(double line)
{
	for (;;) {
		double a = now(); uint32_t st = rd(0, STATE7), l = rd(0, 0x1d4) >> 16; double b = now();
		if (!(st & 0x2000)) { usleep(100); continue; }
		if (b - a < 0.02 && l > 1 && l < 1800) return b + (1841 - l) * line;
	}
}
static double active_ms(void) { return mode.vtotal ? 1840.0 / mode.vtotal * 1e3 / 120 : 7.5; }
// Write in the middle of the next picture, so both links take the new value in the same frame
static void set_porch(uint32_t lines)
{
	uint32_t cur = rd(0, VFP);
	double line = 1e3 / 120 / 2050, v = vblank();
	until(v + line * (cur + 184) + active_ms() / 2);
	both(VFP, lines);
}
static void flip(void)
{
	struct drm_mode_crtc_page_flip f = { .crtc_id = crtc, .fb_id = fbs[back], .flags = DRM_MODE_PAGE_FLIP_EVENT };
	if (io(DRM_IOCTL_MODE_PAGE_FLIP, &f)) die("flip");
	back ^= 1;
}
static double flipped(void)
{
	char b[256]; struct pollfd p = { fd, POLLIN, 0 };
	if (poll(&p, 1, 500) <= 0) return 0;
	double t = now();
	if (read(fd, b, sizeof b) < 0) die("event");
	return t;
}
// The way of the kernel patch (0370): the stop bit ends the porch now, and goes away in the middle of the new picture. Never
// inside a porch: the links could end that at different times. Returns the time of the flip event
static double kick(void)
{
	double line = 1e3 / 120 / 2050, half = line * (MIN_LINES + 184) + active_ms() / 2, ev = 0;
	int waits = rd(0, STATE7) >> 12 & 1;
	both(EARLY, 1 | 1 << 8 | MIN_LINES << 16);
	if (!waits) { ev = flipped(); until(ev + half); } else until(now() + half);
	both(EARLY, 1 | MIN_LINES << 16);
	return ev ? ev : flipped();
}
static void start(void)
{
	struct drm_mode_card_res r = { 0 }; uint32_t ids[16], cid[16], enc[16], crt[16];
	if ((fd = open("/dev/dri/card1", O_RDWR | O_CLOEXEC)) < 0) die("card1");
	if (ioctl(fd, DRM_IOCTL_SET_MASTER, 0)) die("not the master: is the second console active?");
	if (io(DRM_IOCTL_MODE_GETRESOURCES, &r)) die("resources");
	r.connector_id_ptr = (uintptr_t)cid; r.crtc_id_ptr = (uintptr_t)crt; r.encoder_id_ptr = (uintptr_t)enc; r.fb_id_ptr = (uintptr_t)ids; r.count_fbs = 0;
	if (io(DRM_IOCTL_MODE_GETRESOURCES, &r)) die("resources");
	crtc = crt[0];
	for (unsigned i = 0; i < r.count_connectors; i++) {
		struct drm_mode_get_connector c = { .connector_id = cid[i] }; struct drm_mode_modeinfo m[16];
		if (io(DRM_IOCTL_MODE_GETCONNECTOR, &c) || c.connector_type != DRM_MODE_CONNECTOR_DSI || c.count_modes > 16) continue;
		c.modes_ptr = (uintptr_t)m; c.count_props = c.count_encoders = 0;
		if (io(DRM_IOCTL_MODE_GETCONNECTOR, &c)) die("connector");
		for (unsigned k = 0; k < c.count_modes; k++) {
			printf("mode %u Hz, lines %u, porch %u, clock %u\n", m[k].vrefresh, m[k].vtotal, m[k].vsync_start - m[k].vdisplay, m[k].clock);
			if (m[k].vrefresh == 120) { mode = m[k]; conn = cid[i]; }
		}
	}
	if (!conn) { fprintf(stderr, "no 120 Hz mode\n"); exit(1); }
	for (int i = 0; i < 2; i++) {
		struct drm_mode_create_dumb d = { .width = mode.hdisplay, .height = mode.vdisplay, .bpp = 32 };
		// the memory of the test before comes back with some delay
		for (int k = 0; io(DRM_IOCTL_MODE_CREATE_DUMB, &d); k++) { if (errno != ENOMEM || k > 25 || stop_now) die("dumb"); if (!k) puts("wait for picture memory"); usleep(200000); }
		struct drm_mode_map_dumb mp = { .handle = d.handle };
		if (io(DRM_IOCTL_MODE_MAP_DUMB, &mp)) die("map");
		uint32_t *p = mmap(0, d.size, PROT_WRITE, MAP_SHARED, fd, mp.offset);
		if (p == MAP_FAILED) die("mmap");
		for (unsigned y = 0; y < d.height; y++) for (unsigned x = 0; x < d.width; x++)
			p[y * d.pitch / 4 + x] = i ? 0x808080 : 0x7f7f7f + ((x / 64 + y / 64) & 1) * 0x101010;
		munmap(p, d.size);
		struct drm_mode_fb_cmd2 f = { .width = d.width, .height = d.height, .pixel_format = DRM_FORMAT_XRGB8888, .handles = { d.handle }, .pitches = { d.pitch } };
		if (io(DRM_IOCTL_MODE_ADDFB2, &f)) die("fb");
		fbs[i] = f.fb_id;
	}
	struct drm_mode_crtc s = { .crtc_id = crtc, .fb_id = fbs[0], .set_connectors_ptr = (uintptr_t)&conn, .count_connectors = 1, .mode_valid = 1, .mode = mode };
	if (io(DRM_IOCTL_MODE_SETCRTC, &s)) die("mode");
	back = 1; vblank(); vblank();
	int m = open("/dev/mem", O_RDWR | O_SYNC);
	if (m < 0) die("/dev/mem");
	volatile uint32_t *a = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0x1400d000);
	volatile uint32_t *b = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0x1420d000);
	if (a == MAP_FAILED || b == MAP_FAILED) die("registers");
	// Both links must run in video mode with the porch of 120 Hz, or this is not the state that the test knows
	if (!(a[MODE / 4] & 3) || !(b[MODE / 4] & 3) || a[VFP / 4] != MIN_LINES || b[VFP / 4] != MIN_LINES) {
		fprintf(stderr, "unexpected state: mode %#x %#x porch %u %u\n", a[MODE / 4], b[MODE / 4], a[VFP / 4], b[VFP / 4]); exit(1); }
	for (int l = 0; l < 2; l++) { volatile uint32_t *r = l ? b : a; old_vfp[l] = r[VFP / 4]; old_early[l] = r[EARLY / 4]; }
	dsi[0] = a; dsi[1] = b;
	atexit(restore);
}
// The whole screen off and on: the driver sets both links up again
static void resync(void)
{
	struct drm_mode_crtc s = { .crtc_id = crtc };
	volatile uint32_t *keep = dsi[0];
	dsi[0] = 0;	// restore() must not touch the registers while the screen is off
	if (io(DRM_IOCTL_MODE_SETCRTC, &s)) die("off");
	s.fb_id = fbs[0]; s.set_connectors_ptr = (uintptr_t)&conn; s.count_connectors = 1; s.mode_valid = 1; s.mode = mode;
	if (io(DRM_IOCTL_MODE_SETCRTC, &s)) die("on");
	dsi[0] = keep; back = 1; vblank(); vblank(); intervals("after off and on", 60); skew();
}
static int cmp(const void *a, const void *b) { double d = *(double *)a - *(double *)b; return d < 0 ? -1 : d > 0; }
static void stats(const char *n, double *v, int c) { qsort(v, c, sizeof *v, cmp); printf("%s: median %.2f ms, 95%% %.2f, highest %.2f (%d)\n", n, v[c / 2], v[c * 95 / 100], v[c - 1], c); }

int main(int c, char **v)
{
	if (c < 2) { fprintf(stderr, "usage: see the top of porch.c\n"); return 2; }
	setvbuf(stdout, 0, _IOLBF, 0);
	signal(SIGTERM, on_signal); signal(SIGINT, on_signal); signal(SIGHUP, on_signal); signal(SIGALRM, on_signal); alarm(75);
	// a late wake-up writes at the wrong time, and the links lose their step
	struct sched_param rt = { .sched_priority = 50 }; if (sched_setscheduler(0, SCHED_FIFO, &rt) || mlockall(MCL_CURRENT)) perror("no real-time priority");
	start();
	for (int l = 0; l < 2; l++) printf("dsi%d: mode %#x porch %u early %#x status %#x state7 %#x shadow %#x lfr %#x\n", l, rd(l, MODE), rd(l, VFP), rd(l, EARLY), rd(l, INTSTA), rd(l, STATE7), rd(l, 0xc00), rd(l, 0x30));
	intervals("start", 60); skew();
	if (!strcmp(v[1], "rate")) {
		for (int i = 2; i < c && !stop_now; i++) {
			char n[64]; snprintf(n, sizeof n, "porch %s", v[i]);
			set_porch(atoi(v[i]));
			double a = vblank(); printf("after the write:"); for (int k = 0; k < 5; k++) { double b = vblank(); printf(" %.2f", b - a); a = b; } printf(" ms\n");
			intervals(n, 40); skew();
		}
	} else if (!strcmp(v[1], "flap") && c > 3) {
		int lines = atoi(v[2]), n = atoi(v[3]); double *g = calloc(n * 2, sizeof *g);
		for (int i = 0; i < n * 2 && !stop_now; i++) { double t = now(); set_porch(i & 1 ? MIN_LINES : lines); vblank(); g[i] = now() - t; usleep(50000 + (i * 7919) % 40000); }
		stats("time of a change with its next frame", g, n * 2); set_porch(MIN_LINES); intervals("after all changes", 60); skew();
	} else if (!strcmp(v[1], "early") && c > 3) {
		int lines = atoi(v[2]), n = atoi(v[3]); double *g = calloc(n, sizeof *g), *h = calloc(n, sizeof *h);
		set_porch(lines); intervals("long porch", 30);
		for (int i = 0; i < n; i++) { usleep(60000 + (i * 7919) % 33000); double t = now(); flip(); g[i] = flipped() - t; }
		stats("flip without the early stop", g, n);
		both(EARLY, 1 | MIN_LINES << 16); intervals("early stop armed", 30); skew();
		for (int i = 0; i < n && !stop_now; i++) {
			usleep(60000 + (i * 7919) % 33000); double t = now(); flip(); until(now() + 0.4); h[i] = kick() - t;
		}
		stats("flip with the early stop", h, n); intervals("after the flips", 30); skew();
		both(EARLY, 1 | 1 << 8 | MIN_LINES << 16); vblank(); intervals("early stop left on", 60); skew();
		both(EARLY, old_early[0]); set_porch(MIN_LINES); intervals("end", 60); skew();
	} else if (!strcmp(v[1], "pace") && c > 4) {
		int lines = atoi(v[2]); double gap = 1e3 / atof(v[3]), end = now() + atof(v[4]) * 1e3, last = 0, lo = 1e9, hi = 0; int n = 0;
		set_porch(lines); both(EARLY, 1 | MIN_LINES << 16);
		for (double next = now() + gap; now() < end && !stop_now; next += gap) {
			until(next); flip(); until(now() + 0.4); double t = kick();
			if (last && n > 3) { if (t - last < lo) lo = t - last; if (t - last > hi) hi = t - last; } last = t; n++;
		}
		printf("%d pictures, gap wanted %.2f ms, seen %.2f to %.2f ms\n", n, gap, lo, hi); skew();
		both(EARLY, old_early[0]); set_porch(MIN_LINES); intervals("end", 60);
	} else if (!strcmp(v[1], "stop") && c > 2) {
		// When does the stop bit count: as an edge, as a level, outside of the porch, on one link?
		int lines = atoi(v[2]); double line = 1e3 / 120 / 2050, mid = line * (lines + 184) + active_ms() / 2, half = line * (MIN_LINES + 184) + active_ms() / 2, t, u;
		uint32_t arm = 1 | MIN_LINES << 16, go = arm | 1 << 8;
		set_porch(lines); both(EARLY, arm); vblank();
		printf("written in the picture, next interval:"); for (int i = 0; i < 6; i++) { t = vblank(); until(t + mid); both(EARLY, go); t = vblank(); u = vblank(); printf(" %.1f", u - t); until(u + (u - t > 20 ? mid : half)); both(EARLY, arm); vblank(); } puts("");
		printf("written 5 ms into the porch, interval:"); for (int i = 0; i < 6; i++) { t = vblank(); until(t + 5); both(EARLY, go); until(now() + half); both(EARLY, arm); u = vblank(); printf(" %.1f", u - t); } puts("");
		printf("the same without taking it back:"); for (int i = 0; i < 6; i++) { t = vblank(); until(t + 5); both(EARLY, go); u = vblank(); printf(" %.1f", u - t); } puts("");
		t = vblank(); until(t + mid); both(EARLY, arm); vblank(); skew();
		printf("at each start of the porch:"); t = vblank(); for (int i = 0; i < 12; i++) { until(t + .05); both(EARLY, go); until(t + .05 + half); both(EARLY, arm); u = vblank(); printf(" %.1f", u - t); t = u; } puts("");
		vblank(); skew();
		printf("on the first link only:"); for (int i = 0; i < 6; i++) { t = vblank(); until(t + 5); dsi[0][EARLY / 4] = go; until(now() + half); dsi[0][EARLY / 4] = arm; u = vblank(); printf(" %.1f", u - t); } puts("");
		for (int i = 0; i < 3; i++) skew();
		both(EARLY, old_early[0]); set_porch(MIN_LINES); intervals("end", 60); skew(); resync();
	} else if (!strcmp(v[1], "repair")) {
		for (int i = 0; i < 5; i++) skew();
		resync();
	} else if (!strcmp(v[1], "cancel") && c > 2) {
		// A request in the picture, taken back 1 ms later: is the next porch long? First on both links, then on the second link only
		int lines = atoi(v[2]); double line = 1e3 / 120 / 2050, mid = line * (lines + 184) + active_ms() / 2, t, u;
		uint32_t arm = 1 | MIN_LINES << 16, go = arm | 1 << 8;
		set_porch(lines); both(EARLY, arm); vblank();
		for (int one = 0; one < 2; one++) {
			printf(one ? "second link only:" : "both links:");
			for (int i = 0; i < 8; i++) { t = vblank(); until(t + mid - 1); if (one) dsi[1][EARLY / 4] = go; else both(EARLY, go); (void)rd(1, EARLY); until(t + mid); both(EARLY, arm); t = vblank(); u = vblank(); printf(" %.1f", u - t); }
			puts(""); skew(); skew();
		}
		both(EARLY, old_early[0]); set_porch(MIN_LINES); intervals("end", 60); skew(); resync();
	} else if (!strcmp(v[1], "gap")) {
		// From the porch bit to the vblank interrupt of the same frame, and the real time of a frame, over 1000 frames
		static double g[1000]; double first = 0, last = 0, lo = 1e9; int n = 0, frames = 0, early = 0;
		for (int i = 0; i < 1000 && !stop_now; i++) {
			union drm_wait_vblank w = { .request = { .type = _DRM_VBLANK_RELATIVE, .sequence = 0 } };
			while (rd(0, STATE7) & 0x1000) ;
			until(last ? last + 7.6 : now());
			if (rd(0, STATE7) & 0x1000) { last = 0; continue; }	// too late to see it start
			while (!(rd(0, STATE7) & 0x1000)) ;
			double b = now(); if (!first) first = b;
			frames = (int)((b - first) / 8.36 + 0.5); last = b; usleep(3000);
			if (io(DRM_IOCTL_WAIT_VBLANK, &w)) die("vblank");
			g[n] = w.reply.tval_sec * 1e3 + w.reply.tval_usec / 1e3 - b; if (g[n] < lo) lo = g[n]; if (g[n] < 0) early++; n++;
		}
		printf("a frame takes %.4f ms over %d frames, the mode says %.4f; interrupts before the porch: %d, earliest %.3f ms\n", (last - first) / frames, frames, mode.htotal * (double)mode.vtotal / mode.clock, early, lo);
		stats("porch to interrupt", g, n); printf("5%% %.3f, 25%% %.3f, 75%% %.3f, 99%% %.3f ms\n", g[n / 20], g[n / 4], g[n * 3 / 4], g[n * 99 / 100]);
	} else if (!strcmp(v[1], "count") && c > 2) {
		// Is there a register that counts the lines? Reads the state registers through two frames, and prints those that keep changing
		static uint32_t r[2][600][64]; static double at[2][600]; int lines = atoi(v[2]), n[2] = { 0, 0 };
		set_porch(lines); vblank(); vblank();
		for (int f = 0; f < 2; f++) {
			while (rd(0, STATE7) & 0x1000) ;
			while (!(rd(0, STATE7) & 0x1000)) ;
			double b = now(), end = b + (lines + 2024) * 4.0795e-3;
			while (now() < end && n[f] < 600) { at[f][n[f]] = now() - b; for (int i = 0; i < 64; i++) r[f][n[f]][i] = rd(0, 0x100 + i * 4); n[f]++; until(now() + 0.03); }
		}
		set_porch(MIN_LINES);
		for (int i = 0; i < 64; i++) {
			int ch = 0; for (int k = 1; k < n[0]; k++) ch += r[0][k][i] != r[0][k - 1][i];
			if (ch < 6) continue;
			printf("%#x: %d changes in %d;", 0x100 + i * 4, ch, n[0]);
			for (int f = 0; f < 2; f++) { printf(f ? " | " : " "); for (int q = 0; q < 12; q++) { int k = n[f] * q / 12; printf(" %.2f:%x", at[f][k], r[f][k][i]); } }
			puts("");
		}
	} else if (!strcmp(v[1], "line") && c > 4) {
		// Asks for a new frame at any time, but the hardware ends the porch at 26 lines and a multiple of 2050, so all frames keep
		// the grid of 120 Hz. The time comes from the line counter of the DSI in the picture before, as in patch 0380
		int lines = atoi(v[2]), n = 0, seen[4] = { 0 }, bad = 0, skip = 0, before = 0; double line = mode.htotal * 1e0 / mode.clock, end = now() + atof(v[4]) * 1e3, lo = 9, hi = -9;
		int apart = 0, two = c > 5; alarm(atoi(v[4]) + 30); resync(); sync_line(line); set_porch(lines); both(EARLY, 1); vblank(); srand(time(0));
		double t = sync_line(line);
		while (now() < end && !stop_now) {
			until(now() + rand() % 34000 / 1000.);
			double since = now() + 0.25 - t - MIN_LINES * line; int k = since > 0 ? (int)(since / (2050 * line)) + 1 : 0, porch = MIN_LINES + 2050 * k;
			if (porch >= lines) { until(t + (lines + 184 + 200) * line); t = sync_line(line); skip++; continue; }
			if (now() < t) before++;
			if (two) { both(EARLY, 1 | porch << 16); (void)rd(1, EARLY); until(now() + atof(v[5]) / 1e3); }	// the length first, and then the request
			both(EARLY, 1 | 1 << 8 | porch << 16);
			until(t + (porch + 184 + 200) * line); double u = sync_line(line), off = u - t - (k + 1) * 8.3628; t = u;
			int d = (int)(rd(0, 0x1d4) >> 16) - (int)(rd(1, 0x1d4) >> 16);
			if (d > 3 || d < -3) { printf("at %.3f s: %d steps, the links are %d lines apart\n", now() / 1e3, k + 1, d); apart++; resync(); set_porch(lines); both(EARLY, 1); vblank(); t = sync_line(line); continue; }
			if (off < lo) lo = off;
			if (off > hi) hi = off;
			if (off > 0.1 || off < -0.1) { bad++; printf("at %.3f s: %d steps, %.3f ms off the grid\n", now() / 1e3, k + 1, off); }
			seen[k]++; n++; if (atoi(v[3])) { usleep(atoi(v[3]) * 1000); t = sync_line(line); }
		}
		printf("%d requests (%d in the picture), frames of 1, 2, 3 steps: %d %d %d, %d too late to help; off the grid %.3f to %.3f ms, over 0.1 ms: %d, links out of step: %d\n", n, before, seen[0], seen[1], seen[2], skip, lo, hi, bad, apart); skew();
		vblank(); sync_line(line); both(EARLY, 0); both(VFP, MIN_LINES); intervals("end", 60); skew();
	} else if (!strcmp(v[1], "solo") && c > 2) {
		// Only the first link gets the long porch: does the second one follow it?
		uint32_t lines = atoi(v[2]); double line = 1e3 / 120 / 2050;
		until(vblank() + line * 210 + active_ms() / 2); dsi[0][VFP / 4] = lines;
		intervals("first link only", 20); for (int i = 0; i < 4; i++) skew();
		until(vblank() + line * (lines + 184) + active_ms() / 2); dsi[0][VFP / 4] = MIN_LINES;
		intervals("back", 30); for (int i = 0; i < 4; i++) skew();
		resync();
	} else if (!strcmp(v[1], "cycle") && c > 3) {
		// Battery current for each porch, there and back again. The charger has to be off: measure-power.sh run beside this
		int secs = atoi(v[2]), n = c - 3; double sum[16] = { 0 };
		alarm((secs + 15) * 2 * n + 30);
		for (int k = 0; k < 2 * n && n <= 16 && !stop_now; k++) {
			int i = k < n ? k : 2 * n - 1 - k; double m = 0, q = 0;
			if (k != n) { set_porch(atoi(v[i + 3])); for (int w = 0; w < 15 && !stop_now; w++) sleep(1); }
			for (int w = 0; w < secs && !stop_now; w++) {
				long ua = 0; FILE *f = fopen("/sys/class/power_supply/mm8013/current_now", "r");
				if (f) { if (fscanf(f, "%ld", &ua) != 1) ua = 0; fclose(f); }
				m += -ua / 1e3; q += ua / 1e3 * (ua / 1e3); sleep(1);
			}
			m /= secs; q = q / secs - m * m; sum[i] += m / 2;
			printf("porch %s: %.0f mA, variance %.0f\n", v[i + 3], m, q);
		}
		for (int i = 0; i < n; i++) printf("RESULT porch %s: %.0f mA, against the first %+.0f\n", v[i + 3], sum[i], sum[i] - sum[0]);
		set_porch(MIN_LINES); intervals("end", 60); skew();
	}
	restore();
	for (int i = 0; i < 2; i++) { struct drm_mode_closefb k = { .fb_id = fbs[i] }; io(DRM_IOCTL_MODE_CLOSEFB, &k); }
	return 0;
}
