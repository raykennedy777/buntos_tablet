// SPDX-License-Identifier: GPL-2.0-only
/*
 * TB375FC (MT6897): APU driver, part 1: power, messages and IOMMU.
 *
 * apuboot has done the one cold start and stays loaded. This module takes over its buffers, page table and
 * message counter by address (test-driver.sh reads them from /proc/kallsyms), like the test module apuwarm.
 *
 * Power: a message switches the APU on (three firmware calls, then the start message). The firmware switches
 * it off: it asks for a lock, and gets it when no answer is missing. Its timer for that starts only after
 * some messages, so this driver asks for the power status when all other work is done.
 */
#include <linux/arm-smccc.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/freezer.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/io-pgtable.h>
#include <linux/iopoll.h>
#include <linux/irqdomain.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/sched/clock.h>
#include <linux/suspend.h>
#include <linux/uaccess.h>
#include <clocksource/arm_arch_timer.h>
#include "apu.h"

#define APUSYS_CONTROL		0xc200051e
#define OP_PWR_RCX		26		/* argument: 0 AFC on, 1 wake the RPC, 2 clocks on */
#define HYP_TABLE_CHANGED	0xbb00ffa7	/* the hypervisor walks its own copy of the page table */
#define HYP_TABLE_APU		1

/* RPC, the power controller. Only read it: a write from Linux resets the tablet */
#define RPC_STATUS		0x14
#define RPC_STATUS_1		0x34
#define RPC_PWR_RDY		0x44
#define RPC_PWR_ACK		0x48

#define MBOX_IN			0x00
#define MBOX_OUT		0x20
#define MBOX_CONFIG_ADDR	0x48
#define MBOX_IN_IRQ		0xc0
#define MBOX_OUT_IRQ		0xc4
#define MBOX_IN_MASK		0xd0
#define MBOX_OUT_MASK		0xd8
#define MBOX_SPI		0x27c

#define IDLE_LOCK		0x5a00
#define IDLE_UNLOCK		0x5a01
#define IDLE_POWER_DOWN		0x5a02
#define IDLE_ACK_BUSY		1
#define PWR_CURR_STATUS		4

struct apu_config {		/* the head only */
	u32 magic, rev, entry_offset, size;
	u32 ramdump_offset, ramdump_type, ramdump_module;
	u64 time_offset, time_diff, time_diff_cycle;
} __packed;

struct msg_hdr {
	u32 id, len, serial, csum;
};

static unsigned long at_conf, at_msg, at_tx, at_cfg, at_pgt;
module_param(at_conf, ulong, 0);
module_param(at_msg, ulong, 0);
module_param(at_tx, ulong, 0);
module_param(at_cfg, ulong, 0);
module_param(at_pgt, ulong, 0);
static bool use_irq = true;
module_param(use_irq, bool, 0);
MODULE_PARM_DESC(use_irq, "0: poll the mailbox only");
static bool trace;
module_param(trace, bool, 0644);
static bool ask = true;		/* off only for a test: does a real command alone start the timer? */
module_param(ask, bool, 0644);
MODULE_PARM_DESC(trace, "log each message");

struct device *apu_dev;
static struct platform_device *pdev;
static void __iomem *rpc, *mbox, *mmu[2];
static struct apu_config *conf;
static u8 *msg;			/* first half: from the APU, second half: to the APU */
static u32 *tx_serial;
static struct io_pgtable_ops *pgt;

/*
 * gate: the power state. While it is held, the APU does not get its lock and stays on.
 * tx: the mailbox to the APU, also for answers, so it is taken after gate or alone.
 * rx: the mailbox from the APU.
 */
