// SPDX-License-Identifier: GPL-2.0-only
/*
 * Adds the device tree nodes of the TB375FC fingerprint reader to the running
 * tree, and gives the sensor its 3.0 V supply.
 *
 * The board tree has no node for the VFP output of the MT6368, so its regulator
 * is registered without constraints and no consumer may turn it on. The supply
 * here has the constraints and uses the operations of that regulator.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>
#include <linux/slab.h>
#include <linux/unaligned.h>

#define PIO_MARK	0xfee1de01
#define FP_UV		3000000

extern const u8 fp_dtbo_start[], fp_dtbo_end[];
asm(".pushsection .rodata\n"
    ".balign 8\n"
    ".global fp_dtbo_start, fp_dtbo_end\n"
    "fp_dtbo_start: .incbin \"" FP_DTBO "\"\n"
    "fp_dtbo_end:\n"
    ".popsection\n");

static int ovcs_id;

static int fp_vdd_enable(struct regulator_dev *rdev)
{
	struct regulator_dev *vfp = rdev_get_drvdata(rdev);
	const struct regulator_ops *ops = vfp->desc->ops;
	unsigned int sel;
	int ret;

	for (sel = 0; sel < vfp->desc->n_voltages; sel++)
		if (ops->list_voltage(vfp, sel) == FP_UV)
			break;
	if (sel == vfp->desc->n_voltages)
		return -EINVAL;
	ret = ops->set_voltage_sel(vfp, sel);
	return ret ?: ops->enable(vfp);
}

static int fp_vdd_disable(struct regulator_dev *rdev)
{
	struct regulator_dev *vfp = rdev_get_drvdata(rdev);

	return vfp->desc->ops->disable(vfp);
}

static int fp_vdd_is_enabled(struct regulator_dev *rdev)
{
	struct regulator_dev *vfp = rdev_get_drvdata(rdev);

	return vfp->desc->ops->is_enabled(vfp);
}

static const struct regulator_ops fp_vdd_ops = {
	.enable = fp_vdd_enable,
	.disable = fp_vdd_disable,
	.is_enabled = fp_vdd_is_enabled,
};

static const struct regulator_desc fp_vdd_desc = {
	.name = "fp_vdd",
	.ops = &fp_vdd_ops,
	.type = REGULATOR_VOLTAGE,
	.owner = THIS_MODULE,
	.n_voltages = 1,
	.fixed_uV = FP_UV,
	.enable_time = 1000,
};

static int is_vfp(struct device *dev, const void *data)
{
	struct regulator_dev *rdev;

	if (strncmp(dev_name(dev), "regulator.", 10))
		return 0;
	rdev = dev_get_drvdata(dev);
	return rdev && !strcmp(rdev->desc->name, "vfp");
}

static int fp_supply_probe(struct platform_device *pdev)
{
	struct regulator_config cfg = { .dev = &pdev->dev, .of_node = pdev->dev.of_node };
	struct platform_device *pmic;
	struct device_node *np;
	struct device *vfp;

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6368-regulator");
	if (!np)
		return -ENODEV;
	pmic = of_find_device_by_node(np);
	of_node_put(np);
	if (!pmic)
		return -EPROBE_DEFER;
	vfp = device_find_child(&pmic->dev, NULL, is_vfp);
	put_device(&pmic->dev);
	if (!vfp)
		return -EPROBE_DEFER;

	cfg.driver_data = dev_get_drvdata(vfp);	/* the PMIC driver never unbinds */
	cfg.init_data = of_get_regulator_init_data(&pdev->dev, pdev->dev.of_node, &fp_vdd_desc);
	if (!cfg.init_data)
		return -ENOMEM;
	return PTR_ERR_OR_ZERO(devm_regulator_register(&pdev->dev, &fp_vdd_desc, &cfg));
}

static const struct of_device_id fp_supply_of[] = {
	{ .compatible = "lenovo,tb375fc-fp-supply" },
	{ }
};

static struct platform_driver fp_supply_driver = {
	.probe = fp_supply_probe,
	.driver = {
		.name = "tb375fc-fp-supply",
		.of_match_table = fp_supply_of,
		.suppress_bind_attrs = true,
	},
};

static int __init fp_hw_init(void)
{
	size_t size = fp_dtbo_end - fp_dtbo_start, i;
	struct device_node *pio;
	int ret, marks = 0;
	u8 *fdt;

	if (!of_machine_is_compatible("lenovo,tb375fc"))
		return -ENODEV;
	if (of_find_compatible_node(NULL, NULL, "mediatek,goodix-fp"))
		return -EEXIST;		/* a newer board tree already has the nodes */

	pio = of_find_node_by_path("/soc/pinctrl@10005000");
	if (!pio || !pio->phandle)
		return -ENODEV;
	fdt = kmemdup(fp_dtbo_start, size, GFP_KERNEL);
	if (!fdt)
		return -ENOMEM;
	for (i = 0; i + 4 <= size; i += 4) {
		if (get_unaligned_be32(fdt + i) == PIO_MARK) {
			put_unaligned_be32(pio->phandle, fdt + i);
			marks++;
		}
	}
	of_node_put(pio);
	ret = marks == 2 ? platform_driver_register(&fp_supply_driver) : -EINVAL;
	if (!ret) {
		ret = of_overlay_fdt_apply(fdt, size, &ovcs_id, NULL);
		if (ret) {
			if (ovcs_id)
				of_overlay_remove(&ovcs_id);
			platform_driver_unregister(&fp_supply_driver);
		}
	}
	kfree(fdt);
	return ret;
}
module_init(fp_hw_init);
/* No exit: the TEE keeps the shared memory that Linux gave it until the next boot */

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Lenovo TB375FC fingerprint reader nodes and supply");
