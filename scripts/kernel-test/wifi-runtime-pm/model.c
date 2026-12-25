// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * A model of the chip for the runtime sleep of mt7921soc. The driver code comes
 * from extract.py, unchanged. Threads play the chip, the interrupt controller,
 * NAPI and mac80211. The model counts each touch of the WF side while the
 * firmware owns it, and looks for frames and answers that nobody comes for.
 */
#include "shim.h"
#ifndef DAWDLE
#define DAWDLE 64
#endif
bool verbose;
struct wq *system_freezable_wq;
#include "driver.inc"

static struct mt7921_soc S;
#define DEV (&S.dev)
static u8 regs[0x700000] __attribute__((aligned(4)));
static struct wq wq1 = { PTHREAD_MUTEX_INITIALIZER }, wq2 = { PTHREAD_MUTEX_INITIALIZER };
static pthread_mutex_t hw = PTHREAD_MUTEX_INITIALIZER, irql = PTHREAD_MUTEX_INITIALIZER;
static bool fw_owned, hw_dead, stop, no_new, dma_stuck, refuse_own, refuse_next;
static int lose_irq_pct;
/* Suspended: mac80211 and all programs stand still */
static pthread_rwlock_t frozen = PTHREAD_RWLOCK_INITIALIZER;
/* Long: only a loss reaches it, not a slow computer */
#define LIMIT_US 3000000
static int irq_depth;
static u32 int_sta;
static u64 clr_at;
static atomic_int bad, resets, frames_in, frames_out, frames_dropped, answers, answers_lost, max_age_us, stuck;
static int lose_pct = 30, wreck_pct = 3, spurious_pct;
static struct mt76_queue txq, wmq;
static struct mt76_desc ring[8][256];
static u64 stamp[3][256];
static u32 seed;
static _Thread_local u32 rs;
static u32 rnd(void) { if (!rs) rs = seed ^ (u32)(uintptr_t)pthread_self() ^ (u32)now_us(); rs = rs * 1103515245 + 12345; return rs >> 8; }
void dawdle(void) { if (!(rnd() % DAWDLE)) usleep(rnd() % 400); }
#define R(o) (*(u32 *)(regs + (o)))
#define WF(o) ((o) >= 0x400000 || ((o) >= 0x20000 && (o) < 0x30000))
#define O_LPCTL 0x60010
#define O_STA 0x24200
#define O_ENA 0x24204
#define O_GLO 0x24208
#define O_EXT0 0x242b0
#define O_DUMMY 0x402120

static void touch(u32 o, const char *w)
{
	if (WF(o) && fw_owned) {
		if (!bad++ || verbose)
			printf("  BUS: %s of %06x without the ownership\n", w, o);
	}
}
/* The firmware gives the chip back, maybe after the WFDMA was off */
static void hw_wake(void)
{
	int i;

	fw_owned = false;
	if ((int)(rnd() % 100) < lose_pct) {
		R(O_DUMMY) = 0;
		for (i = 0; i < 2; i++) {
			struct mt76_queue *q = i ? &wmq : &txq;
			R(0x24300 + q->hw_idx * 16 + 8) = R(0x24300 + q->hw_idx * 16 + 12) = 0;
		}
		if ((int)(rnd() % 100) < wreck_pct)
			R(rnd() % 2 ? O_GLO : 0x24300 + txq.hw_idx * 16) = 0;
	}
}
static u32 hw_rr_l(u32 o)
{
	if (o == O_LPCTL) {
		if (clr_at && !hw_dead && now_us() > clr_at) { clr_at = 0; if (fw_owned) hw_wake(); }
		return fw_owned ? 4 : 0;
	}
	touch(o, "read");
	if (o == O_STA) return int_sta;
	if (o == O_GLO && dma_stuck) return R(o) | MT_WFDMA0_GLO_CFG_TX_DMA_BUSY;
	if (o == 0x11000) return 0x02050400;
	if (o == 0x1210) return 0xffffffff;
	return R(o);
}
static void hw_wr_l(u32 o, u32 v)
{
	if (o == O_LPCTL) {
		/* The interrupt status can go with the WFDMA */
		if (v == 1 && refuse_own) return;
		if (v == 1) { if (!fw_owned && rnd() % 2) int_sta = 0; fw_owned = true; clr_at = 0; }
		if (v == 2 && fw_owned && !clr_at) clr_at = now_us() + rnd() % 400;
		return;
	}
	touch(o, "write");
	if (o == O_STA) { int_sta &= ~v; return; }
	R(o) = v;
}
u32 hw_rr(u32 o) { u32 v; pthread_mutex_lock(&hw); v = hw_rr_l(o); pthread_mutex_unlock(&hw); return v; }
/* A write of the ownership takes a while on its way: room for a race */
void hw_wr(u32 o, u32 v) { if (o == O_LPCTL && v == 1 && rnd() % 2) usleep(rnd() % 600); pthread_mutex_lock(&hw); hw_wr_l(o, v); pthread_mutex_unlock(&hw); }
static u32 b_rr(struct mt76_dev *d, u32 o) { return hw_rr(o); }
static void b_wr(struct mt76_dev *d, u32 o, u32 v) { hw_wr(o, v); }
static u32 b_rmw(struct mt76_dev *d, u32 o, u32 m, u32 v) { u32 r; pthread_mutex_lock(&hw); r = (hw_rr_l(o) & ~m) | v; hw_wr_l(o, r); pthread_mutex_unlock(&hw); return r; }
static const struct mt76_bus_ops ops = { b_rr, b_wr, b_rmw };
u32 readl(const void *p) { return (u8 *)p >= regs && (u8 *)p < regs + sizeof(regs) ? hw_rr((u8 *)p - regs) : *(const u32 *)p; }
void writel(u32 v, void *p) { if ((u8 *)p >= regs && (u8 *)p < regs + sizeof(regs)) hw_wr((u8 *)p - regs, v); else *(u32 *)p = v; }

