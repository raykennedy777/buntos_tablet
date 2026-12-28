// SPDX-License-Identifier: GPL-2.0-only
/*
 * TB375FC (MT6897): APU driver, part 2: /dev/apusys for the stock library libapu_mdw.so.
 *
 * Memory: a buffer is a dma-buf. MAP gives it an address for the APU. The units see a data buffer 512 MB below
 * its IOVA, and command buffers and the memory inside the APU (VLM) at their own address. The firmware gets a
 * table with each command that says which blocks of the address space the session uses.
 *
 * Commands: the parts of a command are copied to uncached memory of the session, the firmware gets one message,
 * and its answer signals a fence. The formats come from the stock driver (midware/2.0, command format 4).
 */
#include <linux/dma-buf.h>
#include <linux/dma-fence.h>
#include <linux/dma-mapping.h>
#include <linux/file.h>
#include <linux/genalloc.h>
#include <linux/idr.h>
#include <linux/iosys-map.h>
#include <linux/iova.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/sched/clock.h>
#include <linux/sched/signal.h>
#include <linux/slab.h>
#include <linux/sync_file.h>
#include <linux/thermal.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include "apu.h"
#include "mdw_uapi.h"

#define EVA_OFFSET	0x20000000ULL
#define ALIGN_DEF	16
#define POOL_SIZE	SZ_4M
#define POOL_ORDER	8		/* blocks of 256 bytes */
#define SC_MAX		64
#define CB_MAX		1024
#define CMD_SIZE_MAX	SZ_64M
#define BUF_SIZE_MAX	SZ_1G
#define UNIT_MVPU	6
#define UNITS		32
#define MDLA_SIZE	0x7000

static unsigned int cmd_timeout = 30;
module_param(cmd_timeout, uint, 0644);
MODULE_PARM_DESC(cmd_timeout, "seconds until a command without an answer is a failure");
static unsigned int mem_limit = 1536;
module_param(mem_limit, uint, 0644);
MODULE_PARM_DESC(mem_limit, "MB of memory for all programs together");
static unsigned int boost_max = 100;
module_param(boost_max, uint, 0644);
MODULE_PARM_DESC(boost_max, "limit for the speed that a program asks for, 0 to 100");
static unsigned int heat_limit = 85;
module_param(heat_limit, uint, 0644);
MODULE_PARM_DESC(heat_limit, "degrees Celsius of the APU at a long load. The speed goes down from 100 at 7 degrees less to 10 at 3 degrees more");
static unsigned int heat_speed = 100;
module_param(heat_speed, uint, 0444);
MODULE_PARM_DESC(heat_speed, "highest speed that the heat allows now");
static bool times;
module_param(times, bool, 0644);
MODULE_PARM_DESC(times, "log start, end and speed of each part of a command");
static atomic_long_t mem_used;		/* pages */
static int mem_used_get(char *b, const struct kernel_param *kp)
{
	return sysfs_emit(b, "%ld\n", atomic_long_read(&mem_used) >> (20 - PAGE_SHIFT));
}
static const struct kernel_param_ops mem_used_ops = { .get = mem_used_get };
module_param_cb(mem_used, &mem_used_ops, NULL, 0444);
MODULE_PARM_DESC(mem_used, "MB in use now");

/* ---- messages to the firmware ---- */
enum { IPI_CMD = 1, IPI_HANDSHAKE = 2 };
enum { HS_BASIC = 0, HS_DEV = 1, HS_MEM = 3 };
enum { ST_OK, ST_BUSY, ST_ERR, ST_TIMEOUT, ST_ABORT };

struct handshake {
	u32 h_id;
	union {
		struct {
			u64 magic;
			u32 version;
			u64 dev_bmp;
			u64 mem_bmp;
			u64 stat_iova;
			u32 stat_size;
			u32 power_gain_time;
		} basic;
		struct { u32 type, num; u8 meta[MDW_DEV_META_SIZE]; } dev;
		struct { u32 type; u64 start; u32 size; } mem;
	};
};

struct mdw_msg {
	u64 sync_id;
	u32 id;
	s32 ret;
	union {
		struct { u64 start_ts_ns, iova; u32 size; } __packed c;
		struct handshake h;
	};
} __packed;
static_assert(sizeof(struct mdw_msg) == 72);

struct ammu_msg {
	u32 cmd, option, ack, sn, data[12];
};
enum { AMMU_HANDSHAKE = 0, AMMU_DEFAULT_IOVA = 3, AMMU_GENERAL_S = 8 };

struct mdla_msg {
	u32 type0;
	u16 type1, dir;
	u64 data;
};

/* ---- one command in memory, for the firmware ---- */
struct rv_cmd {
	u64 session_id, cmd_id, inference_id;
	u32 pid, tgid, priority, hardlimit, softlimit, fastmem_ms, power_plcy, power_dtime, power_etime, app_type;
	u32 num_subcmds, subcmds_offset, num_cmdbufs, cmdbuf_infos_offset, ammu_offset, adj_matrix_offset, exec_infos_offset;
	u32 num_links, link_offset, inference_ms, tolerance_ms, cmd_done;
} __packed;
static_assert(sizeof(struct rv_cmd) == 112);

struct rv_sc {
	u32 type, suggest_time, vlm_usage, vlm_ctx_id, vlm_force, boost, turbo_boost, min_boost, max_boost, hse_en;
	u32 driver_time, ip_time, bw, pack_id, affinity, trigger_type, cmdbuf_start_idx, num_cmdbufs, history_ip_time;
} __packed;

struct rv_cb { u64 device_va; u32 size; } __packed;
struct rv_ammu { u32 cb_head, table, table_size; } __packed;
struct rv_link { u32 producer_idx, consumer_idx, vid; u64 va, x, y; } __packed;

struct ammu_table {		/* the blocks of the address space that a session uses */
	u32 ext_slb;
	u32 mask[2];		/* 1-4 GB in blocks of 128 MB, 4-16 GB in blocks of 512 MB */
	u8 en_num[2], mem_mask, rsv_start, rsv_page;
};
static_assert(sizeof(struct ammu_table) == 20);

/* ---- objects ---- */
enum { R_LOW, R_HIGH, R_CMD, RANGES };
static struct iova_domain dom[RANGES];
static const u64 range_start[RANGES] = { IOVA_LOW, IOVA_HIGH, IOVA_CMD };
static const u64 range_end[RANGES] = { IOVA_CMD, IOVA_END, IOVA_CMD_END };

struct buf {			/* memory that this driver has allocated */
	size_t size;
	struct page **pages;	/* NULL: memory inside the APU */
	struct sg_table sgt;
	bool cached, high;
	u32 type;
};

struct map {			/* a dma-buf with an address for the APU, in one session */
	struct list_head node;
	struct dma_buf *dbuf;
	struct dma_buf_attachment *att;
	struct sg_table *sgt;
	struct iova *iova;
	int range;
	unsigned int count;
	u32 type;
	u64 va;
};

struct chunk {			/* memory of a session for its commands */
	struct list_head node;
	struct buf *b;
	void *cpu;
	struct iova *iova;
};

struct sess {
	struct kref ref;
	struct mutex lock;
	u32 id, count;
	struct list_head maps, dead, chunks;
	struct idr cmds;
	struct gen_pool *pool;
	u32 head;		/* address of the newest chunk */
	struct ammu_table table;
	int running;
};

struct cb {
	struct dma_buf *dbuf;
	struct iosys_map cpu;
	u32 size, ofs, dir;
};

struct piece { void *cpu; dma_addr_t iova; size_t size; };

struct cmd {
	struct kref ref;
	struct sess *s;
	int id;
	u64 kid;
	struct mdw_cmd_in in;
	struct mdw_subcmd_info *sc;
	struct cb *cb;
	unsigned int num_cb;
	u8 *adj;
	struct piece cbs, rv;		/* copies of the command buffers, and the command itself */
	struct cb exec;
	u32 sc_ofs;
	u32 exec_size, exec_ofs;	/* the copy in rv is not to be trusted: the APU can write there */
	u64 inference;
	/* one run */
	bool running;
	struct completion done;
	struct dma_fence *fence, *wait;
	struct work_struct trigger, finish;
	struct delayed_work timeout;
	struct list_head node, kept;
	u64 sync, start;
	int ret;
};

