// SPDX-License-Identifier: GPL-2.0-only
/*
 * Read-only view of the MT6897 power controller (SPM) and hardware voter, now and
 * at the last point of the last system sleep. Reads registers and sends only GET
 * requests to the firmware.
 */
#include <linux/arm-smccc.h>
#include <linux/cpu_pm.h>
#include <linux/cpumask.h>
#include <linux/debugfs.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/pm.h>
#include <linux/seq_file.h>
#include <linux/timekeeping.h>

#define LPM_CONTROL	0xc2000507
#define DBG_GET(uid)	(0xda010000 | (uid))

static const u16 spm_regs[] = {
	0x110, 0x600, 0x608, 0x618, 0x61c, 0x620, 0x624, 0x628, 0x62c, 0x630, 0x634, 0x638, 0x63c, 0x640, 0x800, 0x818,
	0x81c, 0x820, 0x824, 0x828, 0x82c, 0x830, 0x834, 0x838, 0x83c, 0x840, 0x844, 0x848,
	0x84c, 0x850, 0x854, 0x858, 0x85c, 0x860, 0x864, 0x868, 0x86c, 0x870, 0x874, 0x878,
	0x978, 0x97c, 0xfb0, 0xfb4, 0xfb8, 0xfbc,
};
static const u16 hwv_regs[] = {
	0x190, 0x198, 0xf90, 0xf98, 0x1400, 0x1404, 0x140c, 0x1410, 0x1414, 0x141c, 0x1464, 0x1468, 0x146c, 0x1470,
};
/* SRCLKEN_RC (0x1c00d000): sub-ID req/ack at 0x114 + 4*id (0 suspend, 6 GPS, 7 BT, 8 Wi-Fi, 9 CONN, 13 UFS) */
static const u16 rc_regs[] = { 0x114, 0x12c, 0x130, 0x134, 0x138, 0x148 };
/* DVFSRC (0x1c00f000): SW_REQ (+0x18), VCORE (+0x80), LEVEL (+0x5f0) */
static const u16 dvfsrc_regs[] = { 0x018, 0x080, 0x5f0 };

static bool extra;
module_param(extra, bool, 0644);
MODULE_PARM_DESC(extra, "Also read SRCLKEN_RC and DVFSRC status registers (default: off)");

struct snap {
	u64 ns;
	u32 spm[ARRAY_SIZE(spm_regs)], hwv[ARRAY_SIZE(hwv_regs)];
	u32 rc[ARRAY_SIZE(rc_regs)], dvfsrc[ARRAY_SIZE(dvfsrc_regs)];
	bool has_extra;
	u64 stat[2][3][2], usage[10], hwcg[6][3][2], peri[5][2], raw[2];
};
static struct snap now, before, last, after;
static void __iomem *spm, *hwv, *srclken_rc, *dvfsrc;
static struct platform_device *pdev;
static u64 last_get;

static u64 get(u32 uid, u64 a, u64 b)
{
	struct arm_smccc_res r;

	arm_smccc_smc(LPM_CONTROL, DBG_GET(uid), 4, a, b, 0, 0, 0, &r);
	return r.a0;
}

static void take(struct snap *s)
{
	int i, j, k;

	s->ns = ktime_get_mono_fast_ns();
	for (i = 0; i < ARRAY_SIZE(spm_regs); i++)
		s->spm[i] = readl_relaxed(spm + spm_regs[i]);
	for (i = 0; i < ARRAY_SIZE(hwv_regs); i++)
		s->hwv[i] = readl_relaxed(hwv + hwv_regs[i]);
	s->has_extra = READ_ONCE(extra) && srclken_rc && dvfsrc;
	if (s->has_extra) {
		for (i = 0; i < ARRAY_SIZE(rc_regs); i++)
			s->rc[i] = readl_relaxed(srclken_rc + rc_regs[i]);
		for (i = 0; i < ARRAY_SIZE(dvfsrc_regs); i++)
			s->dvfsrc[i] = readl_relaxed(dvfsrc + dvfsrc_regs[i]);
	}
	for (i = 0; i < 2; i++)			/* idle, suspend */
		for (j = 0; j < 3; j++)		/* AP, 26M, VCORE */
			for (k = 0; k < 2; k++)	/* count, 32 kHz ticks */
				s->stat[i][j][k] = get(42 + i, j, k);
	for (i = 0; i < 9; i++)
		s->usage[i] = get(13, i, 0);
	for (i = 0; i < 6; i++)			/* dram, vrf18, infra, pmic, 26m, vcore */
		for (j = 0; j < 3; j++)		/* power domains 0-31, 32-63, unknown */
			for (k = 0; k < 2; k++)	/* on, blocks the resource */
				s->hwcg[i][j][k] = get(27 + k, i, j);
	for (i = 0; i < 5; i++)			/* 26m and pmic, infra, syspll, apsrc and emi, ddren */
		for (k = 0; k < 2; k++)
			s->peri[i][k] = get(37 + k, i, 0);
	for (i = 0; i < 2; i++)			/* PERICG0, PERICG1: 1 is on */
		s->raw[i] = get(41, 0, 32 + i);
}

