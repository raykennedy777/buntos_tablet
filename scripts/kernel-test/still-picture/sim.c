// SPDX-License-Identifier: GPL-2.0-only
/*
 * A model of the two DSI hosts around the code for idle_hz in mtk_crtc.c. idle.inc is that code, cut out of the driver.
 * Time runs in steps of a quarter line. Commits come at random, and each interrupt, timer and pair of writes comes late at random.
 * It checks: both hosts always take the same porch in the same frame, no write in the porch, the vblank reference comes back,
 * a still picture gets the low rate, and a commit brings the full rate back in time. The parameter changes at random too, also
 * without a commit after it: 300 ms later the porch must be the one of the new value.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint32_t u32; typedef uint64_t u64; typedef int64_t ktime_t; typedef int spinlock_t;
struct drm_display_mode { int hdisplay, htotal, vdisplay, vsync_start, vtotal, clock; };
struct work_struct { int x; }; struct delayed_work { struct work_struct work; bool on; unsigned long at; };
enum hrtimer_restart { HRTIMER_NORESTART }; struct hrtimer { bool on; ktime_t at; };
struct device { int x; }; struct mtk_ddp_comp { struct device *dev; };
struct drm_crtc_state { struct drm_display_mode adjusted_mode; };
struct drm_crtc { struct drm_crtc_state *state; };
struct mtk_crtc { struct drm_crtc base; unsigned second_pipe; spinlock_t idle_lock; bool idle_on, idle_vblank; unsigned idle_porch, idle_porch_now;
	unsigned long idle_at; ktime_t idle_irq_at; struct drm_display_mode idle_mode; struct delayed_work idle_work; struct hrtimer idle_timer; struct mtk_ddp_comp *ddp_comp[8]; };
#define module_param(a, b, c)
#define module_param_cb(a, b, c, d)
#define DEFINE_SPINLOCK(x) spinlock_t x
struct kernel_param { unsigned *arg; }; struct kernel_param_ops { int (*set)(const char *, const struct kernel_param *); int (*get)(char *, const struct kernel_param *); };
static int param_set_uint(const char *v, const struct kernel_param *p) { *p->arg = atoi(v); return 0; }
static int param_get_uint(char *v, const struct kernel_param *p) { return 0; }
#define MODULE_PARM_DESC(a, b)
#define READ_ONCE(x) (x)
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define to_delayed_work(w) container_of(w, struct delayed_work, work)
#define spin_lock_irqsave(l, f) (f = 0, (void)(l))
#define spin_unlock_irqrestore(l, f) ((void)(l), (void)(f))
#define spin_lock(l) (void)(l)
#define spin_unlock(l) (void)(l)
#define clamp(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))
#define msecs_to_jiffies(m) (((m) + 3) / 4)
#define time_after_eq(a, b) ((long)((a) - (b)) >= 0)
#define system_percpu_wq 0
#define HRTIMER_MODE_REL 0
#define ktime_sub(a, b) ((a) - (b))
#define ktime_to_ns(a) (a)
#define ns_to_ktime(a) ((ktime_t)(a))
#define mul_u32_u32(a, b) ((u64)(a) * (b))
#define div_u64(a, b) ((a) / (b))
#define drm_mode_copy(a, b) (*(a) = *(b))
static ktime_t now; static int refs; static unsigned long jiffies;
static int drm_mode_vrefresh(const struct drm_display_mode *m) { return (m->clock * 1000LL + m->htotal * m->vtotal / 2) / (m->htotal * m->vtotal); }
static int drm_crtc_vblank_get(struct drm_crtc *c) { refs++; return 0; }
static void drm_crtc_vblank_put(struct drm_crtc *c) { refs--; }
static ktime_t ktime_get(void) { return now; }
static void mod_delayed_work(int q, struct delayed_work *w, unsigned long d) { w->on = true; w->at = jiffies + d; }
static void cancel_delayed_work_sync(struct delayed_work *w) { w->on = false; }
static bool hrtimer_active(struct hrtimer *t) { return t->on; }
static void hrtimer_cancel(struct hrtimer *t) { t->on = false; }
static ktime_t late(void) { return rand() % 50 ? rand() % 60000 : rand() % 5000000; }	/* mostly under 60 us, 2 % up to 5 ms */
static void hrtimer_start(struct hrtimer *t, ktime_t d, int m) { t->on = true; t->at = now + d + late(); }
/* the hosts */
static bool shadow, in_active; static u32 reg[2], used[2]; static int bad, second_pending; static ktime_t second_at; static u32 second_val; static long writes_porch;
static bool mtk_ovl_in_frame(struct device *d) { return in_active; }
static void mtk_dsi_set_vfront_porch(struct device *d, u32 v) { if (!in_active) writes_porch++; reg[0] = v; second_pending = 1; second_val = v; second_at = now + rand() % 3000; }
#include "idle.inc"
int main(int argc, char **argv)
{
	struct drm_crtc_state st = { { 2944, 3320, 1840, 1866, 2050, 816720 } }; struct device dev; struct mtk_ddp_comp comp = { &dev }; struct mtk_crtc c = { .second_pipe = 3 };
	long sets = 0, slow_time = 0, still_time = 0, frames = 0; ktime_t last_commit = 0, next_commit = 0, last_set = 0, next_set = 2000000000, irq_at = -1, back_max = 0; double line = 3320e6 / 816720; int i, seed = atoi(argv[2]);
	unsigned pos = 0; /* quarter lines since the start of the frame: sync and back porch, picture, front porch */
	for (i = 0; i < 8; i++) c.ddp_comp[i] = &comp;
	c.base.state = &st; idle_hz = atoi(argv[1]); shadow = seed & 1; srand(seed);
	mtk_crtc_idle_start(&c); reg[0] = reg[1] = used[0] = used[1] = 26;
	for (u64 step = 0; now < 60000000000LL; step++) {
		now = step * line / 4; jiffies = now / 4000000;
		unsigned head = (2050 - 1866) * 4, act = head + 1840 * 4;
		in_active = pos >= head && pos < act;
		if (second_pending && now >= second_at) { reg[1] = second_val; second_pending = 0; }
		if (pos == 0) { frames++; if (shadow) { used[0] = reg[0]; used[1] = reg[1]; } if (second_pending) bad++; }
		if (pos == act) { if (!shadow) { used[0] = reg[0]; used[1] = reg[1]; } if (refs) irq_at = now + late(); }
		if (used[0] != used[1]) bad++;
		if (irq_at >= 0 && now >= irq_at) { irq_at = -1; mtk_crtc_idle_irq(&c); }
		if (c.idle_timer.on && now >= c.idle_timer.at) { c.idle_timer.on = false; mtk_crtc_idle_timer(&c.idle_timer); }
		if (c.idle_work.on && jiffies >= c.idle_work.at) { c.idle_work.on = false; mtk_crtc_idle_work(&c.idle_work.work); }
		if (now >= next_commit) { last_commit = now; mtk_crtc_idle_kick(&c); next_commit = now + (rand() % 4 ? rand() % 20000000 : rand() % 1500000000LL); }
		if (now >= next_set) {
			const char *v[] = { "0", argv[1], argv[1], atoi(argv[1]) == 30 ? "60" : atoi(argv[1]) ? "30" : "0" }; struct kernel_param kp = { &idle_hz };
			last_set = now; next_set = now + rand() % 3000000000LL; mtk_crtc_idle_param_ops.set(v[rand() % 4], &kp); sets++;
		}
		if (now - last_commit > 300000000 && now - last_set > 300000000) { still_time++; slow_time += used[0] == (idle_hz ? 26 + 2050 * (120 / idle_hz - 1) : 26); }
		if (now - last_commit < 90000000 && used[0] != 26 && now - last_commit > back_max) back_max = now - last_commit;
		if (++pos >= act + used[0] * 4) pos = 0;
	}
	mtk_crtc_idle_stop(&c);
	bool ok = !bad && !writes_porch && !refs && slow_time > still_time * 0.99 && back_max < 90000000;
	printf("%s idle_hz %d seed %d shadow %d: %ld frames, %u changes, %u retries, %ld sets, still picture at the right rate %.1f %%, full rate back after at most %.0f ms, different %d, writes in the porch %ld, references %d\n",
		ok ? "ok  " : "FAIL", atoi(argv[1]), seed, shadow, frames, idle_changes, idle_retries, sets, still_time ? 100.0 * slow_time / still_time : 0, back_max / 1e6, bad, writes_porch, refs);
	return !ok;
}
