/* SPDX-License-Identifier: GPL-2.0-only */
/* The part of the kernel that tb375fc_scp.c uses, for a normal program with one thread and its own clock (test.c). */
#pragma once
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

typedef uint8_t u8; typedef uint32_t u32; typedef int32_t s32; typedef uint64_t u64; typedef int8_t s8;
#define U32_MAX UINT32_MAX
#define __iomem
#define __init
#define __exit
#define BIT(n) (1UL << (n))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define NSEC_PER_SEC 1000000000UL
#define GFP_KERNEL 0
#define kzalloc(n, f) calloc(1, n)
#define kfree test_free
void test_free(void *p);
#define IS_ERR(p) ((p) == NULL)
#define PTR_ERR(p) (-ENODEV)

/* One jiffy is one millisecond here */
extern unsigned long jiffies;
void pass_time(unsigned long ms);
#define msecs_to_jiffies(ms) ((unsigned long)(ms))
#define time_after(a, b) ((long)((b) - (a)) < 0)
#define time_before(a, b) time_after(b, a)
#define usleep_range(a, b) pass_time(max((a) / 1000, 1))
#define msleep(ms) pass_time(ms)
#define udelay(us) ((void)0)

#define pr_info(...) printf(__VA_ARGS__)
#define pr_warn(...) printf(__VA_ARGS__)
#define pr_err(...) printf(__VA_ARGS__)

#define module_param(n, t, p)
#define MODULE_PARM_DESC(n, d)
#define MODULE_DESCRIPTION(d)
#define MODULE_LICENSE(l)
#define module_init(f) int (*const test_init)(void) = f;
#define module_exit(f) void (*const test_exit)(void) = f;

struct arm_smccc_res { unsigned long a0; };
#define arm_smccc_smc(fn, a1, a2, a3, a4, a5, a6, a7, res) ((res)->a0 = 0)

void __iomem *ioremap(unsigned long phys, size_t n);
#define ioremap_wc ioremap
#define iounmap(p) ((void)(p))
u32 readl(const void *p);
void writel(u32 v, void *p);

struct mutex { int held; };
#define mutex_init(m) ((m)->held = 0)
void mutex_lock(struct mutex *m);
void mutex_unlock(struct mutex *m);

struct work_struct { int unused; };
struct delayed_work { struct work_struct work; void (*fn)(struct work_struct *); bool pending; unsigned long at; };
#define INIT_DELAYED_WORK(w, f) ((w)->fn = (f))
#define to_delayed_work(w) container_of(w, struct delayed_work, work)
bool schedule_delayed_work(struct delayed_work *w, unsigned long delay);
bool cancel_delayed_work_sync(struct delayed_work *w);

struct device { int unused; };
struct platform_device { struct device dev; };
#define platform_device_register_simple(n, id, r, c) ((struct platform_device *)calloc(1, sizeof(struct platform_device)))
#define platform_device_unregister(p) ((void)(p))

struct notifier_block { int (*notifier_call)(struct notifier_block *, unsigned long, void *); };
#define NOTIFY_OK 1
#define PM_SUSPEND_PREPARE 3
#define PM_POST_SUSPEND 4
#define register_pm_notifier(n) (test_pm = (n))
#define unregister_pm_notifier(n) (test_pm = NULL)
extern struct notifier_block *test_pm;

enum { IIO_CHAN_INFO_RAW, IIO_CHAN_INFO_SCALE, IIO_CHAN_INFO_SAMP_FREQ };
enum { IIO_VAL_INT = 1, IIO_VAL_FRACTIONAL = 10 };
enum { IIO_AVAIL_LIST };
enum { IIO_LIGHT, IIO_ACCEL };
enum { IIO_MOD_X = 1, IIO_MOD_Y, IIO_MOD_Z };
#define INDIO_DIRECT_MODE 1
struct iio_dev;
struct iio_chan_spec;
struct iio_mount_matrix { const char *rotation[9]; };
struct iio_chan_spec_ext_info { const struct iio_mount_matrix *(*get)(const struct iio_dev *, const struct iio_chan_spec *); };
#define IIO_SHARED_BY_TYPE 1
#define IIO_MOUNT_MATRIX(shared, f) { .get = f }
struct iio_chan_spec {
	int type, modified, channel2;
	unsigned long address;
	long info_mask_separate, info_mask_shared_by_type, info_mask_shared_by_type_available;
	const struct iio_chan_spec_ext_info *ext_info;
};
struct iio_info {
	int (*read_raw)(struct iio_dev *, struct iio_chan_spec const *, int *, int *, long);
	int (*read_avail)(struct iio_dev *, struct iio_chan_spec const *, const int **, int *, int *, long);
	int (*write_raw)(struct iio_dev *, struct iio_chan_spec const *, int, int, long);
};
struct iio_dev {
	const char *name, *label;
	const struct iio_info *info;
	const struct iio_chan_spec *channels;
	int num_channels, modes;
};
#define devm_iio_device_alloc(d, n) ((struct iio_dev *)calloc(1, sizeof(struct iio_dev)))
int devm_iio_device_register(struct device *d, struct iio_dev *i);
