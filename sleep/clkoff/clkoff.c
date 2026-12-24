// SPDX-License-Identifier: GPL-2.0-only
/*
 * Test module: switch off clocks that the bootloader left on and no driver uses, by
 * taking and dropping one reference, as the stock clk-disable-unused driver does.
 * A clock with a user stays on, and a driver that needs one later switches it on again.
 */
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/module.h>
#include <linux/of.h>

#define PLL	"mediatek,mt6897-apmixedsys"
#define PERI	"mediatek,mt6897-pericfg-ao"

#define LOOK	31	/* only report: used, or behind the hardware voter */
static const struct { u8 group, id; const char *of, *name; } clks[] = {
	{ 0, 2, PLL, "msdcpll" }, { 1, 4, PLL, "adsppll" },
	{ 2, 6, PLL, "apll1" }, { 3, 7, PLL, "apll2" },
	{ 4, 22, PERI, "peri_ao_msdc1" }, { 4, 23, PERI, "peri_ao_msdc1_fclk" },
	{ 4, 24, PERI, "peri_ao_msdc1_hclk" }, { 4, 25, PERI, "peri_ao_msdc2" },
	{ 4, 26, PERI, "peri_ao_msdc2_fclk" }, { 4, 27, PERI, "peri_ao_msdc2_hclk" },
	{ 5, 15, PERI, "peri_ao_spi3_bclk" }, { 5, 16, PERI, "peri_ao_spi4_bclk" },
	{ 5, 17, PERI, "peri_ao_spi5_bclk" }, { 5, 18, PERI, "peri_ao_spi6_bclk" },
	{ 5, 19, PERI, "peri_ao_spi7_bclk" },
	{ 6, 4, PERI, "peri_ao_pwm_hclk" }, { 6, 5, PERI, "peri_ao_pwm_bclk" },
	{ 6, 6, PERI, "peri_ao_pwm_fbclk1" }, { 6, 7, PERI, "peri_ao_pwm_fbclk2" },
	{ 6, 8, PERI, "peri_ao_pwm_fbclk3" }, { 6, 9, PERI, "peri_ao_pwm_fbclk4" },
	{ 7, 1, PERI, "peri_ao_uart1" }, { 7, 2, PERI, "peri_ao_uart2" },
	{ 8, 0, PERI, "peri_ao_uart0" },
	/* HWV-voted peripheral gates (unused on TB375FC: backlight is pwm0, fp is spi1, touch is spi2) */
	{ 9, 11, PERI, "peri_ao_disp_pwm1" },
	{ 10, 12, PERI, "peri_ao_spi0_bclk" },
	/* HWV-voted PLLs the bootloader leaves on without a vote: a set and a clear switch them off */
	{ 11, 5, PLL, "tvdpll" }, { 12, 10, PLL, "imgpll" },
	{ LOOK, 3, PERI, "peri_ao_uart3" }, { LOOK, 10, PERI, "peri_ao_disp_pwm0" },
	{ LOOK, 0, PLL, "mainpll" }, { LOOK, 1, PLL, "univpll" }, { LOOK, 3, PLL, "mmpll" },
};
static uint mask;
module_param(mask, uint, 0444);
MODULE_PARM_DESC(mask, "bit 0 msdcpll, 1 adsppll, 2 apll1, 3 apll2, 4 msdc, 5 spi3-7, 6 pwm, 7 uart1-2, 8 uart0, 9 disp_pwm1, 10 spi0, 11 tvdpll, 12 imgpll");

/* A PLL has no is_enabled, so __clk_is_enabled() and clk_summary do not show its hardware state */
static bool is_on(int i, struct clk *clk)
{
	return strcmp(clks[i].of, PLL) ? __clk_is_enabled(clk) : clk_hw_is_prepared(__clk_get_hw(clk));
}

static int __init clkoff_init(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(clks); i++) {
		struct device_node *np = of_find_compatible_node(NULL, NULL, clks[i].of);
		struct of_phandle_args a = { .np = np, .args_count = 1, .args = { clks[i].id } };
		struct clk *clk = np ? of_clk_get_from_provider(&a) : ERR_PTR(-ENODEV);
		int was, ret = 0;

		of_node_put(np);
		if (IS_ERR(clk)) {
			pr_err("clkoff: %s: %ld\n", clks[i].name, PTR_ERR(clk));
			continue;
		}
		was = is_on(i, clk);
		if (strcmp(__clk_get_name(clk), clks[i].name)) {
			pr_err("clkoff: %s is %s here\n", clks[i].name, __clk_get_name(clk));
		} else if (clks[i].group != LOOK && mask & BIT(clks[i].group)) {
			ret = clk_prepare_enable(clk);
			if (!ret)
				clk_disable_unprepare(clk);
		}
		pr_info("clkoff: group %u %s on %d -> %d (%d)\n", clks[i].group, clks[i].name,
			was, is_on(i, clk), ret);
		clk_put(clk);
	}
	return -ENODEV;	/* done, nothing stays loaded */
}
module_init(clkoff_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Switch off unused MT6897 clocks, for tests");