static DEFINE_MUTEX(gate);
static DEFINE_MUTEX(tx);
static DEFINE_MUTEX(rx);
static DEFINE_MUTEX(call_lock);
static DEFINE_MUTEX(pgt_lock);
static DECLARE_WAIT_QUEUE_HEAD(wq);
static DECLARE_COMPLETION(booted);
static bool on, locked, failed, sleeping;
static bool ask_off;		/* no message in this power cycle has started the timer yet */
static bool stale;		/* a mapping changed while the APU was going off */
static atomic_t pending;	/* answers that are missing */
static u32 rx_serial;
static bool have_rx;

static struct { u32 id, len; void *reply; bool waits, good; struct completion done; } call;
static DEFINE_SPINLOCK(call_spin);

static struct task_struct *poller;
static int irq;
static unsigned int n_irq, n_poll, n_start, n_off, n_busy, n_sent, n_nudge, n_fault;
static u64 boot_us;

static void nudge_fn(struct work_struct *w);
static DECLARE_DELAYED_WORK(nudge, nudge_fn);

static int power(unsigned long arg)
{
	struct arm_smccc_res r;

	arm_smccc_smc(APUSYS_CONTROL, OP_PWR_RCX, arg, 0, 0, 0, 0, 0, &r);
	return (int)r.a0 < 0 ? -EIO : 0;
}

/* d is aligned to 4 bytes */
static u32 csum(const u8 *d, u32 len)
{
	u32 i, sum = 0, rest = 0;

	for (i = 0; i < len / 4; i++)
		sum += ((const u32 *)d)[i];
	for (i = 0; i < len % 4; i++)
		rest |= d[(len & ~3) + i] << i * 8;
	return sum + rest;
}

static int post(u32 id, const void *data, u32 len)
{
	struct msg_hdr h = { id, len, 0, csum(data, len) };
	u32 v;
	int i, ret;

	mutex_lock(&tx);
	writel(~8U, mbox + MBOX_IN_MASK);
	ret = readl_poll_timeout(mbox + MBOX_IN_IRQ, v, !(v & BIT(3)), 10, 1000000);
	if (!ret) {
		h.serial = (*tx_serial)++;
		memcpy(msg + MSG_MAX, data, len);
		wmb(); /* the message before its header */
		for (i = 0; i < 4; i++)
			writel(((u32 *)&h)[i], mbox + MBOX_IN + 4 * i);
	}
	mutex_unlock(&tx);
	if (trace || ret)
		pr_info("mtk_apu: sent %u, length %u, %d: %*ph\n", id, len, ret, (int)min(len, 32U), data);
	return ret;
}

bool apu_failed(void)
{
	return READ_ONCE(failed);
}

void apu_fail(const char *why)
{
	if (xchg(&failed, true))
		return;
	pr_err("mtk_apu: FAILED: %s. on %d, locked %d, missing answers %d\n", why, on, locked, atomic_read(&pending));
	pr_err("mtk_apu: no more work. The tablet does not sleep while the APU has power: restart it, or write 1 to parameters/recover\n");
	__module_get(THIS_MODULE);	/* the APU can still use our memory */
	wake_up_all(&wq);
	mdw_abort();
}

/* gate is held and the APU is on */
static int mmu_flush(void)
{
	u32 v;
	int i, ret = 0;

	for (i = 0; i < 2; i++) {
		writel(3, mmu[i] + 0x2c);
		writel(2, mmu[i] + 0x20);
		ret = readl_poll_timeout_atomic(mmu[i] + 0x12c, v, v, 10, 1000) ?: ret;
		writel(0, mmu[i] + 0x12c);
	}
	if (ret)
		pr_err_ratelimited("mtk_apu: IOMMU flush %d\n", ret);
	return ret;
}

