// SPDX-License-Identifier: GPL-2.0-only
/*
 * A simulated NPU in place of fw.c, for a virtual machine: tests mdw.c without the hardware. apu/sim/run.sh starts it.
 *
 * It answers the questions of the driver and runs commands. It reads each command by its IOVA as the firmware does,
 * and checks the format and the table of allowed blocks. The first command buffer of a part says what to do:
 * copy "size" bytes from "src" to "dst" with an XOR. An access to an address that is not mapped counts as a fault.
 */
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/xarray.h>
#include "apu.h"

/* Units and memory as the firmware of the tablet reports them (warm-20261226-220847.log) */
#define VLM		0x2000000ULL
#define VLM_SIZE	0x600000
#define TEST_MAGIC	0x5445u

enum { M_GOOD, M_STATUS, M_HANG, M_PART, M_TWICE, M_NO_SEND, M_GARBAGE, M_LATE };
static int mode;
module_param(mode, int, 0644);
static bool stock;	/* commands of the stock software: check and show them, and answer without any work */
module_param(stock, bool, 0644);
static int delay_us = 100;
module_param(delay_us, int, 0644);
static int faults, runs, bad;	/* bad: a command in a wrong format */
module_param(faults, int, 0644);
module_param(runs, int, 0444);
module_param(bad, int, 0644);

struct device *apu_dev;
static struct platform_device *pdev;
static DEFINE_XARRAY(table);
static DEFINE_MUTEX(mem);		/* an access of the NPU and a change of the table do not overlap */
static bool failed, on;
static atomic_t cycle, hangs, busy;		/* the number of starts, and the runs that hang now */
static DEFINE_SPINLOCK(q_lock);
static LIST_HEAD(queue);
static DECLARE_WAIT_QUEUE_HEAD(q_wait);
static struct task_struct *core[2];
static u8 *vlm;			/* one for each core: the firmware gives a command its own part */

struct job { struct list_head node; u64 sync, iova; u32 size; };
struct work { u32 magic, size; u64 src, dst; u32 xor, pad; };

struct head {
	u64 session_id, cmd_id, inference_id;
	u32 pid, tgid, priority, hardlimit, softlimit, fastmem_ms, power_plcy, power_dtime, power_etime, app_type;
	u32 num_subcmds, subcmds_offset, num_cmdbufs, cmdbuf_infos_offset, ammu_offset, adj_matrix_offset, exec_infos_offset;
	u32 num_links, link_offset, inference_ms, tolerance_ms, cmd_done;
} __packed;
struct sub { u32 type, x[15], first, num, last; } __packed;
struct cbuf { u64 va; u32 size; } __packed;
struct ammu { u32 cb_head, table, size; } __packed;
struct blocks { u32 ext_slb, mask[2]; u8 en_num[2], mem_mask, start, page; };

static bool allowed(const struct blocks *b, u64 iova)
{
	if (!b)
		return true;
	if (iova >= SZ_4G)
		return (iova - SZ_4G) >> 29 < 32 && b->mask[1] & BIT((iova - SZ_4G) >> 29) && b->mem_mask & 2;
	return iova >= SZ_1G && b->mask[0] & BIT((iova - SZ_1G) >> 27) && b->mem_mask & 1;
}

/* One access of the NPU to memory. iova: real address of the IOMMU */
static int access(const struct blocks *b, u64 iova, void *p, size_t n, bool write)
{
	while (n) {
		size_t part = min_t(size_t, n, PAGE_SIZE - offset_in_page(iova));
		void *e;

		mutex_lock(&mem);
		e = xa_load(&table, iova >> PAGE_SHIFT);
		if (!e || !allowed(b, iova)) {
			mutex_unlock(&mem);
			pr_err("fake: FAULT at %#llx, %s, %s\n", iova, write ? "write" : "read", e ? "block not allowed" : "not mapped");
			faults++;
			return -EFAULT;
		}
		e = phys_to_virt(PFN_PHYS(xa_to_value(e))) + offset_in_page(iova);
		if (write)
			memcpy(e, p, part);
		else
			memcpy(p, e, part);
		mutex_unlock(&mem);
		iova += part;
		p += part;
		n -= part;
	}
	return 0;
}

/* Data address as a unit sees it */
static int data(int cpu, const struct blocks *b, u64 va, void *p, size_t n, bool write)
{
	if (va >= VLM && va + n <= VLM + VLM_SIZE) {
		if (write)
			memcpy(vlm + cpu * VLM_SIZE + (va - VLM), p, n);
		else
			memcpy(p, vlm + cpu * VLM_SIZE + (va - VLM), n);
		return 0;
	}
	return access(b, va + 0x20000000ULL, p, n, write);
}