static u32 dev_num[UNITS], mem_size[MDW_MEM_TYPE_MAX];
static u8 dev_meta[UNITS][MDW_DEV_META_SIZE];
static u64 dev_mask, mem_mask, vlm_start;

static LIST_HEAD(running);
static DEFINE_SPINLOCK(run_lock);
static atomic64_t ids = ATOMIC64_INIT(0);
static struct workqueue_struct *wq;
static void abort_fn(struct work_struct *w);
static DECLARE_WORK(abort_work, abort_fn);

static DEFINE_MUTEX(vlm_lock);
static struct chunk *vlm_dram;
static u32 vlm_dram_size;
static u32 ammu_sn;

/* What the APU could still write to after a failure. mdw_recovered() frees it when the APU has gone off */
static DEFINE_MUTEX(kept_lock);
static LIST_HEAD(kept_maps);
static LIST_HEAD(kept_chunks);
static LIST_HEAD(kept_cmds);

/* ---- memory ---- */
static void buf_free(struct buf *b)
{
	size_t i;

	if (b->pages) {
		if (b->sgt.sgl) {
			dma_unmap_sgtable(apu_dev, &b->sgt, DMA_BIDIRECTIONAL, DMA_ATTR_SKIP_CPU_SYNC);
			sg_free_table(&b->sgt);
		}
		for (i = 0; i < b->size >> PAGE_SHIFT; i++)
			if (b->pages[i])
				__free_page(b->pages[i]);
		kvfree(b->pages);
		atomic_long_sub(b->size >> PAGE_SHIFT, &mem_used);
	}
	kfree(b);
}

static struct buf *buf_alloc(size_t size, bool cached)
{
	struct buf *b = kzalloc(sizeof(*b), GFP_KERNEL);
	size_t n, i, j;
	int ret = -ENOMEM;

	if (!b)
		return ERR_PTR(-ENOMEM);
	b->size = PAGE_ALIGN(size);
	b->cached = cached;
	n = b->size >> PAGE_SHIFT;
	if (atomic_long_add_return(n, &mem_used) > (long)mem_limit << (20 - PAGE_SHIFT)) {
		pr_err_ratelimited("mtk_apu: the limit of %u MB is reached\n", mem_limit);
		goto err_used;
	}
	b->pages = kvcalloc(n, sizeof(*b->pages), GFP_KERNEL);
	if (!b->pages)
		goto err_used;
	for (i = 0; i < n; ) {
		struct page *p = NULL;
		unsigned int order = 4;

		if (fatal_signal_pending(current)) {
			ret = -EINTR;
			goto err;
		}
		if (n - i >= 16)	/* 64 KB: one entry of the IOMMU */
			p = alloc_pages(GFP_KERNEL | __GFP_ZERO | __GFP_NOWARN | __GFP_NORETRY, order);
		if (p)
			split_page(p, order);
		else
			p = alloc_pages(GFP_KERNEL | __GFP_ZERO | __GFP_RETRY_MAYFAIL, order = 0);
		if (!p)
			goto err;
		for (j = 0; j < 1U << order; j++)
			b->pages[i++] = p + j;
	}
	ret = sg_alloc_table_from_pages(&b->sgt, b->pages, n, 0, b->size, GFP_KERNEL);
	if (ret) {
		b->sgt.sgl = NULL;
		goto err;
	}
	/* This also writes the zeros from the cache to the memory */
	ret = dma_map_sgtable(apu_dev, &b->sgt, DMA_BIDIRECTIONAL, 0);
	if (ret) {
		sg_free_table(&b->sgt);
		b->sgt.sgl = NULL;
		goto err;
	}
	return b;
err:
	buf_free(b);
	return ERR_PTR(ret);
err_used:
	atomic_long_sub(n, &mem_used);
	kfree(b);
	return ERR_PTR(ret);
}

static pgprot_t buf_prot(struct buf *b, pgprot_t p)
{
	return b->cached ? p : pgprot_writecombine(p);
}

static struct iova *iova_get(int range, size_t size)
{
	return alloc_iova(&dom[range], PFN_UP(size), (range_end[range] >> PAGE_SHIFT) - 1, true);
}

static u64 iova_of(struct iova *i)
{
	return (u64)i->pfn_lo << PAGE_SHIFT;
}

static void chunk_free(struct chunk *c)
{
	if (c->cpu)
		vunmap(c->cpu);
	c->cpu = NULL;
	if (apu_unmap(&c->b->sgt, iova_of(c->iova))) {	/* the APU can still use it: keep the memory and the address */
		mutex_lock(&kept_lock);
		list_add(&c->node, &kept_chunks);
		mutex_unlock(&kept_lock);
		return;
	}
	__free_iova(&dom[R_CMD], c->iova);
	buf_free(c->b);
	kfree(c);
}

/* Uncached memory for the CPU and the APU, at the same address for all parts of the APU */
static struct chunk *chunk_alloc(size_t size)
{
	struct chunk *c = kzalloc(sizeof(*c), GFP_KERNEL);
	int ret = -ENOMEM;

	if (!c)
		return ERR_PTR(-ENOMEM);
	c->b = buf_alloc(size, false);
	if (IS_ERR(c->b)) {
		ret = PTR_ERR(c->b);
		goto free;
	}
	c->cpu = vmap(c->b->pages, c->b->size >> PAGE_SHIFT, VM_MAP, buf_prot(c->b, PAGE_KERNEL));
	if (!c->cpu)
		goto free_buf;
	c->iova = iova_get(R_CMD, c->b->size);
	if (!c->iova)
		goto unmap;
	ret = apu_map(&c->b->sgt, iova_of(c->iova), c->b->size);
	if (!ret)
		return c;
	__free_iova(&dom[R_CMD], c->iova);
unmap:
	vunmap(c->cpu);
free_buf:
	buf_free(c->b);
free:
	kfree(c);
	return ERR_PTR(ret);
}

/* ---- dma-buf ---- */
static int exp_attach(struct dma_buf *d, struct dma_buf_attachment *a)
{
	struct buf *b = d->priv;
	struct sg_table *t;
	int ret;

	if (!b->pages)
		return -EINVAL;
	t = kzalloc(sizeof(*t), GFP_KERNEL);
	if (!t)
		return -ENOMEM;
	ret = sg_alloc_table_from_pages(t, b->pages, b->size >> PAGE_SHIFT, 0, b->size, GFP_KERNEL);
	if (ret) {
		kfree(t);
		return ret;
	}
	a->priv = t;
	return 0;
}

static void exp_detach(struct dma_buf *d, struct dma_buf_attachment *a)
{
	sg_free_table(a->priv);
	kfree(a->priv);
}

static struct sg_table *exp_map(struct dma_buf_attachment *a, enum dma_data_direction dir)
{
	struct buf *b = a->dmabuf->priv;
	int ret = dma_map_sgtable(a->dev, a->priv, dir, b->cached ? 0 : DMA_ATTR_SKIP_CPU_SYNC);

	return ret ? ERR_PTR(ret) : a->priv;
}

/* No cache work: an unmap must not drop data that a program has just written. Programs use DMA_BUF_IOCTL_SYNC */
static void exp_unmap(struct dma_buf_attachment *a, struct sg_table *t, enum dma_data_direction dir)
{
	dma_unmap_sgtable(a->dev, t, dir, DMA_ATTR_SKIP_CPU_SYNC);
}

static int exp_begin(struct dma_buf *d, enum dma_data_direction dir)
{
	struct buf *b = d->priv;

	if (times)
		pr_info("mtk_apu: buffer %p: before the CPU, %d\n", b, dir);
	if (b->pages && b->cached)
		dma_sync_sgtable_for_cpu(apu_dev, &b->sgt, dir);
	return 0;
}