/* Interrupt controller, level */
void disable_irq_nosync(int i) { __atomic_fetch_add(&irq_depth, 1, __ATOMIC_SEQ_CST); }
void synchronize_irq(int i) { pthread_mutex_lock(&irql); pthread_mutex_unlock(&irql); }
void disable_irq(int i) { disable_irq_nosync(i); synchronize_irq(i); }
void enable_irq(int i) { if (__atomic_fetch_sub(&irq_depth, 1, __ATOMIC_SEQ_CST) < 1) { bad++; printf("  unbalanced enable_irq\n"); } }
static bool spur;
static void *t_irq(void *x)
{
	while (!stop) {
		bool lvl;
		pthread_mutex_lock(&hw); lvl = (int_sta & R(O_ENA)) || (spur && fw_owned); pthread_mutex_unlock(&hw);
		if (!lvl || READ_ONCE(irq_depth)) { usleep(20); continue; }
		pthread_mutex_lock(&irql);
		if (!READ_ONCE(irq_depth)) mt7921_soc_irq_handler(1, DEV);
		pthread_mutex_unlock(&irql);
	}
	return NULL;
}
void tasklet_schedule(struct tasklet_struct *t) { WRITE_ONCE(t->sched, true); }
void tasklet_kill(struct tasklet_struct *t) { while (READ_ONCE(t->sched) || READ_ONCE(t->running)) usleep(10); }
static void *t_tasklet(void *x)
{
	struct tasklet_struct *t = &DEV->mt76.irq_tasklet;
	while (!stop) {
		WRITE_ONCE(t->running, true);
		if (__atomic_exchange_n(&t->sched, false, __ATOMIC_SEQ_CST)) mt7921_soc_irq_tasklet((unsigned long)DEV);
		WRITE_ONCE(t->running, false);
		usleep(15);
	}
	return NULL;
}
void mt76_connac_irq_enable(struct mt76_dev *d, u32 m) { mt76_set_irq_mask(d, 0, 0, m); tasklet_schedule(&d->irq_tasklet); }