static int wrong(const char *what, u64 v)
{
	pr_err("fake: WRONG FORMAT: %s %#llx\n", what, v);
	bad++;
	return -EINVAL;
}

/* Gives the bits of the parts that failed. hung: keep on writing until the driver has recovered */
static int run(int cpu, struct job *j, u64 *fails, bool hung)
{
	struct head h;
	struct ammu a;
	struct blocks b;
	unsigned int i, k;
	u8 *page = kmalloc(PAGE_SIZE, GFP_KERNEL);
	int ret, now = atomic_read(&cycle);

	if (!page)
		return -ENOMEM;
	if (hung)
		atomic_inc(&hangs);
	ret = access(NULL, j->iova, &h, sizeof(h), false);
	if (ret)
		goto out;
	ret = -EINVAL;
	if (!h.num_subcmds || h.num_subcmds > 64 || h.cmd_done || !h.pid)
		wrong("head", h.num_subcmds);
	else if (h.exec_infos_offset + 32 + 44 * h.num_subcmds > j->size)
		wrong("size", j->size);
	else
		ret = access(NULL, j->iova + h.ammu_offset, &a, sizeof(a), false) ?: access(NULL, a.table, &b, sizeof(b), false);
	if (!ret && (a.size != sizeof(b) || !allowed(&b, a.cb_head) || !xa_load(&table, a.cb_head >> PAGE_SHIFT)))
		ret = wrong("table", a.cb_head);
	for (i = 0; !ret && i < h.num_subcmds; i++) {
		struct sub s;
		struct cbuf c;
		struct work w;
		u32 count = 0, off;

		ret = access(&b, j->iova + h.subcmds_offset + i * sizeof(s), &s, sizeof(s), false);
		if (ret)
			break;
		if (!s.num || s.first + s.num > h.num_cmdbufs) {
			ret = wrong("part", s.first);
			break;
		}
		ret = access(&b, j->iova + h.cmdbuf_infos_offset + s.first * sizeof(c), &c, sizeof(c), false) ?:
			access(&b, c.va, &w, min_t(u32, sizeof(w), c.size), false);
		if (ret)
			break;
		if (stock) {
			pr_info("fake: command %llu, part %u of %u: unit %u, suggest %u, VLM %#x, context %u, boost %u, pack %u, affinity %#x, trigger %u\n",
				h.cmd_id, i, h.num_subcmds, s.type, s.x[0], s.x[1], s.x[2], s.x[4], s.x[12], s.x[13], s.x[14]);
			for (k = 0; !ret && k < s.num; k++) {
				u8 first[48] = {};

				ret = access(&b, j->iova + h.cmdbuf_infos_offset + (s.first + k) * sizeof(c), &c, sizeof(c), false);
				for (off = 0; !ret && off < c.size; off += PAGE_SIZE)
					ret = access(&b, c.va + off, page, min_t(u32, PAGE_SIZE, c.size - off), false);
				ret = ret ?: access(&b, c.va, first, min_t(u32, sizeof(first), c.size), false);
				pr_info("fake:   buffer %u: %#llx, %u bytes: %*ph\n", k, c.va, c.size, 48, first);
			}
			continue;
		}
		if (w.magic != TEST_MAGIC) {
			ret = wrong("magic", w.magic);
			break;
		}
		do {
			for (off = 0; off < w.size; off += PAGE_SIZE) {
				u32 n = min_t(u32, PAGE_SIZE, w.size - off);

				if (atomic_read(&cycle) != now)
					break;
				if (data(cpu, &b, w.src + off, page, n, false))
					break;
				for (k = 0; k < n; k++)
					page[k] ^= w.xor;
				if (data(cpu, &b, w.dst + off, page, n, true))
					break;
				count += n;
			}
			if (hung)
				msleep(2);
		} while (hung && atomic_read(&cycle) == now && !kthread_should_stop());
		if (count < w.size)
			*fails |= BIT_ULL(i);
		if (s.num > 1) {	/* the second buffer takes the number of bytes */
			ret = access(&b, j->iova + h.cmdbuf_infos_offset + (s.first + 1) * sizeof(c), &c, sizeof(c), false) ?:
				access(&b, c.va, &count, sizeof(count), true);
			if (ret)
				break;
		}
	}
	if (!ret && !hung) {
		if (mode == M_PART)
			*fails |= 1;
		access(&b, j->iova + h.exec_infos_offset, fails, sizeof(*fails), true);
		if (mode == M_GARBAGE) {	/* all of the head and the offsets */
			memset(page, 0xff, PAGE_SIZE);
			access(&b, j->iova, page, sizeof(h), true);
		}
	}
out:
	if (hung)
		atomic_dec(&hangs);
	kfree(page);
	return ret;
}