/* gate is held and the APU is on. Our setup has the interrupts for faults off, but the state is kept */
static void mmu_check(void)
{
	u32 a, b;
	int i;

	for (i = 0; i < 2; i++) {
		a = readl(mmu[i] + 0x130);
		b = readl(mmu[i] + 0x134);
		if (!a && !b)
			continue;
		n_fault++;
		pr_err_ratelimited("mtk_apu: IOMMU %d fault %08x %08x, address %08x %08x, id %08x %08x\n", i, a, b,
			readl(mmu[i] + 0x13c), readl(mmu[i] + 0x144), readl(mmu[i] + 0x150), readl(mmu[i] + 0x154));
		/* Forget it, as the kernel driver does, or each check counts it again */
		writel(readl(mmu[i] + 0x120) | BIT(12), mmu[i] + 0x120);
		mmu_flush();
	}
}

/* gate is held */
static int power_on(void)
{
	u64 t0 = ktime_get_ns(), ticks;
	u32 v;
	int ret;

	if (readl(rpc + RPC_PWR_RDY) & 1) {
		WRITE_ONCE(on, true);	/* no sleep with it */
		apu_fail("the APU has power before the start");
		return -EIO;
	}
	reinit_completion(&booted);
	conf->time_offset = sched_clock();
	ticks = arch_timer_read_counter();
	conf->time_diff = ticks * 1000 / 13 - conf->time_offset;
	conf->time_diff_cycle = ticks - conf->time_offset * 13 / 1000;
	writel(~8U, mbox + MBOX_IN_MASK);
	wmb(); /* the new time before the start */

	ret = power(0) ?: power(1);
	if (!ret)
		ret = readl_poll_timeout_atomic(rpc + RPC_PWR_RDY, v, v & 1, 50, 10000) ?:
		      readl_poll_timeout_atomic(rpc + RPC_STATUS_1, v, v & BIT(13), 50, 10000) ?:
		      readl_poll_timeout_atomic(rpc + RPC_PWR_ACK, v, v & 3, 50, 10000) ?: power(2);
	if (ret) {
		WRITE_ONCE(on, true);
		apu_fail("no power");
		return -EIO;
	}
	mmu_flush();
	stale = false;
	ask_off = true;
	WRITE_ONCE(on, true);
	wake_up_all(&wq);	/* the poller */
	if (!wait_for_completion_timeout(&booted, 3 * HZ)) {
		apu_fail("no start message");
		return -EIO;
	}
	boot_us = (ktime_get_ns() - t0) / 1000;
	n_start++;
	return 0;
}

int apu_send(u32 id, const void *data, u32 len)
{
	int ret;

	for (;;) {
		ret = wait_event_state(wq, READ_ONCE(failed) || (!READ_ONCE(locked) && !READ_ONCE(sleeping)),
				       (TASK_KILLABLE | TASK_FREEZABLE));
		if (ret)
			return -EINTR;
		mutex_lock(&gate);
		if (failed || (!locked && !sleeping))
			break;
		mutex_unlock(&gate);
	}
	ret = failed ? -EIO : 0;
	if (!ret && !on)
		ret = power_on();
	if (!ret) {
		ask_off = true;
		atomic_inc(&pending);
		ret = post(id, data, len);
		if (ret)
			apu_fail("the APU does not take a message");
		else
			n_sent++;
	}
	mutex_unlock(&gate);
	return ret;
}

int apu_call(u32 id, const void *req, void *reply, u32 len)
{
	int ret;

	mutex_lock(&call_lock);
	spin_lock(&call_spin);
	call.id = id;
	call.len = len;
	call.reply = reply;
	call.good = false;
	call.waits = true;
	reinit_completion(&call.done);
	spin_unlock(&call_spin);
	ret = apu_send(id, req, len);
	if (!ret && !wait_for_completion_timeout(&call.done, 5 * HZ)) {
		pr_err("mtk_apu: no answer to message %u\n", id);
		apu_fail("no answer");
		ret = -ETIMEDOUT;
	}
	spin_lock(&call_spin);
	call.waits = false;
	if (!ret && !call.good)
		ret = -EBADMSG;
	spin_unlock(&call_spin);
	mutex_unlock(&call_lock);
	return ret;
}

