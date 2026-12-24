// SPDX-License-Identifier: GPL-2.0-only
/*
 * Test module: hold single SPM resources on during a sleep, with the debug requests of the MT6897
 * firmware (stock: /proc/mtk_lpm/spm/spm_resource_req, suspend_ctrl and /proc/mtk_lpm/peri_req).
 * Finds which resource does not come back after a deep sleep. A restart undoes everything.
 *
 * echo "peri <0..4> <bits>" > /sys/kernel/debug/lpmset	peripherals that may hold a resource on: 0 26m_pmic_vcore,
 *							1 infra, 2 syspll, 3 apsrc_emi, 4 ddren. The default is 0x7fffd
 * echo "res <mask>"	request resources (0 releases them). Without effect on the TB375FC: no user shows up
 * echo "flagset <v>" / "flagclr <v>"			pcm_flags bits of the suspend state, on top of the default
 * echo "rcbt <0..7>"	clock request mode of Bluetooth in SRCLKEN_RC (bits 5:3 of 0x1c00d03c): 0 hardware
 *			(stock), 1 no request. The entry is shared with PCIe and asks for the clock in modes 0, 2 and 3
 *
 * trace=<n>: print the next n CPU entries and exits of a system sleep. With console_suspend off they
 * reach the pstore console, also when the tablet does not come back.
 */
#include <linux/arm-smccc.h>
#include <linux/cpu_pm.h>
#include <linux/debugfs.h>
#include <linux/io.h>
#include <linux/irqchip/arm-gic-v3.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/uaccess.h>

#define LPM_CONTROL	0xc2000507
#define DBG_ID(uid)	(0xda010000 | (uid))
#define SUSPEND_PWR_CTRL	2
#define RES_REQ			12
#define RES_USAGE		13
#define PERI_STATUS		37
#define PERI_SETTING		38
#define PERI_BITS		0x7fffd
#define ACT_SET	1
#define ACT_CLR	2
#define ACT_GET	4

#define RC_CFG(id)	(0x20 + 4 * (id))
#define RC_STA(id)	(0x114 + 4 * (id))
#define RC_BT		7
static void __iomem *spm, *rc;

static u64 smc(u32 uid, u32 act, u64 a, u64 b)
{
	struct arm_smccc_res r;

	arm_smccc_smc(LPM_CONTROL, DBG_ID(uid), act, a, b, 0, 0, 0, &r);
	return r.a0;
}

static ssize_t lpmset_write(struct file *f, const char __user *u, size_t n, loff_t *p)
{
	char b[64] = "", cmd[16];
	unsigned int v, w = 0;
	int args;
	u64 r;

	if (n >= sizeof(b) || copy_from_user(b, u, n))
		return -EINVAL;
	args = sscanf(b, "%15s %i %i", cmd, &v, &w);
	if (args < 2)
		return -EINVAL;
	if (!strcmp(cmd, "res"))
		r = v ? smc(RES_REQ, ACT_SET, 0, v) : smc(RES_REQ, ACT_CLR, 0, 0);
	else if (!strcmp(cmd, "flagset"))
		r = smc(SUSPEND_PWR_CTRL, ACT_SET, 2, v);
	else if (!strcmp(cmd, "flagclr"))
		r = smc(SUSPEND_PWR_CTRL, ACT_SET, 3, v);
	else if (!strcmp(cmd, "peri") && args == 3 && v < 5 && !(w & ~PERI_BITS)) {
		r = smc(PERI_SETTING, ACT_CLR, (u64)v << 32, PERI_BITS & ~w);
		r |= smc(PERI_SETTING, ACT_SET, (u64)v << 32, w);
	} else if (!strcmp(cmd, "rcbt") && v < 8) {
		u32 old = readl(rc + RC_CFG(RC_BT));

		writel((old & ~0x38) | v << 3, rc + RC_CFG(RC_BT));
		r = readl(rc + RC_CFG(RC_BT));
		pr_info("lpmset: RC 7 %08x -> %08llx\n", old, r);
	} else
		return -EINVAL;
	pr_info("lpmset: %s %#x %#x: firmware says %lld\n", cmd, v, w, (s64)r);
	return n;
}

static int lpmset_show(struct seq_file *m, void *v)
{
	int i;

	for (i = 0; i < 9; i++)
		seq_printf(m, "res %d users %#llx\n", i, smc(RES_USAGE, ACT_GET, i, 0));
	for (i = 0; i < 5; i++)
		seq_printf(m, "peri %d on %#llx may hold %#llx\n", i, smc(PERI_STATUS, ACT_GET, i, 0),
			   smc(PERI_SETTING, ACT_GET, i, 0));
	for (i = 0; i < 4; i++)
		seq_printf(m, "pcm_flags[%d] %#llx\n", i, smc(SUSPEND_PWR_CTRL, ACT_GET, i, 0));
	for (i = 0; i < 14; i++)
		seq_printf(m, "rc %d cfg %08x sta %08x\n", i, readl(rc + RC_CFG(i)), readl(rc + RC_STA(i)));
	return 0;
}

static int lpmset_open(struct inode *i, struct file *f) { return single_open(f, lpmset_show, NULL); }
static const struct file_operations fops = {
	.owner = THIS_MODULE, .open = lpmset_open, .read = seq_read, .write = lpmset_write,
	.llseek = seq_lseek, .release = single_release,
};
static struct dentry *file;

static int trace;
module_param(trace, int, 0644);
MODULE_PARM_DESC(trace, "CPU entries and exits to print in the next sleep (default: 0)");

static int cpu_event(struct notifier_block *nb, unsigned long event, void *unused)
{
	if (system_state != SYSTEM_SUSPEND || READ_ONCE(trace) <= 0)
		return NOTIFY_OK;
	WRITE_ONCE(trace, trace - 1);
	/* hppir: the interrupt that waits, 1023 is none */
	pr_info("lpmset: cpu%d %s, waiting interrupt %llu, spm 800 %08x 978 %08x 97c %08x\n", smp_processor_id(),
		event == CPU_PM_ENTER ? "in" : event == CPU_PM_EXIT ? "out" : "refused",
		read_sysreg_s(SYS_ICC_HPPIR1_EL1), readl_relaxed(spm + 0x800),
		readl_relaxed(spm + 0x978), readl_relaxed(spm + 0x97c));
	return NOTIFY_OK;
}
static struct notifier_block cpu_nb = { .notifier_call = cpu_event };

static int __init lpmset_init(void)
{
	if (!of_machine_is_compatible("mediatek,mt6897"))
		return -ENODEV;
	spm = ioremap(0x1c001000, 0x1000);
	rc = ioremap(0x1c00d000, 0x1000);
	if (!spm || !rc) {
		if (spm)
			iounmap(spm);
		if (rc)
			iounmap(rc);
		return -ENOMEM;
	}
	cpu_pm_register_notifier(&cpu_nb);
	file = debugfs_create_file("lpmset", 0600, NULL, NULL, &fops);
	return 0;
}

static void __exit lpmset_exit(void)
{
	debugfs_remove(file);
	cpu_pm_unregister_notifier(&cpu_nb);
	iounmap(spm);
	iounmap(rc);
	smc(RES_REQ, ACT_CLR, 0, 0);
}
module_init(lpmset_init);
module_exit(lpmset_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MT6897 SPM resource requests for sleep tests");
