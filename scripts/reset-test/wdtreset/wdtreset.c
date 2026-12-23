// SPDX-License-Identifier: GPL-2.0-only
/*
 * wdtreset: a test module for the restart hang of the TB375FC (docs/issues/kernel.md).
 * Linux restarts through PSCI (priority 129) before mtk_wdt (128). This handler comes first and
 * asks the watchdog for the reset, with the same two writes as mtk_wdt_restart(). It writes
 * nothing before a restart. If no reset comes in one second, the usual handlers follow.
 */
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/reboot.h>

#define WDT_MODE		0x00
#define WDT_MODE_IRQ_EN		BIT(3)
#define WDT_MODE_KEY		0x22000000
#define WDT_SWRST		0x14
#define WDT_SWRST_KEY		0x1209

static void __iomem *base;

static int wdtreset_restart(struct notifier_block *nb, unsigned long action, void *data)
{
	u32 mode = readl(base + WDT_MODE);
	int i;

	pr_emerg("wdtreset: mode %#x, reset through the watchdog\n", mode);
	writel((mode & ~WDT_MODE_IRQ_EN) | WDT_MODE_KEY, base + WDT_MODE);
	for (i = 0; i < 200; i++) {
		writel(WDT_SWRST_KEY, base + WDT_SWRST);
		mdelay(5);
	}
	pr_emerg("wdtreset: no reset, on to PSCI\n");
	return NOTIFY_DONE;
}

static struct notifier_block wdtreset_nb = {
	.notifier_call = wdtreset_restart,
	.priority = 200,
};

static int __init wdtreset_init(void)
{
	struct device_node *np;
	int ret;

	if (!of_machine_is_compatible("mediatek,mt6897"))
		return -ENODEV;
	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6897-wdt");
	if (!np)
		return -ENODEV;
	base = of_iomap(np, 0);
	of_node_put(np);
	if (!base)
		return -ENOMEM;
	ret = register_restart_handler(&wdtreset_nb);
	if (ret) {
		iounmap(base);
		return ret;
	}
	pr_info("wdtreset: ready, mode %#x\n", readl(base + WDT_MODE));
	return 0;
}

static void __exit wdtreset_exit(void)
{
	unregister_restart_handler(&wdtreset_nb);
	iounmap(base);
}

module_init(wdtreset_init);
module_exit(wdtreset_exit);
MODULE_DESCRIPTION("Restart the TB375FC through its watchdog (test)");
MODULE_LICENSE("GPL");
