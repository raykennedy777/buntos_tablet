/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What the extracted driver code needs of the kernel, in user space */
#pragma once
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef u32 __le32; typedef int64_t ktime_t; typedef int irqreturn_t;
enum { IRQ_NONE, IRQ_HANDLED };
#define __iomem
#define __force
#define __user
#define __acquires(x)
#define __releases(x)
#define EXPORT_SYMBOL_GPL(x)
#define module_param(...)
#define MODULE_PARM_DESC(...)
#define BIT(n) (1u << (n))
#define GENMASK(h, l) ((u32)((~0ull >> (63 - (h))) & (~0ull << (l))))
#define __ffs32(m) __builtin_ctz(m)
#define FIELD_PREP(m, v) (((u32)(v) << __ffs32(m)) & (m))
#define FIELD_GET(m, v) (((v) & (m)) >> __ffs32(m))
#define ARRAY_SIZE(a) (int)(sizeof(a) / sizeof((a)[0]))
#define U32_MAX 0xffffffffu
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define READ_ONCE(x) __atomic_load_n(&(x), __ATOMIC_RELAXED)
#define WRITE_ONCE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELAXED)
#define smp_load_acquire(p) __atomic_load_n(p, __ATOMIC_ACQUIRE)
#define smp_store_release(p, v) __atomic_store_n(p, v, __ATOMIC_RELEASE)
#define smp_mb() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define cpu_to_le32(x) (x)
#define le32_to_cpu(x) (x)
#define lower_32_bits(x) ((u32)(x))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define HZ 1000
#define MSEC_PER_SEC 1000
#define test_bit(n, p) (!!(__atomic_load_n(p, __ATOMIC_SEQ_CST) & (1ul << (n))))
#define set_bit(n, p) ((void)__atomic_fetch_or(p, 1ul << (n), __ATOMIC_SEQ_CST))
#define clear_bit(n, p) ((void)__atomic_fetch_and(p, ~(1ul << (n)), __ATOMIC_SEQ_CST))
#define test_bit_acquire(n, p) test_bit(n, p)
#define clear_bit_unlock(n, p) clear_bit(n, p)
#define test_and_set_bit(n, p) (!!(__atomic_fetch_or(p, 1ul << (n), __ATOMIC_SEQ_CST) & (1ul << (n))))
#define test_and_clear_bit(n, p) (!!(__atomic_fetch_and(p, ~(1ul << (n)), __ATOMIC_SEQ_CST) & (1ul << (n))))
typedef struct { int v; } atomic_t;
#define atomic_inc(a) ((void)__atomic_fetch_add(&(a)->v, 1, __ATOMIC_SEQ_CST))
#define atomic_read(a) __atomic_load_n(&(a)->v, __ATOMIC_SEQ_CST)

static inline u64 now_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000ull + t.tv_nsec / 1000;
}
#define jiffies ((unsigned long)(now_us() / 1000))
#define time_after(a, b) ((long)((b) - (a)) < 0)
#define time_before(a, b) time_after(b, a)
#define time_is_after_jiffies(a) time_before(jiffies, a)
#define ktime_get() ((ktime_t)now_us())
#define ktime_us_delta(a, b) ((a) - (b))
/* All waits are 20 times shorter than on the chip */
#define fsleep(us) usleep((us) / 20 + 1)
#define msleep(ms) usleep((ms) * 50)

struct mutex { pthread_mutex_t m; };
typedef pthread_mutex_t spinlock_t;
typedef pthread_rwlock_t rwlock_t;
#define mutex_lock(x) pthread_mutex_lock(&(x)->m)
#define mutex_unlock(x) pthread_mutex_unlock(&(x)->m)
#define mutex_trylock(x) (!pthread_mutex_trylock(&(x)->m))
static inline bool mutex_is_locked(struct mutex *x)
{
	if (!mutex_trylock(x))
		return true;
	mutex_unlock(x);
	return false;
}
#define spin_lock_bh(x) pthread_mutex_lock(x)
#define spin_unlock_bh(x) pthread_mutex_unlock(x)
#define spin_lock_irqsave(x, f) ((void)(f), pthread_mutex_lock(x))
#define spin_unlock_irqrestore(x, f) pthread_mutex_unlock(x)