static int exp_end(struct dma_buf *d, enum dma_data_direction dir)
{
	struct buf *b = d->priv;

	if (times)
		pr_info("mtk_apu: buffer %p: after the CPU, %d\n", b, dir);
	if (b->pages && b->cached)
		dma_sync_sgtable_for_device(apu_dev, &b->sgt, dir);
	return 0;
}

static int exp_mmap(struct dma_buf *d, struct vm_area_struct *vma)
{
	struct buf *b = d->priv;

	if (!b->pages)
		return -EINVAL;
	vma->vm_page_prot = buf_prot(b, vma->vm_page_prot);
	vm_flags_set(vma, VM_DONTEXPAND | VM_DONTDUMP);
	return vm_map_pages(vma, b->pages, b->size >> PAGE_SHIFT);
}

static int exp_vmap(struct dma_buf *d, struct iosys_map *m)
{
	struct buf *b = d->priv;
	void *v;

	if (!b->pages)
		return -EINVAL;
	v = vmap(b->pages, b->size >> PAGE_SHIFT, VM_MAP, buf_prot(b, PAGE_KERNEL));
	if (!v)
		return -ENOMEM;
	iosys_map_set_vaddr(m, v);
	return 0;
}

static void exp_vunmap(struct dma_buf *d, struct iosys_map *m)
{
	vunmap(m->vaddr);
}

static void exp_release(struct dma_buf *d)
{
	buf_free(d->priv);
}

static const struct dma_buf_ops exp_ops = {
	.attach = exp_attach, .detach = exp_detach, .map_dma_buf = exp_map, .unmap_dma_buf = exp_unmap,
	.begin_cpu_access = exp_begin, .end_cpu_access = exp_end,
	.mmap = exp_mmap, .vmap = exp_vmap, .vunmap = exp_vunmap, .release = exp_release,
};

static int mem_alloc(union mdw_mem_args *args)
{
	DEFINE_DMA_BUF_EXPORT_INFO(info);
	u32 type = args->in.alloc.type, align = args->in.alloc.align;
	size_t size = args->in.alloc.size;
	u64 flags = args->in.alloc.flags;
	struct dma_buf *d;
	struct buf *b;
	int fd;

	if (!size || size > BUF_SIZE_MAX || align > SZ_16M || (align && !is_power_of_2(align)))
		return -EINVAL;
	switch (type) {
	case MDW_MEM_TYPE_MAIN:
		/* The address is aligned to the size, so a large alignment needs a large size */
		b = buf_alloc(max_t(size_t, size, align), flags & F_MDW_MEM_CACHEABLE);
		if (IS_ERR(b))
			return PTR_ERR(b);
		break;
	case MDW_MEM_TYPE_VLM:
	case MDW_MEM_TYPE_LOCAL:
		if (!(mem_mask & BIT_ULL(type)) || size > mem_size[MDW_MEM_TYPE_VLM])
			return -EINVAL;
		b = kzalloc(sizeof(*b), GFP_KERNEL);
		if (!b)
			return -ENOMEM;
		b->size = PAGE_ALIGN(size);
		break;
	default:
		return -EINVAL;
	}
	b->type = type;
	b->high = flags & F_MDW_MEM_HIGHADDR;
	info.ops = &exp_ops;
	info.size = b->size;
	info.flags = O_RDWR | O_CLOEXEC;
	info.priv = b;
	d = dma_buf_export(&info);
	if (IS_ERR(d)) {
		buf_free(b);
		return PTR_ERR(d);
	}
	fd = dma_buf_fd(d, O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		dma_buf_put(d);
		return fd;
	}
	if (times)
		pr_info("mtk_apu: buffer %p: %zu bytes, type %u, flags %#llx\n", b, b->size, type, flags);
	memset(args, 0, sizeof(*args));
	args->out.alloc.handle = fd;
	return 0;
}

/* The stock driver only adds blocks, so a session keeps them until it ends */
static void table_add(struct sess *s, u64 iova, size_t size)
{
	bool high = iova >= SZ_4G;
	u64 base = high ? SZ_4G : SZ_1G, last = iova + size - 1;
	int shift = high ? 29 : 27, i;

	for (i = (iova - base) >> shift; i <= (last - base) >> shift; i++)
		s->table.mask[high] |= BIT(i);
	s->table.en_num[high] = fls(s->table.mask[high]);
	s->table.mem_mask |= BIT(high);
}

static void map_free(struct map *m)
{
	if (m->iova) {
		if (apu_unmap(m->sgt, iova_of(m->iova))) {	/* the APU can still use it: keep all */
			mutex_lock(&kept_lock);
			list_add(&m->node, &kept_maps);
			mutex_unlock(&kept_lock);
			return;
		}
		__free_iova(&dom[m->range], m->iova);
		dma_buf_unmap_attachment_unlocked(m->att, m->sgt, DMA_BIDIRECTIONAL);
		dma_buf_detach(m->dbuf, m->att);
	}
	dma_buf_put(m->dbuf);
	kfree(m);
}

static void maps_free(struct list_head *l)
{
	struct map *m, *n;

	list_for_each_entry_safe(m, n, l, node) {
		list_del(&m->node);
		map_free(m);
	}
}

/* Takes over the reference to the dma-buf, also after an error */
static struct map *map_new(struct dma_buf *d, bool high)
{
	struct map *m = kzalloc(sizeof(*m), GFP_KERNEL);
	struct buf *b = d->ops == &exp_ops ? d->priv : NULL;
	int ret = -ENOMEM;

	if (!m)
		goto put;
	m->dbuf = d;
	m->count = 1;
	if (b && !b->pages) {
		m->type = b->type;
		m->va = vlm_start;
		return m;
	}
	m->range = high ? R_HIGH : R_LOW;
	m->att = dma_buf_attach(d, apu_dev);
	if (IS_ERR(m->att)) {
		ret = PTR_ERR(m->att);
		goto free;
	}
	m->sgt = dma_buf_map_attachment_unlocked(m->att, DMA_BIDIRECTIONAL);
	if (IS_ERR(m->sgt)) {
		ret = PTR_ERR(m->sgt);
		goto detach;
	}
	m->iova = iova_get(m->range, d->size);
	if (!m->iova)
		goto unmap;
	ret = apu_map(m->sgt, iova_of(m->iova), PAGE_ALIGN(d->size));
	if (ret)
		goto free_iova;
	m->va = iova_of(m->iova) - EVA_OFFSET;
	return m;
free_iova:
	__free_iova(&dom[m->range], m->iova);
unmap:
	dma_buf_unmap_attachment_unlocked(m->att, m->sgt, DMA_BIDIRECTIONAL);
detach:
	dma_buf_detach(d, m->att);
free:
	kfree(m);
put:
	dma_buf_put(d);
	return ERR_PTR(ret);
}

/* s->lock is held */
static struct map *map_find(struct sess *s, struct dma_buf *d)
{
	struct map *m;

	list_for_each_entry(m, &s->maps, node)
		if (m->dbuf == d)
			return m;
	return NULL;
}

static int buf_map(struct sess *s, union mdw_mem_args *args)
{
	bool high = args->in.map.flags & F_MDW_MEM_HIGHADDR;
	u32 size = args->in.map.size;
	struct dma_buf *d = dma_buf_get(args->in.map.handle);
	struct map *m;
	int ret = 0;

	if (IS_ERR(d))
		return PTR_ERR(d);
	if (!size || size > d->size || d->size > BUF_SIZE_MAX || !d->size ||
	    (d->ops == &exp_ops && ((struct buf *)d->priv)->high != high)) {
		dma_buf_put(d);
		return -EINVAL;
	}
	mutex_lock(&s->lock);
	m = map_find(s, d);
	if (m) {
		m->count++;
		dma_buf_put(d);
	} else {
		m = map_new(d, high);
		if (IS_ERR(m)) {
			ret = PTR_ERR(m);
			goto out;
		}
		list_add(&m->node, &s->maps);
		if (m->iova)
			table_add(s, iova_of(m->iova), d->size);
	}
	memset(args, 0, sizeof(*args));
	args->out.map.type = m->type;
	args->out.map.device_va = m->va;
out:
	mutex_unlock(&s->lock);
	return ret;
}

