/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Runs the real tb375fc_scp.c (#include below) against a model of the sensor hub, and the real orientation code of
 * iio-sensor-proxy on what comes out. The model follows the MediaTek source (sensor_comm.h, share_memory.c). It proves
 * the logic of the driver, not that the firmware of the tablet acts like the model.
 */
#include "shim.h"
#include DRIVER
#include "orientation.h"
#include "accel-mount-matrix.h"

unsigned long jiffies = 1000;
struct notifier_block *test_pm;
static struct iio_dev *als, *acc;
static struct delayed_work *works[8];
static int n_works, failures;
static u8 mem[16][0x120000];	/* one block for each ioremap */
static unsigned long phys_of[16], size_of[16];
static int n_maps;

/* The hub */
static struct { bool on, dead; u64 period_ns; unsigned long next; int starts, stops, samples; s32 v[3]; } hub[8];
static bool with_accel = true;
static u32 ring_phys[6];

static u8 *at(unsigned long phys)
{
	for (int i = 0; i < n_maps; i++)
		if (phys >= phys_of[i] && phys < phys_of[i] + size_of[i])
			return mem[i] + (phys - phys_of[i]);
	abort();
}
static u32 *reg(unsigned long phys) { return (u32 *)at(phys); }
void *ioremap(unsigned long phys, size_t n)
{
	if (n > sizeof(mem[0]))
		abort();
	for (int i = 0; i < n_maps; i++)
		if (phys_of[i] == phys)
			return mem[i];
	phys_of[n_maps] = phys;
	size_of[n_maps] = n;
	if (phys == CLKSEL_PHYS)
		*(u32 *)mem[n_maps] = 0x400;	/* the core runs already */
	return mem[n_maps++];
}
u32 readl(const void *p) { return *(const u32 *)p; }

static void hub_notify(u8 cmd, u32 value)
{
	u32 *mb = reg(MBOX_PHYS), w[7] = { 0 };
	u8 *b = (u8 *)w;

	if (mb[MB_PEND / 4] & P_NTFY_RX)
		return;		/* the pin is busy, as on the tablet when nobody reads for a while */
	b[2] = cmd; b[3] = 4; b[4] = crc8_8c(b, 4); w[2] = value;
	memcpy(mb + W_NTFY_RX, w, sizeof(w));
	mb[MB_PEND / 4] |= P_NTFY_RX;
}

static void hub_put(int ring, const void *rec, u32 n)
{
	u32 *r = reg(ring_phys[ring]);

	if ((r[1] + n) % r[2] == r[0])
		return;		/* full */
	memcpy((u8 *)(r + 4) + r[1], rec, n);
	r[1] = (r[1] + n) % r[2];
}

static void hub_control(void)
{
	u32 *mb = reg(MBOX_PHYS), w[16], a[2] = { 0 };
	u8 *b = (u8 *)w, *r = (u8 *)a;

	memcpy(w, mb + W_CTRL_TX, sizeof(w));
	if (b[4] != crc8_8c(b, 4) || hub[b[1] & 7].dead)
		return;
	if (b[2] == CMD_SHARE)
		for (int i = 0; i < b[8]; i++)
			memcpy(&ring_phys[b[9 + 8 * i]], b + 13 + 8 * i, 4);
	if (b[2] == CMD_ENABLE) {
		memcpy(&hub[b[1]].period_ns, w + 2, 8);
		hub[b[1]].starts += !hub[b[1]].on;
		hub[b[1]].on = true;
		hub[b[1]].next = jiffies + 90;
	}
	if (b[2] == CMD_DISABLE) {
		hub[b[1]].stops += hub[b[1]].on;
		hub[b[1]].on = false;
	}
	r[0] = b[0]; r[1] = b[1]; r[2] = b[2]; r[4] = crc8_8c(r, 4);
	memcpy(mb + W_CTRL_RX, a, 8);
	mb[MB_PEND / 4] |= P_CTRL_RX;
}

static void hub_list(void)
{
	struct { u32 type, gain; char name[16], vendor[16]; } e[2] = {
		{ TYPE_LIGHT, 1, "light", "model" }, { TYPE_ACCEL, 1000, "accel", "model" } };

	hub_put(2, &e[0], 40);
	if (with_accel)
		hub_put(2, &e[1], 40);
	hub_notify(CMD_LIST, reg(ring_phys[2])[1]);
}

void writel(u32 v, void *p)
{
	u8 *mb = n_maps ? at(MBOX_PHYS) : NULL;

	if (p == mb + MB_PEND) {
		*(u32 *)p &= ~v;
	} else if (p == mb + MB_SET) {
		if (v & P_CTRL_TX)
			hub_control();
		if ((v & P_NTFY_TX) && ((u8 *)(mb + W_NTFY_TX * 4))[2] == CMD_HUB_READY)
			hub_notify(CMD_HUB_READY, 0);
		if ((v & P_NTFY_TX) && ((u8 *)(mb + W_NTFY_TX * 4))[2] == CMD_LIST)
			hub_list();
	} else if (p == at(TOP_PHYS) + 0x1000 + AWAKE_SET) {
		*(u32 *)p = v & ~3;	/* the core answers by clearing the request bit */
	} else {
		*(u32 *)p = v;
	}
}

/* Time, works and the lock: works run on the clock, but not while the driver holds its lock */
static struct mutex *held;
static bool in_work;

static void run_works(void)
{
	for (int i = 0; i < n_works && !held && !in_work; i++) {
		if (works[i]->pending && !time_before(jiffies, works[i]->at)) {
			works[i]->pending = false;
			in_work = true;
			works[i]->fn(&works[i]->work);
			in_work = false;
		}
	}
}
void pass_time(unsigned long ms)
{
	while (ms--) {
		jiffies++;
		for (int t = 0; t < 8; t++) {
			if (!hub[t].on || time_before(jiffies, hub[t].next))
				continue;
			struct { u8 type, action, acc, pad; u32 ts[2]; s32 v[6]; } rec = { .type = t };

			memcpy(rec.v, hub[t].v, 12);
			hub_put(0, &rec, sizeof(rec));
			hub_notify(0, reg(ring_phys[0])[1]);
			hub[t].samples++;
			hub[t].next = jiffies + hub[t].period_ns / 1000000;
		}
		run_works();
	}
}
void mutex_lock(struct mutex *m) { if (m->held++) abort(); held = m; }
void mutex_unlock(struct mutex *m) { if (--m->held) abort(); held = NULL; }
bool schedule_delayed_work(struct delayed_work *w, unsigned long delay)
{
	int i;

	if (w->pending)
		return false;
	w->pending = true;
	w->at = jiffies + delay;
	for (i = 0; i < n_works; i++)
		if (works[i] == w)
			return true;
	works[n_works++] = w;
	return true;
}
bool cancel_delayed_work_sync(struct delayed_work *w) { bool was = w->pending; w->pending = false; return was; }
int devm_iio_device_register(struct device *d, struct iio_dev *i)
{
	(void)d;
	*(!strcmp(i->name, "tb375fc-als") ? &als : &acc) = i;
	return 0;
}

void test_free(void *p)
{
	for (int i = 0; i < n_works; i++)
		if (works[i]->pending)
			failures++, puts("FAIL: a work is left at the unload");
	free(p);
}

#define CHECK(c) do { if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } else printf("ok: %s\n", #c); } while (0)

static int read_axes(int v[3])
{
	int v2, ret = 0;

	for (int i = 0; i < 3; i++)
		if ((ret = acc->info->read_raw(acc, &acc->channels[i], &v[i], &v2, IIO_CHAN_INFO_RAW)) < 0)
			return ret;
	return ret;
}

/* What iio-sensor-proxy makes of the values, with its own code */
static const char *seen(OrientationUp before)
{
	const char *const *m = acc->channels[0].ext_info->get(acc, acc->channels)->rotation;
	int v[3], val, val2;
	char text[64];
	AccelVec3 *mount, a;
	AccelScale scale;

	if (read_axes(v) < 0)
		return "error";
	acc->info->read_raw(acc, acc->channels, &val, &val2, IIO_CHAN_INFO_SCALE);
	set_accel_scale(&scale, (double)val / val2);
	snprintf(text, sizeof(text), "%s, %s, %s; %s, %s, %s; %s, %s, %s", m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8]);
	if (!parse_mount_matrix(text, &mount))
		return "bad matrix";
	a.x = v[0]; a.y = v[1]; a.z = v[2];
	apply_mount_matrix(mount, &a);
	if (tilt_calc(TILT_UNDEFINED, a.x, a.y, a.z, scale) == FACE_UP)
		return "face-up";
	return orientation_to_string(orientation_calc(before, a.x, a.y, a.z, scale));
}