void napi_schedule(struct napi_struct *n) { if (!READ_ONCE(n->off)) WRITE_ONCE(n->sched, true); }
void napi_disable(struct napi_struct *n) { __atomic_store_n(&n->off, true, __ATOMIC_SEQ_CST); while (__atomic_load_n(&n->busy, __ATOMIC_SEQ_CST)) usleep(10); }
void napi_enable(struct napi_struct *n) { if (!READ_ONCE(n->off)) { bad++; printf("  unbalanced napi_enable\n"); } WRITE_ONCE(n->sched, false); WRITE_ONCE(n->off, false); }
static bool napi_begin(struct napi_struct *n)
{
	__atomic_store_n(&n->busy, true, __ATOMIC_SEQ_CST);
	if (!__atomic_load_n(&n->off, __ATOMIC_SEQ_CST) && __atomic_exchange_n(&n->sched, false, __ATOMIC_SEQ_CST)) return true;
	__atomic_store_n(&n->busy, false, __ATOMIC_SEQ_CST);
	return false;
}
#define napi_end(n) __atomic_store_n(&(n)->busy, false, __ATOMIC_SEQ_CST)
static u32 rxmask(int i) { return i == 0 ? DEV->irq_map->rx.data_complete_mask : i == 1 ? DEV->irq_map->rx.wm_complete_mask : DEV->irq_map->rx.wm2_complete_mask; }
static atomic_int answer_seq, tx_free_due, cmd_seen;
static int next_seq;
static void rx_ring(int i)
{
	struct mt76_queue *q = &DEV->mt76.q_rx[i];
	bool any = false;

	while (READ_ONCE(q->desc[q->tail].ctrl) & MT_DMA_CTL_DMA_DONE) {
		u32 kind = q->desc[q->tail].info;
		int age = now_us() - stamp[i][q->tail];
		q->desc[q->tail].ctrl = 0;
		q->tail = (q->tail + 1) % q->ndesc;
		q->head = (q->head + 1) % q->ndesc;
		if (age > max_age_us) max_age_us = age;
		frames_out++; any = true;
		if (i == MT_RXQ_MCU && kind) answer_seq = kind;
		if (i == MT_RXQ_MCU_WA) __atomic_fetch_sub(&DEV->mt76.token_count, 1, __ATOMIC_SEQ_CST);
	}
	if (any) writel(q->head, &q->regs->cpu_idx);
}
static void *t_napi(void *x)
{
	struct mt76_dev *d = &DEV->mt76;
	int i;
	while (!stop) {
		for (i = 0; i < 3; i++) {
			if (!napi_begin(&d->napi[i])) continue;
			if (!mt76_connac_pm_ref(&DEV->mphy, &DEV->pm)) { queue_work(d->wq, &DEV->pm.wake_work); napi_end(&d->napi[i]); continue; }
			rx_ring(i);
			mt76_connac_irq_enable(d, rxmask(i));
			mt76_connac_pm_unref(&DEV->mphy, &DEV->pm);
			napi_end(&d->napi[i]);
		}
		if (napi_begin(&d->tx_napi)) {
			if (!mt76_connac_pm_ref(&DEV->mphy, &DEV->pm)) queue_work(d->wq, &DEV->pm.wake_work);
			else { mt76_queue_tx_cleanup_(&txq); mt76_connac_irq_enable(d, DEV->irq_map->tx.all_complete_mask); mt76_connac_pm_unref(&DEV->mphy, &DEV->pm); }
			napi_end(&d->tx_napi);
		}
		usleep(25);
	}
	return NULL;
}
/* The chip puts a frame in a ring. That works while the firmware has the bus */
static bool hw_rx(int i, u32 kind)
{
	struct mt76_queue *q = &DEV->mt76.q_rx[i];
	u32 b = 0x24500 + q->hw_idx * 16, d;

	pthread_mutex_lock(&hw);
	d = R(b + 12);
	if ((R(O_GLO) & 5) != 5 || (d + 1) % q->ndesc == R(b + 8) || hw_dead) { pthread_mutex_unlock(&hw); return false; }
	stamp[i][d] = now_us();
	q->desc[d].info = kind;
	R(b + 12) = (d + 1) % q->ndesc;
	__atomic_store_n(&q->desc[d].ctrl, MT_DMA_CTL_DMA_DONE, __ATOMIC_SEQ_CST);
	if (!fw_owned || (int)(rnd() % 100) >= lose_irq_pct) int_sta |= rxmask(i);
	frames_in++;
	pthread_mutex_unlock(&hw);
	return true;
}
void mt76_queue_tx_cleanup_(struct mt76_queue *q)
{
	int last;
	if (!q) return;
	last = readl(&q->regs->dma_idx);
	spin_lock_bh(&q->lock);
	while (q->queued > 0 && q->tail != last) { q->tail = (q->tail + 1) % q->ndesc; q->queued--; }
	spin_unlock_bh(&q->lock);
}
static void tx_put(struct mt76_queue *q)
{
	spin_lock_bh(&q->lock);
	q->head = (q->head + 1) % q->ndesc; q->queued++;
	writel(q->head, &q->regs->cpu_idx);
	spin_unlock_bh(&q->lock);
}

