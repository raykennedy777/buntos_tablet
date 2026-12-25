// SPDX-License-Identifier: GPL-2.0-only
/*
 * dvfsstep: which changes of the memory level swap the PLL bank of the memory
 * controller? For research on patch 0410 (docs/research/mt6897-memory-scale-sleep.md).
 *
 * Writes one field of one register: the memory level request of Linux (DVFSRC
 * + 0x18, bits 15:12), and only to levels 4 to 8. Each is a level that scaling
 * uses with the screens on. It puts the old value back at the end.
 *
 * Before: "scale" 2 with scale_dram=4 and scale_cpu=0, so that nothing else asks.
 *   insmod dvfsstep.ko seq=8,7,6,8	steps in this order, with each word on the way
 *   insmod dvfsstep.ko pairs=3		all pairs, this number of times
 *   insmod dvfsstep.ko boot=1		who changes DVFSRC + 0x10? Writes 0x7000 and 0 there, as the driver does
 * It does its work in insmod and does not stay (error -ENODATA is the good end).
 */
#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/ktime.h>
#include <linux/module.h>

#define DVFSRC		0x1c00f000
#define SW_REQ_BOOT	0x10
#define SW_REQ		0x18
#define SW_BW_INIT	0x200
#define LEVEL		0x5f0
#define DRAM		0x10238000
#define DRAM_PLL	0xe98
#define WORD_MASK	(BIT(25) | BIT(23) | GENMASK(22, 19) | GENMASK(15, 14) | GENMASK(11, 8))
#define BANK2		BIT(23)

static int seq[32];
static int nseq;
module_param_array(seq, int, &nseq, 0);
static int pairs;
module_param(pairs, int, 0);
static int boot;
module_param(boot, int, 0);
static int wait_us = 3000;
module_param(wait_us, int, 0);

static void __iomem *dvfsrc, *dram;

static u32 word(void)
{
	return readl(dram + DRAM_PLL) & WORD_MASK;
}

/* Writes a level and records the different words until wait_us is over. Returns the last word */
static u32 step(int level, char *buf, size_t size)
{
	u32 val = readl(dvfsrc + SW_REQ), last = word(), now;
	ktime_t start = ktime_get();
	int len = 0, n = 0;

	buf[0] = 0;
	val = (val & ~GENMASK(15, 12)) | level << 12;
	writel(val, dvfsrc + SW_REQ);
	while (ktime_us_delta(ktime_get(), start) < wait_us) {
		now = word();
		if (now != last && n++ < 8)
			len += scnprintf(buf + len, size - len, " %lld:%08x",
					 ktime_us_delta(ktime_get(), start), now);
		last = now;
		if (n > 8)
			usleep_range(20, 40);
	}
	return last;
}

/* Shows each new value of SW_REQ_BOOT for 30 ms after a write to it (val) or a new level */
static void watch_boot(int level, int val)
{
	u32 req = readl(dvfsrc + SW_REQ), last, now;
	ktime_t start = ktime_get();
	char buf[200];
	int len = 0, n = 0;

	if (level)
		writel((req & ~GENMASK(15, 12)) | level << 12, dvfsrc + SW_REQ);
	if (val >= 0)
		writel(val, dvfsrc + SW_REQ_BOOT);
	last = readl(dvfsrc + SW_REQ_BOOT);
	len = scnprintf(buf, sizeof(buf), " 0:%#x", last);
	while (ktime_us_delta(ktime_get(), start) < 30000) {
		now = readl(dvfsrc + SW_REQ_BOOT);
		if (now != last && n++ < 8)
			len += scnprintf(buf + len, sizeof(buf) - len, " %lld:%#x",
					 ktime_us_delta(ktime_get(), start), now);
		last = now;
		usleep_range(5, 10);
	}
	pr_info("dvfsstep: level %d, write %#x: SW_REQ_BOOT%s, level now %#x\n", level, val, buf,
		readl(dvfsrc + LEVEL));
}

static int __init dvfsstep_init(void)
{
	char buf[256];
	u32 old, a, b;
	int i, j, r, ret = -ENODATA;

	for (i = 0; i < nseq; i++)
		if (seq[i] < 4 || seq[i] > 8)
			return -EINVAL;
	wait_us = clamp(wait_us, 500, 20000);
	pairs = clamp(pairs, 0, 10);
	dvfsrc = ioremap(DVFSRC, 0x1000);
	dram = ioremap(DRAM, 0x1000);
	if (!dvfsrc || !dram) {
		ret = -ENOMEM;
		goto unmap;
	}
	old = readl(dvfsrc + SW_REQ);
	/* Our requests must count: the init request away, and level 4 or more as the floor */
	if (readl(dvfsrc + SW_BW_INIT) || FIELD_GET(GENMASK(15, 12), old) < 4) {
		pr_err("dvfsstep: scaling is off, or its floor is below 4\n");
		ret = -EBUSY;
		goto unmap;
	}

	for (i = 0; i < nseq; i++) {
		b = step(seq[i], buf, sizeof(buf));
		pr_info("dvfsstep: to %d: bank %d word %08x hw %08x way%s\n", seq[i],
			b & BANK2 ? 2 : 1, b, readl(dvfsrc + LEVEL), buf);
	}
	for (i = 4; i <= 8 && pairs; i++) {
		for (j = 4; j <= 8; j++) {
			int swaps = 0, lvl = 0;

			if (i == j)
				continue;
			for (r = 0; r < pairs; r++) {
				a = step(i, buf, sizeof(buf));
				b = step(j, buf, sizeof(buf));
				swaps += !!((a ^ b) & BANK2);
				lvl += 9 - FIELD_GET(GENMASK(11, 8), b) == j;
			}
			pr_info("dvfsstep: %d to %d: swaps %d of %d, level right %d, last way%s\n",
				i, j, swaps, pairs, lvl, buf);
			cond_resched();
		}
	}
	if (boot) {
		u32 before = readl(dvfsrc + SW_REQ_BOOT);

		watch_boot(0, -1);
		watch_boot(0, 0);
		watch_boot(8, -1);
		watch_boot(0, 0x7000);
		watch_boot(0, 0);
		watch_boot(0, 0x7000);
		watch_boot(4, -1);
		watch_boot(0, 0x7000);
		watch_boot(0, 0);
		writel(before, dvfsrc + SW_REQ_BOOT);
	}
	writel(old, dvfsrc + SW_REQ);
unmap:
	if (dram)
		iounmap(dram);
	if (dvfsrc)
		iounmap(dvfsrc);
	return ret;
}
module_init(dvfsstep_init);

MODULE_DESCRIPTION("MT6897: which memory level changes swap the PLL bank");
MODULE_LICENSE("GPL");
