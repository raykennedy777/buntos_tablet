// SPDX-License-Identifier: GPL-2.0-only
/*
 * Lenovo TB375FC: which sensor is behind the rear camera?
 *
 * One load of this module is one test: it powers the rear sensor on, reads the
 * chip ID at the addresses of the two candidates, powers the sensor off and
 * then refuses to stay loaded. insmod always ends with an error; -ECANCELED
 * ("Operation canceled") means that the test ran to its end.
 *
 * - DOVDD (VSIM2) and AVDD (GPIO36) are the rails of the front camera. The
 *   module takes them through the device of the front camera, at the voltage
 *   that they have there. It never sets a voltage.
 * - DVDD is a switch behind GPIO38. Hardware fixes its voltage.
 * - The focus motor (VIBR) stays off.
 * - The bus is driven by software and open drain: a line is pulled low or is
 *   an input, never driven high. The I2C controller of the bus is not used.
 * - It writes only register addresses, never register data.
 *
 * The order and the delays are those of the vendor drivers gc13a0_mipi_raw and
 * ov13b10_mipi_raw. The vendor kernel runs both on every tablet.
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/gpio/driver.h>
#include <linux/gpio/machine.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_clk.h>
#include <linux/pinctrl/consumer.h>
#include <linux/pinctrl/machine.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/units.h>

#include <dt-bindings/clock/mediatek,mt6897-clock.h>

#define NAME			"rear-camera-id"

#define PIN_DVDD		38
#define PIN_RESET		116
#define PIN_SCL			145
#define PIN_SDA			146

#define MCLK_RATE		(24 * HZ_PER_MHZ)

/* About 50 kHz. The candidates accept 400 kHz */
#define HALF_BIT_US		10
#define STRETCH_US		2000

static bool scan = true;
module_param(scan, bool, 0444);
MODULE_PARM_DESC(scan, "Look for an answer at each address if no candidate matches (default on)");

struct rear {
	struct i2c_client *front;
	struct platform_device *pdev;
	struct gpio_device *gdev;
	struct gpio_chip *gc;
	struct gpio_desc *dvdd_gpio;
	struct gpio_desc *reset_gpio;
	struct gpio_desc *scl;
	struct gpio_desc *sda;
	struct regulator *dovdd;
	struct regulator *avdd;
	struct clk *mclk;
	struct clk *mclk_src;
	struct clk *mclk_old;
	struct pinctrl *pinctrl;
	struct pinctrl_state *mclk_on;
	struct pinctrl_state *mclk_off;
};

struct candidate {
	const char *name;
	u8 addr;
	u16 reg;
	u8 len;
	u32 id;
};

static const struct candidate candidates[] = {
	{ "GC13A0",  0x11, 0x03f0, 2, 0x13a0 },
	{ "OV13B10", 0x36, 0x300a, 3, 0x560d42 },
	{ "OV13B10", 0x10, 0x300a, 3, 0x560d42 },
};

/* ctrl_dev_name is filled in before the registration */
static struct pinctrl_map mclk_map[] = {
	PIN_MAP_MUX_GROUP(NAME, "on", NULL, "GPIO124", "func1"),
	PIN_MAP_MUX_GROUP(NAME, "off", NULL, "GPIO124", "func0"),
};

/* The bus */

static void line_low(struct gpio_desc *line)
{
	gpiod_direction_output_raw(line, 0);
}

static void line_release(struct gpio_desc *line)
{
	gpiod_direction_input(line);
}

static int line_get(struct gpio_desc *line)
{
	return gpiod_get_raw_value_cansleep(line);
}

static int scl_release(struct rear *r)
{
	unsigned int i;

	line_release(r->scl);
	for (i = 0; i < STRETCH_US; i += HALF_BIT_US) {
		udelay(HALF_BIT_US);
		if (line_get(r->scl) > 0)
			return 0;
	}

	return -ETIMEDOUT;
}

static int bus_start(struct rear *r)
{
	int ret;

	line_release(r->sda);
	udelay(HALF_BIT_US);
	ret = scl_release(r);
	if (ret)
		return ret;
	if (line_get(r->sda) <= 0)
		return -EBUSY;
	line_low(r->sda);
	udelay(HALF_BIT_US);
	line_low(r->scl);

	return 0;
}

static void bus_stop(struct rear *r)
{
	line_low(r->sda);
	udelay(HALF_BIT_US);
	scl_release(r);
	line_release(r->sda);
	udelay(HALF_BIT_US);
}

