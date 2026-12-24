// SPDX-License-Identifier: GPL-2.0-only
/*
 * Test module: wake the APU (the AI processor) one time as the stock kernel does at start, then let it
 * go off, and check after each step if its register engine (ARE) answers the SPM. The SPM waits for this
 * answer, without a limit, before it switches INFRA off.
 *
 * insmod apuwake.ko steps=<bits>: 1 wake, 2 clocks on, 4 sleep request from the CPU. The insmod always
 * "fails", so that the module does not stay loaded. A restart undoes everything.
 */
#include <linux/arm-smccc.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/module.h>

#define APUSYS_CONTROL	0xc200051e
#define PWR_RCX		26	/* argument: 0 AFC on, 1 wake the RPC, 2 clocks on */

#define TOP_CON		0x00
#define TOP_SEL		0x04
#define STATUS		0x14
#define STATUS_1	0x34
#define INTF_PWR_RDY	0x44
#define PWR_ACK		0x48

#define SPM2APU_CON	0x414
#define ARE_REQ		BIT(4)
#define ARE_ACK		BIT(8)

static unsigned int steps;
module_param(steps, uint, 0);
static void __iomem *spm, *rpc;

static long smc(unsigned long op)
{
	struct arm_smccc_res r;

	arm_smccc_smc(APUSYS_CONTROL, PWR_RCX, op, 0, 0, 0, 0, 0, &r);
	return r.a0;
}

static void show(const char *when)
{
	u32 v, old = readl(spm + SPM2APU_CON);
	int off, on;

	writel(old & ~ARE_REQ, spm + SPM2APU_CON);
	off = readl_poll_timeout(spm + SPM2APU_CON, v, !(v & ARE_ACK), 5, 20000);
	pr_info("apuwake: %s: request 0 %s, %08x\n", when, off ? "NO ANSWER" : "ok", v);
	writel(old | ARE_REQ, spm + SPM2APU_CON);
	on = readl_poll_timeout(spm + SPM2APU_CON, v, v & ARE_ACK, 5, 20000);
	pr_info("apuwake: %s: request 1 %s, %08x; CON %08x SEL %08x STATUS %08x %08x RDY %08x ACK %08x\n",
		when, on ? "NO ANSWER" : "ok", v, readl(rpc + TOP_CON), readl(rpc + TOP_SEL),
		readl(rpc + STATUS), readl(rpc + STATUS_1), readl(rpc + INTF_PWR_RDY), readl(rpc + PWR_ACK));
}

static int __init apuwake_init(void)
{
	long a, b;
	u32 v;
	int ret;

	spm = ioremap(0x1c001000, 0x1000);
	rpc = ioremap(0x190f0000, 0x1000);
	if (!spm || !rpc)
		goto out;
	show("before");
	if (steps & 1) {
		a = smc(0);
		b = smc(1);
		ret = readl_poll_timeout(rpc + INTF_PWR_RDY, v, v & 1, 50, 10000);
		ret = ret ?: readl_poll_timeout(rpc + STATUS_1, v, v & BIT(13), 50, 10000);
		ret = ret ?: readl_poll_timeout(rpc + PWR_ACK, v, v & 3, 50, 10000);
		pr_info("apuwake: wake: firmware %ld %ld, poll %d\n", a, b, ret);
		show("awake");
		if (!ret && steps & 2) {
			pr_info("apuwake: clocks: firmware %ld\n", smc(2));
			show("clocks on");
		}
	}
	if (steps & 4) {
		writel(BIT(12), rpc + TOP_CON);
		udelay(10);
		writel(readl(rpc + TOP_SEL) | BIT(7), rpc + TOP_SEL);
		udelay(10);
		pr_info("apuwake: sleep request: SEL %08x\n", readl(rpc + TOP_SEL));
		writel(1, rpc + TOP_CON);
		ret = readl_poll_timeout(rpc + INTF_PWR_RDY, v, !(v & 1), 50, 50000);
		ret = ret ?: readl_poll_timeout(rpc + STATUS, v, v & 1, 50, 10000);
		pr_info("apuwake: sleep: poll %d\n", ret);
		show("asleep");
	}
out:
	if (rpc)
		iounmap(rpc);
	if (spm)
		iounmap(spm);
	return -EAGAIN;
}
module_init(apuwake_init);
MODULE_DESCRIPTION("TB375FC test: wake the APU one time");
MODULE_LICENSE("GPL");