/* All answers are here: let the firmware start its timer to go off. Then look each 5 s if it did */
static void nudge_fn(struct work_struct *w)
{
	const u32 status[5] = { PWR_CURR_STATUS };

	mutex_lock(&gate);
	if (on && ask && !locked && !failed && !atomic_read(&pending)) {
		mmu_check();
		if (!ask_off)
			pr_info("mtk_apu: the APU is still on, asked again\n");
		ask_off = false;
		n_nudge++;
		atomic_inc(&pending);
		if (post(MSG_PWR_TX, status, sizeof(status)))
			apu_fail("the APU does not take the last message");
	}
	if (on && !failed)
		mod_delayed_work(system_percpu_wq, &nudge, 5 * HZ);
	mutex_unlock(&gate);
}

static void answered(u32 id, const u8 *d, u32 len)
{
	bool mine;

	spin_lock(&call_spin);
	mine = call.waits && call.id == id;
	if (mine) {
		/* The MDLA firmware repeats our 16 bytes and adds 8. The stock driver does not look at the length */
		call.good = len == call.len || (id == MSG_MDLA_TX && len > call.len);
		if (call.good)
			memcpy(call.reply, d, call.len);
		call.waits = false;
		complete(&call.done);
	}
	spin_unlock(&call_spin);
	if (!mine && id == MSG_MIDWARE)
		mdw_message(d, len);
	if (atomic_dec_if_positive(&pending) < 0)
		pr_info("mtk_apu: message %u without a question\n", id);
	else if (!atomic_read(&pending) && id != MSG_PWR_TX)
		mod_delayed_work(system_percpu_wq, &nudge, HZ / 20);
}

static void went_off(void)
{
	u32 v;

	if (readl_poll_timeout(rpc + RPC_PWR_RDY, v, !(v & 1), 50, 500000) ||
	    readl_poll_timeout(rpc + RPC_STATUS, v, v & 1, 50, 10000)) {
		apu_fail("the APU does not go off");
		return;
	}
	mutex_lock(&gate);
	n_off++;
	WRITE_ONCE(on, false);
	WRITE_ONCE(locked, false);
	mutex_unlock(&gate);
	cancel_delayed_work(&nudge);
	wake_up_all(&wq);
}

static void idle(u32 cmd)
{
	u32 ack[2] = { cmd, 0 };

	switch (cmd) {
	case IDLE_LOCK:
		/* No sleep while an answer is missing or a message goes out */
		ack[1] = IDLE_ACK_BUSY;
		if (mutex_trylock(&gate)) {
			if (!atomic_read(&pending)) {
				WRITE_ONCE(locked, true);
				ack[1] = 0;
			}
			mutex_unlock(&gate);
		}
		n_busy += ack[1];
		break;
	case IDLE_UNLOCK:
		mutex_lock(&gate);
		WRITE_ONCE(locked, false);
		if (stale)
			mmu_flush();
		stale = false;
		mutex_unlock(&gate);
		wake_up_all(&wq);
		break;
	}
	if (post(MSG_DEEP_IDLE, ack, sizeof(ack)))
		apu_fail("the APU does not take the answer for its power");
	else if (cmd == IDLE_POWER_DOWN)
		went_off();
}