static int buf_unmap(struct sess *s, u64 handle)
{
	struct dma_buf *d = dma_buf_get(handle);
	struct map *m;
	int ret = 0;

	if (IS_ERR(d))
		return PTR_ERR(d);
	mutex_lock(&s->lock);
	m = map_find(s, d);
	if (!m) {
		ret = -EINVAL;
	} else if (!--m->count) {
		/* A command that runs can use each buffer of its session */
		if (s->running) {
			list_move(&m->node, &s->dead);
		} else {
			list_del(&m->node);
			map_free(m);
		}
	}
	mutex_unlock(&s->lock);
	dma_buf_put(d);
	return ret;
}

/* ---- sessions ---- */
static void sess_free(struct kref *r)
{
	struct sess *s = container_of(r, struct sess, ref);
	struct chunk *c, *n;

	maps_free(&s->maps);
	maps_free(&s->dead);
	if (s->pool)
		gen_pool_destroy(s->pool);
	list_for_each_entry_safe(c, n, &s->chunks, node)
		chunk_free(c);
	idr_destroy(&s->cmds);
	kfree(s);
}

/* s->lock is held */
static int piece_get(struct sess *s, struct piece *p, size_t size, int align)
{
	struct chunk *c;
	int ret;

	if (!s->pool) {
		s->pool = gen_pool_create(POOL_ORDER, NUMA_NO_NODE);
		if (!s->pool)
			return -ENOMEM;
	}
	p->size = size;
	p->cpu = gen_pool_dma_alloc_align(s->pool, size, &p->iova, align);
	if (p->cpu)
		return 0;
	c = chunk_alloc(max_t(size_t, POOL_SIZE, roundup_pow_of_two(size)));
	if (IS_ERR(c))
		return PTR_ERR(c);
	ret = gen_pool_add_virt(s->pool, (unsigned long)c->cpu, iova_of(c->iova), c->b->size, NUMA_NO_NODE);
	if (ret) {
		chunk_free(c);
		return ret;
	}
	list_add(&c->node, &s->chunks);
	s->head = iova_of(c->iova);
	table_add(s, iova_of(c->iova), c->b->size);
	p->cpu = gen_pool_dma_alloc_align(s->pool, size, &p->iova, align);
	return p->cpu ? 0 : -ENOMEM;
}

static void piece_put(struct sess *s, struct piece *p)
{
	if (p->cpu)
		gen_pool_free(s->pool, (unsigned long)p->cpu, p->size);
}

/* ---- commands ---- */
static const char *fence_driver(struct dma_fence *f)
{
	return "mtk_apu";
}

static const char *fence_timeline(struct dma_fence *f)
{
	return "command";
}

static const struct dma_fence_ops fence_ops = { .get_driver_name = fence_driver, .get_timeline_name = fence_timeline };

static int cb_open(struct cb *b, u64 handle, u32 size)
{
	int ret;

	b->dbuf = dma_buf_get(handle);
	if (IS_ERR(b->dbuf)) {
		ret = PTR_ERR(b->dbuf);
		b->dbuf = NULL;
		return ret;
	}
	ret = -EINVAL;
	/* Memory inside the APU has no address for the CPU, and dma_buf_vmap() gives a kernel warning for it */
	if (size && size <= b->dbuf->size && (b->dbuf->ops != &exp_ops || ((struct buf *)b->dbuf->priv)->pages))
		ret = dma_buf_vmap_unlocked(b->dbuf, &b->cpu);
	if (!ret && b->cpu.is_iomem) {	/* memory of a device: memcpy() is not right for it */
		dma_buf_vunmap_unlocked(b->dbuf, &b->cpu);
		ret = -EINVAL;
	}
	if (ret) {
		dma_buf_put(b->dbuf);
		b->dbuf = NULL;
		return ret;
	}
	b->size = size;
	return 0;
}

static void cb_close(struct cb *b)
{
	if (!b->dbuf)
		return;
	dma_buf_vunmap_unlocked(b->dbuf, &b->cpu);
	dma_buf_put(b->dbuf);
}

static void cmd_free(struct kref *r)
{
	struct cmd *c = container_of(r, struct cmd, ref);
	struct sess *s = c->s;
	unsigned int i;

	piece_put(s, &c->rv);
	piece_put(s, &c->cbs);
	for (i = 0; c->cb && i < c->num_cb; i++)
		cb_close(&c->cb[i]);
	cb_close(&c->exec);
	kvfree(c->cb);
	kfree(c->adj);
	kfree(c->sc);
	kfree(c);
	kref_put(&s->ref, sess_free);
}

static void cmd_put(struct cmd *c)
{
	kref_put(&c->ref, cmd_free);
}

/* A run has ended: the answer of the firmware, or a failure */
static void finish_fn(struct work_struct *w)
{
	struct cmd *c = container_of(w, struct cmd, finish);
	struct mdw_cmd_exec_info *e = c->exec.cpu.vaddr;
	struct sess *s = c->s;
	LIST_HEAD(dead);
	unsigned int i;
	int ret;

	cancel_delayed_work_sync(&c->timeout);
	mutex_lock(&s->lock);
	ret = c->ret;
	memcpy(e, c->rv.cpu + c->exec_ofs, c->exec_size);
	for (i = 0; i < c->num_cb; i++)
		if (c->cb[i].dir != MDW_CB_IN)
			memcpy(c->cb[i].cpu.vaddr, c->cbs.cpu + c->cb[i].ofs, c->cb[i].size);
	for (i = 0; times && i < c->in.exec.num_subcmds; i++) {
		struct mdw_subcmd_exec_info *x = c->rv.cpu + c->exec_ofs + sizeof(*e) + i * sizeof(*x);

		pr_info("mtk_apu: command %llu part %u: VLM %u, context %u, forced %u, turbo %u, speed %u to %u, HSE %u, bandwidth %u, pack %u, cores %#x, trigger %u, buffers %u\n",
			c->kid, i, c->sc[i].vlm_usage, c->sc[i].vlm_ctx_id, c->sc[i].vlm_force, c->sc[i].turbo_boost, c->sc[i].min_boost,
			c->sc[i].max_boost, c->sc[i].hse_en, c->sc[i].bw, c->sc[i].pack_id, c->sc[i].affinity, c->sc[i].trigger_type,
			c->sc[i].num_cmdbufs);
		pr_info("mtk_apu: command %llu part %u: unit %u, start %u, end %u, driver %u us, unit %u us, boost %u of %u, tcm %u, cores %#x, ret %d, after %*ph\n",
			c->kid, i, c->sc[i].type, x->ip_start_ts, x->ip_end_ts, x->driver_time, x->ip_time, x->boost, c->sc[i].boost,
			x->tcm_usage, x->executed_core_bitmap, x->ret, min(c->in.exec.num_subcmds, 8U), c->adj + i * c->in.exec.num_subcmds);
	}
	if (e->sc_rets && !ret)
		ret = -EIO;
	if (ret)
		pr_err("mtk_apu: command %llu: %d, failed parts %#llx\n", c->kid, ret, e->sc_rets);
	e->ret = ret;
	e->total_us = (sched_clock() - c->start) / 1000;
	e->inference_id = c->inference;
	if (ret)
		dma_fence_set_error(c->fence, ret);
	dma_fence_signal(c->fence);
	dma_fence_put(c->fence);
	c->fence = NULL;
	c->running = false;
	complete_all(&c->done);
	if (!--s->running)
		list_splice_init(&s->dead, &dead);
	mutex_unlock(&s->lock);
	maps_free(&dead);
	cmd_put(c);
}

static void timeout_fn(struct work_struct *w)
{
	struct cmd *c = container_of(to_delayed_work(w), struct cmd, timeout);
	bool waits;

	spin_lock(&run_lock);
	waits = !list_empty(&c->node);
	spin_unlock(&run_lock);
	if (!waits)
		return;
	pr_err("mtk_apu: command %llu: no answer after %u s\n", c->kid, cmd_timeout);
	apu_fail("a command hangs");
}

