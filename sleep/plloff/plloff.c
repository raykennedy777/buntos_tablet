// SPDX-License-Identifier: GPL-2.0-only
/*
 * Test module: switch off PLLs that the bootloader left on and no driver uses, by
 * taking and dropping one reference, as the stock clk-disable-unused driver does.
 * A driver that needs one later switches it on again.
 */
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/module.h>
#include <linux/of.h>

/* Only PLLs with a plain enable bit. The others go through the hardware voter. */
static const struct { u32 id; const char *name; } plls[] = {
	{ 2, "msdcpll" }, { 4, "adsppll" }, { 6, "apll1" }, { 7, "apll2" },
};
static uint mask;
module_param(mask, uint, 0444);
MODULE_PARM_DESC(mask, "bit 0 msdcpll, 1 adsppll, 2 apll1, 3 apll2");

static int __init plloff_init(void)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, "mediatek,mt6897-apmixedsys");
	int i;

	if (!np)
		return -ENODEV;
	for (i = 0; i < ARRAY_SIZE(plls); i++) {
		struct of_phandle_args a = { .np = np, .args_count = 1, .args = { plls[i].id } };
		struct clk *clk = of_clk_get_from_provider(&a);
		struct clk_hw *hw;
		int ret;

		if (IS_ERR(clk)) {
			pr_err("plloff: %s: %ld\n", plls[i].name, PTR_ERR(clk));
			continue;
		}
		hw = __clk_get_hw(clk);
		pr_info("plloff: %s rate %lu prepared %d on %d\n", clk_hw_get_name(hw),
			clk_get_rate(clk), clk_hw_is_prepared(hw), __clk_is_enabled(clk));
		if ((mask & BIT(i)) && !strcmp(clk_hw_get_name(hw), plls[i].name)) {
			ret = clk_prepare_enable(clk);
			if (!ret)
				clk_disable_unprepare(clk);
			pr_info("plloff: %s -> prepared %d on %d (%d)\n", plls[i].name,
				clk_hw_is_prepared(hw), __clk_is_enabled(clk), ret);
		}
		clk_put(clk);
	}
	of_node_put(np);
	return -ENODEV;	/* done, nothing stays loaded */
}
module_init(plloff_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Switch off unused MT6897 PLLs, for tests");