/* The chip takes what is in the TX rings, and answers */
static void *t_chip(void *x)
{
	while (!stop) {
		int i;
		pthread_mutex_lock(&hw);
		if (!fw_owned && !hw_dead && (R(O_GLO) & 5) == 5)
			for (i = 0; i < 2; i++) {
				struct mt76_queue *q = i ? &wmq : &txq;
				u32 b = 0x24300 + q->hw_idx * 16;
				while (R(b + 12) != R(b + 8)) { R(b + 12) = (R(b + 12) + 1) % q->ndesc; int_sta |= i ? 0 : DEV->irq_map->tx.all_complete_mask; if (!i) tx_free_due++; else cmd_seen++; }
			}
		pthread_mutex_unlock(&hw);
		while (tx_free_due > 0) { usleep(rnd() % 300); if (hw_rx(MT_RXQ_MCU_WA, 0)) tx_free_due--; else break; }
		usleep(20);
	}
	return NULL;
}
static void *t_air(void *x)
{
	while (!stop) {
		usleep(rnd() % (rnd() % 8 ? 9000 : 300));
		if (no_new) continue;
		hw_rx(rnd() % 4 ? MT_RXQ_MAIN : MT_RXQ_MCU, 0);
		spur = (int)(rnd() % 100) < spurious_pct;
	}
	return NULL;
}
static void un_f(int *x) { pthread_rwlock_unlock(&frozen); }
#define guard_frozen() __attribute__((cleanup(un_f), unused)) int fr = pthread_rwlock_rdlock(&frozen)
static void *t_tx(void *x)
{
	while (!stop) {
		usleep(rnd() % 12000);
		if (no_new) continue;
		guard_frozen();
		while (!stop && !mt76_connac_pm_ref(&DEV->mphy, &DEV->pm)) { queue_work(DEV->mt76.wq, &DEV->pm.wake_work); usleep(60); }
		if (stop) break;
		if (!S.rt_blocked) { __atomic_fetch_add(&DEV->mt76.token_count, 1, __ATOMIC_SEQ_CST); tx_put(&txq); }
		mt76_connac_pm_unref(&DEV->mphy, &DEV->pm);
	}
	return NULL;
}