/* The APU can still write to the memory of these commands: one more reference until the APU has gone off */
static void abort_fn(struct work_struct *w)
{
	struct cmd *c, *n;

	mutex_lock(&kept_lock);
	spin_lock(&run_lock);
	list_for_each_entry_safe(c, n, &running, node) {
		list_del_init(&c->node);
		kref_get(&c->ref);
		__module_get(THIS_MODULE);
		list_add(&c->kept, &kept_cmds);
		c->ret = -EIO;
		queue_work(wq, &c->finish);
	}
	spin_unlock(&run_lock);
	mutex_unlock(&kept_lock);
}

void mdw_recovered(void)
{
	struct chunk *k, *kn;
	struct map *m, *mn;
	struct cmd *c, *n;
	LIST_HEAD(cmds);
	LIST_HEAD(maps);
	LIST_HEAD(chunks);

	if (!wq)
		return;
	flush_workqueue(wq);
	mutex_lock(&kept_lock);
	list_splice_init(&kept_cmds, &cmds);
	list_splice_init(&kept_maps, &maps);
	list_splice_init(&kept_chunks, &chunks);
	mutex_unlock(&kept_lock);
	list_for_each_entry_safe(c, n, &cmds, kept) {
		list_del_init(&c->kept);
		cmd_put(c);
		module_put(THIS_MODULE);	/* the caller has one more */
	}
	list_for_each_entry_safe(m, mn, &maps, node) {
		list_del(&m->node);
		map_free(m);
	}
	list_for_each_entry_safe(k, kn, &chunks, node) {
		list_del(&k->node);
		chunk_free(k);
	}
}

void mdw_abort(void)
{
	if (wq)
		queue_work(wq, &abort_work);
}

void mdw_message(const void *data, u32 len)
{
	const struct mdw_msg *m = data;
	struct cmd *c;
	bool found = false;

	if (len != sizeof(*m)) {
		pr_err("mtk_apu: answer to a command with length %u\n", len);
		return;
	}
	spin_lock(&run_lock);
	list_for_each_entry(c, &running, node)
		if (c->sync == m->sync_id) {
			static const int err[] = { 0, -EBUSY, -EREMOTEIO, -ETIME, -ECANCELED };

			list_del_init(&c->node);
			c->ret = m->ret >= 0 && m->ret < ARRAY_SIZE(err) ? err[m->ret] : -EREMOTEIO;
			queue_work(wq, &c->finish);
			found = true;
			break;
		}
	spin_unlock(&run_lock);
	if (!found)
		pr_err("mtk_apu: answer %llu without a command\n", m->sync_id);
}

/* s->lock is held, c->fence is set. After an error the caller ends the run */
/*
 * Heat. Nothing else slows the APU: at full speed it goes from 65 to 90 degrees in 2 s. The sensors have no value while it is
 * off. The next command takes the new speed. Runs as long as there is work or the speed is not back.
 */
#define HEAT_MS 50
static struct thermal_zone_device *zone[2];
static void heat_fn(struct work_struct *w);
static DECLARE_DELAYED_WORK(heat_work, heat_fn);
static void heat_fn(struct work_struct *w)
{
	int i, t, hot = 0, free = (clamp(heat_limit, 40U, 100U) - 7) * 1000, speed;
	bool busy;

	for (i = 0; i < 2; i++)
		if (!IS_ERR_OR_NULL(zone[i]) && !thermal_zone_get_temp(zone[i], &t))
			hot = max(hot, t);
	/* The speed follows the temperature directly. Steps up and down from the last speed overshoot by 5 degrees */
	speed = 100 - (hot - free) * 9 / 1000;
	WRITE_ONCE(heat_speed, clamp(speed, 10, min((int)heat_speed + 5, 100)));
	spin_lock(&run_lock);
	busy = !list_empty(&running);
	spin_unlock(&run_lock);
	if (busy || heat_speed < 100)
		queue_delayed_work(system_freezable_wq, &heat_work, msecs_to_jiffies(HEAT_MS));
}

static unsigned int speed_limit(void)
{
	return min(boost_max, IS_ERR_OR_NULL(zone[0]) ? 40 : READ_ONCE(heat_speed));
}

static int cmd_start(struct cmd *c)
{
	struct rv_cmd *rv = c->rv.cpu;
	struct rv_sc *sc = c->rv.cpu + c->sc_ofs;
	struct mdw_msg m = { .id = IPI_CMD };
	unsigned int i;
	int ret;

	for (i = 0; i < c->in.exec.num_subcmds; i++)
		sc[i].boost = min(c->sc[i].boost, speed_limit());
	memset(c->rv.cpu + c->exec_ofs, 0, c->exec_size);
	rv->cmd_done = 0;
	c->inference = BIT_ULL(60) | (u64)(c->s->id & 0xfffffff) << 32 | c->s->count++;
	rv->inference_id = c->inference;
	c->start = sched_clock();
	c->sync = atomic64_inc_return(&ids);
	m.sync_id = c->sync;
	m.c.start_ts_ns = c->start;
	m.c.iova = c->rv.iova;
	m.c.size = c->rv.size;

	spin_lock(&run_lock);
	list_add_tail(&c->node, &running);
	spin_unlock(&run_lock);
	queue_delayed_work(system_freezable_wq, &heat_work, 0);
	mod_delayed_work(wq, &c->timeout, max(cmd_timeout, 1U) * HZ);
	ret = apu_send(MSG_MIDWARE, &m, sizeof(m));
	if (!ret)
		return 0;
	spin_lock(&run_lock);
	if (list_empty(&c->node))
		ret = 0;	/* the failure has ended this run already */
	else
		list_del_init(&c->node);
	spin_unlock(&run_lock);
	if (ret)
		cancel_delayed_work(&c->timeout);
	return ret;
}

static void run_end(struct cmd *c, int ret)
{
	if (ret)
		dma_fence_set_error(c->fence, ret);
	dma_fence_signal(c->fence);
	dma_fence_put(c->fence);
	c->fence = NULL;
	c->running = false;
	complete_all(&c->done);
}

/* The run waits for a fence of another driver first */
static void trigger_fn(struct work_struct *w)
{
	struct cmd *c = container_of(w, struct cmd, trigger);
	struct sess *s = c->s;
	LIST_HEAD(dead);
	long left;
	int ret;

	/* A fence of a program that never comes must not hold the session, its memory and this module for ever */
	left = dma_fence_wait_timeout(c->wait, false, max(cmd_timeout, 1U) * HZ);
	dma_fence_put(c->wait);
	c->wait = NULL;
	mutex_lock(&s->lock);
	ret = left > 0 ? cmd_start(c) : -ETIME;
	if (ret) {
		run_end(c, ret);
		if (!--s->running)
			list_splice_init(&s->dead, &dead);
	}
	mutex_unlock(&s->lock);
	if (ret) {
		maps_free(&dead);
		cmd_put(c);
	}
}

/* Copies one array from the program. n is checked before */
static void *copy_array(u64 from, size_t n, size_t size)
{
	return memdup_array_user(u64_to_user_ptr(from), n, size);
}

/* The parts of the command, checked */
static int cmd_read(struct cmd *c)
{
	const struct mdw_cmd_in *in = &c->in;
	unsigned int n = in->exec.num_subcmds, i, j;
	void *p;

	if (!n || n > SC_MAX || in->exec.priority >= 32 || in->exec.num_links > n)
		return -EINVAL;
	p = copy_array(in->exec.subcmd_infos, n, sizeof(*c->sc));
	if (IS_ERR(p))
		return PTR_ERR(p);
	c->sc = p;
	for (i = 0; i < n; i++) {
		const struct mdw_subcmd_info *sc = &c->sc[i];

		if (sc->type >= UNITS || !(dev_mask & BIT_ULL(sc->type)) || sc->vlm_ctx_id >= SC_MAX || sc->boost > 100 ||
		    sc->pack_id >= SC_MAX || !sc->num_cmdbufs || sc->num_cmdbufs > CB_MAX - c->num_cb)
			return -EINVAL;
		c->num_cb += sc->num_cmdbufs;
	}
	p = copy_array(in->exec.adj_matrix, n * n, 1);
	if (IS_ERR(p))
		return PTR_ERR(p);
	c->adj = p;
	for (i = 0; i < n; i++) {
		c->adj[i * n + i] = 0;
		for (j = 0; j < i; j++)
			if (c->adj[i * n + j] && c->adj[j * n + i])
				return -EINVAL;
	}
	c->exec_size = sizeof(struct mdw_cmd_exec_info) + n * sizeof(struct mdw_subcmd_exec_info);
	return cb_open(&c->exec, in->exec.exec_infos, c->exec_size);
}

