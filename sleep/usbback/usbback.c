// SPDX-License-Identifier: GPL-2.0-only
/*
 * TB375FC (MT6897): set up the USB controller and its PHY again after a system sleep in which they lost their state.
 *
 * With INFRA, 26 MHz and VCORE off, the controller comes back in reset (SSUSB_IP_SW_RST) and the PHY has its default
 * values. The mtu3 driver expects that both keep their state, so USB is dead until a restart, as host and as device.
 * This module runs just before mtu3 resumes and does the steps of mtu3_probe() that belong to the hardware. A bound
 * xHCI is bound again after the sleep. If the controller kept its state, nothing happens.
 *
 * It uses the private data of the built-in driver, so it must be built from the same kernel source.
 */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/phy/phy.h>
#include <linux/platform_device.h>
#include <linux/suspend.h>
#include "mtu3.h"
#include "mtu3_hw_regs.h"

static struct device *usb;
static struct platform_device *pdev;
static bool rebind;
static unsigned int count;
module_param(count, uint, 0444);
MODULE_PARM_DESC(count, "sleeps in which USB lost its state");

/* The IPPC registers that the driver sets, saved with the ports powered down */
static const u16 regs[] = { U3D_SSUSB_IP_PW_CTRL1, U3D_SSUSB_IP_PW_CTRL2, U3D_SSUSB_IP_PW_CTRL3, SSUSB_U3_CTRL(0), SSUSB_U2_CTRL(0) };
static u32 vals[ARRAY_SIZE(regs)];

static void device_part(struct ssusb_mtk *ssusb)
{
	struct mtu3 *mtu = ssusb->u3d;
	void __iomem *ibase = ssusb->ippc_base, *mbase = mtu->mac_base;
	u32 want = SSUSB_SYS125_RST_B_STS | SSUSB_SYSPLL_STABLE | SSUSB_REF_RST_B_STS, v;
	int ret;

	mtu3_setbits(ibase, U3D_SSUSB_DEV_RST_CTRL, SSUSB_DEV_SW_RST);
	udelay(1);
	mtu3_clrbits(ibase, U3D_SSUSB_DEV_RST_CTRL, SSUSB_DEV_SW_RST);

	mtu3_clrbits(ibase, U3D_SSUSB_IP_PW_CTRL2, SSUSB_IP_DEV_PDN);
	if (mtu->u3_capable)
		mtu3_clrbits(ibase, SSUSB_U3_CTRL(0), SSUSB_U3_PORT_PDN);
	mtu3_clrbits(ibase, SSUSB_U2_CTRL(0), SSUSB_U2_PORT_PDN);
	ret = readl_poll_timeout(ibase + U3D_SSUSB_IP_PW_STS1, v, (v & want) == want, 100, 20000) ?:
	      readl_poll_timeout(ibase + U3D_SSUSB_IP_PW_STS2, v, v & SSUSB_U2_MAC_SYS_RST_B_STS, 100, 10000);
	dev_info(usb, "usbback: device clocks %d, sts1 %08x\n", ret, mtu3_readl(ibase, U3D_SSUSB_IP_PW_STS1));

	if (!ret) {
		mtu3_writel(mbase, U3D_LV1IECR, ~0x0);
		mtu3_writel(mbase, U3D_EPIECR, ~0x0);
		if (mtu->u3_capable) {
			mtu3_clrbits(mbase, U3D_LINK_POWER_CONTROL, SW_U1_REQUEST_ENABLE | SW_U2_REQUEST_ENABLE);
			mtu3_setbits(mbase, U3D_LINK_POWER_CONTROL, SW_U1_ACCEPT_ENABLE | SW_U2_ACCEPT_ENABLE);
			mtu3_clrbits(mbase, U3D_LTSSM_CTRL, SOFT_U3_EXIT_EN);
			mtu3_setbits(mbase, U3D_USB2_TEST_MODE, U2U3_AUTO_SWITCH);
			mtu3_setbits(mbase, U3D_U3U2_SWITCH_CTRL, SOFTCON_CLR_AUTO_EN);
		}
		mtu3_clrbits(mbase, U3D_LINK_RESET_INFO, WTCHRP_MSK);
		mtu3_setbits(mbase, U3D_POWER_MANAGEMENT, LPM_HRWE);
		mtu3_writel(mbase, U3D_DEVICE_CONF, 0);
		if (mtu->gen2cp)
			mtu3_writel(mbase, U3D_QFCR, ~0x0);
		if (mtu->speed >= USB_SPEED_HIGH)
			mtu3_setbits(mbase, U3D_POWER_MANAGEMENT, HS_ENABLE);
		else
			mtu3_clrbits(mbase, U3D_POWER_MANAGEMENT, HS_ENABLE);
		if (mtu->is_active && ssusb->force_vbus)
			mtu3_setbits(mbase, U3D_MISC_CTRL, VBUS_FRC_EN | VBUS_ON);
	}

	/* As mtu3 left it, its resume switches on what it needs */
	mtu3_writel(ibase, SSUSB_U3_CTRL(0), vals[3]);
	mtu3_writel(ibase, SSUSB_U2_CTRL(0), vals[4]);
	mtu3_writel(ibase, U3D_SSUSB_IP_PW_CTRL2, vals[1]);
}

