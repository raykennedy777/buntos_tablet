// SPDX-License-Identifier: GPL-2.0-only
/*
 * TB375FC (MT6897): start the processor of the APU (the AI unit) one time and let it switch the APU off,
 * as the stock kernel does at start. Before the first start the APU does not answer the SPM (bit 8 of
 * SPM2APU_CON), the SPM waits for that answer without a limit, and INFRA can never go off in a sleep.
 *
 * The boot loader loads and checks the program of the processor, and the secure firmware starts it. This
 * module gives it power, an IOMMU table, a configuration block and the replies that it needs to go to
 * sleep. Nothing uses the APU after that. The module stays loaded, because the program knows its buffers.
 */
#include <linux/arm-smccc.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/io.h>
#include <linux/io-pgtable.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/sched/clock.h>
#include <clocksource/arm_arch_timer.h>

#define APUSYS_CONTROL		0xc200051e
#define OP_DEVAPC_INIT		7
#define OP_RV_RESET		9
#define OP_RV_SETUP_BOOT	10
#define OP_RV_START		11
#define OP_PWR_RCX		26	/* argument: 0 AFC on, 1 wake the RPC, 2 clocks on */
#define OP_SETUP_APUMMU		30

#define IOMMU_CONTROL		0xc2000514
#define HYP_TABLE_CHANGED	0xbb00ffa7	/* the hypervisor walks its own copy of the page table */
#define HYP_TABLE_APU		1
#define APU_SEC_BANK_INIT(id)	(1 << 24 | (id) << 16 | 4 << 8)

/* RPC, the power controller */
#define RPC_STATUS		0x14
#define RPC_STATUS_1		0x34
#define RPC_PWR_RDY		0x44
#define RPC_PWR_ACK		0x48

/* Mailbox 0, and the spare registers of mailbox 4 for the power settings */
#define MBOX_IN			0x00
#define MBOX_OUT		0x20
#define MBOX_CONFIG_ADDR	0x48
#define MBOX_IN_IRQ		0xc0
#define MBOX_OUT_IRQ		0xc4
#define MBOX_IN_MASK		0xd0
#define PWR_D_ACX_LIMIT		0x428
#define PWR_ACX0_LIMIT		0x42c
#define PWR_DRV_CFG		0x43c

#define SPM2APU_CON		0x414
#define ARE_REQ			BIT(4)
#define ARE_ACK			BIT(8)

#define MSG_INIT		0
#define MSG_DEEP_IDLE		2
#define MSG_TIMESYNC		10
#define MSG_MAX			256
#define IDLE_LOCK		0x5a00
#define IDLE_UNLOCK		0x5a01
#define IDLE_POWER_DOWN		0x5a02

/* Addresses for the APU; its code window is 1 to 4 GB */
#define IOVA_CONFIG		0x41000000
#define IOVA_MSG		0x41010000
#define IOVA_LOG		0x41100000
#define LOG_SIZE		SZ_1M

struct apu_config {
	u32 magic, rev, entry_offset, size;
	u32 ramdump_offset, ramdump_type, ramdump_module;
	u64 time_offset, time_diff, time_diff_cycle;
	u32 entry[6];
	struct { u64 in, out; } __packed ipi;
	u32 vpu[30];
	u32 chip[4];
	struct { u32 iova, iova_h, aov_iova, aov_iova_h, aov_size, lbc_size; } __packed log;
	struct { u32 boundary; u64 dram[32]; } __packed reviser;
	u32 mvpu[20];
} __packed;

struct msg_hdr {
	u32 id, len, serial, csum;
};

static bool start = true;
module_param(start, bool, 0);
MODULE_PARM_DESC(start, "0: only wake the APU and set up its IOMMU");

static struct platform_device *pdev;
static struct io_pgtable_ops *pgt;
static void __iomem *spm, *rpc, *mbox, *mmu[2];
static struct apu_config *conf;
static u8 *msg;		/* first half: from the APU, second half: to the APU */
static void *logbuf;
static u32 tx_serial;

static long smc(u32 fn, u32 op, unsigned long arg)
{
	struct arm_smccc_res r;

	arm_smccc_smc(fn, op, arg, 0, 0, 0, 0, 0, &r);
	pr_info("apuboot: firmware %08x %#x %lu: %ld\n", fn, op, arg, (long)r.a0);
	return (int)r.a0;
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
	pr_info("apuboot: SPM request: release %s, take back %s, %08x\n", off ? "NO ANSWER" : "ok", on ? "NO ANSWER" : "ok", v);
	return !off && !on;
}

static void tlb_all(void *cookie) { }
static void tlb_walk(unsigned long iova, size_t size, size_t granule, void *cookie) { }
static const struct iommu_flush_ops tlb_ops = { .tlb_flush_all = tlb_all, .tlb_flush_walk = tlb_walk };
static struct io_pgtable_cfg cfg;

static int map(unsigned long iova, dma_addr_t pa, size_t size)
{
	size_t done, n = 0;
	int ret;

	while (n < size) {
		done = 0;
		ret = pgt->map_pages(pgt, iova + n, pa + n, SZ_4K, 1, IOMMU_READ | IOMMU_WRITE, GFP_KERNEL, &done);
		if (ret || !done)
			return ret ?: -EINVAL;
		n += done;
	}
	return 0;
}

