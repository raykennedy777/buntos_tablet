// SPDX-License-Identifier: GPL-2.0-only
/*
 * ufshold: a test module for the restart hang of the TB375FC (docs/issues/kernel.md).
 * At a restart ufshcd_wl_shutdown() switches off the storage and then its supplies, VCC and VCCQ. The
 * vendor driver leaves the supplies on. This module enables both once more, as a second user, so they stay
 * on through the restart. It changes nothing else. rmmod gives them back.
 */
#include <linux/err.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>

static const char * const names[] = { "vcc", "vccq" };
static struct regulator *held[ARRAY_SIZE(names)];

static void release(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(names); i++) {
		if (!held[i])
			continue;
		regulator_disable(held[i]);
		regulator_put(held[i]);
		held[i] = NULL;
	}
}

static int __init ufshold_init(void)
{
	struct platform_device *pdev;
	struct device_node *np;
	struct regulator *r;
	int i, ret = 0;

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6897-ufshci");
	if (!np)
		return -ENODEV;
	pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev)
		return -ENODEV;

	for (i = 0; i < ARRAY_SIZE(names); i++) {
		/* _optional: an error instead of a dummy if the supply is not there */
		r = regulator_get_optional(&pdev->dev, names[i]);
		if (IS_ERR(r)) {
			ret = PTR_ERR(r);
			break;
		}
		ret = regulator_enable(r);
		if (ret) {
			regulator_put(r);
			break;
		}
		held[i] = r;
	}
	put_device(&pdev->dev);
	if (ret) {
		pr_err("ufshold: %s: %d\n", names[i], ret);
		release();
		return ret;
	}
	pr_info("ufshold: vcc and vccq stay on\n");
	return 0;
}

static void __exit ufshold_exit(void)
{
	release();
}

module_init(ufshold_init);
module_exit(ufshold_exit);
MODULE_DESCRIPTION("Keep the UFS supplies of the TB375FC on through a restart (test)");
MODULE_LICENSE("GPL");