/* rx is held */
static void serve(void)
{
	u8 d[MSG_MAX + 1] __aligned(8) = {};
	struct msg_hdr h;
	u64 now;
	int i;

	for (i = 0; i < 4; i++)
		((u32 *)&h)[i] = readl(mbox + MBOX_OUT + 4 * i);
	if (h.len <= MSG_MAX)
		memcpy(d, msg, h.len);
	writel(readl(mbox + MBOX_OUT_IRQ), mbox + MBOX_OUT_IRQ);
	if (h.len > MSG_MAX || csum(d, h.len) != h.csum) {
		pr_err("mtk_apu: bad message %u, length %u\n", h.id, h.len);
		return;
	}
	if (have_rx && h.serial != rx_serial + 1)
		pr_err("mtk_apu: message counter %u after %u\n", h.serial, rx_serial);
	rx_serial = h.serial;
	have_rx = true;
	if (trace)
		pr_info("mtk_apu: got %u, length %u: %*ph\n", h.id, h.len, (int)min(h.len, 64U), d);

	switch (h.id) {
	case MSG_INIT:
		complete(&booted);
		break;
	case MSG_TIMESYNC:
		now = sched_clock();
		if (post(h.id, &now, sizeof(now)))
			apu_fail("the APU does not take the time");
		break;
	case MSG_DEEP_IDLE:
		idle(*(u32 *)d);
		break;
	case MSG_MDLA_RX:
	case MSG_MVPU_RX:	/* a report of an error in a unit. Stock sends it back as the answer */
		pr_err("mtk_apu: report of unit %u: %*ph\n", h.id, (int)min(h.len, 32U), d);
		post(h.id, d, h.len);
		break;
	case MSG_MIDWARE:
	case MSG_PWR_TX:
	case MSG_MDLA_TX:
	case MSG_EDMA_TX:
	case MSG_MNOC_TX:
	case MSG_MVPU_TX:
	case MSG_LOG_LEVEL:
	case MSG_APUMMU:
		answered(h.id, d, h.len);
		break;
	default:
		pr_info("mtk_apu: message %u, length %u: %*ph\n", h.id, h.len, (int)min(h.len, 64U), d);
	}
}

static int serve_all(void)
{
	int n = 0;
	u32 v;

	mutex_lock(&rx);
	while ((readl(mbox + MBOX_OUT_IRQ) & 0xf) == 0xf) {
		serve();
		n++;
	}
	/* A part of a header: wait for the rest, or drop it, so that the interrupt does not stay */
	v = readl(mbox + MBOX_OUT_IRQ);
	if (!n && v && readl_poll_timeout(mbox + MBOX_OUT_IRQ, v, (v & 0xf) == 0xf || !v, 10, 1000)) {
		pr_err_ratelimited("mtk_apu: mailbox state %08x\n", v);
		writel(v, mbox + MBOX_OUT_IRQ);
	}
	mutex_unlock(&rx);
	return n;
}

static irqreturn_t mbox_irq(int i, void *data)
{
	n_irq++;
	serve_all();
	return IRQ_HANDLED;
}

/* Works without the interrupt, and finds a message that the interrupt has missed */
static int poll_fn(void *data)
{
	while (!kthread_should_stop()) {
		wait_event_idle(wq, READ_ONCE(on) || kthread_should_stop());
		if (n_irq)
			schedule_timeout_idle(HZ / 5);
		else
			usleep_range(300, 600);
		if (READ_ONCE(on))
			n_poll += serve_all();
	}
	return 0;
}

phys_addr_t apu_phys(u64 iova)
{
	return pgt->iova_to_phys(pgt, iova);
}

static size_t block(u64 iova, dma_addr_t pa, size_t left)
{
	static const size_t sizes[] = { SZ_16M, SZ_1M, SZ_64K };
	int i;

	for (i = 0; i < ARRAY_SIZE(sizes); i++)
		if (left >= sizes[i] && !((iova | pa) & (sizes[i] - 1)))
			return sizes[i];
	return SZ_4K;
}

static size_t walk(struct sg_table *sgt, u64 iova, size_t max, bool map)
{
	struct scatterlist *sg;
	size_t done = 0, off, n, got;
	int i;

	for_each_sgtable_dma_sg(sgt, sg, i)
		for (off = 0; off < sg_dma_len(sg); off += n) {
			n = block(iova + done, sg_dma_address(sg) + off, sg_dma_len(sg) - off);
			if (done >= max)
				return done;
			got = 0;
			if (map && (pgt->map_pages(pgt, iova + done, sg_dma_address(sg) + off, n, 1, IOMMU_READ | IOMMU_WRITE,
						   GFP_KERNEL, &got) || got != n))
				return done;
			if (!map && pgt->unmap_pages(pgt, iova + done, n, 1, NULL) != n)
				return done;
			done += n;
		}
	return done;
}