/* Copies the command buffers, and the table of the session after them. s->lock is held */
static int cmd_copy_cbs(struct cmd *c, u32 *table)
{
	size_t size = 0;
	int align = 256, ret;
	unsigned int i, j, k = 0;

	c->cb = kvcalloc(c->num_cb, sizeof(*c->cb), GFP_KERNEL);
	if (!c->cb)
		return -ENOMEM;
	for (i = 0; i < c->in.exec.num_subcmds; i++) {
		struct mdw_subcmd_cmdbuf *u = copy_array(c->sc[i].cmdbufs, c->sc[i].num_cmdbufs, sizeof(*u));

		if (IS_ERR(u))
			return PTR_ERR(u);
		for (j = 0, ret = 0; j < c->sc[i].num_cmdbufs && !ret; j++, k++) {
			int a = u[j].align ?: ALIGN_DEF;

			if (u[j].align > SZ_4K || !is_power_of_2(a) || u[j].direction > MDW_CB_OUT) {
				ret = -EINVAL;
				break;
			}
			ret = cb_open(&c->cb[k], u[j].handle, u[j].size);
			align = max(align, a);
			size = ALIGN(size, a);
			c->cb[k].ofs = size;
			c->cb[k].dir = u[j].direction;
			size += u[j].size;
			if (size > CMD_SIZE_MAX)
				ret = -EINVAL;
		}
		kfree(u);
		if (ret)
			return ret;
	}
	size = ALIGN(size, ALIGN_DEF);
	*table = size;
	ret = piece_get(c->s, &c->cbs, size + sizeof(struct ammu_table), align);
	if (ret)
		return ret;
	memset(c->cbs.cpu, 0, c->cbs.size);
	for (k = 0; k < c->num_cb; k++)
		if (c->cb[k].dir != MDW_CB_OUT)
			memcpy(c->cbs.cpu + c->cb[k].ofs, c->cb[k].cpu.vaddr, c->cb[k].size);
	return 0;
}

/* The command in the format of the firmware. s->lock is held */
static int cmd_build(struct cmd *c)
{
	const struct mdw_cmd_in *in = &c->in;
	unsigned int n = in->exec.num_subcmds, i, k = 0;
	struct mdw_subcmd_link_v1 *links = NULL;
	struct rv_cmd h = {};
	struct rv_ammu *ammu;
	struct rv_link *l;
	struct rv_sc *sc;
	struct rv_cb *cb;
	u32 size, table;
	int ret;

	ret = cmd_copy_cbs(c, &table);
	if (ret)
		return ret;
	if (in->exec.num_links) {
		links = copy_array(in->exec.links, in->exec.num_links, sizeof(*links));
		if (IS_ERR(links))
			return PTR_ERR(links);
		for (i = 0; i < in->exec.num_links; i++)
			if (links[i].producer_idx >= n || links[i].consumer_idx >= n || !links[i].x || !links[i].y || !links[i].va) {
				kfree(links);
				return -EINVAL;
			}
	}
	h.adj_matrix_offset = ALIGN(sizeof(h), ALIGN_DEF);
	h.subcmds_offset = ALIGN(h.adj_matrix_offset + n * n, ALIGN_DEF);
	h.cmdbuf_infos_offset = ALIGN(h.subcmds_offset + n * sizeof(*sc), ALIGN_DEF);
	h.ammu_offset = ALIGN(h.cmdbuf_infos_offset + c->num_cb * sizeof(*cb), ALIGN_DEF);
	h.exec_infos_offset = h.ammu_offset + sizeof(*ammu);
	c->exec_ofs = h.exec_infos_offset;
	c->sc_ofs = h.subcmds_offset;
	size = h.exec_infos_offset + c->exec_size;
	if (links) {
		h.link_offset = size;
		size += in->exec.num_links * sizeof(*l);
	}
	ret = piece_get(c->s, &c->rv, size, 256);
	if (ret) {
		kfree(links);
		return ret;
	}
	h.session_id = c->s->id;
	h.cmd_id = c->kid;
	h.pid = task_pid_nr(current);
	h.tgid = task_tgid_nr(current);
	h.priority = in->exec.priority;
	h.hardlimit = in->exec.hardlimit;
	h.softlimit = in->exec.softlimit;
	h.fastmem_ms = in->exec.fastmem_ms;
	h.power_plcy = in->exec.power_plcy;
	h.power_dtime = in->exec.power_dtime;
	h.power_etime = in->exec.power_etime;
	h.app_type = in->exec.app_type;
	h.num_subcmds = n;
	h.num_cmdbufs = c->num_cb;
	h.num_links = in->exec.num_links;
	h.inference_ms = in->exec.inference_ms;
	h.tolerance_ms = in->exec.tolerance_ms;

	memset(c->rv.cpu, 0, size);
	memcpy(c->rv.cpu, &h, sizeof(h));
	memcpy(c->rv.cpu + h.adj_matrix_offset, c->adj, n * n);
	sc = c->rv.cpu + h.subcmds_offset;
	cb = c->rv.cpu + h.cmdbuf_infos_offset;
	for (i = 0; i < n; i++) {
		const struct mdw_subcmd_info *u = &c->sc[i];

		sc[i] = (struct rv_sc) {
			.type = u->type, .suggest_time = u->suggest_time, .vlm_usage = u->vlm_usage, .vlm_ctx_id = u->vlm_ctx_id,
			.vlm_force = u->vlm_force, .boost = u->boost, .turbo_boost = u->turbo_boost, .min_boost = u->min_boost,
			.max_boost = u->max_boost, .hse_en = u->hse_en, .driver_time = u->driver_time, .ip_time = u->ip_time,
			.bw = u->bw, .pack_id = u->pack_id, .affinity = u->affinity, .trigger_type = u->trigger_type,
			.cmdbuf_start_idx = k, .num_cmdbufs = u->num_cmdbufs,
		};
		k += u->num_cmdbufs;
	}
	for (k = 0; k < c->num_cb; k++)
		cb[k] = (struct rv_cb) { c->cbs.iova + c->cb[k].ofs, c->cb[k].size };
	l = c->rv.cpu + h.link_offset;
	for (i = 0; i < in->exec.num_links; i++)
		l[i] = (struct rv_link) { links[i].producer_idx, links[i].consumer_idx, links[i].vid, links[i].va, links[i].x, links[i].y };
	kfree(links);

	/* The table last: the memory for this command can have added a block */
	memcpy(c->cbs.cpu + table, &c->s->table, sizeof(c->s->table));
	ammu = c->rv.cpu + h.ammu_offset;
	*ammu = (struct rv_ammu) { c->s->head, c->cbs.iova + table, sizeof(c->s->table) };
	return 0;
}

/* Memory that takes the place of the VLM when too many commands want it. The firmware wants it before the first command */
static int vlm_dram_set(void)
{
	struct ammu_msg m = { .cmd = AMMU_DEFAULT_IOVA, .option = 1 };
	struct chunk *c;
	u64 iova;
	int ret = 0;

	mutex_lock(&vlm_lock);
	if (vlm_dram || !vlm_dram_size)
		goto out;
	c = chunk_alloc(vlm_dram_size);
	if (IS_ERR(c)) {
		ret = PTR_ERR(c);
		goto out;
	}
	iova = iova_of(c->iova);
	memcpy(m.data, &iova, sizeof(iova));
	m.data[2] = AMMU_GENERAL_S;
	m.sn = ammu_sn++;
	ret = apu_call(MSG_APUMMU, &m, &m, sizeof(m));
	if (!ret && m.ack)
		ret = -EIO;
	if (ret) {
		pr_err("mtk_apu: memory for the VLM: %d, %u\n", ret, m.ack);
		chunk_free(c);
	} else {
		vlm_dram = c;
	}
out:
	mutex_unlock(&vlm_lock);
	return ret;
}