static int usbback_suspend_late(struct device *dev)
{
	struct ssusb_mtk *ssusb = dev_get_drvdata(usb);
	int i;

	if (!ssusb || clk_bulk_prepare_enable(BULK_CLKS_CNT, ssusb->clks))
		return 0;
	for (i = 0; i < ARRAY_SIZE(regs); i++)
		vals[i] = mtu3_readl(ssusb->ippc_base, regs[i]);
	clk_bulk_disable_unprepare(BULK_CLKS_CNT, ssusb->clks);
	return 0;
}

static int usbback_resume_early(struct device *dev)
{
	struct ssusb_mtk *ssusb = dev_get_drvdata(usb);
	void __iomem *ibase;
	int i;

	if (!ssusb || clk_bulk_prepare_enable(BULK_CLKS_CNT, ssusb->clks))
		return 0;
	ibase = ssusb->ippc_base;
	if (!(mtu3_readl(ibase, U3D_SSUSB_IP_PW_CTRL0) & SSUSB_IP_SW_RST))
		goto out;

	count++;
	/* The PHY framework counts one init and no power-on now, so call the operations below its counters */
	for (i = 0; i < ssusb->num_phys; i++) {
		const struct phy_ops *ops = ssusb->phys[i]->ops;

		ops->exit(ssusb->phys[i]);
		ops->init(ssusb->phys[i]);
		ops->power_on(ssusb->phys[i]);
	}
	mtu3_setbits(ibase, U3D_SSUSB_IP_PW_CTRL0, SSUSB_IP_SW_RST);
	udelay(1);
	mtu3_clrbits(ibase, U3D_SSUSB_IP_PW_CTRL0, SSUSB_IP_SW_RST);
	for (i = 0; i < ARRAY_SIZE(regs); i++)
		mtu3_writel(ibase, regs[i], vals[i]);
	dev_info(usb, "usbback: USB lost its state, set up again as %s\n", ssusb->is_host ? "host" : "device");
	if (!ssusb->is_host && ssusb->u3d)
		device_part(ssusb);
	else if (ssusb->is_host)
		rebind = true;
	for (i = 0; i < ssusb->num_phys; i++)
		ssusb->phys[i]->ops->power_off(ssusb->phys[i]);
out:
	clk_bulk_disable_unprepare(BULK_CLKS_CNT, ssusb->clks);
	return 0;
}

/* The xHCI lost its rings and its devices: bind it again when the tasks run */
static int usbback_event(struct notifier_block *nb, unsigned long event, void *unused)
{
	struct ssusb_mtk *ssusb = dev_get_drvdata(usb);

	if (event != PM_POST_SUSPEND || !rebind)
		return NOTIFY_DONE;
	rebind = false;
	if (ssusb && ssusb->is_host && ssusb->host_dev && device_is_bound(ssusb->host_dev)) {
		device_release_driver(ssusb->host_dev);
		dev_info(usb, "usbback: xHCI bound again: %d\n", device_attach(ssusb->host_dev));
	}
	return NOTIFY_DONE;
}

static struct notifier_block usbback_nb = { .notifier_call = usbback_event };
static const struct dev_pm_ops usbback_pm = { LATE_SYSTEM_SLEEP_PM_OPS(usbback_suspend_late, usbback_resume_early) };
static struct platform_driver usbback_driver = { .driver = { .name = "usbback", .pm = &usbback_pm } };

static int __init usbback_init(void)
{
	int ret;

	usb = bus_find_device_by_name(&platform_bus_type, NULL, "11201000.usb");
	if (!usb)
		return -ENODEV;
	if (!usb->driver || strcmp(usb->driver->name, "mtu3") || !dev_get_drvdata(usb)) {
		ret = -ENODEV;
		goto put;
	}
	ret = platform_driver_register(&usbback_driver);
	if (ret)
		goto put;
	pdev = platform_device_register_simple("usbback", -1, NULL, 0);
	if (IS_ERR(pdev)) {
		ret = PTR_ERR(pdev);
		platform_driver_unregister(&usbback_driver);
		goto put;
	}
	return register_pm_notifier(&usbback_nb);
put:
	put_device(usb);
	return ret;
}

static void __exit usbback_exit(void)
{
	unregister_pm_notifier(&usbback_nb);
	platform_device_unregister(pdev);
	platform_driver_unregister(&usbback_driver);
	put_device(usb);
}
module_init(usbback_init);
module_exit(usbback_exit);
MODULE_DESCRIPTION("TB375FC: set USB up again after a sleep with INFRA off");
MODULE_LICENSE("GPL");