static inline void un_m(struct mutex **x) { mutex_unlock(*x); }
static inline void un_s(spinlock_t **x) { spin_unlock_bh(*x); }
static inline void un_rw(rwlock_t **x) { pthread_rwlock_unlock(*x); }
static inline struct mutex *do_m(struct mutex *x) { mutex_lock(x); return x; }
static inline spinlock_t *do_s(spinlock_t *x) { spin_lock_bh(x); return x; }
/* Now and then a long way from the check of a caller to its access */
void dawdle(void);
static inline rwlock_t *do_r(rwlock_t *x) { dawdle(); pthread_rwlock_rdlock(x); return x; }
static inline rwlock_t *do_w(rwlock_t *x) { pthread_rwlock_wrlock(x); return x; }
#define CAT2(a, b) a##b
#define CAT(a, b) CAT2(a, b)
#define G(t, un, f) __attribute__((cleanup(un), unused)) t *CAT(g_, __COUNTER__) = f
#define guard(n) guard_##n
#define guard_mutex(x) G(struct mutex, un_m, do_m(x))
#define guard_spinlock_bh(x) G(spinlock_t, un_s, do_s(x))
#define guard_read_lock_irqsave(x) G(rwlock_t, un_rw, do_r(x))
#define guard_write_lock_irqsave(x) G(rwlock_t, un_rw, do_w(x))

/* Workqueues: one thread each, in order of the time they are due */
struct work_struct { void (*fn)(struct work_struct *); struct wq *wq; bool pending, running; u64 due; struct work_struct *next; };
struct delayed_work { struct work_struct work; };
struct wq { pthread_mutex_t l; struct work_struct *all; pthread_t t; const char *name; };
static inline bool __queue(struct wq *q, struct work_struct *w, unsigned long ms)
{
	bool r = false;

	pthread_mutex_lock(&q->l);
	if (!w->wq) { w->wq = q; w->next = q->all; q->all = w; }
	if (!w->pending) { w->pending = true; w->due = now_us() + ms * 1000; r = true; }
	pthread_mutex_unlock(&q->l);
	return r;
}
#define queue_work(q, w) __queue(q, w, 0)
#define queue_delayed_work(q, w, d) __queue(q, &(w)->work, d)
#define work_pending(w) READ_ONCE((w)->pending)
static inline void __cancel(struct work_struct *w, bool sync)
{
	if (!w->wq)
		return;
	pthread_mutex_lock(&w->wq->l);
	w->pending = false;
	if (sync && !pthread_equal(pthread_self(), w->wq->t))
		while (w->running) {
			pthread_mutex_unlock(&w->wq->l);
			usleep(20);
			pthread_mutex_lock(&w->wq->l);
			/* What it did to start itself again does not count */
			w->pending = false;
		}
	pthread_mutex_unlock(&w->wq->l);
}
#define cancel_delayed_work_sync(w) __cancel(&(w)->work, true)
#define cancel_delayed_work(w) __cancel(&(w)->work, false)
#define cancel_work_sync(w) __cancel(w, true)
static inline void *wq_run(void *p)
{
	struct wq *q = p;

	for (;;) {
		struct work_struct *w, *b = NULL;
		u64 t = now_us();

		pthread_mutex_lock(&q->l);
		for (w = q->all; w; w = w->next)
			if (w->pending && w->due <= t && (!b || w->due < b->due))
				b = w;
		if (b) { b->pending = false; b->running = true; }
		pthread_mutex_unlock(&q->l);
		if (!b) { usleep(30); continue; }
		b->fn(b);
		pthread_mutex_lock(&q->l);
		b->running = false;
		pthread_mutex_unlock(&q->l);
	}
	return NULL;
}
#define wait_event_timeout(wq, cond, t) ({ u64 __e = now_us() + (t) * 1000ull; bool __c; \
	while (!(__c = (cond)) && now_us() < __e) usleep(20); __c; })
#define wake_up(x) ((void)0)

#define LOG(fmt, ...) do { if (verbose) printf(fmt, ##__VA_ARGS__); } while (0)
extern bool verbose;
#define dev_err(d, fmt, ...) LOG(fmt, ##__VA_ARGS__)
#define dev_warn(d, fmt, ...) LOG(fmt, ##__VA_ARGS__)
#define dev_info(d, fmt, ...) LOG(fmt, ##__VA_ARGS__)
#define dev_err_ratelimited(d, fmt, ...) LOG(fmt, ##__VA_ARGS__)