static struct cmd *cmd_new(struct sess *s, const struct mdw_cmd_in *in)
{
	struct cmd *c = kzalloc(sizeof(*c), GFP_KERNEL);
	int ret;

	if (!c)
		return ERR_PTR(-ENOMEM);
	kref_init(&c->ref);
	kref_get(&s->ref);
	c->s = s;
	c->in = *in;
	c->kid = atomic64_inc_return(&ids);
	init_completion(&c->done);
	INIT_WORK(&c->trigger, trigger_fn);
	INIT_WORK(&c->finish, finish_fn);
	INIT_DELAYED_WORK(&c->timeout, timeout_fn);
	INIT_LIST_HEAD(&c->node);
	INIT_LIST_HEAD(&c->kept);
	ret = cmd_read(c) ?: cmd_build(c);
	if (!ret) {
		c->id = idr_alloc(&s->cmds, c, 1, 64, GFP_KERNEL);
		if (c->id < 0)
			ret = c->id;
	}
	if (ret) {
		cmd_put(c);
		return ERR_PTR(ret);
	}
	return c;
}

static int cmd_run(struct sess *s, union mdw_cmd_args *args)
{
	const struct mdw_cmd_in in = args->in;
	struct sync_file *sf = NULL;
	struct cmd *c, *old = NULL;
	bool fresh = false;
	int ret, fd;

	ret = apu_failed() ? -EIO : vlm_dram_set();
	if (ret)
		return ret;
	mutex_lock(&s->lock);
	c = in.id > 0 && in.id < 64 ? idr_find(&s->cmds, in.id) : NULL;
	if (c && in.op == MDW_CMD_IOCTL_RUN_STALE) {
		while (c->running) {
			long left;

			kref_get(&c->ref);
			mutex_unlock(&s->lock);
			left = wait_for_completion_killable_timeout(&c->done, 5 * HZ);
			mutex_lock(&s->lock);
			ret = left < 0 ? left : left ? 0 : -ETIME;
			if (!ret && idr_find(&s->cmds, in.id) != c)
				ret = -EINVAL;	/* deleted in this time */
			cmd_put(c);
			if (ret)
				goto out;
		}
	} else {
		if (c)
			old = idr_remove(&s->cmds, in.id);
		c = cmd_new(s, &in);
		if (IS_ERR(c)) {
			ret = PTR_ERR(c);
			goto out;
		}
		fresh = true;
	}
	if (in.op == MDW_CMD_IOCTL_ENQ) {
		memset(args, 0, sizeof(*args));
		args->out.exec.fence = in.exec.fence;
		args->out.exec.id = c->id;
		goto out;
	}

	fd = get_unused_fd_flags(O_CLOEXEC);
	if (fd < 0) {
		ret = fd;
		goto drop;
	}
	ret = -ENOMEM;
	c->fence = kzalloc(sizeof(*c->fence), GFP_KERNEL);
	if (!c->fence)
		goto put_fd;
	dma_fence_init(c->fence, &fence_ops, NULL, dma_fence_context_alloc(1), 1);
	sf = sync_file_create(c->fence);
	if (!sf) {
		dma_fence_put(c->fence);
		c->fence = NULL;
		goto put_fd;
	}
	reinit_completion(&c->done);
	c->running = true;
	s->running++;
	kref_get(&c->ref);	/* the run */
	c->wait = sync_file_get_fence(in.exec.fence);
	if (c->wait) {
		queue_work(wq, &c->trigger);
	} else {
		ret = cmd_start(c);
		if (ret) {
			run_end(c, ret);
			s->running--;	/* no buffer can be on the dead list: the lock was held */
			cmd_put(c);
			fput(sf->file);
			goto put_fd;
		}
	}
	fd_install(fd, sf->file);
	memset(args, 0, sizeof(*args));
	args->out.exec.fence = fd;
	args->out.exec.id = c->id;
	args->out.exec.ext_id = c->kid;
	ret = 0;
	goto out;
put_fd:
	put_unused_fd(fd);
drop:
	if (fresh) {
		idr_remove(&s->cmds, c->id);
		cmd_put(c);
	}
out:
	if (old)
		cmd_put(old);
	mutex_unlock(&s->lock);
	return ret;
}

static int cmd_del(struct sess *s, s64 id)
{
	struct cmd *c = NULL;

	mutex_lock(&s->lock);
	if (id > 0 && id < 64)
		c = idr_remove(&s->cmds, id);
	if (c)
		cmd_put(c);
	mutex_unlock(&s->lock);
	return c ? 0 : -EINVAL;
}

/* ---- the device ---- */
static int handshake(union mdw_hs_args *args)
{
	u32 type;

	switch (args->in.op) {
	case MDW_HS_IOCTL_OP_BASIC:
		memset(args, 0, sizeof(*args));
		args->out.basic.version = 4;
		args->out.basic.dev_bitmask = dev_mask;
		args->out.basic.mem_bitmask = mem_mask;
		args->out.basic.meta_size = MDW_DEV_META_SIZE;
		return 0;
	case MDW_HS_IOCTL_OP_DEV:
		type = args->in.dev.type;
		if (type >= UNITS || !(dev_mask & BIT_ULL(type)))
			return -EINVAL;
		memset(args, 0, sizeof(*args));
		args->out.dev.type = type;
		args->out.dev.num = dev_num[type];
		memcpy(args->out.dev.meta, dev_meta[type], MDW_DEV_META_SIZE);
		return 0;
	case MDW_HS_IOCTL_OP_MEM:
		type = args->in.mem.type;
		if (type >= MDW_MEM_TYPE_MAX)
			return -EINVAL;
		memset(args, 0, sizeof(*args));
		args->out.mem.type = type;
		if (mem_mask & BIT_ULL(type)) {
			args->out.mem.start = type == MDW_MEM_TYPE_VLM ? vlm_start : 0;
			args->out.mem.size = mem_size[type];
		}
		return 0;
	}
	return -EINVAL;
}

static long mdw_ioctl(struct file *f, unsigned int nr, unsigned long arg)
{
	union {
		union mdw_hs_args hs;
		union mdw_mem_args mem;
		union mdw_cmd_args cmd;
		union mdw_util_args util;
	} a = {};
	struct sess *s = f->private_data;
	size_t size = _IOC_SIZE(nr);
	void __user *u = (void __user *)arg;
	int ret = -EINVAL;

	if (size > sizeof(a))
		return -ENOTTY;
	switch (nr) {
	case APU_MDW_IOCTL_HANDSHAKE:
	case APU_MDW_IOCTL_MEM:
	case APU_MDW_IOCTL_CMD:
	case APU_MDW_IOCTL_UTIL:
		break;
	default:
		return -ENOTTY;
	}
	if (copy_from_user(&a, u, size))
		return -EFAULT;
	switch (nr) {
	case APU_MDW_IOCTL_HANDSHAKE:
		ret = handshake(&a.hs);
		break;
	case APU_MDW_IOCTL_MEM:
		switch (a.mem.in.op) {
		case MDW_MEM_IOCTL_ALLOC:
			ret = mem_alloc(&a.mem);
			break;
		case MDW_MEM_IOCTL_MAP:
			ret = buf_map(s, &a.mem);
			break;
		case MDW_MEM_IOCTL_UNMAP:
			ret = buf_unmap(s, a.mem.in.unmap.handle);
			break;
		}
		break;
	case APU_MDW_IOCTL_CMD:
		switch (a.cmd.in.op) {
		case MDW_CMD_IOCTL_RUN:
		case MDW_CMD_IOCTL_RUN_STALE:
		case MDW_CMD_IOCTL_ENQ:
			ret = cmd_run(s, &a.cmd);
			break;
		case MDW_CMD_IOCTL_DEL:
			ret = cmd_del(s, a.cmd.in.id);
			break;
		}
		break;
	case APU_MDW_IOCTL_UTIL:
		if (a.util.in.op == MDW_UTIL_IOCTL_INFO)
			ret = 0;
		break;
	}
	if (!ret && copy_to_user(u, &a, size))
		ret = -EFAULT;
	return ret;
}

