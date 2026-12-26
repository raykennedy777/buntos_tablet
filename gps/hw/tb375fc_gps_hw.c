// SPDX-License-Identifier: GPL-2.0-only
/*
 * Adds the MT6897 GNSS device tree node to the running tree of the Lenovo
 * TB375FC so the GPS driver can bind without installing a new kernel.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/unaligned.h>

#define CONSYS_MARK	0xfee1de02

extern const u8 gps_dtbo_start[], gps_dtbo_end[];
asm(".pushsection .rodata\n"
    ".balign 8\n"
    ".global gps_dtbo_start, gps_dtbo_end\n"
    "gps_dtbo_start: .incbin \"" GPS_DTBO "\"\n"
    "gps_dtbo_end:\n"
    ".popsection\n");

static int ovcs_id;

static int __init gps_hw_init(void)
{
	size_t size = gps_dtbo_end - gps_dtbo_start, i;
	struct device_node *consys;
	int ret, marks = 0;
	u8 *fdt;

	if (!of_machine_is_compatible("lenovo,tb375fc"))
		return -ENODEV;
	if (of_find_compatible_node(NULL, NULL, "mediatek,mt6897-gps"))
		return -EEXIST;

	consys = of_find_node_by_path("/soc/consys@18001000");
	if (!consys || !consys->phandle) {
		of_node_put(consys);
		return -ENODEV;
	}

	fdt = kmemdup(gps_dtbo_start, size, GFP_KERNEL);
	if (!fdt) {
		of_node_put(consys);
		return -ENOMEM;
	}

	for (i = 0; i + 4 <= size; i += 4) {
		if (get_unaligned_be32(fdt + i) == CONSYS_MARK) {
			put_unaligned_be32(consys->phandle, fdt + i);
			marks++;
		}
	}
	of_node_put(consys);

	if (marks != 1) {
		kfree(fdt);
		return -EINVAL;
	}

	ret = of_overlay_fdt_apply(fdt, size, &ovcs_id, NULL);
	if (ret && ovcs_id)
		of_overlay_remove(&ovcs_id);
	kfree(fdt);
	return ret;
}

static void __exit gps_hw_exit(void)
{
	if (ovcs_id)
		of_overlay_remove(&ovcs_id);
}

module_init(gps_hw_init);
module_exit(gps_hw_exit);
MODULE_DESCRIPTION("Device tree overlay for the Lenovo TB375FC GNSS block");
MODULE_LICENSE("GPL");
