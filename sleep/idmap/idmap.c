// SPDX-License-Identifier: GPL-2.0
/*
 * Test aid for the TB375FC: map the picture memory (CMA) in the media IOMMUs at its own address.
 *
 * The overlays scan out physical addresses. After a power cycle of ovl1 the right one goes through
 * the IOMMU, and nothing maps the picture there. With this map, both ways lead to the same memory.
 *
 * The video decoder, the camera and both IOMMUs share this page table. So the range must be free,
 * and it is taken out of the address allocator first. The page table has no permission bits: the
 * masters behind these IOMMUs can also write to this memory while the module is loaded.
 *
 * check=1 (default) only looks and then fails to load on purpose. check=0 maps. There is no
 * unload: the display can use the map at any time. A restart removes it.
 */
#include <linux/device.h>
#include <linux/iommu.h>
#include <linux/iova.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/sizes.h>

static bool check = true;
module_param(check, bool, 0444);
static unsigned long base = 0xe8000000;
module_param(base, ulong, 0444);
static unsigned long size = SZ_256M;
module_param(size, ulong, 0444);

/* The first member of struct iommu_dma_cookie, which is private to dma-iommu.c */
static struct iova_domain *idmap_iovad(struct iommu_domain *domain)
{
	return (struct iova_domain *)domain->iova_cookie;
}

static bool idmap_allocated(struct iova_domain *iovad, unsigned long lo, unsigned long hi)
{
	struct rb_node *node;
	unsigned long flags;
	unsigned int n = 0;
	bool hit = false;

	spin_lock_irqsave(&iovad->iova_rbtree_lock, flags);
	for (node = rb_first(&iovad->rbroot); node; node = rb_next(node)) {
		struct iova *iova = rb_entry(node, struct iova, node);

		n++;
		if (iova->pfn_lo <= hi && iova->pfn_hi >= lo)
			hit = true;
	}
	spin_unlock_irqrestore(&iovad->iova_rbtree_lock, flags);
	pr_info("idmap: %u address ranges in use, %s this one\n", n, hit ? "also in" : "none in");
	return hit;
}

static int __init idmap_init(void)
{
	struct iommu_domain *domain;
	struct iova_domain *iovad;
	unsigned long a, lo, hi;
	struct device *dev;
	int ret;

	if (!size || !IS_ALIGNED(base | size, SZ_1M) || base + size > SZ_4G)
		return -EINVAL;

	dev = bus_find_device_by_name(&platform_bus_type, NULL, "16000000.video-codec");
	if (!dev)
		return -ENODEV;
	/* The device stays: it is on the chip. The reference is not needed after this. */
	domain = iommu_get_domain_for_dev(dev);
	put_device(dev);
	if (!domain || domain->type != IOMMU_DOMAIN_DMA ||
	    domain->cookie_type != IOMMU_COOKIE_DMA_IOVA || !domain->iova_cookie)
		return -ENODEV;
	if (base < domain->geometry.aperture_start ||
	    base + size - 1 > domain->geometry.aperture_end)
		return -ERANGE;

	iovad = idmap_iovad(domain);
	/* Catch a wrong idea of the private struct before use of it */
	if (iovad->granule != PAGE_SIZE || iovad->start_pfn != 1) {
		pr_err("idmap: unexpected allocator: granule %lx, start %lx\n", iovad->granule,
		       iovad->start_pfn);
		return -EINVAL;
	}
	lo = iova_pfn(iovad, base);
	hi = iova_pfn(iovad, base + size - 1);
	if (idmap_allocated(iovad, lo, hi))
		return -EBUSY;
	for (a = base; a < base + size; a += PAGE_SIZE) {
		if (iommu_iova_to_phys(domain, a)) {
			pr_err("idmap: %lx is mapped already\n", a);
			return -EBUSY;
		}
	}
	pr_info("idmap: %lx+%lx is free, page sizes %lx\n", base, size, domain->pgsize_bitmap);
	if (check)
		return -ECANCELED;

	if (!reserve_iova(iovad, lo, hi))
		return -ENOMEM;
	/* On a failure below, the range stays reserved. That is harmless. */
	ret = iommu_map(domain, base, base, size, IOMMU_READ, GFP_KERNEL);
	if (ret) {
		pr_err("idmap: map failed: %d\n", ret);
		return ret;
	}
	for (a = base; a < base + size; a += PAGE_SIZE) {
		if (iommu_iova_to_phys(domain, a) != a) {
			pr_err("idmap: %lx reads back wrong\n", a);
			iommu_unmap(domain, base, size);
			return -EIO;
		}
	}
	pr_info("idmap: mapped, all pages read back right\n");
	return 0;
}
module_init(idmap_init);

MODULE_DESCRIPTION("Map the picture memory at its own address, for power tests");
MODULE_LICENSE("GPL");