static int bus_bit(struct rear *r, bool out)
{
	int in, ret;

	if (out)
		line_release(r->sda);
	else
		line_low(r->sda);
	udelay(HALF_BIT_US);
	ret = scl_release(r);
	if (ret)
		return ret;
	in = line_get(r->sda);
	line_low(r->scl);

	return in;
}

/* 0 if the byte was acknowledged */
static int bus_write(struct rear *r, u8 byte)
{
	int i, ret;

	for (i = 7; i >= 0; i--) {
		ret = bus_bit(r, byte & BIT(i));
		if (ret < 0)
			return ret;
	}
	ret = bus_bit(r, true);
	if (ret < 0)
		return ret;

	return ret ? -ENXIO : 0;
}

/* One byte, without an acknowledge: the reads here are one byte long */
static int bus_read(struct rear *r)
{
	int i, ret, byte = 0;

	for (i = 0; i < 8; i++) {
		ret = bus_bit(r, true);
		if (ret < 0)
			return ret;
		byte = byte << 1 | ret;
	}
	ret = bus_bit(r, true);

	return ret < 0 ? ret : byte;
}

static int probe_address(struct rear *r, u8 addr)
{
	int ret;

	ret = bus_start(r);
	if (!ret)
		ret = bus_write(r, addr << 1);
	bus_stop(r);

	return ret;
}

static int read_reg(struct rear *r, u8 addr, u16 reg)
{
	int ret;

	ret = bus_start(r);
	if (!ret)
		ret = bus_write(r, addr << 1);
	if (!ret)
		ret = bus_write(r, reg >> 8);
	if (!ret)
		ret = bus_write(r, reg & 0xff);
	if (!ret)
		ret = bus_start(r);
	if (!ret)
		ret = bus_write(r, addr << 1 | 1);
	if (!ret)
		ret = bus_read(r);
	bus_stop(r);

	return ret;
}

/* The test */

static bool read_candidate(struct rear *r, const struct candidate *c)
{
	u32 id = 0;
	int i, ret;

	for (i = 0; i < c->len; i++) {
		ret = read_reg(r, c->addr, c->reg + i);
		if (ret < 0) {
			pr_info(NAME ": 0x%02x (%s): %s (%d)\n", c->addr, c->name,
				ret == -ENXIO ? "no answer" : "bus error", ret);
			return false;
		}
		id = id << 8 | ret;
	}

	pr_info(NAME ": 0x%02x (%s): register 0x%04x = 0x%0*x, %s\n", c->addr,
		c->name, c->reg, c->len * 2, id,
		id == c->id ? "MATCH" : "another chip");

	return id == c->id;
}

static void identify(struct rear *r)
{
	static const u8 others[] = { 0x0c, 0x50, 0x58 };
	bool found = false;
	unsigned int i;

	i = line_get(r->scl) > 0 && line_get(r->sda) > 0;
	pr_info(NAME ": idle bus: SCL %d, SDA %d\n", line_get(r->scl),
		line_get(r->sda));
	if (!i) {
		pr_err(NAME ": a line stays low: no pull-up, or a chip without power holds it. No read\n");
		return;
	}

	for (i = 0; i < ARRAY_SIZE(candidates); i++)
		found |= read_candidate(r, &candidates[i]);

	/* Focus motor and module memory: only the address, no contents */
	for (i = 0; i < ARRAY_SIZE(others); i++)
		pr_info(NAME ": 0x%02x: %s\n", others[i],
			probe_address(r, others[i]) ? "no answer" : "answers");

	if (found || !scan)
		return;

	for (i = 0x08; i < 0x78; i++)
		if (!probe_address(r, i))
			pr_info(NAME ": scan: 0x%02x answers\n", i);
	pr_info(NAME ": scan done\n");
}