struct answer { u64 sync; u32 id; s32 ret; u8 rest[56]; } __packed;

static int core_fn(void *x)
{
	while (!kthread_should_stop()) {
		struct job *j;
		struct answer a = { .id = 1 };
		u64 fails = 0;
		int m, ret;

		wait_event_interruptible(q_wait, kthread_should_stop() || !list_empty(&queue));
		spin_lock(&q_lock);
		j = list_first_entry_or_null(&queue, struct job, node);
		if (j) {
			list_del(&j->node);
			atomic_inc(&busy);
		}
		spin_unlock(&q_lock);
		if (!j)
			continue;
		m = mode;
		if (delay_us)
			fsleep(delay_us);
		if (m == M_LATE)	/* the answer comes before the end of apu_send() elsewhere, here it comes late */
			msleep(200);
		ret = run((long)x, j, &fails, m == M_HANG);
		runs++;
		a.sync = j->sync;
		a.ret = ret ? 2 : m == M_STATUS ? 3 : 0;
		if (m != M_HANG && !READ_ONCE(failed)) {
			if (m == M_TWICE) {
				mdw_message(&a, 12);
				a.sync += 1000000;
				mdw_message(&a, sizeof(a));
				a.sync -= 1000000;
				mdw_message(&a, sizeof(a));
			}
			mdw_message(&a, sizeof(a));
		}
		kfree(j);
		atomic_dec(&busy);
	}
	return 0;
}

bool apu_failed(void)
{
	return READ_ONCE(failed);
}

void apu_fail(const char *why)
{
	if (xchg(&failed, true))
		return;
	pr_err("fake: FAILED: %s\n", why);
	__module_get(THIS_MODULE);
	mdw_abort();
}

int apu_send(u32 id, const void *d, u32 len)
{
	const struct { u64 sync; u32 id; s32 ret; u64 ts, iova; u32 size; } __packed *m = d;
	struct job *j;

	if (READ_ONCE(failed))
		return -EIO;
	if (id != MSG_MIDWARE || len != 72 || m->id != 1)
		return wrong("message", id);
	if (mode == M_NO_SEND) {
		WRITE_ONCE(on, true);
		apu_fail("the test wants it");
		return -EIO;
	}
	j = kzalloc(sizeof(*j), GFP_KERNEL);
	if (!j)
		return -ENOMEM;
	j->sync = m->sync;
	j->iova = m->iova;
	j->size = m->size;
	WRITE_ONCE(on, true);
	spin_lock(&q_lock);
	list_add_tail(&j->node, &queue);
	spin_unlock(&q_lock);
	wake_up_all(&q_wait);
	return 0;
}

int apu_call(u32 id, const void *req, void *reply, u32 len)
{
	u32 *r = reply;

	memmove(reply, req, len);
	if (id == MSG_APUMMU) {
		if (r[0] == 0) {	/* question */
			r[3] = 7;
			r[4] = 32;	/* as on the tablet: 192 MB */
			r[5] = VLM;
			r[6] = VLM_SIZE;
		}
		r[2] = 0;
	} else if (id == MSG_MIDWARE) {
		struct { u64 sync; u32 id; s32 ret; u32 what; u32 pad; } __packed *m = reply;
		u8 *h = reply + 16;	/* struct handshake: u32, then a union aligned to 8 */

		m->ret = 0;
		switch (m->what) {
		case 0:
			*(u32 *)(h + 16) = 4;
			*(u64 *)(h + 24) = 0xd6;
			*(u64 *)(h + 32) = 0x36;
			break;
		case 1:
			switch (*(u32 *)(h + 8)) {
			case 1:
				*(u32 *)(h + 12) = 2;
				memcpy(h + 16, "0x15556", 7);
				break;
			case 4:
				*(u32 *)(h + 12) = 2;
				memcpy(h + 16, "\x0b\x01\x01", 3);
				break;
			default:
				*(u32 *)(h + 12) = 1;
			}
			break;
		case 3:
			*(u64 *)(h + 16) = *(u32 *)(h + 8) == 1 ? VLM : 0;
			*(u32 *)(h + 24) = *(u32 *)(h + 8) == 1 ? VLM_SIZE : 0x300000;
			break;
		}
	}
	return 0;
}