static void hold(s32 x, s32 y, s32 z)
{
	hub[TYPE_ACCEL].v[0] = x; hub[TYPE_ACCEL].v[1] = y; hub[TYPE_ACCEL].v[2] = z;
	pass_time(700);
}

static void unload(void)
{
	test_exit();
	n_works = 0;
}

int main(void)
{
	int v[3], val, val2, n;

	setvbuf(stdout, NULL, _IOLBF, 0);
	stage = 3;
	hub[TYPE_LIGHT].v[0] = 321;

	puts("# default: only the light sensor");
	CHECK(test_init() == 0);
	CHECK(als && !acc);
	pass_time(6000);
	CHECK(als->info->read_raw(als, als->channels, &val, &val2, IIO_CHAN_INFO_RAW) == IIO_VAL_INT && val == 321);
	CHECK(hub[TYPE_ACCEL].starts == 0);
	unload();
	CHECK(!hub[TYPE_LIGHT].on);

	puts("# accel=1");
	accel = true;
	als = NULL;
	CHECK(test_init() == 0);
	CHECK(als && acc && !strcmp(acc->label, "accel-display"));
	pass_time(10000);
	CHECK(hub[TYPE_ACCEL].starts == 0);	/* nobody reads: it stays off */

	/* The axes of Android: the edge that points up has the positive value */
	hold(9810, 0, 0);
	CHECK(!strcmp(seen(ORIENTATION_UNDEFINED), "normal"));
	CHECK(hub[TYPE_ACCEL].starts == 1 && hub[TYPE_ACCEL].period_ns == 100000000);
	hold(0, 9810, 0);
	CHECK(!strcmp(seen(ORIENTATION_NORMAL), "left-up"));
	hold(-9810, 0, 0);
	CHECK(!strcmp(seen(ORIENTATION_NORMAL), "bottom-up"));
	hold(0, -9810, 0);
	CHECK(!strcmp(seen(ORIENTATION_NORMAL), "right-up"));
	hold(0, 0, 9810);
	CHECK(!strcmp(seen(ORIENTATION_NORMAL), "face-up"));
	hold(7000, 100, 6800);	/* on a stand */
	CHECK(!strcmp(seen(ORIENTATION_LEFT_UP), "normal"));

	puts("# it stops when nobody reads, and starts again");
	for (int i = 0; i < 20; i++) {
		read_axes(v);
		pass_time(700);
	}
	CHECK(hub[TYPE_ACCEL].on && hub[TYPE_ACCEL].starts == 1);
	pass_time(3100);
	CHECK(!hub[TYPE_ACCEL].on && hub[TYPE_ACCEL].stops == 1);
	n = hub[TYPE_ACCEL].samples;
	pass_time(60000);
	CHECK(hub[TYPE_ACCEL].samples == n);
	hub[TYPE_ACCEL].v[0] = -5;
	CHECK(read_axes(v) >= 0 && v[0] == -5);	/* no old value after a pause */

	puts("# sampling frequency");
	CHECK(acc->info->write_raw(acc, acc->channels, 25, 0, IIO_CHAN_INFO_SAMP_FREQ) == 0);
	CHECK(hub[TYPE_ACCEL].period_ns == 40000000 && hub[TYPE_ACCEL].starts == 2);
	CHECK(acc->info->write_raw(acc, acc->channels, 11, 0, IIO_CHAN_INFO_SAMP_FREQ) == -EINVAL);
	CHECK(acc->info->write_raw(acc, acc->channels, 0, 0, IIO_CHAN_INFO_SAMP_FREQ) == -EINVAL);

	puts("# system sleep");
	CHECK(hub[TYPE_ACCEL].on);
	test_pm->notifier_call(test_pm, PM_SUSPEND_PREPARE, NULL);
	CHECK(!hub[TYPE_ACCEL].on && !hub[TYPE_LIGHT].on);
	CHECK(!(*reg(MBOX_PHYS + MB_PEND)));	/* no message is left that could wake the tablet */
	CHECK(read_axes(v) == -EBUSY && !hub[TYPE_ACCEL].on);
	pass_time(5000);
	test_pm->notifier_call(test_pm, PM_POST_SUSPEND, NULL);
	CHECK(hub[TYPE_LIGHT].on && !hub[TYPE_ACCEL].on);
	CHECK(read_axes(v) >= 0 && hub[TYPE_ACCEL].on);
	pass_time(20000);
	CHECK(!hub[TYPE_ACCEL].on);

	puts("# a hub that does not answer");
	hub[TYPE_ACCEL].dead = true;
	CHECK(read_axes(v) == -ETIMEDOUT);
	n = jiffies;
	CHECK(read_axes(v) == -EIO && (int)jiffies == n);	/* no wait again */
	hub[TYPE_LIGHT].v[0] = 99;
	pass_time(11000);
	CHECK(als->info->read_raw(als, als->channels, &val, &val2, IIO_CHAN_INFO_RAW) == IIO_VAL_INT && val == 99);
	hub[TYPE_ACCEL].dead = false;
	CHECK(read_axes(v) >= 0);
	unload();
	CHECK(!hub[TYPE_ACCEL].on && !hub[TYPE_LIGHT].on);

	puts("# a hub without an accelerometer");
	with_accel = false;
	als = acc = NULL;
	CHECK(test_init() == 0 && als && !acc);
	unload();
	printf("%d failures\n", failures);
	return failures != 0;
}