static int power_on_and_identify(struct rear *r)
{
	int ret;

	/* The reset is low already: the hog of the device tree holds it */
	ret = clk_prepare_enable(r->mclk);
	if (ret)
		return ret;
	ret = pinctrl_select_state(r->pinctrl, r->mclk_on);
	if (ret)
		goto clk_off;
	usleep_range(5000, 6000);

	ret = regulator_enable(r->dovdd);
	if (ret)
		goto mclk_pin_off;
	usleep_range(5000, 6000);

	gpiod_set_raw_value_cansleep(r->dvdd_gpio, 1);
	usleep_range(5000, 6000);

	ret = regulator_enable(r->avdd);
	if (ret)
		goto dvdd_off;
	usleep_range(8000, 9000);

	gpiod_set_raw_value_cansleep(r->reset_gpio, 1);
	usleep_range(10000, 11000);
	pr_info(NAME ": power on, MCLK %lu Hz, reset %d, DVDD switch %d\n",
		clk_get_rate(r->mclk),
		gpiod_get_raw_value_cansleep(r->reset_gpio),
		gpiod_get_raw_value_cansleep(r->dvdd_gpio));

	identify(r);

	gpiod_set_raw_value_cansleep(r->reset_gpio, 0);
	usleep_range(1000, 2000);
	regulator_disable(r->avdd);
	usleep_range(1000, 2000);
dvdd_off:
	gpiod_set_raw_value_cansleep(r->dvdd_gpio, 0);
	usleep_range(1000, 2000);
	regulator_disable(r->dovdd);
	usleep_range(1000, 2000);
mclk_pin_off:
	pinctrl_select_state(r->pinctrl, r->mclk_off);
clk_off:
	clk_disable_unprepare(r->mclk);
	pr_info(NAME ": power off, reset %d, DVDD switch %d\n",
		gpiod_get_raw_value_cansleep(r->reset_gpio),
		gpiod_get_raw_value_cansleep(r->dvdd_gpio));

	return ret;
}

/* The parts that the test needs */

static struct clk *get_topck(unsigned int id)
{
	struct of_phandle_args args = { .args_count = 1, .args = { id } };
	struct clk *clk;

	args.np = of_find_compatible_node(NULL, NULL,
					  "mediatek,mt6897-topckgen");
	if (!args.np)
		return ERR_PTR(-ENODEV);
	clk = of_clk_get_from_provider(&args);
	of_node_put(args.np);

	return clk;
}

static int run_with_clock(struct rear *r)
{
	int ret;

	r->mclk = get_topck(CLK_TOP_CAMTG2);
	if (IS_ERR(r->mclk))
		return PTR_ERR(r->mclk);
	r->mclk_src = get_topck(CLK_TOP_UNIVPLL_192M_D8);
	if (IS_ERR(r->mclk_src)) {
		ret = PTR_ERR(r->mclk_src);
		goto put_mclk;
	}

	r->mclk_old = clk_get_parent(r->mclk);
	ret = clk_set_parent(r->mclk, r->mclk_src);
	if (ret)
		goto put_src;

	if (clk_get_rate(r->mclk) == MCLK_RATE) {
		ret = power_on_and_identify(r);
	} else {
		pr_err(NAME ": MCLK is %lu Hz, not 24 MHz\n",
		       clk_get_rate(r->mclk));
		ret = -ERANGE;
	}

	if (r->mclk_old)
		clk_set_parent(r->mclk, r->mclk_old);
put_src:
	clk_put(r->mclk_src);
put_mclk:
	clk_put(r->mclk);
	return ret;
}

static int run_with_mclk_pin(struct rear *r)
{
	unsigned int i;
	int ret;

	for (i = 0; i < ARRAY_SIZE(mclk_map); i++) {
		mclk_map[i].dev_name = dev_name(&r->pdev->dev);
		mclk_map[i].ctrl_dev_name = dev_name(r->gc->parent);
	}
	ret = pinctrl_register_mappings(mclk_map, ARRAY_SIZE(mclk_map));
	if (ret)
		return ret;

	r->pinctrl = pinctrl_get(&r->pdev->dev);
	if (IS_ERR(r->pinctrl)) {
		ret = PTR_ERR(r->pinctrl);
		goto unregister;
	}
	r->mclk_on = pinctrl_lookup_state(r->pinctrl, "on");
	r->mclk_off = pinctrl_lookup_state(r->pinctrl, "off");
	if (IS_ERR(r->mclk_on) || IS_ERR(r->mclk_off))
		ret = -ENODEV;
	else
		ret = run_with_clock(r);

	pinctrl_put(r->pinctrl);
unregister:
	pinctrl_unregister_mappings(mclk_map);
	return ret;
}

static int run_with_rails(struct rear *r)
{
	int dovdd, avdd, ret;

	r->dovdd = regulator_get(&r->front->dev, "dovdd");
	if (IS_ERR(r->dovdd))
		return PTR_ERR(r->dovdd);
	r->avdd = regulator_get(&r->front->dev, "avdd");
	if (IS_ERR(r->avdd)) {
		ret = PTR_ERR(r->avdd);
		goto put_dovdd;
	}

	/* These are the values of the front camera. A dummy supply fails here */
	dovdd = regulator_get_voltage(r->dovdd);
	avdd = regulator_get_voltage(r->avdd);
	pr_info(NAME ": DOVDD is set to %d uV, AVDD to %d uV\n", dovdd, avdd);
	if (dovdd < 1700000 || dovdd > 1900000 ||
	    avdd < 2700000 || avdd > 2900000) {
		pr_err(NAME ": this is not 1.8 V and 2.8 V\n");
		ret = -ERANGE;
	} else {
		ret = run_with_mclk_pin(r);
	}

	regulator_put(r->avdd);
put_dovdd:
	regulator_put(r->dovdd);
	return ret;
}