static void show(struct seq_file *m, const char *name, const struct snap *s)
{
	int i, j;

	seq_printf(m, "[%s] ns %llu\n", name, s->ns);
	for (i = 0; i < ARRAY_SIZE(spm_regs); i++)
		seq_printf(m, "spm %03x %08x\n", spm_regs[i], s->spm[i]);
	for (i = 0; i < ARRAY_SIZE(hwv_regs); i++)
		seq_printf(m, "hwv %04x %08x\n", hwv_regs[i], s->hwv[i]);
	if (s->has_extra) {
		for (i = 0; i < ARRAY_SIZE(rc_regs); i++)
			seq_printf(m, "rc %03x %08x\n", rc_regs[i], s->rc[i]);
		for (i = 0; i < ARRAY_SIZE(dvfsrc_regs); i++)
			seq_printf(m, "dvfsrc %03x %08x\n", dvfsrc_regs[i], s->dvfsrc[i]);
	}
	for (i = 0; i < 2; i++)
		for (j = 0; j < 3; j++)
			seq_printf(m, "stat %s %s %lld %lld\n", i ? "suspend" : "idle",
				   (const char *[]){ "ap", "26m", "vcore" }[j], s->stat[i][j][0], s->stat[i][j][1]);
	for (i = 0; i < 9; i++)
		seq_printf(m, "usage %d %llx\n", i, s->usage[i]);
	for (i = 0; i < 6; i++)
		for (j = 0; j < 3; j++)
			seq_printf(m, "hwcg %d %d %llx/%llx\n", i, j, s->hwcg[i][j][0], s->hwcg[i][j][1]);
	for (i = 0; i < 5; i++)
		seq_printf(m, "peri %d %llx/%llx\n", i, s->peri[i][0], s->peri[i][1]);
	seq_printf(m, "pericg %llx %llx\n", s->raw[0], s->raw[1]);
}

static int state_show(struct seq_file *m, void *v)
{
	take(&now);
	show(m, "now", &now);
	show(m, "asleep", &before);
	show(m, "last", &last);
	show(m, "awake", &after);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(state);

static ssize_t get_write(struct file *f, const char __user *u, size_t n, loff_t *p)
{
	char b[64] = "";
	u32 uid;
	long long a1, a2;

	if (n >= sizeof(b) || copy_from_user(b, u, n))
		return -EINVAL;
	if (sscanf(b, "%u %lli %lli", &uid, &a1, &a2) != 3 || uid > 47)
		return -EINVAL;
	last_get = get(uid, a1, a2);
	return n;
}

static int get_show(struct seq_file *m, void *v)
{
	seq_printf(m, "0x%llx\n", last_get);
	return 0;
}

static int get_open(struct inode *i, struct file *f) { return single_open(f, get_show, NULL); }
static const struct file_operations get_fops = {
	.owner = THIS_MODULE, .open = get_open, .read = seq_read, .write = get_write,
	.llseek = seq_lseek, .release = single_release,
};

/*
 * The driver callback below comes before the power domains go off. So look again when the
 * last CPU goes to sleep. Syscore operations do not run in s2idle. SYSTEM_SUSPEND is set
 * only while the timekeeping is stopped, so the idle CPUs during the wake-up do not count.
 */
static struct cpumask cpus_in;
static int cpu_event(struct notifier_block *nb, unsigned long event, void *unused)
{
	if (event != CPU_PM_ENTER) {
		cpumask_clear_cpu(smp_processor_id(), &cpus_in);
		return NOTIFY_OK;
	}
	cpumask_set_cpu(smp_processor_id(), &cpus_in);
	if (system_state == SYSTEM_SUSPEND && cpumask_equal(&cpus_in, cpu_online_mask))
		take(&last);
	return NOTIFY_OK;
}
static struct notifier_block cpu_nb = { .notifier_call = cpu_event };

static int spmlog_suspend(struct device *d) { take(&before); return 0; }
static int spmlog_resume(struct device *d) { take(&after); return 0; }
static const struct dev_pm_ops pm = { .suspend_noirq = spmlog_suspend, .resume_noirq = spmlog_resume };
static struct platform_driver drv = { .driver = { .name = "spmlog", .pm = &pm } };
static int spmlog_probe(struct platform_device *d) { return 0; }
static struct dentry *dir;

static int __init spmlog_init(void)
{
	int ret;

	spm = ioremap(0x1c001000, 0x1000);
	hwv = ioremap(0x10320000, 0x2000);
	srclken_rc = ioremap(0x1c00d000, 0x1000);
	dvfsrc = ioremap(0x1c00f000, 0x1000);
	if (!spm || !hwv) {
		ret = -ENOMEM;
		goto err_unmap;
	}
	drv.probe = spmlog_probe;
	ret = platform_driver_register(&drv);
	if (ret)
		goto err_unmap;
	cpu_pm_register_notifier(&cpu_nb);
	pdev = platform_device_register_simple("spmlog", -1, NULL, 0);
	dir = debugfs_create_dir("spmlog", NULL);
	debugfs_create_file("state", 0400, dir, NULL, &state_fops);
	debugfs_create_file("get", 0600, dir, NULL, &get_fops);
	return 0;

err_unmap:
	if (dvfsrc)
		iounmap(dvfsrc);
	if (srclken_rc)
		iounmap(srclken_rc);
	if (hwv)
		iounmap(hwv);
	if (spm)
		iounmap(spm);
	return ret;
}

static void __exit spmlog_exit(void)
{
	debugfs_remove(dir);
	cpu_pm_unregister_notifier(&cpu_nb);
	platform_device_unregister(pdev);
	platform_driver_unregister(&drv);
	if (dvfsrc)
		iounmap(dvfsrc);
	if (srclken_rc)
		iounmap(srclken_rc);
	iounmap(spm);
	iounmap(hwv);
}
module_init(spmlog_init);
module_exit(spmlog_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MT6897 power controller log");