/* The hypervisor copies the changed range, then the IOMMUs forget the old state */
static int changed(u64 iova, size_t size)
{
	u64 end = iova + size - 1;
	struct arm_smccc_res r;
	int ret = 0;

	arm_smccc_smc(HYP_TABLE_CHANGED, (lower_32_bits(iova) & GENMASK(31, 12)) | upper_32_bits(iova),
		      (lower_32_bits(end) & GENMASK(31, 12)) | upper_32_bits(end), HYP_TABLE_APU, 0, 0, 0, 0, &r);
	if (r.a0)
		pr_err("mtk_apu: the hypervisor does not take %#llx, size %#zx: %ld\n", iova, size, (long)r.a0);
	mutex_lock(&gate);
	if (on && locked)
		stale = true;
	else if (on && !failed)
		ret = mmu_flush();
	mutex_unlock(&gate);
	return r.a0 ? -EIO : ret;
}

int apu_map(struct sg_table *sgt, u64 iova, size_t range)
{
	struct scatterlist *sg;
	size_t size = 0, done;
	int i, ret = 0;

	for_each_sgtable_dma_sg(sgt, sg, i) {
		if ((sg_dma_address(sg) | sg_dma_len(sg)) & ~PAGE_MASK || sg_dma_address(sg) >> 35)
			return -EINVAL;
		size += sg_dma_len(sg);
	}
	if (!size || size > range)	/* another driver has exported it: do not trust its size */
		return -EINVAL;
	mutex_lock(&pgt_lock);
	done = walk(sgt, iova, size, true);
	if (done == size)
		ret = changed(iova, size);
	if (done != size || ret) {
		pr_err("mtk_apu: map %#llx, size %#zx: %#zx done, %d\n", iova, size, done, ret);
		if (done) {
			walk(sgt, iova, done, false);
			changed(iova, done);
		}
		ret = -ENOMEM;
	}
	mutex_unlock(&pgt_lock);
	return ret;
}

int apu_unmap(struct sg_table *sgt, u64 iova)
{
	struct scatterlist *sg;
	size_t size = 0;
	int i, ret;

	if (READ_ONCE(failed) && READ_ONCE(on))
		return -EBUSY;
	for_each_sgtable_dma_sg(sgt, sg, i)
		size += sg_dma_len(sg);
	mutex_lock(&pgt_lock);
	ret = walk(sgt, iova, size, false) == size ? 0 : -EIO;
	ret = changed(iova, size) ?: ret;
	mutex_unlock(&pgt_lock);
	return ret;
}

/* The tablet sleeps only while the APU is off */
static int sleep_event(struct notifier_block *nb, unsigned long event, void *data)
{
	switch (event) {
	case PM_SUSPEND_PREPARE:
	case PM_HIBERNATION_PREPARE:
	case PM_RESTORE_PREPARE:
		mutex_lock(&gate);
		WRITE_ONCE(sleeping, true);
		mutex_unlock(&gate);
		if (wait_event_timeout(wq, !READ_ONCE(on), 8 * HZ))
			return NOTIFY_OK;
		pr_err("mtk_apu: no sleep: the APU has power, missing answers %d\n", atomic_read(&pending));
		WRITE_ONCE(sleeping, false);
		wake_up_all(&wq);
		return NOTIFY_BAD;
	case PM_POST_SUSPEND:
	case PM_POST_HIBERNATION:
	case PM_POST_RESTORE:
		WRITE_ONCE(sleeping, false);
		wake_up_all(&wq);
	}
	return NOTIFY_OK;
}
static struct notifier_block sleep_nb = { .notifier_call = sleep_event };

