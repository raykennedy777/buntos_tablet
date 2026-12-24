// SPDX-License-Identifier: GPL-2.0-only
/*
 * restartlog: a test module for the restart hang of the TB375FC
 * (docs/research/tb375fc-restart-hang.md). It does nothing until a normal restart. Then it writes one
 * line to the kernel log at each step, which ramoops keeps, and it ends a hang by itself:
 *
 *  - Linux still runs after "timeout" seconds: print the stack of the restart task, then panic. The
 *    panic restarts without the switch-off of the devices, the path that is known to work.
 *  - Linux is dead, or the reset does not come: the hardware watchdog resets after 31 s. BL31 makes this
 *    about 8 s when it gets the reset call. Linux stops the watchdog at a normal restart, so this
 *    module starts it again.
 *
 * With /sys/module/kernel/parameters/initcall_debug = Y, the last "shutdown" line names the device.
 * device_shutdown() also takes the lock of each device and waits for its runtime PM. A hang there has no
 * "shutdown" line, so the module finds that device through the list of the devices.
 */
#include <linux/console.h>
#include <linux/glob.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/panic.h>
#include <linux/platform_device.h>
#include <linux/printk.h>
#include <linux/reboot.h>
#include <linux/sched/debug.h>
#include <linux/sched/task.h>
#include <linux/slab.h>
#include <linux/syscore_ops.h>
#include <linux/sysrq.h>
#include <linux/timer.h>

#define WDT_MODE		0x00
#define WDT_MODE_EN		BIT(0)
#define WDT_MODE_IRQ_EN		BIT(3)
#define WDT_MODE_DUAL_EN	BIT(6)
#define WDT_MODE_KEY		0x22000000
#define WDT_LENGTH		0x04
#define WDT_LENGTH_31S		(((31 << 6) << 5) | 0x8)
#define WDT_RST			0x08
#define WDT_RST_KEY		0x1971
#define WDT_STA			0x0c
#define WDT_NONRST2		0x24

enum { STEP_NONE, STEP_FIRST, STEP_NOTIFIED, STEP_DEVICES, STEP_SYSCORE, STEP_RESET };

static const char * const steps[] = {
	[STEP_NONE]	= "idle",
	[STEP_FIRST]	= "1 notifiers start",
	[STEP_NOTIFIED]	= "2 notifiers done",
	[STEP_DEVICES]	= "3 device shutdown starts",
	[STEP_SYSCORE]	= "4 all devices are down",
	[STEP_RESET]	= "5 reset call",
};

static unsigned int timeout = 25;
module_param(timeout, uint, 0644);
MODULE_PARM_DESC(timeout, "Seconds until a restart that still runs ends in a panic (5 to 28, 0 = never)");

static bool wdt = true;
module_param(wdt, bool, 0644);
MODULE_PARM_DESC(wdt, "Run the hardware watchdog (31 s) through the restart");

static unsigned int jump;
module_param(jump, uint, 0644);
MODULE_PARM_DESC(jump, "Restart at once at this step (1 to 4), 0 = off");

static char skip[256];
module_param_string(skip, skip, sizeof(skip), 0644);
MODULE_PARM_DESC(skip, "Devices to leave on: patterns for a device or driver name, with commas");

static void __iomem *base;
static struct platform_device *pdev;
static struct task_struct *task;
static struct timer_list timer;
static int step;
static struct device **devs;
static int ndevs;

static void restartlog_step(int now)
{
	step = now;
	pr_emerg("restartlog: step %s, watchdog mode %#x status %#x flags %#x\n", steps[now],
		 readl(base + WDT_MODE), readl(base + WDT_STA), readl(base + WDT_NONRST2));
	if (jump && jump == now) {
		pr_emerg("restartlog: jump to the reset\n");
		emergency_restart();
	}
}

static void restartlog_wdt_start(void)
{
	u32 mode = readl(base + WDT_MODE) & ~(WDT_MODE_IRQ_EN | WDT_MODE_DUAL_EN);

	writel(WDT_LENGTH_31S, base + WDT_LENGTH);
	writel(WDT_RST_KEY, base + WDT_RST);
	writel(mode | WDT_MODE_EN | WDT_MODE_KEY, base + WDT_MODE);
}

/* Keep the order of the devices. device_shutdown() goes from the last one to the first one */
static void restartlog_save_order(void)
{
	struct kset *devices = pdev->dev.kobj.kset;
	struct kobject *kobj;
	int count = 0;

	spin_lock(&devices->list_lock);
	list_for_each_entry(kobj, &devices->list, entry)
		count++;
	devs = kcalloc(count, sizeof(*devs), GFP_ATOMIC);
	if (devs) {
		list_for_each_entry(kobj, &devices->list, entry)
			devs[ndevs++] = get_device(kobj_to_dev(kobj));
	}
	spin_unlock(&devices->list_lock);
	pr_emerg("restartlog: %d devices\n", ndevs);
}

/* The device that Linux works on is the last one that it took from the list */
static void restartlog_show_device(void)
{
	int i, last = ndevs;

	for (i = ndevs - 1; i >= 0 && list_empty(&devs[i]->kobj.entry); i--)
		last = i;
	for (i = last; i < min(last + 3, ndevs); i++)
		pr_emerg("restartlog: %s device %d: %s (%s), parent %s\n", i == last ? "at" : "before it",
			 i, dev_name(devs[i]), dev_driver_string(devs[i]),
			 devs[i]->parent ? dev_name(devs[i]->parent) : "none");
}

