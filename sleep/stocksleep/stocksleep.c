// SPDX-License-Identifier: GPL-2.0-only
/*
 * Test module: enter system sleep on the MT6897 the way the stock kernel does.
 * It changes only s2idle, not the normal idle states. A restart undoes everything.
 *
 * stage=1  tell the firmware on each CPU that this is a system sleep, same idle state
 * stage=2  and set up the SPM interrupt and hold the common SODI state off, as stock
 * stage=3  and ask for the stock sleep state 0x020180ff instead of cluster-off
 *
 * Load it with the highest stage to test. Then /sys/module/stocksleep/parameters/stage
 * can go down, to 0 for the kernel's own way, and up again without a restart.
 *
 * Stage 3 needs psci_enter=0x<address of psci_cpu_suspend_enter in /proc/kallsyms>,
 * which the kernel does not export.
 */
#include <linux/arm-smccc.h>
#include <linux/cpu_pm.h>
#include <linux/cpuidle.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/irqdomain.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/suspend.h>
#include <asm/arch_timer.h>

#define LPM_CONTROL		0xc2000507
#define LPM_ID(user, uid)	(0xda000000 | (user) << 16 | (uid))
#define SODI5_CTRL		LPM_ID(1, 45)
#define SET_PENDING_IRQ_INIT	LPM_ID(2, 5)
#define SUSPEND_SRC		LPM_ID(3, 6)
#define ACT_SET	1
#define ACT_CLR	2
#define ACT_GET	4
#define SPM_SPI	0x140	/* mediatek,sleep in the stock device tree */

static uint stage = 1;
module_param(stage, uint, 0644);
static uint loaded_stage, now;	/* now: fixed at the start of each sleep */
static uint state = 0x020180ff;
module_param(state, uint, 0444);
static ulong psci_enter;
module_param(psci_enter, ulong, 0400);

struct cpu_stat {
	struct cpuidle_state *st;
	int (*orig)(struct cpuidle_device *dev, struct cpuidle_driver *drv, int idx);
	u32 entries, refused;
	int last_error;
	u64 ticks, longest;
};
static DEFINE_PER_CPU(struct cpu_stat, stats);
static int spm_virq;
static unsigned long sodi;

static __always_inline unsigned long smc(u32 id, u32 act, u64 a, u64 b)
{
	struct arm_smccc_res r;

	arm_smccc_smc(LPM_CONTROL, id, act, a, b, 0, 0, 0, &r);
	return r.a0;
}

/* Interrupts are off, and RCU watches: the states carry CPUIDLE_FLAG_RCU_IDLE */
static int enter(struct cpuidle_device *dev, struct cpuidle_driver *drv, int idx)
{
	struct cpu_stat *s = this_cpu_ptr(&stats);
	int cpu = smp_processor_id(), ret = -1;
	u64 t = read_sysreg(cntvct_el0);

	if (now >= 1)
		smc(SUSPEND_SRC, ACT_SET, cpu, 0);
	if (now >= 3) {
		int (*fn)(u32) = (void *)psci_enter;

		ret = cpu_pm_enter();
		if (!ret) {
			ret = fn(state);
			cpu_pm_exit();
		}
		if (ret) {
			s->refused++;
			s->last_error = ret;
		} else {
			ret = idx;
		}
	}
	/* A refusal must not leave the CPU in a busy loop */
	if (now < 3 || ret < 0)
		ret = s->orig(dev, drv, idx);
	if (now >= 1)
		smc(SUSPEND_SRC, ACT_CLR, cpu, 0);

	t = read_sysreg(cntvct_el0) - t;
	s->entries++;
	s->ticks += t;
	s->longest = max(s->longest, t);
	return ret;
}

static void hook(void *unused)
{
	struct cpuidle_driver *drv = cpuidle_get_driver();
	struct cpu_stat *s = this_cpu_ptr(&stats);

	if (!drv || drv->state_count < 2)
		return;
	/* s2idle takes the deepest state. Each CPU has its own table */
	s->st = &drv->states[drv->state_count - 1];
	if (s->st->enter_s2idle == enter)
		return;
	s->orig = s->st->enter_s2idle;
	if (s->orig)
		s->st->enter_s2idle = enter;
}