/* After a failure: forget the missing answers and ask the APU to go off */
static int recover_set(const char *val, const struct kernel_param *kp)
{
	const u32 status[5] = { PWR_CURR_STATUS };
	bool was_on;
	int ret = 0;

	if (!READ_ONCE(failed))
		return -EINVAL;
	mutex_lock(&gate);
	was_on = on && readl(rpc + RPC_PWR_RDY) & 1;
	if (was_on) {
		mmu_check();
		atomic_set(&pending, 1);
		ret = post(MSG_PWR_TX, status, sizeof(status));
	} else {
		WRITE_ONCE(on, false);
		WRITE_ONCE(locked, false);
	}
	mutex_unlock(&gate);
	if (ret || !wait_event_timeout(wq, !READ_ONCE(on), 5 * HZ)) {
		pr_err("mtk_apu: recover: the APU stays on: %d\n", ret);
		return -EIO;
	}
	atomic_set(&pending, 0);
	WRITE_ONCE(failed, false);
	mdw_recovered();
	module_put(THIS_MODULE);
	pr_info("mtk_apu: recover: the APU is off (it had power: %d)\n", was_on);
	return 0;
}
static const struct kernel_param_ops recover_ops = { .set = recover_set };
module_param_cb(recover, &recover_ops, NULL, 0200);