static int mdw_open(struct inode *i, struct file *f)
{
	struct sess *s;

	if (apu_failed())
		return -EIO;
	s = kzalloc(sizeof(*s), GFP_KERNEL);
	if (!s)
		return -ENOMEM;
	kref_init(&s->ref);
	mutex_init(&s->lock);
	INIT_LIST_HEAD(&s->maps);
	INIT_LIST_HEAD(&s->dead);
	INIT_LIST_HEAD(&s->chunks);
	idr_init(&s->cmds);
	s->id = atomic64_inc_return(&ids);
	f->private_data = s;
	return nonseekable_open(i, f);
}

static int mdw_release(struct inode *i, struct file *f)
{
	struct sess *s = f->private_data;
	struct cmd *c;
	int id;

	mutex_lock(&s->lock);
	idr_for_each_entry(&s->cmds, c, id) {
		idr_remove(&s->cmds, id);
		cmd_put(c);
	}
	mutex_unlock(&s->lock);
	kref_put(&s->ref, sess_free);	/* a command that runs keeps the session */
	return 0;
}

static const struct file_operations mdw_fops = {
	.owner = THIS_MODULE, .open = mdw_open, .release = mdw_release, .unlocked_ioctl = mdw_ioctl,
};
static struct miscdevice misc = { .minor = MISC_DYNAMIC_MINOR, .name = "apusys", .fops = &mdw_fops, .mode = 0600 };

/* ---- start ---- */
static int ask(struct mdw_msg *m, u32 what)
{
	int ret;

	m->id = IPI_HANDSHAKE;
	m->h.h_id = what;
	m->sync_id = atomic64_inc_return(&ids);
	ret = apu_call(MSG_MIDWARE, m, m, sizeof(*m));
	if (!ret && (m->ret || m->id != IPI_HANDSHAKE || m->h.h_id != what))
		ret = -EPROTO;
	if (ret)
		pr_err("mtk_apu: question %u: %d, status %d\n", what, ret, m->ret);
	return ret;
}

static int ask_all(void)
{
	struct mdw_msg m = {};
	struct ammu_msg a = { .cmd = AMMU_HANDSHAKE };
	u64 units;
	int i, ret;

	m.h.basic.stat_iova = IOVA_STAT;
	m.h.basic.stat_size = 324;
	ret = ask(&m, HS_BASIC);
	if (ret)
		return ret;
	if (m.h.basic.version != 4) {
		pr_err("mtk_apu: firmware version %u\n", m.h.basic.version);
		return -EPROTO;
	}
	/* The MVPU needs start values that this driver does not give. System memory needs the cache of the SoC */
	units = m.h.basic.dev_bmp & ~BIT_ULL(UNIT_MVPU) & GENMASK_ULL(UNITS - 1, 0);
	mem_mask = m.h.basic.mem_bmp & (BIT(MDW_MEM_TYPE_VLM) | BIT(MDW_MEM_TYPE_LOCAL));
	for (i = 0; i < UNITS; i++) {
		if (!(units & BIT_ULL(i)))
			continue;
		memset(&m, 0, sizeof(m));
		m.h.dev.type = i;
		ret = ask(&m, HS_DEV);
		if (ret)
			return ret;
		dev_num[i] = m.h.dev.num;
		memcpy(dev_meta[i], m.h.dev.meta, MDW_DEV_META_SIZE);
	}
	dev_mask = units;
	for (i = 0; i < MDW_MEM_TYPE_MAX; i++) {
		if (!(mem_mask & BIT_ULL(i)))
			continue;
		memset(&m, 0, sizeof(m));
		m.h.mem.type = i;
		ret = ask(&m, HS_MEM);
		if (ret)
			return ret;
		mem_size[i] = m.h.mem.size;
		if (i == MDW_MEM_TYPE_VLM)
			vlm_start = m.h.mem.start;
	}
	ret = apu_call(MSG_APUMMU, &a, &a, sizeof(a));
	if (!ret && a.ack)
		ret = -EPROTO;
	if (ret) {
		pr_err("mtk_apu: APUMMU: %d, %u\n", ret, a.ack);
		return ret;
	}
	ammu_sn = a.sn;
	pr_info("mtk_apu: units %#llx, memory %#llx, VLM %#llx size %#x. APUMMU: %u x %#x at %#x, SLB %#x %#x size %#x\n", dev_mask,
		mem_mask, vlm_start, mem_size[MDW_MEM_TYPE_VLM], a.data[0], a.data[2], a.data[1], a.data[3], a.data[4], a.data[5]);
	/* The firmware of this tablet: 32 parts of 6 MB. The stock driver takes all of it too */
	if (a.data[1] != vlm_start || a.data[2] > SZ_16M || (u64)a.data[0] * a.data[2] > SZ_256M) {
		pr_err("mtk_apu: values of the APUMMU that this driver does not know\n");
		return -EPROTO;
	}
	vlm_dram_size = a.data[0] * a.data[2];
	return 0;
}

/* Work memory of the MDLA firmware, for each start of the APU. It is never freed: the firmware keeps the address */
static int mdla_memory(void)
{
	static const struct { u16 addr, size_id; u32 ofs, size; } part[] = {
		{ 3, 8, 0, 0x2000 }, { 2, 7, 0x2000, 0x3000 }, { 4, 9, 0x5000, 0x2000 },	/* backup, debug, RV data */
	};
	struct mdla_msg m, r;
	struct buf *b;
	int i, j, ret;

	if (!apu_phys(IOVA_MDLA)) {
		b = buf_alloc(MDLA_SIZE, false);
		if (IS_ERR(b))
			return PTR_ERR(b);
		ret = apu_map(&b->sgt, IOVA_MDLA, b->size);
		if (ret) {
			buf_free(b);
			return ret;
		}
	}
	for (i = 0; i < ARRAY_SIZE(part); i++)
		for (j = 0; j < 2; j++) {
			m = (struct mdla_msg) { 7, j ? part[i].size_id : part[i].addr, 1, j ? part[i].size : IOVA_MDLA + part[i].ofs };
			ret = apu_call(MSG_MDLA_TX, &m, &r, sizeof(m));
			if (ret) {
				pr_err("mtk_apu: memory of the MDLA, %u: %d\n", m.type1, ret);
				return ret;
			}
		}
	return 0;
}

int mdw_init(void)
{
	int i, ret;

	wq = alloc_workqueue("mtk_apu", WQ_UNBOUND | WQ_HIGHPRI, 0);
	if (!wq)
		return -ENOMEM;
	zone[0] = thermal_zone_get_zone_by_name("apu0-thermal");
	zone[1] = thermal_zone_get_zone_by_name("apu1-thermal");
	if (IS_ERR(zone[0]) || IS_ERR(zone[1]))
		pr_warn("mtk_apu: no temperature sensors, the speed stays at 40\n");
	for (i = 0; i < RANGES; i++)
		init_iova_domain(&dom[i], PAGE_SIZE, range_start[i] >> PAGE_SHIFT);
	ret = ask_all() ?: mdla_memory() ?: misc_register(&misc);
	if (!ret) {
		pr_info("mtk_apu: /dev/apusys is ready\n");
		return 0;
	}
	if (!apu_failed()) {
		for (i = 0; i < RANGES; i++)
			put_iova_domain(&dom[i]);
		destroy_workqueue(wq);
		wq = NULL;
	}
	return ret;
}

void mdw_exit(void)
{
	int i;

	if (!misc.this_device)	/* loaded after a failure, without the device */
		goto out;
	misc_deregister(&misc);
	flush_workqueue(wq);
	cancel_delayed_work_sync(&heat_work);
	if (vlm_dram)
		chunk_free(vlm_dram);
out:
	destroy_workqueue(wq);
	wq = NULL;
	for (i = 0; i < RANGES; i++)
		put_iova_domain(&dom[i]);
	synchronize_rcu();	/* the names of old fences */
}

MODULE_IMPORT_NS("DMA_BUF");
