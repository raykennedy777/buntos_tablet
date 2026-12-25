// SPDX-License-Identifier: GPL-2.0-only
/*
 * Read-only: what a change of the memory level leaves behind on the MT6897, in DVFSRC (the block that chooses the level),
 * in the power controller (SPM) and in the memory controller. For patches 0375 and 0410 (mtk_dvfsrc.scale).
 *
 *   /sys/kernel/debug/dvfsstate/save	write anything: keep the registers of this moment
 *   /sys/kernel/debug/dvfsstate/diff	the kept value, the value now, and "DIFFERENT"
 *
 * dram=1 also reads one status word per memory channel, as the memory driver of the stock kernel does.
 * Voltages are different per chip, so they show only as "same" or "DIFFERENT".
 */
#include <linux/debugfs.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/seq_file.h>

#define VOLT	BIT(0)	/* never show the value */
#define MOVES	BIT(1)	/* changes by itself all the time, so a difference means nothing */
#define DRAM	BIT(2)	/* only with dram=1 */

enum { B_DVFSRC, B_SPM, B_DRAM0, B_DRAM1, B_DRAM2, B_DRAM3, BLOCKS };
static const phys_addr_t phys[BLOCKS] = {
	0x1c00f000, 0x1c001000, 0x10238000, 0x10248000, 0x10258000, 0x10268000,
};

static const struct {
	const char *name;
	u16 from, to;
	u8 block, flags;
} regs[] = {
	{ "BASIC_CONTROL", 0x000, 0x000, B_DVFSRC },
	{ "SW_REQ", 0x010, 0x02c, B_DVFSRC },
	{ "VCORE", 0x080, 0x080, B_DVFSRC },
	{ "MD_TURBO", 0x0e0, 0x0e0, B_DVFSRC },
	{ "SW_BW", 0x1dc, 0x20c, B_DVFSRC },
	{ "RSRV_4", 0x290, 0x290, B_DVFSRC },
	{ "DEBUG_STA", 0x29c, 0x2ac, B_DVFSRC, MOVES },
	{ "RECORD_LAST", 0x3ac, 0x3ac, B_DVFSRC, MOVES },
	{ "LEVEL", 0x5f0, 0x5f0, B_DVFSRC },
	{ "AVS_RETRY", 0x5f4, 0x5f4, B_DVFSRC },
	{ "PWRAP_CMD", 0x310, 0x38c, B_SPM, VOLT },
	{ "DVFSRC_EVENT", 0x390, 0x390, B_SPM, MOVES },
	{ "FORCE_DVFS", 0x394, 0x394, B_SPM },
	{ "SPM_DVFS_STA", 0x398, 0x398, B_SPM },
	{ "DVS_DFS_LEVEL", 0x39c, 0x39c, B_SPM },
	{ "SPM_DVFS_LEVEL", 0x3a0, 0x3a0, B_SPM },
	{ "SPM_DVFS_OPP", 0x3a4, 0x3a4, B_SPM },
	{ "SPM_DVFS_CON", 0x3ac, 0x3ac, B_SPM },
	{ "RSV_PLL_CON", 0x420, 0x420, B_SPM },
	{ "SW_FLAG_0", 0x600, 0x600, B_SPM },
	{ "SW_FLAG_1", 0x608, 0x608, B_SPM },
	{ "SW_RSV_0_2", 0x610, 0x618, B_SPM },
	{ "SW_RSV_3", 0x61c, 0x61c, B_SPM, VOLT },
	{ "SW_RSV_4_8", 0x620, 0x630, B_SPM },
	{ "LATCH_SPARE_4", 0x988, 0x988, B_SPM },
	/* PLL: bit 21, register bank: bits 15:14 */
	{ "DRAM_PLL_CH0", 0xe98, 0xe98, B_DRAM0, DRAM },
	{ "DRAM_PLL_CH1", 0xe98, 0xe98, B_DRAM1, DRAM },
	{ "DRAM_PLL_CH2", 0xe98, 0xe98, B_DRAM2, DRAM },
	{ "DRAM_PLL_CH3", 0xe98, 0xe98, B_DRAM3, DRAM },
};

static bool dram;
module_param(dram, bool, 0444);
MODULE_PARM_DESC(dram, "Also read the PLL and the register bank of the memory controller (default: off)");

static void __iomem *base[BLOCKS];
static DEFINE_MUTEX(lock);
static u32 saved[96], now[96];
static bool have;

static int take(u32 *v)
{
	int i, n = 0;
	u32 r;

	for (i = 0; i < ARRAY_SIZE(regs); i++)
		for (r = regs[i].from; r <= regs[i].to && n < ARRAY_SIZE(now); r += 4, n++)
			v[n] = regs[i].flags & DRAM && !dram ? 0 : readl(base[regs[i].block] + r);
	return n;
}

static int diff_show(struct seq_file *m, void *unused)
{
	int i, n = 0, count = 0;
	u32 r;

	guard(mutex)(&lock);
	if (!have) {
		seq_puts(m, "nothing kept yet: write to save first\n");
		return 0;
	}
	take(now);
	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		for (r = regs[i].from; r <= regs[i].to && n < ARRAY_SIZE(now); r += 4, n++) {
			bool other = saved[n] != now[n];

			if (regs[i].flags & DRAM && !dram)
				continue;
			count += other && !(regs[i].flags & MOVES);
			seq_printf(m, "%-6s %03x %-14s ", regs[i].block == B_DVFSRC ? "dvfsrc" :
				   regs[i].block == B_SPM ? "spm" : "dram", r, regs[i].name);
			if (regs[i].flags & VOLT)
				seq_printf(m, "%s\n", other ? "DIFFERENT" : "same");
			else
				seq_printf(m, "%08x %08x%s\n", saved[n], now[n], !other ? "" :
					   regs[i].flags & MOVES ? " (moves)" : " DIFFERENT");
		}
	}
	seq_printf(m, "%d different\n", count);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(diff);

static ssize_t save_write(struct file *f, const char __user *u, size_t n, loff_t *p)
{
	guard(mutex)(&lock);
	take(saved);
	have = true;
	return n;
}
static const struct file_operations save_fops = { .owner = THIS_MODULE, .open = simple_open, .write = save_write };

static struct dentry *dir;

static void unmap(void)
{
	int i;

	for (i = 0; i < BLOCKS; i++)
		if (base[i])
			iounmap(base[i]);
}

static int __init dvfsstate_init(void)
{
	int i;

	for (i = 0; i < (dram ? BLOCKS : B_DRAM0); i++) {
		base[i] = ioremap(phys[i], SZ_4K);
		if (!base[i]) {
			unmap();
			return -ENOMEM;
		}
	}
	dir = debugfs_create_dir("dvfsstate", NULL);
	debugfs_create_file("save", 0200, dir, NULL, &save_fops);
	debugfs_create_file("diff", 0400, dir, NULL, &diff_fops);
	return 0;
}

static void __exit dvfsstate_exit(void)
{
	debugfs_remove(dir);
	unmap();
}
module_init(dvfsstate_init);
module_exit(dvfsstate_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MT6897 memory level state, read-only");