static int stats_show(struct seq_file *s, void *data)
{
	seq_printf(s, "on %d\nlocked %d\nfailed %d\nmissing answers %d\nstarts %u\ntimes off %u\nlast start us %llu\nmessages sent %u\n"
		   "interrupts %u\nfound by polling %u\nlock refused %u\nasked to go off %u\nIOMMU faults %u\n",
		   on, locked, failed, atomic_read(&pending), n_start, n_off, boot_us, n_sent, n_irq, n_poll, n_busy, n_nudge, n_fault);
	/* The APU stays on while gate is held. Control, power saving, write order, write length, address range */
	mutex_lock(&gate);
	for (int i = 0; i < 2 && on && !locked && !failed; i++)
		seq_printf(s, "IOMMU %d %08x %08x %08x %08x %08x\n", i, readl(mmu[i] + 0x110), readl(mmu[i] + 0x50),
			   readl(mmu[i] + 0x48), readl(mmu[i] + 0x54), readl(mmu[i] + 0x118));
	mutex_unlock(&gate);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(stats);
static struct dentry *dbg;

static int irq_setup(void)
{
	struct of_phandle_args a = { .args_count = 4, .args = { 0, MBOX_SPI, IRQ_TYPE_LEVEL_HIGH, 0 } };
	int ret;

	if (!use_irq)
		return 0;
	a.np = of_find_compatible_node(NULL, NULL, "arm,gic-v3");
	if (!a.np)
		return -ENODEV;
	irq = irq_create_of_mapping(&a);
	of_node_put(a.np);
	if (!irq)
		return -EINVAL;
	ret = request_threaded_irq(irq, NULL, mbox_irq, IRQF_ONESHOT | IRQF_TRIGGER_HIGH, "mtk_apu", &irq);
	if (ret) {
		irq_dispose_mapping(irq);
		irq = 0;
	}
	return ret;
}

/* The state of apuboot, by address. Nothing is used before all of it is right */
static int adopt(void)
{
	struct io_pgtable_cfg cfg;
	struct apu_config c;
	u32 serial;

	if (!at_conf || !at_msg || !at_tx || !at_cfg || !at_pgt ||
	    copy_from_kernel_nofault(&conf, (void *)at_conf, sizeof(conf)) ||
	    copy_from_kernel_nofault(&msg, (void *)at_msg, sizeof(msg)) ||
	    copy_from_kernel_nofault(&serial, (void *)at_tx, sizeof(serial)) ||
	    copy_from_kernel_nofault(&cfg, (void *)at_cfg, sizeof(cfg)) ||
	    copy_from_kernel_nofault(&pgt, (void *)at_pgt, sizeof(pgt)) ||
	    copy_from_kernel_nofault(&c, conf, sizeof(c)) ||
	    copy_from_kernel_nofault(&serial, msg, sizeof(serial)))
		return -EFAULT;
	if (c.magic != 0xc0de0101 || cfg.ias != 34 || !cfg.arm_v7s_cfg.ttbr || readl(mbox + MBOX_CONFIG_ADDR) != 0x41000000)
		return -EINVAL;
	tx_serial = (u32 *)at_tx;
	/* The stat block of the firmware must be in the page that apuboot has mapped */
	return apu_phys(IOVA_STAT) ? 0 : -EINVAL;
}

/* Everything that can start work is gone: wait until the APU is off */
static void quiet(void)
{
	wait_event_timeout(wq, !READ_ONCE(on) || READ_ONCE(failed), 10 * HZ);
	if (READ_ONCE(on))
		apu_fail("the APU stays on at the end");
}

static void teardown(void)
{
	void __iomem *m[] = { rpc, mbox, mmu[0], mmu[1] };
	int i;

	cancel_delayed_work_sync(&nudge);
	if (irq) {
		free_irq(irq, &irq);
		irq_dispose_mapping(irq);
	}
	if (!IS_ERR_OR_NULL(poller))
		kthread_stop(poller);
	debugfs_remove(dbg);
	if (!IS_ERR_OR_NULL(pdev))
		platform_device_unregister(pdev);
	for (i = 0; i < ARRAY_SIZE(m); i++)
		if (m[i])
			iounmap(m[i]);
}

static int __init apu_init(void)
{
	int ret = -ENOMEM;

	init_completion(&call.done);
	rpc = ioremap(0x190f0000, 0x1000);
	mbox = ioremap(0x190e1000, 0x1000);
	mmu[0] = ioremap(0x19010000, 0x1000);
	mmu[1] = ioremap(0x19015000, 0x1000);
	if (!rpc || !mbox || !mmu[0] || !mmu[1])
		goto out;
	ret = adopt();
	if (ret)
		goto out;
	ret = -EBUSY;
	if (readl(rpc + RPC_PWR_RDY) & 1)
		goto out;
	pdev = platform_device_register_simple("mtk_apu", PLATFORM_DEVID_NONE, NULL, 0);
	ret = PTR_ERR_OR_ZERO(pdev);
	if (ret)
		goto out;
	apu_dev = &pdev->dev;
	ret = dma_set_mask_and_coherent(apu_dev, DMA_BIT_MASK(35));
	if (ret)
		goto out;
	poller = kthread_run(poll_fn, NULL, "mtk_apu");
	ret = PTR_ERR_OR_ZERO(poller);
	if (ret)
		goto out;
	ret = irq_setup();
	if (ret)
		pr_info("mtk_apu: no interrupt: %d, the mailbox is polled\n", ret);
	pr_info("mtk_apu: interrupt %d, mask of the mailbox %08x\n", irq, readl(mbox + MBOX_OUT_MASK));
	ret = register_pm_notifier(&sleep_nb);
	if (ret)
		goto out;
	dbg = debugfs_create_file("mtk_apu", 0400, NULL, NULL, &stats_fops);
	ret = mdw_init();
	if (!ret)
		return 0;
	quiet();
	if (failed) {
		pr_err("mtk_apu: loaded without /dev/apusys: %d\n", ret);
		return 0;	/* the APU has power and can use our memory */
	}
	unregister_pm_notifier(&sleep_nb);
out:
	pr_info("mtk_apu: not loaded: %d\n", ret);
	teardown();
	return ret;
}
module_init(apu_init);

static void __exit apu_exit(void)
{
	mdw_exit();
	quiet();
	unregister_pm_notifier(&sleep_nb);
	teardown();
}
module_exit(apu_exit);
MODULE_DESCRIPTION("TB375FC: driver for the APU of the MT6897");
MODULE_LICENSE("GPL");