/* The parts of the mt76 structures that this code uses, with their names */
struct mt76_queue_regs { u32 desc_base, ring_size, cpu_idx, dma_idx; };
struct mt76_desc { __le32 buf0, ctrl, buf1, info; };
#define MT_DMA_CTL_DMA_DONE BIT(31)
#define MT_RING_SIZE 0x10
struct mt76_queue { struct mt76_queue_regs *regs; spinlock_t lock; struct mt76_desc *desc; u64 desc_dma; u16 head, tail; int ndesc, queued, hw_idx; };
enum { MT76_STATE_RUNNING, MT76_STATE_MCU_RUNNING, MT76_HW_SCANNING, MT76_HW_SCHED_SCANNING, MT76_RESET, MT76_MCU_RESET, MT76_STATE_PM, MT76_STATE_ROC, MT76_REMOVED, MT76_STATE_INITIALIZED };
enum { MT_MCUQ_WM, MT_MCUQ_WA, MT_MCUQ_FWDL, __MT_MCUQ_MAX };
enum { MT_RXQ_MAIN, MT_RXQ_MCU, MT_RXQ_MCU_WA, __MT_RXQ_MAX };
#define __MT_TXQ_MAX 6
struct ieee80211_hw { int x; };
struct mt76_dev;
struct mt76_phy { struct mt76_dev *dev; unsigned long state; struct mt76_queue *q_tx[__MT_TXQ_MAX]; struct delayed_work mac_work; struct ieee80211_hw *hw; };
struct napi_struct { int id; bool sched, busy, off; };
struct tasklet_struct { bool sched, running; };
struct mt76_dev {
	struct mt76_phy phy; struct { struct mt76_queue_regs *regs_; char *regs; u32 irqmask; spinlock_t irq_lock; } mmio;
	struct mutex mutex; struct { struct mutex mutex; } mcu; struct mt76_queue *q_mcu[__MT_MCUQ_MAX]; struct mt76_queue q_rx[__MT_RXQ_MAX];
	struct napi_struct napi[__MT_RXQ_MAX], tx_napi; struct tasklet_struct irq_tasklet; struct wq *wq; struct { int txrx_worker; } sdio; int token_count; void *dev;
};
#define mt76_for_each_q_rx(d, i) for (i = 0; i < __MT_RXQ_MAX; i++) if ((d)->q_rx[i].ndesc)
struct mt76_connac_pm {
	bool enable, enable_user, ds_enable, ds_enable_user, suspended;
	struct delayed_work ps_work; struct work_struct wake_work; struct mutex mutex; int wait;
	struct { spinlock_t lock; int count; } wake; unsigned long last_activity, idle_timeout;
	struct { unsigned long last_wake_event, awake_time, last_doze_event, doze_time; u32 lp_wake; } stats;
};
struct mt792x_irq_map { u32 host_irq_enable; struct { u32 all_complete_mask, mcu_complete_mask; } tx; struct { u32 data_complete_mask, wm_complete_mask, wm2_complete_mask; } rx; };
struct mt792x_phy { struct mt76_phy *mt76; };
struct mt76_bus_ops { u32 (*rr)(struct mt76_dev *, u32); void (*wr)(struct mt76_dev *, u32, u32); u32 (*rmw)(struct mt76_dev *, u32, u32, u32); };
struct mt792x_dev {
	union { struct mt76_dev mt76; struct mt76_phy mphy; }; struct mt792x_phy phy; struct mt76_connac_pm pm; const struct mt792x_irq_map *irq_map;
	const struct mt76_bus_ops *bus_ops; struct work_struct reset_work; bool fw_assert, hw_full_reset, hw_init_done, aspm_supported;
};
struct timer_list { bool p; };
#define timer_pending(t) READ_ONCE((t)->p)
/* It can wait for the timer to end */
#define timer_delete_sync(t) (WRITE_ONCE((t)->p, false), model_pause())
void model_pause(void);
struct mt76_connac_reg_map { u32 phys, maps, size; };
#define mt76_is_usb(d) false
#define mt76_is_sdio(d) false
#define mt76_is_mmio(d) true
#define ieee80211_wake_queues(h) ((void)0)
#define mt76_connac_pm_dequeue_skbs(a, b) ((void)0)
#define ieee80211_queue_delayed_work(h, w, d) ((void)0)
#define mt76_connac_tx_cleanup(d) mt76_queue_tx_cleanup_((d)->q_mcu[MT_MCUQ_WM])
#define usleep_range(a, b) usleep((a) / 20)
#define is_mt7927(d) false
#define mt76_worker_enable(w) ((void)0)
#define mt76_worker_disable(w) ((void)0)
/* System sleep: the messages about it are not part of the model */
#define mt7921_soc_sleep_tell(d, w, s) ((void)0)
#define mt7921_soc_sleep_ack(d) ((void)0)
#define mt7921_soc_host_flag(d, s) ((void)0)
#define mt7921_soc_wake_sources(d, s) ((void)0)
#define mt7921_soc_report(d, w, s) ((void)0)
#define mt7921_roc_abort_sync(d) (mt792x_mutex_acquire(d), mt792x_mutex_release(d))
#define MT7921_SOC_SUSPEND_EMI 1
/* The watch: its counters are registers */
#define mt792x_mutex_acquire(d) mt76_connac_mutex_acquire(&(d)->mt76, &(d)->pm)
#define mt792x_mutex_release(d) mt76_connac_mutex_release(&(d)->mt76, &(d)->pm)
#define mt76_update_survey(p) ((void)mt76_rr(dev, MT_WFDMA0_GLO_CFG))
#define mt792x_mac_update_mib_stats(p) ((void)0)
#define mt76_tx_status_check(d, f) ((void)0)
#define mt7921_soc_watch(d) ((void)0)
#define mt76_connac_mcu_set_deep_sleep(d, s) model_command()
#define MT792x_WATCHDOG_TIME 0
void model_command(void);
#define mt76_worker_schedule(w) ((void)0)
#define local_bh_disable() ((void)0)
#define local_bh_enable() ((void)0)
#define trace_dev_irq(...) ((void)0)
void napi_schedule(struct napi_struct *n);
void napi_disable(struct napi_struct *n); void napi_enable(struct napi_struct *n);
void tasklet_schedule(struct tasklet_struct *t);
void tasklet_kill(struct tasklet_struct *t);
void disable_irq(int irq); void disable_irq_nosync(int irq); void enable_irq(int irq); void synchronize_irq(int irq);
void mt76_connac_irq_enable(struct mt76_dev *dev, u32 mask);
u32 hw_rr(u32 ofs); void hw_wr(u32 ofs, u32 val);
u32 readl(const void *p); void writel(u32 v, void *p);
extern struct wq *system_freezable_wq;
int mt792x_wpdma_reset(struct mt792x_dev *dev, bool force);
int mt792x_wpdma_reinit_cond(struct mt792x_dev *dev);
void mt76_queue_tx_cleanup_(struct mt76_queue *q);
#define mt76_queue_tx_cleanup(d, q, f) mt76_queue_tx_cleanup_(q)
#define mt76_mmio_wr(d, a, v) hw_wr(a, v)
u32 mt7921_soc_rr(struct mt76_dev *, u32); void mt7921_soc_wr(struct mt76_dev *, u32, u32); u32 mt7921_soc_rmw(struct mt76_dev *, u32, u32, u32);
#define mt76_rr(d, a) mt7921_soc_rr(&(d)->mt76, a)
#define mt76_wr(d, a, v) mt7921_soc_wr(&(d)->mt76, a, v)
#define mt76_rmw(d, a, m, v) mt7921_soc_rmw(&(d)->mt76, a, m, v)
#define mt76_set(d, a, v) mt76_rmw(d, a, 0, v)
#define mt76_clear(d, a, v) mt76_rmw(d, a, v, 0)
#define mt76_get_field(d, a, f) FIELD_GET(f, mt76_rr(d, a))
#define mt76_poll_msec_tick(d, a, m, v, ms, t) ({ int __i; bool __o = false; \
	for (__i = 0; __i < (ms) && !__o; __i++) { __o = (mt76_rr(d, a) & (m)) == (v); if (!__o) usleep(40); } __o; })
#define __mt792x_mcu_drv_pmctrl(d) mt7921_soc_drv_own(d)
#define __mt792x_mcu_fw_pmctrl(d) mt7921_soc_fw_own(d)
#define MT792x_DRV_OWN_RETRY_COUNT 10