static void restartlog_timeout(struct timer_list *unused)
{
	/* 31 s more for the log */
	writel(WDT_RST_KEY, base + WDT_RST);
	pr_emerg("restartlog: still running after %u s, last step %s\n", timeout, steps[step]);
	restartlog_show_device();
	sched_show_task(task);
	handle_sysrq('w');
	panic_timeout = -1;
	panic("restartlog: the restart hangs");
}

static bool restartlog_match(struct device *dev)
{
	char list[sizeof(skip)], *next = list, *pattern;

	strscpy(list, skip);
	while ((pattern = strsep(&next, ",\n"))) {
		if (!*pattern)
			continue;
		if (glob_match(pattern, dev_name(dev)) ||
		    (dev->driver && glob_match(pattern, dev->driver->name)))
			return true;
	}
	return false;
}

/* device_shutdown() takes the devices from this list, so a device that is not on it stays on */
static void restartlog_skip(void)
{
	struct kset *devices = pdev->dev.kobj.kset;
	struct kobject *kobj, *tmp;
	int count = 0;

	if (!skip[0])
		return;
	spin_lock(&devices->list_lock);
	list_for_each_entry_safe(kobj, tmp, &devices->list, entry) {
		struct device *dev = kobj_to_dev(kobj);

		if (dev == &pdev->dev || !restartlog_match(dev))
			continue;
		list_del_init(&kobj->entry);
		if (dev->driver)
			pr_emerg("restartlog: leave %s (%s) on\n", dev_name(dev), dev->driver->name);
		count++;
	}
	spin_unlock(&devices->list_lock);
	pr_emerg("restartlog: %d devices stay on\n", count);
}

static int restartlog_first(struct notifier_block *nb, unsigned long action, void *data)
{
	if (action != SYS_RESTART)
		return NOTIFY_DONE;
	/* The "shutdown" lines of initcall_debug have the level "info" */
	console_loglevel = CONSOLE_LOGLEVEL_DEBUG;
	task = get_task_struct(current);
	if (timeout)
		mod_timer(&timer, jiffies + clamp(timeout, 5U, 28U) * HZ);
	restartlog_step(STEP_FIRST);
	return NOTIFY_DONE;
}

static int restartlog_last(struct notifier_block *nb, unsigned long action, void *data)
{
	if (action != SYS_RESTART)
		return NOTIFY_DONE;
	restartlog_step(STEP_NOTIFIED);
	if (wdt)
		restartlog_wdt_start();
	restartlog_skip();
	restartlog_save_order();
	return NOTIFY_DONE;
}

static void restartlog_dev_shutdown(struct platform_device *unused)
{
	if (step)
		restartlog_step(STEP_DEVICES);
}

static void restartlog_syscore_shutdown(void *data)
{
	if (step)
		restartlog_step(STEP_SYSCORE);
}

/* Also runs for SysRq b and a panic, so the watchdog state of the good path can be compared */
static int restartlog_reset(struct notifier_block *nb, unsigned long action, void *data)
{
	restartlog_step(STEP_RESET);
	return NOTIFY_DONE;
}

static struct notifier_block first_nb = {
	.notifier_call = restartlog_first,
	.priority = INT_MAX,
};

/* After the notifier of the watchdog core, which stops the watchdog */
static struct notifier_block last_nb = {
	.notifier_call = restartlog_last,
	.priority = INT_MIN,
};

/* Before PSCI (129) */
static struct notifier_block reset_nb = {
	.notifier_call = restartlog_reset,
	.priority = 255,
};

static struct platform_driver restartlog_driver = {
	.driver.name = "restartlog",
	.shutdown = restartlog_dev_shutdown,
};

static const struct syscore_ops restartlog_syscore_ops = {
	.shutdown = restartlog_syscore_shutdown,
};

static struct syscore restartlog_syscore = {
	.ops = &restartlog_syscore_ops,
};

static int __init restartlog_init(void)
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

	timer_setup(&timer, restartlog_timeout, 0);
	ret = platform_driver_register(&restartlog_driver);
	if (ret)
		goto err_unmap;
	pdev = platform_device_register_simple("restartlog", PLATFORM_DEVID_NONE, NULL, 0);
	if (IS_ERR(pdev)) {
		ret = PTR_ERR(pdev);
		goto err_driver;
	}
	ret = register_restart_handler(&reset_nb);
	if (ret)
		goto err_device;
	ret = register_reboot_notifier(&last_nb);
	if (ret)
		goto err_reset;
	ret = register_reboot_notifier(&first_nb);
	if (ret)
		goto err_last;
	register_syscore(&restartlog_syscore);

	pr_info("restartlog: ready, watchdog mode %#x status %#x flags %#x\n",
		readl(base + WDT_MODE), readl(base + WDT_STA), readl(base + WDT_NONRST2));
	return 0;

err_last:
	unregister_reboot_notifier(&last_nb);
err_reset:
	unregister_restart_handler(&reset_nb);
err_device:
	platform_device_unregister(pdev);
err_driver:
	platform_driver_unregister(&restartlog_driver);
err_unmap:
	iounmap(base);
	return ret;
}

static void __exit restartlog_exit(void)
{
	unregister_syscore(&restartlog_syscore);
	unregister_reboot_notifier(&first_nb);
	unregister_reboot_notifier(&last_nb);
	unregister_restart_handler(&reset_nb);
	timer_shutdown_sync(&timer);
	platform_device_unregister(pdev);
	platform_driver_unregister(&restartlog_driver);
	iounmap(base);
}

module_init(restartlog_init);
module_exit(restartlog_exit);
MODULE_DESCRIPTION("Log each step of a restart of the TB375FC and end a hang (test)");
MODULE_LICENSE("GPL");