static void set_sodi(unsigned long v)
{
	/* The firmware needs a pause before and after, see lpm_dbg_logger.c of stock */
	cpuidle_pause_and_lock();
	udelay(1500);
	smc(SODI5_CTRL, ACT_SET, v, 0);
	udelay(1500);
	cpuidle_resume_and_unlock();
}

static int pm_event(struct notifier_block *nb, unsigned long event, void *unused)
{
	u32 hz = arch_timer_get_cntfrq();
	int cpu;

	if (event == PM_SUSPEND_PREPARE) {
		for_each_possible_cpu(cpu) {
			struct cpu_stat *s = per_cpu_ptr(&stats, cpu);

			s->entries = s->refused = s->last_error = 0;
			s->ticks = s->longest = 0;
		}
		now = min(stage, loaded_stage);
		sodi = now >= 2 ? smc(SODI5_CTRL, ACT_GET, 0, 0) : 0;
		if (sodi == 1)
			set_sodi(0);
	} else if (event == PM_POST_SUSPEND) {
		if (sodi == 1)
			set_sodi(1);
		for_each_online_cpu(cpu) {
			struct cpu_stat *s = per_cpu_ptr(&stats, cpu);

			pr_info("stocksleep: cpu%d entries %u refused %u (%d) total %llu ms longest %llu ms\n",
				cpu, s->entries, s->refused, s->last_error,
				s->ticks * 1000 / hz, s->longest * 1000 / hz);
		}
		pr_info("stocksleep: stage %u state %#x sodi %ld\n", now, state, (long)sodi);
	}
	return NOTIFY_DONE;
}
static struct notifier_block pm_nb = { .notifier_call = pm_event };

static irqreturn_t spm_irq(int irq, void *unused) { return IRQ_HANDLED; }

static int setup_spm_irq(void)
{
	struct device_node *gic = of_find_compatible_node(NULL, NULL, "arm,gic-v3");
	struct irq_fwspec spec = {
		.param_count = 4, .param = { 0, SPM_SPI, IRQ_TYPE_LEVEL_HIGH, 0 },
	};
	unsigned long r;
	int ret;

	if (!gic)
		return -ENODEV;
	spec.fwnode = of_fwnode_handle(gic);
	spm_virq = irq_create_fwspec_mapping(&spec);
	of_node_put(gic);
	if (!spm_virq)
		return -EINVAL;
	ret = request_irq(spm_virq, spm_irq, 0, "stocksleep-spm", &stats);
	if (ret)
		return ret;
	ret = enable_irq_wake(spm_virq);
	if (ret)
		goto free;
	r = smc(SET_PENDING_IRQ_INIT, ACT_SET, irq_get_irq_data(spm_virq)->hwirq, 0);
	pr_info("stocksleep: SPM interrupt %lu, firmware says %ld\n",
		irq_get_irq_data(spm_virq)->hwirq, (long)r);
	if (!r)
		return 0;
	disable_irq_wake(spm_virq);
	ret = -EIO;
free:
	free_irq(spm_virq, &stats);
	return ret;
}

static int __init stocksleep_init(void)
{
	int cpu, ret;

	if (!of_machine_is_compatible("mediatek,mt6897") || !stage || stage > 3)
		return -EINVAL;
	if (stage >= 3) {
		char name[KSYM_SYMBOL_LEN];

		sprint_symbol(name, psci_enter);
		if (strncmp(name, "psci_cpu_suspend_enter+0x0/", 27)) {
			pr_err("stocksleep: psci_enter is %s\n", name);
			return -EINVAL;
		}
	}
	if (stage >= 2) {
		ret = setup_spm_irq();
		if (ret)
			return ret;
	}
	loaded_stage = stage;
	cpuidle_pause_and_lock();
	on_each_cpu(hook, NULL, 1);
	cpuidle_resume_and_unlock();
	for_each_online_cpu(cpu)
		if (!per_cpu(stats, cpu).orig)
			pr_warn("stocksleep: cpu%d has no s2idle state\n", cpu);
	register_pm_notifier(&pm_nb);
	pr_info("stocksleep: ready, stage %u\n", stage);
	/* The firmware keeps the interrupt number, so there is no unload: restart */
	__module_get(THIS_MODULE);
	return 0;
}
module_init(stocksleep_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MT6897 system sleep as in the stock kernel, for tests");