static int buffers(void)
{
	struct device *dev = &pdev->dev;
	dma_addr_t c, m, l;
	u64 ticks;
	int ret;

	/* The buffers below 4 GB; the tables can be anywhere (MTK_TTBR_EXT) */
	ret = dma_set_mask(dev, DMA_BIT_MASK(35)) ?: dma_set_coherent_mask(dev, DMA_BIT_MASK(32));
	if (ret)
		return ret;
	conf = dma_alloc_coherent(dev, SZ_4K, &c, GFP_KERNEL);
	msg = dma_alloc_coherent(dev, SZ_4K, &m, GFP_KERNEL);
	logbuf = dma_alloc_coherent(dev, LOG_SIZE, &l, GFP_KERNEL);
	if (!conf || !msg || !logbuf)
		return -ENOMEM;

	cfg = (struct io_pgtable_cfg) {
		.quirks = IO_PGTABLE_QUIRK_ARM_NS | IO_PGTABLE_QUIRK_NO_PERMS | IO_PGTABLE_QUIRK_ARM_MTK_EXT |
			  IO_PGTABLE_QUIRK_ARM_MTK_TTBR_EXT,
		.pgsize_bitmap = SZ_4K | SZ_64K | SZ_1M | SZ_16M,
		.ias = 34, .oas = 35, .tlb = &tlb_ops, .iommu_dev = dev,
	};
	pgt = alloc_io_pgtable_ops(ARM_V7S, &cfg, NULL);
	if (!pgt)
		return -ENOMEM;
	ret = map(IOVA_CONFIG, c, SZ_4K) ?: map(IOVA_MSG, m, SZ_4K) ?: map(IOVA_LOG, l, LOG_SIZE);
	if (ret)
		return ret;

	conf->magic = 0xc0de0101;
	conf->rev = 1;
	conf->entry_offset = offsetof(struct apu_config, entry);
	conf->size = sizeof(*conf);
	conf->entry[0] = offsetof(struct apu_config, ipi);
	conf->entry[1] = offsetof(struct apu_config, vpu);
	conf->entry[2] = offsetof(struct apu_config, chip);
	conf->entry[3] = offsetof(struct apu_config, log);
	conf->entry[4] = offsetof(struct apu_config, reviser);
	conf->entry[5] = offsetof(struct apu_config, mvpu);
	conf->time_offset = sched_clock();
	ticks = arch_timer_read_counter();
	conf->time_diff = ticks * 1000 / 13 - conf->time_offset;
	conf->time_diff_cycle = ticks - conf->time_offset * 13 / 1000;
	conf->ipi.in = IOVA_MSG + MSG_MAX;
	conf->ipi.out = IOVA_MSG;
	conf->log.iova = IOVA_LOG;
	return 0;
}

static void hyp_sync(u32 iova, u32 size)
{
	struct arm_smccc_res r;

	arm_smccc_smc(HYP_TABLE_CHANGED, iova, (iova + size - 1) & GENMASK(31, 12), HYP_TABLE_APU, 0, 0, 0, 0, &r);
	pr_info("apuboot: hypervisor takes %08x: %ld\n", iova, (long)r.a0);
}

static void mmu_init(int id)
{
	void __iomem *b = mmu[id];
	u32 v;
	int ret;

	writel(readl(b + 0x110) | BIT(3) | BIT(1), b + 0x110);
	writel(0, b + 0x50);
	writel(0, b + 0x120);			/* no interrupts: faults are read by hand */
	writel(0, b + 0x124);
	writel(cfg.arm_v7s_cfg.ttbr, b);
	smc(IOMMU_CONTROL, APU_SEC_BANK_INIT(id), 0);
	hyp_sync(IOVA_CONFIG, SZ_4K);
	hyp_sync(IOVA_MSG, SZ_4K);
	hyp_sync(IOVA_LOG, LOG_SIZE);
	writel(3, b + 0x2c);
	writel(2, b + 0x20);
	ret = readl_poll_timeout(b + 0x12c, v, v, 10, 1000);
	writel(0, b + 0x12c);
	pr_info("apuboot: IOMMU %d: table %08x, flush %d\n", id, readl(b), ret);
}

