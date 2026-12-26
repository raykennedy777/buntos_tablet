// SPDX-License-Identifier: GPL-2.0-only
/*
 * TB375FC (MT6897): test module. Restart the APU as the stock kernel does for each command: a "warm" start.
 *
 * apuboot has done the one cold start: the secure firmware has set up the processor, and its program knows the
 * buffers of apuboot. A warm start gives power only. It must not repeat the cold calls (DEVAPC, APUMMU, reset,
 * boot, start): that resets the tablet. This module takes over the buffers and the message counter of apuboot
 * by their addresses (test-warm.sh reads them from /proc/kallsyms) and changes nothing else in it.
 *
 * After a warm start the firmware goes off only when a message has started its timer of 1000 ms. The question for
 * the power status does that. The questions for version, units and memory (ask=1) do not: stock asks them only
 * after the cold start, which has a timer of 6 s. So raw= must end with a message that starts the timer.
 *
 * resume=1 goes on with an APU that still has power after a failed test.
 */
#include <linux/arm-smccc.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/io-pgtable.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/pm_wakeup.h>
#include <linux/sched/clock.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include <clocksource/arm_arch_timer.h>

#define APUSYS_CONTROL		0xc200051e
#define OP_PWR_RCX		26	/* argument: 0 AFC on, 1 wake the RPC, 2 clocks on */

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

#define SPM2APU_CON		0x414
#define ARE_REQ			BIT(4)
#define ARE_ACK			BIT(8)

#define MSG_INIT		0
#define MSG_DEEP_IDLE		2
#define MSG_MIDWARE		4
#define MSG_TIMESYNC		10
#define MSG_MAX			256
#define IDLE_LOCK		0x5a00
#define IDLE_UNLOCK		0x5a01
#define IDLE_POWER_DOWN		0x5a02
#define IDLE_ACK_BUSY		1

#define IOVA_CONFIG		0x41000000
#define IOVA_STAT		0x41010800	/* free part of the message page of apuboot */
#define IOVA_LOG		0x41100000
#define LOG_SIZE		SZ_1M
#define STAT_SIZE		(9 * 3 * 12)	/* struct mdw_stat: 9 unit types, 3 queues */

struct apu_config {		/* the head only */
	u32 magic, rev, entry_offset, size;
	u32 ramdump_offset, ramdump_type, ramdump_module;
	u64 time_offset, time_diff, time_diff_cycle;
} __packed;

struct msg_hdr {
	u32 id, len, serial, csum;
};

#define MDW_HANDSHAKE		2
enum { MDW_BASIC, MDW_DEV_NUM, MDW_TASK_NUM, MDW_MEM_INFO };

struct mdw_msg {		/* struct mdw_ipi_msg */
	u64 sync_id;
	u32 id;
	s32 ret;
	struct {
		u32 h_id;
		union {
			struct {
				u64 magic;
				u32 version;
				u64 dev_bmp, mem_bmp, stat_iova;
				u32 stat_size, power_gain_time;
			} basic;
			struct { u32 type, num; u8 meta[32]; } dev;
			struct { u32 type; u64 start; u32 size; } mem;
		};
	} h;
} __packed;
static_assert(sizeof(struct mdw_msg) == 72);

static unsigned long at_conf, at_msg, at_tx, at_cfg;
module_param(at_conf, ulong, 0);
module_param(at_msg, ulong, 0);
module_param(at_tx, ulong, 0);
module_param(at_cfg, ulong, 0);
static int rounds = 1;
module_param(rounds, int, 0);
static bool resume;
module_param(resume, bool, 0);
static unsigned long at_pgt;	/* only for the log of the firmware */
module_param(at_pgt, ulong, 0);
static int wait_s = 15;
module_param(wait_s, int, 0);
static bool ask = true;
module_param(ask, bool, 0);
static uint raw[64];		/* stock messages for each start: id, number of words, words, id, ... */
static int raw_n;
module_param_array(raw, uint, &raw_n, 0);
static int pause_ms = 300;
module_param(pause_ms, int, 0);
MODULE_PARM_DESC(pause_ms, "wait before each start, so that the log is on the disk");
static int good;
module_param(good, int, 0444);
static int result = -EINPROGRESS;
module_param(result, int, 0444);
MODULE_PARM_DESC(result, "0: all starts were good and the APU answers the SPM");

static void __iomem *spm, *rpc, *mbox, *mmu[2];
static struct apu_config *conf;
static u8 *msg;		/* first half: from the APU, second half: to the APU */
static u32 *tx_serial;
static u32 ttbr;
static struct wakeup_source *ws;