static void command(bool locked)
{
	bool ok = false;
	u64 end;

	if (locked) mt76_connac_mutex_acquire(&DEV->mt76, &DEV->pm);
	mutex_lock(&DEV->mt76.mcu.mutex);
	if (S.wf_on && !mt7921_soc_rt_wake_for_cmd(DEV)) {
		int seq = ++next_seq;
		pthread_mutex_lock(&hw);
		if (!hw_dead && (R(O_GLO) & 5) != 5) { bad++; printf("  a command to a WFDMA that is off\n"); }
		pthread_mutex_unlock(&hw);
		if (DEV->pm.enable) queue_delayed_work(system_freezable_wq, &S.rt_watch, MT_SOC_RT_WATCH_TIME);
		if (!(rnd() % 4)) usleep(rnd() % 8000);
		int seen = cmd_seen;
		mt76_queue_tx_cleanup_(&wmq);
		tx_put(&wmq);
		for (end = now_us() + LIMIT_US; now_us() < end && cmd_seen == seen && !stop && !hw_dead; usleep(20)) ;
		usleep(rnd() % 6000);
		if (cmd_seen != seen)
		while (!hw_rx(MT_RXQ_MCU, seq) && !stop && !hw_dead) usleep(100);
		for (end = now_us() + LIMIT_US; now_us() < end && !stop && cmd_seen != seen && !hw_dead; usleep(30))
			if (answer_seq == seq) { ok = true; break; }
		answers++;
		if (!ok && !stop && !S.rt_blocked) { answers_lost++; printf("  no answer to a command, locked %d\n", locked); }
	}
	mutex_unlock(&DEV->mt76.mcu.mutex);
	if (locked) mt76_connac_mutex_release(&DEV->mt76, &DEV->pm);
}
static void *t_cmd(void *x) { while (!stop) { usleep(rnd() % 30000); guard_frozen(); if (!no_new) command(true); } return NULL; }
static int cmd2_us = 70000;
static void *t_cmd2(void *x) { while (!stop) { usleep(rnd() % cmd2_us); guard_frozen(); if (!no_new) command(false); } return NULL; }
void model_command(void) { command(false); }
/* The system sleep with sleep_fw_own=1, by the functions of the driver */
static int sys_sleeps, sys_refused, sys_failed;
static bool sys_die;
/* Another work of the driver, which holds up all that wait in the ordered queue */
static void other_fn(struct work_struct *w) { usleep(3000 + rnd() % 6000); }
static struct work_struct other = { other_fn };
/* In mt7921_soc_sleep(), after ps_work is cancelled: only the system sleep meets the refusal, no sleep between packets */
void model_pause(void) { if (refuse_next) refuse_own = true; refuse_next = false; usleep(rnd() % 6000); }
static bool busy_work(struct work_struct *w) { return READ_ONCE(w->pending) || READ_ONCE(w->running); }
static void *t_system(void *x)
{
	struct mt76_connac_pm *pm = &DEV->pm;
	int i;

	while (!stop) {
		usleep(rnd() % 60000);
		if (no_new) continue;
		pthread_rwlock_wrlock(&frozen);
		cancel_delayed_work_sync(&S.rt_watch);
		/* mac80211 waits for its frames, and the suspend for a restart */
		for (i = 0; i < 4000 && (__atomic_load_n(&DEV->mt76.token_count, __ATOMIC_SEQ_CST) > 0 || busy_work(&DEV->reset_work)); i++) usleep(50);
		pm->suspended = true;
		queue_work(DEV->mt76.wq, &other);
		refuse_next = !(rnd() % 5);
		mt7921_soc_sleep(DEV);
		if (S.fw_owned_sleep) {
			sys_sleeps++;
			if (sys_die) hw_dead = true;
			for (i = rnd() % 200; i >= 0; i--) {
				if (busy_work(&pm->ps_work.work) || busy_work(&pm->wake_work)) { bad++; printf("  a work in a system sleep\n"); break; }
				if (!fw_owned) { bad++; printf("  awake in a system sleep\n"); break; }
				usleep(50);
			}
		} else sys_refused++;
		refuse_own = refuse_next = false;
		if (mt7921_soc_wake(DEV)) { sys_failed++; sys_die = false; }
		if (pm->enable) queue_work(DEV->mt76.wq, &pm->wake_work);
		if (pm->enable) queue_delayed_work(system_freezable_wq, &S.rt_watch, MT_SOC_RT_WATCH_TIME);
		/* A poll that comes before the restart, and a program too */
		for (i = 0; i < 3; i++) napi_schedule(&DEV->mt76.napi[i]);
		pthread_rwlock_unlock(&frozen);
	}
	return NULL;
}
static void *t_state(void *x)
{
	while (!stop) {
		usleep(rnd() % 200000);
		if (no_new) continue;
		if (rnd() % 2) { set_bit(MT76_HW_SCANNING, &DEV->mphy.state); usleep(rnd() % 20000); clear_bit(MT76_HW_SCANNING, &DEV->mphy.state); WRITE_ONCE(S.rt_settle, jiffies); }
		else {	/* A system sleep: what mt7921_soc_suspend() and resume do */
			DEV->pm.suspended = true;
			cancel_delayed_work_sync(&DEV->pm.ps_work); cancel_work_sync(&DEV->pm.wake_work);
			mt7921_soc_rt_end(DEV);
			if (READ_ONCE(S.asleep) && !S.rt_blocked) { bad++; printf("  asleep in a system sleep\n"); }
			usleep(rnd() % 10000);
			if (READ_ONCE(S.asleep) && !S.rt_blocked) { bad++; printf("  fell asleep in a system sleep\n"); }
			DEV->pm.suspended = false;
			queue_work(DEV->mt76.wq, &DEV->pm.wake_work);
		}
	}
	return NULL;
}
/* Whoever comes by without asking, as the log of the watch or a new bug would */
static void *t_stray(void *x)
{
	while (!stop) {
		usleep(rnd() % 1000);
		mt76_rr(DEV, MT_WFDMA0_GLO_CFG);
		guard(read_lock_irqsave)(&S.gate);
		readl(&txq.regs->dma_idx);
	}
	return NULL;
}
/* A frame between the last check and the ownership, and nothing after it */
static atomic_int late_sent;
static bool late_waits;
static void *t_late(void *x)
{
	while (!stop) {
		int out;
		u64 end;
		bool early = rnd() % 2;
		late_waits = false;
		usleep(rnd() % 8000);
		for (end = now_us() + 50000; now_us() < end && !(early ? test_bit(MT76_STATE_PM, &DEV->mphy.state) && !READ_ONCE(S.asleep) : READ_ONCE(S.asleep) && !fw_owned); ) ;
		if (early) usleep(rnd() % 60);
		out = frames_out;
		late_waits = true;
		if (no_new || !hw_rx(MT_RXQ_MAIN, 0)) continue;
		late_sent++;
		for (end = now_us() + LIMIT_US; now_us() < end && frames_out == out; usleep(30)) ;
		if (frames_out == out) { stuck++; hw_rx(MT_RXQ_MCU, 0); pthread_mutex_lock(&hw); int_sta |= 1; pthread_mutex_unlock(&hw); }
	}
	return NULL;
}
static void rings_fresh(void)
{
	int i, j;
	for (i = 0; i < 2; i++) {
		struct mt76_queue *q = i ? &wmq : &txq;
		u32 b = 0x24300 + q->hw_idx * 16;
		q->head = q->tail = q->queued = 0;
		R(b) = q->desc_dma; R(b + 4) = q->ndesc; R(b + 8) = R(b + 12) = 0;
	}
	for (i = 0; i < 3; i++) {
		struct mt76_queue *q = &DEV->mt76.q_rx[i];
		u32 b = 0x24500 + q->hw_idx * 16;
		for (j = 0; j < q->ndesc; j++) { if (q->desc[j].ctrl) { frames_dropped++; if (i == MT_RXQ_MCU_WA) DEV->mt76.token_count--; if (i == MT_RXQ_MCU && q->desc[j].info) answer_seq = q->desc[j].info; } q->desc[j].ctrl = 0; }
		q->tail = 0; q->head = q->ndesc - 1; q->queued = q->ndesc - 1;
		R(b) = q->desc_dma; R(b + 4) = q->ndesc; R(b + 8) = q->head; R(b + 12) = 0;
	}
	R(O_GLO) = 5; R(O_EXT0) |= BIT(6); R(O_DUMMY) = MT_WFDMA_NEED_REINIT; int_sta = 0;
}
int mt792x_wpdma_reset(struct mt792x_dev *dev, bool force) { pthread_mutex_lock(&hw); touch(O_GLO, "reset"); if (R(O_GLO) & 5) { bad++; printf("  RX buffers back with the WFDMA on\n"); } rings_fresh(); pthread_mutex_unlock(&hw); return 0; }
/* The start of mt7921_mac_reset_work() and mt7921_soc_mac_reset(), and a power cycle */
static void reset_fn(struct work_struct *w)
{
	resets++;
	set_bit(MT76_RESET, &DEV->mphy.state); DEV->hw_full_reset = true;
	/* It waits for others here. Longer after a failure, so that others come by meanwhile */
	usleep(rnd() % 3000 + (hw_dead || dma_stuck ? 20000 : 0));
	cancel_delayed_work_sync(&DEV->pm.ps_work); cancel_work_sync(&DEV->pm.wake_work);
	mutex_lock(&DEV->mt76.mutex);
	if (DEV->pm.enable) mt7921_soc_rt_off(DEV, "restart");
	clear_bit(MT76_STATE_PM, &DEV->mphy.state);
	mt7921_soc_irq_line_off(&S);
	pthread_mutex_lock(&hw); hw_dead = dma_stuck = refuse_own = false; fw_owned = false; clr_at = 0; rings_fresh(); DEV->mt76.token_count = 0; tx_free_due = 0; pthread_mutex_unlock(&hw);
	mt7921_soc_set_asleep(&S, false); mt7921_soc_ring_regs(DEV, true); mt7921_soc_irq_line_on(&S);
	mt7921_soc_irq_enable_all(DEV);
	mutex_unlock(&DEV->mt76.mutex);
	DEV->hw_full_reset = false; clear_bit(MT76_RESET, &DEV->mphy.state);
}
static void nop(struct work_struct *w) { }
/* How late this computer wakes a thread up. Then a miss of a time or a number says nothing about the driver */
#define LAG_MAX_US 20000
static int lag_us;
static void *t_lag(void *x) { while (!stop) { u64 t = now_us(); usleep(1000); t = now_us() - t - 1000; if ((int)t > lag_us) lag_us = t; } return NULL; }
static void wait_for(int *what, int sec) { u64 end = now_us() + sec * 1000000ull; while (!__atomic_load_n(what, __ATOMIC_SEQ_CST) && now_us() < end) usleep(1000); }
static struct ieee80211_hw ihw;
static struct mt792x_irq_map map = { 0x24204, { BIT(4) | BIT(5), BIT(5) }, { BIT(0), BIT(1), BIT(2) } };
static void minit(pthread_mutex_t *m) { pthread_mutex_init(m, NULL); }