static void mmu_show(int id)
{
	pr_info("apuboot: IOMMU %d faults %08x %08x, address %08x %08x\n", id, readl(mmu[id] + 0x130),
		readl(mmu[id] + 0x134), readl(mmu[id] + 0x13c), readl(mmu[id] + 0x144));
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

static int reply(u32 id, const void *data, u32 len)
{
	struct msg_hdr h = { id, len, tx_serial++, csum(data, len) };
	u32 v;
	int i;

	writel(~8U, mbox + MBOX_IN_MASK);
	if (readl_poll_timeout(mbox + MBOX_IN_IRQ, v, !(v & BIT(3)), 10, 1000000))
		return -EBUSY;
	memcpy(msg + MSG_MAX, data, len);
	wmb(); /* the message before its header */
	for (i = 0; i < 4; i++)
		writel(((u32 *)&h)[i], mbox + MBOX_IN + 4 * i);
	return 0;
}

/* Returns 1 when the APU says that it goes off now */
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
		pr_info("apuboot: bad message %u, length %u\n", h.id, h.len);
		return 0;
	}
	switch (h.id) {
	case MSG_INIT:
		pr_info("apuboot: the APU runs: %.80s\n", d);
		return 0;
	case MSG_TIMESYNC:
		now = sched_clock();
		ret = reply(h.id, &now, sizeof(now));
		pr_info("apuboot: time request, reply %d\n", ret);
		return 0;
	case MSG_DEEP_IDLE:
		cmd[0] = *(u32 *)d;
		cmd[1] = 0;
		ret = reply(h.id, cmd, sizeof(cmd));
		pr_info("apuboot: idle command %#x, reply %d\n", cmd[0], ret);
		return cmd[0] == IDLE_POWER_DOWN;
	}
	pr_info("apuboot: message %u, length %u, %*ph\n", h.id, h.len, (int)min(h.len, 32U), d);
	return 0;
}

static int run(void)
{
	unsigned long end;
	u32 v;
	int ret;

	smc(APUSYS_CONTROL, OP_PWR_RCX, 0);
	smc(APUSYS_CONTROL, OP_PWR_RCX, 1);
	ret = readl_poll_timeout(rpc + RPC_PWR_RDY, v, v & 1, 50, 10000) ?:
	      readl_poll_timeout(rpc + RPC_STATUS_1, v, v & BIT(13), 50, 10000) ?:
	      readl_poll_timeout(rpc + RPC_PWR_ACK, v, v & 3, 50, 10000);
	if (ret)
		return ret;
	smc(APUSYS_CONTROL, OP_PWR_RCX, 2);
	writel(~0, mbox + PWR_D_ACX_LIMIT);
	writel(~0, mbox + PWR_ACX0_LIMIT);
	writel(0, mbox + PWR_DRV_CFG);
	mmu_init(0);
	mmu_init(1);
	writel(IOVA_CONFIG, mbox + MBOX_CONFIG_ADDR);
	writel(~8U, mbox + MBOX_IN_MASK);
	writel(readl(mbox + MBOX_OUT_IRQ), mbox + MBOX_OUT_IRQ);
	if (!start)
		return 0;

	if (smc(APUSYS_CONTROL, OP_DEVAPC_INIT, 0) < 0 || smc(APUSYS_CONTROL, OP_SETUP_APUMMU, 0) < 0 ||
	    smc(APUSYS_CONTROL, OP_RV_RESET, 0) < 0 || smc(APUSYS_CONTROL, OP_RV_SETUP_BOOT, 0) < 0 ||
	    smc(APUSYS_CONTROL, OP_RV_START, 0) < 0)
		pr_info("apuboot: a firmware call failed, wait all the same\n");

	end = jiffies + 10 * HZ;
	ret = 0;
	while (!ret && time_before(jiffies, end)) {
		if ((readl(mbox + MBOX_OUT_IRQ) & 0xf) == 0xf)
			ret = serve();
		else
			usleep_range(50, 100);
	}
	if (!ret) {
		mmu_show(0);
		mmu_show(1);
		return -ETIMEDOUT;
	}
	ret = readl_poll_timeout(rpc + RPC_PWR_RDY, v, !(v & 1), 50, 500000) ?:
	      readl_poll_timeout(rpc + RPC_STATUS, v, v & 1, 50, 10000);
	pr_info("apuboot: power off: %d, RPC %08x %08x\n", ret, readl(rpc + RPC_STATUS), readl(rpc + RPC_STATUS_1));
	return are_answers() ? 0 : -EIO;
}

static int result = -EINPROGRESS;
module_param(result, int, 0444);
MODULE_PARM_DESC(result, "0: the APU answers the SPM");

static int __init apuboot_init(void)
{
	int ret;

	spm = ioremap(0x1c001000, 0x1000);
	rpc = ioremap(0x190f0000, 0x1000);
	mbox = ioremap(0x190e1000, 0x1000);
	mmu[0] = ioremap(0x19010000, 0x1000);
	mmu[1] = ioremap(0x19015000, 0x1000);
	if (!spm || !rpc || !mbox || !mmu[0] || !mmu[1])
		return -ENOMEM;
	pdev = platform_device_register_simple("apuboot", PLATFORM_DEVID_AUTO, NULL, 0);
	if (IS_ERR(pdev))
		return PTR_ERR(pdev);
	if (are_answers()) {
		pr_info("apuboot: started before\n");
		ret = -EALREADY;
	} else {
		ret = buffers();
	}
	if (ret) {	/* the APU knows no buffer yet */
		platform_device_unregister(pdev);
		return ret;
	}
	result = run();
	pr_info("apuboot: result %d\n", result);
	return 0;	/* stays, also after a failure: the APU can still use the buffers */
}
module_init(apuboot_init);
MODULE_DESCRIPTION("TB375FC: start the APU one time, so that INFRA can go off in a sleep");
MODULE_LICENSE("GPL");