int apu_unmap(struct sg_table *sgt, u64 iova)
{
	struct scatterlist *sg;
	size_t off;
	int i;

	if (READ_ONCE(failed) && READ_ONCE(on))
		return -EBUSY;
	mutex_lock(&mem);
	for_each_sgtable_dma_sg(sgt, sg, i)
		for (off = 0; off < sg_dma_len(sg); off += PAGE_SIZE, iova += PAGE_SIZE)
			if (!xa_erase(&table, iova >> PAGE_SHIFT)) {
				pr_err("fake: unmap of %#llx, which is not mapped\n", iova);
				bad++;
			}
	mutex_unlock(&mem);
	return 0;
}

int apu_map(struct sg_table *sgt, u64 iova, size_t range)
{
	struct scatterlist *sg;
	size_t off, done = 0;
	int i, ret = 0;

	for_each_sgtable_dma_sg(sgt, sg, i)
		done += sg_dma_len(sg);
	if (!done || done > range)
		return -EINVAL;
	done = 0;
	mutex_lock(&mem);
	for_each_sgtable_dma_sg(sgt, sg, i)
		for (off = 0; off < sg_dma_len(sg); off += PAGE_SIZE, done += PAGE_SIZE) {
			ret = xa_insert(&table, (iova + done) >> PAGE_SHIFT, xa_mk_value(PHYS_PFN(sg_dma_address(sg) + off)), GFP_KERNEL);
			if (ret) {
				pr_err("fake: map of %#llx: %d\n", iova + done, ret);
				bad++;
				goto out;
			}
		}
out:
	while (ret && done) {
		done -= PAGE_SIZE;
		xa_erase(&table, (iova + done) >> PAGE_SHIFT);
	}
	mutex_unlock(&mem);
	return ret;
}

phys_addr_t apu_phys(u64 iova)
{
	void *e = xa_load(&table, iova >> PAGE_SHIFT);

	return e ? PFN_PHYS(xa_to_value(e)) : 0;
}

static int recover_set(const char *val, const struct kernel_param *kp)
{
	struct job *j, *n;
	LIST_HEAD(old);

	if (!READ_ONCE(failed))
		return -EINVAL;
	WRITE_ONCE(on, false);
	spin_lock(&q_lock);
	list_splice_init(&queue, &old);	/* the power is off: what waited is gone */
	spin_unlock(&q_lock);
	list_for_each_entry_safe(j, n, &old, node)
		kfree(j);
	atomic_inc(&cycle);
	do
		msleep(20);
	while (atomic_read(&hangs) || atomic_read(&busy));
	WRITE_ONCE(failed, false);
	mdw_recovered();
	module_put(THIS_MODULE);
	return 0;
}
static const struct kernel_param_ops recover_ops = { .set = recover_set };
module_param_cb(recover, &recover_ops, NULL, 0200);

static int mapped_get(char *b, const struct kernel_param *kp)
{
	unsigned long i, n = 0;
	void *e;

	xa_for_each(&table, i, e)
		n++;
	return sysfs_emit(b, "%lu\n", n);
}
static const struct kernel_param_ops mapped_ops = { .get = mapped_get };
module_param_cb(mapped, &mapped_ops, NULL, 0444);

static int __init fake_init(void)
{
	int i, ret;

	vlm = vzalloc(2 * VLM_SIZE);
	if (!vlm)
		return -ENOMEM;
	pdev = platform_device_register_simple("mtk_apu", PLATFORM_DEVID_NONE, NULL, 0);
	if (IS_ERR(pdev)) {
		vfree(vlm);
		return PTR_ERR(pdev);
	}
	apu_dev = &pdev->dev;
	ret = dma_set_mask_and_coherent(apu_dev, DMA_BIT_MASK(35));
	for (i = 0; !ret && i < 2; i++) {
		core[i] = kthread_run(core_fn, (void *)(long)i, "fake-npu%d", i);
		ret = PTR_ERR_OR_ZERO(core[i]);
	}
	return ret ?: mdw_init();
}
module_init(fake_init);

static void __exit fake_exit(void)
{
	unsigned long i, n = 0;
	void *e;

	mdw_exit();
	for (i = 0; i < 2; i++)
		kthread_stop(core[i]);
	xa_for_each(&table, i, e)
		n++;
	pr_info("fake: end: %lu pages still mapped (7 for the MDLA is right), faults %d, wrong %d, runs %d\n", n, faults, bad, runs);
	xa_destroy(&table);
	platform_device_unregister(pdev);
	vfree(vlm);
}
module_exit(fake_exit);
MODULE_DESCRIPTION("TB375FC: simulated NPU for a test of mdw.c");
MODULE_LICENSE("GPL");