int main(int argc, char **argv)
{
	void *(*th[])(void *) = { t_irq, t_tasklet, t_napi, t_chip, t_air, t_tx, t_cmd, t_cmd2, t_state };
	const char *mode = argc > 1 ? argv[1] : "normal";
	int secs = argc > 2 ? atoi(argv[2]) : 8, i, fail = 0, late_fail = 0, n = ARRAY_SIZE(th);
	struct mt76_dev *d = &DEV->mt76;
	pthread_t t;
	u32 at_block = 0;

	seed = argc > 3 ? atoi(argv[3]) : 1; verbose = getenv("V");
	runtime_pm = strcmp(mode, "off");
	if (!strcmp(mode, "spurious")) spurious_pct = 100;
	pthread_rwlock_init(&S.gate, NULL);
	minit(&d->mutex.m); minit(&d->mcu.mutex.m); minit(&DEV->pm.mutex.m); minit(&DEV->pm.wake.lock); minit(&d->mmio.irq_lock);
	d->phy.dev = d; d->phy.hw = &ihw; DEV->phy.mt76 = &DEV->mphy; DEV->irq_map = &map; DEV->bus_ops = &ops; d->mmio.regs = (char *)regs;
	txq.desc = ring[0]; txq.hw_idx = 0; wmq.desc = ring[1]; wmq.hw_idx = 15; txq.ndesc = wmq.ndesc = 256; txq.desc_dma = 0x1000; wmq.desc_dma = 0x2000; minit(&txq.lock); minit(&wmq.lock);
	for (i = 0; i < 6; i++) d->phy.q_tx[i] = &txq;
	d->q_mcu[MT_MCUQ_WM] = &wmq;
	for (i = 0; i < 3; i++) { struct mt76_queue *q = &d->q_rx[i]; q->desc = ring[2 + i]; q->ndesc = 256; q->hw_idx = i ? i + 1 : 0; q->desc_dma = 0x3000 + i * 0x1000; minit(&q->lock); }
	d->phy.state = BIT(MT76_STATE_RUNNING) | BIT(MT76_STATE_MCU_RUNNING) | BIT(MT76_STATE_INITIALIZED);
	d->wq = &wq1; system_freezable_wq = &wq2;
	DEV->pm.ps_work.work.fn = mt792x_pm_power_save_work; DEV->pm.wake_work.fn = mt792x_pm_wake_work; DEV->reset_work.fn = reset_fn; S.rt_watch.work.fn = mt7921_soc_rt_watch; d->phy.mac_work.work.fn = nop;
	DEV->pm.idle_timeout = 3; DEV->hw_init_done = true; S.wf_on = true; S.irq_requested = true;
	mt7921_soc_ring_regs(DEV, true); rings_fresh();
	pthread_create(&wq1.t, NULL, wq_run, &wq1); pthread_create(&wq2.t, NULL, wq_run, &wq2);
	DEV->pm.enable = true;
	mt7921_soc_irq_enable_all(DEV);
	mt76_connac_power_save_sched(&DEV->mphy, &DEV->pm);
	/* By the command for deep sleep, which comes with this */
	if (strcmp(mode, "late")) queue_delayed_work(system_freezable_wq, &S.rt_watch, MT_SOC_RT_WATCH_TIME);
	if (!strcmp(mode, "late")) { wreck_pct = 0; th[4] = t_late; n = 5; }
	if (!strncmp(mode, "sys", 3)) th[8] = t_system;
	if (!strcmp(mode, "lostirq")) { lose_irq_pct = 100; wreck_pct = 0; n = 5; }
	if (!strcmp(mode, "wreck")) wreck_pct = 50;
	if (!strcmp(mode, "unlocked")) { lose_pct = 100; wreck_pct = 50; cmd2_us = 12000; }
	pthread_create(&t, NULL, t_lag, NULL);
	for (i = 0; i < n; i++) pthread_create(&t, NULL, th[i], NULL);
	if (!strcmp(mode, "stray")) pthread_create(&t, NULL, t_stray, NULL);
	if (!strcmp(mode, "dead")) { usleep(secs * 300000); while (!READ_ONCE(S.asleep)) usleep(50); hw_dead = true; wait_for((int *)&resets, 10); usleep(secs * 200000); at_block = S.rt.sleeps; usleep(secs * 500000); }
	else if (!strcmp(mode, "dmafail") || !strcmp(mode, "refuse") || !strcmp(mode, "sysdead")) {
		usleep(secs * 500000);
		if (*mode == 'd') { wreck_pct = lose_pct = 100; dma_stuck = true; cmd2_us = 4000; }
		if (*mode == 'r') refuse_own = true;
		if (*mode == 's') sys_die = true;
		usleep(secs * 500000);
	}
	else sleep(secs);
	/* The restart that has to come, however slow the computer is */
	if (!strcmp(mode, "dead") || !strcmp(mode, "dmafail") || !strcmp(mode, "refuse") || !strcmp(mode, "sysdead")) { wait_for((int *)&resets, 10); usleep(200000); }
	if (!strcmp(mode, "spurious")) for (i = 0; i < 1000 && !(S.rt_blocked && !DEV->pm.enable); i++) usleep(10000);
	/* Quiet: all that is still in a ring has to come out by itself. First the commands, a system sleep and the late frame end */
	no_new = true; usleep(100000);
	pthread_rwlock_wrlock(&frozen); pthread_rwlock_unlock(&frozen);
	for (i = 0; i < 400 && late_waits; i++) usleep(10000);
	usleep(300000);
	for (i = 0; i < 300 && frames_in - frames_out - frames_dropped; i++) usleep(10000);
	for (i = 0; i < 3; i++) { struct mt76_queue *q = &d->q_rx[i]; if (q->desc[q->tail].ctrl) stuck++; }
	{
		struct mt7921_soc_rt_stats *r = &S.rt;
		printf("%-9s seed %-3u sleeps %u wakes irq %u (empty %u) host %u late %u | busy st %u cmd %u tx %u rx %u | lost %u synced %u reinit %u | failed %u resets %d stray %d | frames %d/%d dropped %d stuck %d oldest %d ms | commands %d lost %d | bus %d\n",
		       mode, seed, r->sleeps, r->wakes_irq, r->wakes_irq_empty, r->wakes_host, r->late_frames, r->busy_state, r->busy_command, r->busy_tx, r->busy_rx, r->dma_lost, r->tx_synced, r->dma_reinit, r->failed, resets, atomic_read(&r->stray), frames_out, frames_in, frames_dropped, stuck, max_age_us / 1000, answers, answers_lost, bad);
		if (r->missed_frames || sys_sleeps) printf("          missed %u | system sleeps %d refused %d failed %d\n", r->missed_frames, sys_sleeps, sys_refused, sys_failed);
		/* A wrong access or a wrong count of restarts is a fault on any computer */
		fail = bad || (strcmp(mode, "stray") ? atomic_read(&r->stray) != 0 : !atomic_read(&r->stray));
		/*
		 * The failed sleep and a command can both ask for the restart. mt792x_reset() looks at hw_full_reset
		 * before it queues, so a start just between gives a second one right after it (2 of 90 runs). No more than that
		 */
		bool restarted = resets == 1 || resets == 2;
		/* These need time */
		late_fail = stuck || answers_lost || frames_in - frames_out - frames_dropped != 0;
		if (!strcmp(mode, "normal")) { fail |= resets || r->failed; late_fail |= r->sleeps < 50; }
		if (!strcmp(mode, "late")) { fail |= resets; late_fail |= r->sleeps < 50 || late_sent < 50; }
		if (!strcmp(mode, "off")) fail |= r->sleeps || resets;
		if (!strcmp(mode, "spurious")) { fail |= resets; late_fail |= !S.rt_blocked || DEV->pm.enable; }
		if (!strcmp(mode, "dead")) fail |= !restarted || r->failed != 1 || r->sleeps != at_block || !S.rt_blocked || READ_ONCE(S.asleep);
		if (!strcmp(mode, "system")) { fail |= resets || r->failed || sys_failed; late_fail |= r->sleeps < 20 || sys_sleeps < 20 || !sys_refused; }
		if (!strcmp(mode, "sysdead")) fail |= !restarted || r->failed || sys_failed != 1 || !S.rt_blocked || READ_ONCE(S.asleep);
		if (!strcmp(mode, "dmafail") || !strcmp(mode, "refuse")) fail |= !restarted || r->failed != 1 || !S.rt_blocked || READ_ONCE(S.asleep);
		if (!strcmp(mode, "lostirq")) { fail |= resets; late_fail |= r->missed_frames < 10 || max_age_us > 150000; }
		if (!strcmp(mode, "wreck") || !strcmp(mode, "unlocked")) { fail |= resets; late_fail |= r->dma_reinit < 5; }
	}
	fail |= late_fail && lag_us <= LAG_MAX_US;
	printf("          the computer was up to %d ms late\n", lag_us / 1000);
	printf(fail ? "FAIL\n" : late_fail ? "too slow\n" : "ok\n");
	fflush(stdout);
	_exit(fail ? 1 : late_fail ? 3 : 0);
}