static bool booted, locked, waiting, have_rx;
static u32 rx_serial;
static struct mdw_msg next;
static bool have_next, trace;
static u64 dev_left, mem_left, t0;
static int answers, raw_at, raw_id = -1;
static unsigned long raw_end;

static int power(unsigned long arg)
{
	struct arm_smccc_res r;

	arm_smccc_smc(APUSYS_CONTROL, OP_PWR_RCX, arg, 0, 0, 0, 0, 0, &r);
	if ((int)r.a0 < 0)
		pr_info("apuwarm: power call %lu: %d\n", arg, (int)r.a0);
	return (int)r.a0 < 0 ? -EIO : 0;
}

/* Ask as the SPM does before it switches INFRA off, and put the request back */
static bool are_answers(void)
{
	u32 v, old = readl(spm + SPM2APU_CON);
	int off, on;

	writel(old & ~ARE_REQ, spm + SPM2APU_CON);
	off = readl_poll_timeout(spm + SPM2APU_CON, v, !(v & ARE_ACK), 5, 20000);
	writel(old | ARE_REQ, spm + SPM2APU_CON);
	on = readl_poll_timeout(spm + SPM2APU_CON, v, v & ARE_ACK, 5, 20000);
	if (off || on)
		pr_info("apuwarm: SPM request: release %d, take back %d, %08x\n", off, on, v);
	return !off && !on;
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

static int send(u32 id, const void *data, u32 len)
{
	struct msg_hdr h = { id, len, 0, csum(data, len) };
	u32 v;
	int i;

	writel(~8U, mbox + MBOX_IN_MASK);
	if (readl_poll_timeout(mbox + MBOX_IN_IRQ, v, !(v & BIT(3)), 10, 1000000))
		return -EBUSY;
	h.serial = (*tx_serial)++;
	memcpy(msg + MSG_MAX, data, len);
	wmb(); /* the message before its header */
	for (i = 0; i < 4; i++)
		writel(((u32 *)&h)[i], mbox + MBOX_IN + 4 * i);
	return 0;
}

/* The next question: each unit type, then each memory type */
static void ask_next(void)
{
	u64 *left = dev_left ? &dev_left : &mem_left;
	u64 sync = next.sync_id + 1;

	have_next = *left;
	if (!*left)
		return;
	memset(&next, 0, sizeof(next));
	next.sync_id = sync;
	next.id = MDW_HANDSHAKE;
	next.h.h_id = dev_left ? MDW_DEV_NUM : MDW_MEM_INFO;
	next.h.dev.type = __ffs64(*left);
	*left &= *left - 1;
}

static void answer(const struct mdw_msg *m, u32 len)
{
	waiting = false;
	if (len < sizeof(*m) || m->sync_id != next.sync_id || m->ret || m->id != MDW_HANDSHAKE) {
		pr_info("apuwarm: handshake refused: length %u, id %u, ret %d, sync %llu\n", len, m->id, m->ret, m->sync_id);
		have_next = false;
		return;
	}
	answers++;
	if (!trace) {
		have_next = false;
		return;
	}
	switch (m->h.h_id) {
	case MDW_BASIC:
		pr_info("apuwarm: handshake: version %u, units %#llx, memory %#llx, power gain %u us\n", m->h.basic.version,
			m->h.basic.dev_bmp, m->h.basic.mem_bmp, m->h.basic.power_gain_time);
		dev_left = m->h.basic.dev_bmp;
		mem_left = m->h.basic.mem_bmp;
		break;
	case MDW_DEV_NUM:
		pr_info("apuwarm: unit type %u: %u, meta %*ph\n", m->h.dev.type, m->h.dev.num, 32, m->h.dev.meta);
		break;
	case MDW_MEM_INFO:
		pr_info("apuwarm: memory type %u: start %#llx, size %#x\n", m->h.mem.type, m->h.mem.start, m->h.mem.size);
		break;
	}
	ask_next();
}

/* Returns 1 when the APU says that it goes off now, negative when a reply does not go out */
static int serve(void)
{
	u8 d[MSG_MAX + 1] __aligned(8) = {};
	struct msg_hdr h;
	u32 cmd[2];
	u64 now;
	int i, ret;

	for (i = 0; i < 4; i++)
		((u32 *)&h)[i] = readl(mbox + MBOX_OUT + 4 * i);
	if (h.len <= MSG_MAX)
		memcpy(d, msg, h.len);
	writel(readl(mbox + MBOX_OUT_IRQ), mbox + MBOX_OUT_IRQ);
	if (h.len > MSG_MAX || csum(d, h.len) != h.csum) {
		pr_info("apuwarm: bad message %u, length %u\n", h.id, h.len);
		return -EBADMSG;
	}
	if (have_rx && h.serial != rx_serial + 1)
		pr_info("apuwarm: message counter %u after %u\n", h.serial, rx_serial);
	rx_serial = h.serial;
	have_rx = true;
	if (trace)
		pr_info("apuwarm: %llu us: message %u, length %u, %*ph\n", (ktime_get_ns() - t0) / 1000, h.id, h.len,
			(int)min(h.len, 64U), d);
	if ((int)h.id == raw_id) {
		raw_id = -1;
		answers++;
	}

	switch (h.id) {
	case MSG_INIT:
		booted = true;
		return 0;
	case MSG_TIMESYNC:
		now = sched_clock();
		return send(h.id, &now, sizeof(now));
	case MSG_MIDWARE:
		answer((struct mdw_msg *)d, h.len);
		return 0;
	case MSG_DEEP_IDLE:
		cmd[0] = *(u32 *)d;
		/* As apu_ipi_lock() in stock: no sleep while an answer is missing */
		cmd[1] = cmd[0] == IDLE_LOCK && waiting ? IDLE_ACK_BUSY : 0;
		if (cmd[0] == IDLE_LOCK && !waiting)
			locked = true;
		ret = send(h.id, cmd, sizeof(cmd));
		if (cmd[0] == IDLE_UNLOCK)
			locked = false;
		return ret ?: cmd[0] == IDLE_POWER_DOWN;
	}
	return 0;	/* shown by the trace */
}

static void mbox_show(void)
{
	pr_info("apuwarm: mailbox: in %4ph, irq in %08x out %08x err %08x, mask in %08x out %08x, out header %08x %08x %08x, dummy %08x %08x %08x\n",
		msg, readl(mbox + MBOX_IN_IRQ), readl(mbox + MBOX_OUT_IRQ), readl(mbox + 0xc8), readl(mbox + MBOX_IN_MASK),
		readl(mbox + 0xd8), readl(mbox + MBOX_OUT), readl(mbox + MBOX_OUT + 4), readl(mbox + MBOX_OUT + 8),
		readl(mbox + 0x40), readl(mbox + 0x44), readl(mbox + 0x4c));
}

/* A copy of the log buffer that apuboot gave to the firmware: debugfs apuwarm_log */
static struct debugfs_blob_wrapper log_copy;
static struct dentry *log_file;

static void fw_log(void)
{
	struct io_pgtable_ops *pgt;
	struct page **pages;
	phys_addr_t pa;
	u32 i, n = LOG_SIZE >> PAGE_SHIFT;
	u8 *b;

	if (!at_pgt || copy_from_kernel_nofault(&pgt, (void *)at_pgt, sizeof(pgt)))
		return;
	pages = kvmalloc_array(n, sizeof(*pages), GFP_KERNEL);
	if (!pages)
		return;
	for (i = 0; i < n; i++) {
		pa = pgt->iova_to_phys(pgt, IOVA_LOG + i * PAGE_SIZE);
		if (!pa || !pfn_valid(PHYS_PFN(pa)))
			goto out;
		pages[i] = phys_to_page(pa);
	}
	b = vmap(pages, n, VM_MAP, pgprot_writecombine(PAGE_KERNEL));
	if (!b)
		goto out;
	log_copy.data = vmalloc(LOG_SIZE);
	if (log_copy.data) {
		memcpy(log_copy.data, b, LOG_SIZE);
		log_copy.size = LOG_SIZE;
		log_file = debugfs_create_blob("apuwarm_log", 0400, NULL, &log_copy);
	}
	vunmap(b);
out:
	kvfree(pages);
}

static void mmu_show(int id)
{
	pr_info("apuwarm: IOMMU %d: table %08x, control %08x, faults %08x %08x, address %08x %08x\n", id, readl(mmu[id]),
		readl(mmu[id] + 0x110), readl(mmu[id] + 0x130), readl(mmu[id] + 0x134), readl(mmu[id] + 0x13c),
		readl(mmu[id] + 0x144));
}

/* Stock does only this at a restart (PM_OPS_SKIP): the firmware must keep the registers */
static int mmu_flush(int id)
{
	void __iomem *b = mmu[id];
	u32 v;
	int ret;

	/* It never shows the table of apuboot: the hypervisor puts its own copy there */
	if (!readl(b))
		pr_info("apuwarm: IOMMU %d has lost its table\n", id);
	writel(3, b + 0x2c);
	writel(2, b + 0x20);
	ret = readl_poll_timeout(b + 0x12c, v, v, 10, 1000);
	writel(0, b + 0x12c);
	return ret;
}

static int one(int n)
{
	u64 t_init = 0, ticks, sync = next.sync_id + 1;
	unsigned long end;
	u32 v;
	int ret, flush;

	booted = locked = waiting = false;
	trace = n == 1;
	answers = raw_at = 0;
	raw_id = -1;
	memset(&next, 0, sizeof(next));
	next.sync_id = sync;
	next.id = MDW_HANDSHAKE;
	if (trace) {
		next.h.h_id = MDW_BASIC;
		next.h.basic.stat_iova = IOVA_STAT;
		next.h.basic.stat_size = STAT_SIZE;
	} else {
		next.h.h_id = MDW_DEV_NUM;
		next.h.dev.type = 2;	/* APUSYS_DEVICE_MDLA */
	}
	have_next = ask;

	pr_info("apuwarm: start %d\n", n);
	msleep(pause_ms);
	if (n == 1 && resume) {
		if (!(readl(rpc + RPC_PWR_RDY) & 1)) {
			pr_info("apuwarm: the APU went off by itself\n");
			return -ENODEV;
		}
		mbox_show();
		t0 = ktime_get_ns();
		booted = true;
		flush = 0;
		goto talk;
	}
	if (readl(rpc + RPC_PWR_RDY) & 1) {
		pr_info("apuwarm: the APU has power before the start\n");
		return -EBUSY;
	}
	conf->time_offset = sched_clock();
	ticks = arch_timer_read_counter();
	conf->time_diff = ticks * 1000 / 13 - conf->time_offset;
	conf->time_diff_cycle = ticks - conf->time_offset * 13 / 1000;
	writel(~8U, mbox + MBOX_IN_MASK);
	wmb(); /* the new time before the start */

	t0 = ktime_get_ns();
	ret = power(0) ?: power(1);
	if (ret)
		return ret;
	ret = readl_poll_timeout_atomic(rpc + RPC_PWR_RDY, v, v & 1, 50, 10000) ?:
	      readl_poll_timeout_atomic(rpc + RPC_STATUS_1, v, v & BIT(13), 50, 10000) ?:
	      readl_poll_timeout_atomic(rpc + RPC_PWR_ACK, v, v & 3, 50, 10000);
	if (ret) {
		pr_info("apuwarm: no power: RPC %08x %08x %08x\n", readl(rpc + RPC_PWR_RDY), readl(rpc + RPC_STATUS_1),
			readl(rpc + RPC_PWR_ACK));
		return ret;
	}
	ret = power(2);
	if (ret)
		return ret;
	flush = mmu_flush(0);
	flush = mmu_flush(1) ?: flush;
	if (n == 1) {
		mmu_show(0);
		mmu_show(1);
	}

talk:
	end = jiffies + wait_s * HZ;
	ret = 0;
	while (!ret && time_before(jiffies, end)) {
		if ((readl(mbox + MBOX_OUT_IRQ) & 0xf) == 0xf) {
			ret = serve();
			if (booted && !t_init)
				t_init = ktime_get_ns();
		} else if (booted && raw_id >= 0 && time_before(jiffies, raw_end)) {
			usleep_range(20, 50);
		} else if (booted && have_next && !waiting && !locked) {
			ret = send(MSG_MIDWARE, &next, sizeof(next));
			waiting = !ret;
		} else if (booted && !waiting && !locked && raw_at + 2 <= raw_n && raw_at + 2 + raw[raw_at + 1] <= raw_n) {
			raw_id = raw[raw_at];
			raw_end = jiffies + HZ / 2;
			ret = send(raw_id, &raw[raw_at + 2], 4 * raw[raw_at + 1]);
			if (trace)
				pr_info("apuwarm: %llu us: sent message %d, %u words, %d\n", (ktime_get_ns() - t0) / 1000,
					raw_id, raw[raw_at + 1], ret);
			raw_at += 2 + raw[raw_at + 1];
		} else {
			usleep_range(20, 50);
		}
	}
	if (ret != 1) {
		mbox_show();
		pr_info("apuwarm: stopped: %d, start message %d, waits for an answer %d\n", ret, booted, waiting);
		if (readl(rpc + RPC_PWR_RDY) & 1) {	/* a read without power resets the tablet */
			mmu_show(0);
			mmu_show(1);
		}
		return ret ?: -ETIMEDOUT;
	}
	ret = readl_poll_timeout(rpc + RPC_PWR_RDY, v, !(v & 1), 50, 500000) ?:
	      readl_poll_timeout(rpc + RPC_STATUS, v, v & 1, 50, 10000);
	pr_info("apuwarm: start %d: start message %d after %llu us, answers %d, flush %d, off %d after %llu us\n", n, booted,
		t_init ? (t_init - t0) / 1000 : 0, answers, flush, ret, (ktime_get_ns() - t0) / 1000);
	if (ret)
		return ret;
	if (!booted || ((ask || raw_n) && !answers))
		return -ENOMSG;
	return are_answers() ? 0 : -EIO;
}

/* The state of apuboot, by address. Nothing is used before all of it is right */
static int adopt(void)
{
	struct io_pgtable_cfg cfg;
	struct apu_config c;
	u32 serial;

	if (!at_conf || !at_msg || !at_tx || !at_cfg ||
	    copy_from_kernel_nofault(&conf, (void *)at_conf, sizeof(conf)) ||
	    copy_from_kernel_nofault(&msg, (void *)at_msg, sizeof(msg)) ||
	    copy_from_kernel_nofault(&serial, (void *)at_tx, sizeof(serial)) ||
	    copy_from_kernel_nofault(&cfg, (void *)at_cfg, sizeof(cfg)) ||
	    copy_from_kernel_nofault(&c, conf, sizeof(c)) ||
	    copy_from_kernel_nofault(&serial, msg, sizeof(serial)))
		return -EFAULT;
	if (c.magic != 0xc0de0101 || cfg.ias != 34 || !cfg.arm_v7s_cfg.ttbr)
		return -EINVAL;
	tx_serial = (u32 *)at_tx;
	ttbr = cfg.arm_v7s_cfg.ttbr;
	pr_info("apuwarm: apuboot has sent %u messages, table %08x, mailbox config address %08x\n", *tx_serial, ttbr,
		readl(mbox + MBOX_CONFIG_ADDR));
	if (readl(mbox + MBOX_CONFIG_ADDR) != IOVA_CONFIG)
		return -EINVAL;
	return 0;
}

static void unmap(void)
{
	void __iomem *m[] = { spm, rpc, mbox, mmu[0], mmu[1] };
	int i;

	for (i = 0; i < ARRAY_SIZE(m); i++)
		if (m[i])
			iounmap(m[i]);
}

static int __init apuwarm_init(void)
{
	struct wakeup_source *w;
	int i, idx, ret = -ENOMEM;

	spm = ioremap(0x1c001000, 0x1000);
	rpc = ioremap(0x190f0000, 0x1000);
	mbox = ioremap(0x190e1000, 0x1000);
	mmu[0] = ioremap(0x19010000, 0x1000);
	mmu[1] = ioremap(0x19015000, 0x1000);
	if (!spm || !rpc || !mbox || !mmu[0] || !mmu[1])
		goto out;
	ret = adopt();
	if (ret)
		goto out;
	if (!resume && !are_answers()) {
		ret = -EIO;
		goto out;
	}
	/* A failed test before this one has left its own */
	idx = wakeup_sources_read_lock();
	for_each_wakeup_source(w)
		if (!strcmp(w->name, "apuwarm"))
			ws = w;
	wakeup_sources_read_unlock(idx);
	if (!ws)
		ws = wakeup_source_register(NULL, "apuwarm");
	if (!ws) {
		ret = -ENOMEM;
		goto out;
	}
	__pm_stay_awake(ws);

	for (i = 1; i <= rounds; i++) {
		result = one(i);
		if (result)
			break;
		good++;
	}
	fw_log();
	pr_info("apuwarm: %d of %d starts good, result %d\n", good, rounds, result);
	if (result)	/* the APU can still have power: no sleep until the restart of the tablet */
		pr_info("apuwarm: the tablet stays awake now. Restart it before a sleep\n");
	else
		__pm_relax(ws);
	return 0;
out:
	pr_info("apuwarm: nothing done: %d\n", ret);
	unmap();
	return ret;
}
module_init(apuwarm_init);

static void __exit apuwarm_exit(void)
{
	/* After a failure the wakeup source stays: it keeps the tablet awake */
	if (!result)
		wakeup_source_unregister(ws);
	debugfs_remove(log_file);
	vfree(log_copy.data);
	unmap();
}
module_exit(apuwarm_exit);
MODULE_DESCRIPTION("TB375FC: test of the warm start of the APU");
MODULE_LICENSE("GPL");