static struct gpio_desc *request_pin(struct rear *r, unsigned int pin,
				     const char *label)
{
	int dir = gpiod_get_direction(gpio_device_get_desc(r->gdev, pin));
	struct gpio_desc *desc;

	desc = gpiochip_request_own_desc(r->gc, pin, label, GPIO_ACTIVE_HIGH,
					 GPIOD_ASIS);
	if (!IS_ERR(desc))
		pr_info(NAME ": GPIO%u (%s) was %s, level %d\n", pin, label,
			dir ? "an input" : "an output",
			gpiod_get_raw_value_cansleep(desc));

	return desc;
}

static int run_with_pins(struct rear *r)
{
	int ret;

	r->reset_gpio = gpio_device_get_desc(r->gdev, PIN_RESET);
	if (IS_ERR(r->reset_gpio))
		return PTR_ERR(r->reset_gpio);
	/* The hog of the device tree owns this pin and holds it low */
	if (gpiod_get_direction(r->reset_gpio) != 0 ||
	    gpiod_get_raw_value_cansleep(r->reset_gpio) != 0) {
		pr_err(NAME ": GPIO116 is not an output at low level\n");
		return -EBUSY;
	}

	r->dvdd_gpio = request_pin(r, PIN_DVDD, "rear DVDD");
	if (IS_ERR(r->dvdd_gpio))
		return PTR_ERR(r->dvdd_gpio);
	ret = gpiod_direction_output_raw(r->dvdd_gpio, 0);
	if (ret)
		goto free_dvdd;

	r->scl = request_pin(r, PIN_SCL, "rear SCL");
	if (IS_ERR(r->scl)) {
		ret = PTR_ERR(r->scl);
		goto free_dvdd;
	}
	line_release(r->scl);

	r->sda = request_pin(r, PIN_SDA, "rear SDA");
	if (IS_ERR(r->sda)) {
		ret = PTR_ERR(r->sda);
		goto free_scl;
	}
	line_release(r->sda);

	ret = run_with_rails(r);

	/* Both lines stay inputs, the DVDD switch stays off */
	line_release(r->sda);
	gpiochip_free_own_desc(r->sda);
free_scl:
	line_release(r->scl);
	gpiochip_free_own_desc(r->scl);
free_dvdd:
	gpiochip_free_own_desc(r->dvdd_gpio);
	return ret;
}

static int run_with_gpio_chip(struct rear *r)
{
	struct device_node *np;
	int ret;

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6897-pinctrl");
	if (!np)
		return -ENODEV;
	r->gdev = gpio_device_find_by_fwnode(of_fwnode_handle(np));
	of_node_put(np);
	if (!r->gdev)
		return -ENODEV;

	r->gc = gpio_device_get_chip(r->gdev);
	r->pdev = platform_device_register_simple(NAME, PLATFORM_DEVID_NONE,
						  NULL, 0);
	if (IS_ERR(r->pdev)) {
		ret = PTR_ERR(r->pdev);
	} else {
		ret = run_with_pins(r);
		platform_device_unregister(r->pdev);
	}

	gpio_device_put(r->gdev);
	return ret;
}

static int __init rear_camera_id_init(void)
{
	struct device_node *np;
	struct rear r = {};
	int ret;

	if (!of_machine_is_compatible("lenovo,tb375fc"))
		return -ENODEV;

	np = of_find_compatible_node(NULL, NULL, "smartsens,sc820cs");
	r.front = of_find_i2c_device_by_node(np);
	of_node_put(np);
	if (!r.front)
		return -ENODEV;

	/* The rails are shared: do not touch them while the front camera runs */
	device_lock(&r.front->dev);
	if (!r.front->dev.driver) {
		pr_err(NAME ": the driver of the front camera is not loaded\n");
		ret = -ENODEV;
	} else if (!pm_runtime_suspended(&r.front->dev)) {
		pr_err(NAME ": the front camera is on. Close the camera first\n");
		ret = -EBUSY;
	} else {
		ret = run_with_gpio_chip(&r);
	}
	device_unlock(&r.front->dev);
	put_device(&r.front->dev);

	pr_info(NAME ": end (%d)\n", ret);

	return ret ?: -ECANCELED;
}
module_init(rear_camera_id_init);

MODULE_DESCRIPTION("Lenovo TB375FC rear camera identification test");
MODULE_LICENSE("GPL");
