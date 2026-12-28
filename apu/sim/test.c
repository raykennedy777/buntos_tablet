// SPDX-License-Identifier: GPL-2.0-only
/* Tests of /dev/apusys against the simulated NPU of fake.c. "test fixed", "test <seconds>" for the random part, or "test chaos" for it with hangs */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/sync_file.h>
#include "mdw_uapi.h"

static const char *P = "/sys/module/fake_apu/parameters/";
struct work { uint32_t magic, size; uint64_t src, dst; uint32_t xor, pad; };
static int fails, checks;

static void check(int good, const char *f, ...)
{
	va_list a;

	checks++;
	if (good)
		return;
	fails++;
	va_start(a, f);
	printf("  FAIL: ");
	vprintf(f, a);
	printf(" (errno %s)\n", strerror(errno));
	va_end(a);
}

static void set(const char *n, int v)
{
	char p[128];
	FILE *f;

	snprintf(p, sizeof(p), "%s%s", P, n);
	f = fopen(p, "w");
	if (!f || fprintf(f, "%d\n", v) < 0 || fclose(f))
		printf("  FAIL: write %s: %s\n", n, strerror(errno)), fails++;
}

static long get(const char *n)
{
	char p[128];
	long v = -1;
	FILE *f;

	snprintf(p, sizeof(p), "%s%s", P, n);
	f = fopen(p, "r");
	if (f) {
		if (fscanf(f, "%ld", &v) != 1)
			v = -1;
		fclose(f);
	}
	return v;
}

static int dev(void) { return open("/dev/apusys", O_RDWR | O_CLOEXEC); }

static int mem_alloc(int d, uint32_t type, uint32_t size, uint32_t align, uint64_t flags)
{
	union mdw_mem_args a = { .in = { .op = MDW_MEM_IOCTL_ALLOC } };

	a.in.alloc.type = type; a.in.alloc.size = size; a.in.alloc.align = align; a.in.alloc.flags = flags;
	return ioctl(d, APU_MDW_IOCTL_MEM, &a) ? -1 : (int)a.out.alloc.handle;
}

static uint64_t mem_map(int d, int h, uint32_t size, uint64_t flags)
{
	union mdw_mem_args a = { .in = { .op = MDW_MEM_IOCTL_MAP } };

	a.in.map.handle = h; a.in.map.size = size; a.in.map.flags = flags;
	return ioctl(d, APU_MDW_IOCTL_MEM, &a) ? 0 : a.out.map.device_va;
}

static int mem_unmap(int d, int h)
{
	union mdw_mem_args a = { .in = { .op = MDW_MEM_IOCTL_UNMAP } };

	a.in.unmap.handle = h;
	return ioctl(d, APU_MDW_IOCTL_MEM, &a);
}

struct buf { int h; uint32_t size; uint8_t *p; uint64_t va; };

static struct buf buf(int d, uint32_t size, uint64_t flags)
{
	struct buf b = { mem_alloc(d, MDW_MEM_TYPE_MAIN, size, 0, flags), size, MAP_FAILED, 0 };

	if (b.h < 0)
		return b;
	b.p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, b.h, 0);
	b.va = mem_map(d, b.h, size, flags);
	return b;
}

static void drop(int d, struct buf *b)
{
	if (b->va)
		mem_unmap(d, b->h);
	if (b->p != MAP_FAILED)
		munmap(b->p, b->size);
	if (b->h >= 0)
		close(b->h);
}

/* A command of n parts; each part has 2 command buffers in one dma-buf each */
#define N 4
struct command {
	int n;
	struct buf cb[N], out[N], exec;
	struct mdw_subcmd_cmdbuf cbs[N][2];
	struct mdw_subcmd_info sc[N];
	uint8_t adj[N * N];
	union mdw_cmd_args a;
	int64_t id;
};

static void cmd_make(int d, struct command *c, int n)
{
	int i;

	memset(c, 0, sizeof(*c));
	c->n = n;
	c->exec = buf(d, 4096, 0);
	for (i = 0; i < n; i++) {
		c->cb[i] = buf(d, 4096, 0);
		c->out[i] = buf(d, 4096, 0);
		c->cbs[i][0] = (struct mdw_subcmd_cmdbuf) { c->cb[i].h, sizeof(struct work), 64, MDW_CB_IN };
		c->cbs[i][1] = (struct mdw_subcmd_cmdbuf) { c->out[i].h, 4, 0, MDW_CB_OUT };
		c->sc[i] = (struct mdw_subcmd_info) { .type = i % 2 ? 4 : 2, .boost = 100, .max_boost = 100, .num_cmdbufs = 2, .cmdbufs = (uintptr_t)c->cbs[i] };
		if (i)
			c->adj[(i - 1) * n + i] = 1;
	}
}

static void cmd_fill(struct command *c, int op, int64_t id, int64_t fence)
{
	memset(&c->a, 0, sizeof(c->a));
	c->a.in.op = op;
	c->a.in.id = id;
	c->a.in.exec.num_subcmds = c->n;
	c->a.in.exec.subcmd_infos = (uintptr_t)c->sc;
	c->a.in.exec.adj_matrix = (uintptr_t)c->adj;
	c->a.in.exec.fence = fence;
	c->a.in.exec.exec_infos = c->exec.h;
}

static int cmd_go(int d, struct command *c, int op, int64_t id, int64_t fence)
{
	cmd_fill(c, op, id, fence);
	if (ioctl(d, APU_MDW_IOCTL_CMD, &c->a))
		return -1;
	c->id = c->a.out.exec.id;
	return (int)c->a.out.exec.fence;
}

static void cmd_drop(int d, struct command *c)
{
	int i;

	for (i = 0; i < c->n; i++) {
		drop(d, &c->cb[i]);
		drop(d, &c->out[i]);
	}
	drop(d, &c->exec);
}

/* 1: good, negative: error of the fence, 0: not ready in time */
static int fence_wait(int f, int ms)
{
	struct pollfd p = { f, POLLIN, 0 };
	struct sync_file_info i = {};

	if (poll(&p, 1, ms) != 1)
		return 0;
	return ioctl(f, SYNC_IOC_FILE_INFO, &i) ? -9999 : i.status;
}

static void work_set(struct command *c, int i, uint64_t src, uint64_t dst, uint32_t size, uint32_t x)
{
	*(struct work *)c->cb[i].p = (struct work) { 0x5445, size, src, dst, x, 0 };
}

static int same(const uint8_t *a, const uint8_t *b, uint32_t n, uint8_t x)
{
	uint32_t i;

	for (i = 0; i < n; i++)
		if (a[i] != (uint8_t)(b[i] ^ x))
			return 0;
	return 1;
}

static void noise(uint8_t *p, uint32_t n)
{
	uint32_t i, r = rand();

	for (i = 0; i < n; i++)
		p[i] = (r = r * 1103515245 + 12345) >> 16;
}

static void base(const char *what, long mem, long mapped)
{
	int i;

	for (i = 0; i < 50 && (get("mem_used") != mem || get("mapped") != mapped); i++)
		usleep(100000);
	check(get("mem_used") == mem && get("mapped") == mapped, "%s: memory %ld MB (before %ld), pages %ld (before %ld)", what,
	      get("mem_used"), mem, get("mapped"), mapped);
}

/* ---- the tests ---- */
static void t_handshake(int d)
{
	union mdw_hs_args a = { .in = { .op = MDW_HS_IOCTL_OP_BASIC } };

	check(!ioctl(d, APU_MDW_IOCTL_HANDSHAKE, &a) && a.out.basic.version == 4 && a.out.basic.dev_bitmask == 0x96, "basic %llx",
	      (long long)a.out.basic.dev_bitmask);
	memset(&a, 0, sizeof(a)); a.in.op = MDW_HS_IOCTL_OP_DEV; a.in.dev.type = 2;
	check(!ioctl(d, APU_MDW_IOCTL_HANDSHAKE, &a) && a.out.dev.num == 1, "unit 2");
	memset(&a, 0, sizeof(a)); a.in.op = MDW_HS_IOCTL_OP_DEV; a.in.dev.type = 6;
	check(ioctl(d, APU_MDW_IOCTL_HANDSHAKE, &a) == -1 && errno == EINVAL, "MVPU is refused");
	memset(&a, 0, sizeof(a)); a.in.op = MDW_HS_IOCTL_OP_DEV; a.in.dev.type = 0xffffffff;
	check(ioctl(d, APU_MDW_IOCTL_HANDSHAKE, &a) == -1, "unit -1");
	memset(&a, 0, sizeof(a)); a.in.op = MDW_HS_IOCTL_OP_MEM; a.in.mem.type = 1;
	check(!ioctl(d, APU_MDW_IOCTL_HANDSHAKE, &a) && a.out.mem.size == 0x600000, "VLM");
	check(ioctl(d, APU_MDW_IOCTL_HANDSHAKE, (void *)8) == -1 && errno == EFAULT, "bad pointer");
	check(ioctl(d, _IOWR('A', 36, int), &a) == -1 && errno == ENOTTY, "unknown ioctl");
	check(ioctl(d, _IOWR('A', 34, int), &a) == -1 && errno == ENOTTY, "wrong size of an ioctl");
}

static void t_memory(int d)
{
	uint32_t sizes[] = { 1, 4096, 4097, 65536, 1 << 20, 5 << 20 };
	struct buf b[24];
	unsigned int i;
	int h;

	for (i = 0; i < 24; i++) {
		b[i] = buf(d, sizes[i % 6], i & 1 ? F_MDW_MEM_HIGHADDR | F_MDW_MEM_CACHEABLE : 0);
		check(b[i].h >= 0 && b[i].p != MAP_FAILED && b[i].va, "buffer %u", i);
		check((i & 1) == (b[i].va + 0x20000000 > 0xffffffffULL), "range of buffer %u: %llx", i, (long long)b[i].va);
		check(same(b[i].p, (uint8_t[4096]) {}, b[i].size < 4096 ? b[i].size : 4096, 0), "buffer %u is not zero", i);
		memset(b[i].p, i, b[i].size);
	}
	check(mem_map(d, b[0].h, 1, 0) == b[0].va, "second map");
	check(!mem_unmap(d, b[0].h) && !mem_unmap(d, b[0].h) && mem_unmap(d, b[0].h) == -1, "count of maps");
	b[0].va = 0;
	check(!mem_map(d, b[2].h, 1 << 30, 0), "map larger than the buffer");
	check(!mem_map(d, b[2].h, 0, 0), "map of 0 bytes");
	check(!mem_map(d, b[2].h, 4096, F_MDW_MEM_HIGHADDR), "map with other flags");
	check(!mem_map(d, 0, 4096, 0) && !mem_map(d, -1, 4096, 0) && !mem_map(d, d, 4096, 0), "map of a wrong handle");
	for (i = 0; i < 24; i++)
		drop(d, &b[i]);
	check(mem_alloc(d, 0, 0, 0, 0) == -1, "0 bytes");
	check(mem_alloc(d, 0, 0xffffffff, 0, 0) == -1, "4 GB");
	check(mem_alloc(d, 0, 4096, 3, 0) == -1 && mem_alloc(d, 0, 4096, 1U << 31, 0) == -1, "alignment");
	check(mem_alloc(d, 3, 4096, 0, 0) == -1 && mem_alloc(d, 77, 4096, 0, 0) == -1, "type");
	check(mem_alloc(d, 1, 7 << 20, 0, 0) == -1, "VLM too large");
	h = mem_alloc(d, 1, 1 << 20, 0, 0);
	check(h >= 0 && mem_map(d, h, 1 << 20, 0) == 0x2000000, "VLM");
	check(mmap(NULL, 4096, PROT_READ, MAP_SHARED, h, 0) == MAP_FAILED, "mmap of VLM");
	close(h);
	/* the limit */
	set("mem_limit", get("mem_used") + 36);
	h = mem_alloc(d, 0, 30 << 20, 0, 0);
	check(h >= 0 && mem_alloc(d, 0, 20 << 20, 0, 0) == -1 && errno == ENOMEM, "limit");
	close(h);
	set("mem_limit", 1536);
}

/* src -> mid -> VLM -> dst in one command, many times */
static void t_run(int d, int times, int heap)
{
	uint32_t size = 200000;
	struct buf src = buf(d, size, 0), mid = buf(d, size, F_MDW_MEM_HIGHADDR), dst = buf(d, size, F_MDW_MEM_CACHEABLE);
	int v = mem_alloc(d, 1, size, 0, 0), f, i, prev;
	uint64_t vlm = mem_map(d, v, size, 0);
	struct mdw_cmd_exec_info *e;
	struct command c;

	if (heap >= 0) {	/* a buffer of another driver */
		struct dma_heap_allocation_data h = { .len = 1 << 20, .fd_flags = O_RDWR | O_CLOEXEC };

		drop(d, &src);
		check(!ioctl(heap, DMA_HEAP_IOCTL_ALLOC, &h), "buffer of the heap");
		src.h = h.fd; src.size = 1 << 20;
		src.p = mmap(NULL, src.size, PROT_READ | PROT_WRITE, MAP_SHARED, src.h, 0);
		src.va = mem_map(d, src.h, src.size, 0);
		check(src.p != MAP_FAILED && src.va, "map of a buffer of the heap");
	}
	cmd_make(d, &c, 3);
	work_set(&c, 0, src.va, mid.va, size, 0x11);
	work_set(&c, 1, mid.va, vlm, size, 0x22);
	work_set(&c, 2, vlm, dst.va, size, 0x44);
	e = (void *)c.exec.p;
	for (i = 0; i < times; i++) {
		noise(src.p, size);
		memset(dst.p, 0, size);
		f = cmd_go(d, &c, i ? MDW_CMD_IOCTL_RUN_STALE : MDW_CMD_IOCTL_RUN, i ? c.id : 0, -1);
		check(f >= 0, "run %d", i);
		if (f < 0)
			break;
		check(fence_wait(f, 20000) == 1, "fence of run %d: %d", i, fence_wait(f, 0));
		close(f);
		check(same(dst.p, src.p, size, 0x77), "result of run %d", i);
		check(!e->ret && !e->sc_rets && *(uint32_t *)c.out[2].p == size, "report of run %d: %lld %llx", i, (long long)e->ret,
		      (long long)e->sc_rets);
	}
	/* a chain: each run waits for the fence of the one before. Without a wait between them */
	for (i = 0, prev = -1; i < 10; i++) {
		f = cmd_go(d, &c, MDW_CMD_IOCTL_RUN, 0, prev);
		check(f >= 0, "chain %d", i);
		if (prev >= 0)
			close(prev);
		prev = f;
	}
	check(fence_wait(prev, 30000) == 1, "end of the chain");
	close(prev);
	cmd_drop(d, &c); drop(d, &src); drop(d, &mid); drop(d, &dst); close(v);
}

static void t_bad(int d)
{
	struct mdw_subcmd_link_v1 l = { 0, 1, 0, 4096, 1, 1 };
	struct buf b = buf(d, 65536, 0);
	struct command c;
	int i;

#define BAD(what, change) do { cmd_make(d, &c, 2); work_set(&c, 0, b.va, b.va, 4096, 0); work_set(&c, 1, b.va, b.va, 4096, 0); \
	cmd_fill(&c, MDW_CMD_IOCTL_RUN, 0, -1); (void)(change); i = ioctl(d, APU_MDW_IOCTL_CMD, &c.a); \
	check(i == -1, "accepted: %s", what); cmd_drop(d, &c); } while (0)
	BAD("no parts", c.a.in.exec.num_subcmds = 0);
	BAD("65 parts", c.a.in.exec.num_subcmds = 65);
	BAD("4 G parts", c.a.in.exec.num_subcmds = -1);
	BAD("pointer of the parts", c.a.in.exec.subcmd_infos = 0);
	BAD("pointer to the kernel", c.a.in.exec.subcmd_infos = 0xffff800000000000ULL);
	BAD("pointer of the matrix", c.a.in.exec.adj_matrix = 1);
	BAD("priority", c.a.in.exec.priority = 32);
	BAD("links", c.a.in.exec.num_links = 3);
	BAD("pointer of the links", c.a.in.exec.num_links = 1);
	BAD("link to a part that is not there", (l.consumer_idx = 2, c.a.in.exec.links = (uintptr_t)&l, c.a.in.exec.num_links = 1));
	BAD("exec info", c.a.in.exec.exec_infos = -1);
	BAD("exec info: not a dma-buf", c.a.in.exec.exec_infos = d);
	BAD("circle in the matrix", (c.adj[1] = 1, c.adj[2] = 1));
	BAD("unit 6", c.sc[0].type = 6);
	BAD("unit -1", c.sc[0].type = -1);
	BAD("boost", c.sc[1].boost = 101);
	BAD("no command buffer", c.sc[1].num_cmdbufs = 0);
	BAD("too many command buffers", c.sc[1].num_cmdbufs = 1023);
	BAD("4 G command buffers", c.sc[1].num_cmdbufs = -1);
	BAD("pointer of the command buffers", c.sc[1].cmdbufs = 0);
	BAD("size 0", c.cbs[0][0].size = 0);
	BAD("size larger than the buffer", c.cbs[0][0].size = 4097);
	BAD("alignment 3", c.cbs[0][1].align = 3);
	BAD("alignment 2 G", c.cbs[0][1].align = 1U << 31);
	BAD("direction", c.cbs[0][1].direction = 3);
	BAD("handle", c.cbs[1][1].handle = 12345);
	i = mem_alloc(d, 1, 4096, 0, 0);
	BAD("command buffer in the VLM", c.cbs[1][1].handle = i);
	close(i);
	BAD("operation", c.a.in.op = 9);
	BAD("delete of a wrong id", (c.a.in.op = MDW_CMD_IOCTL_DEL, c.a.in.id = 1LL << 40));
	BAD("delete of id -1", (c.a.in.op = MDW_CMD_IOCTL_DEL, c.a.in.id = -1));
	drop(d, &b);
	/* more than 63 commands in one session */
	cmd_make(d, &c, 1);
	for (i = 0; i < 70; i++) {
		cmd_fill(&c, MDW_CMD_IOCTL_ENQ, 0, -1);
		if (ioctl(d, APU_MDW_IOCTL_CMD, &c.a))
			break;
	}
	check(i == 63, "%d commands in one session", i);
	cmd_drop(d, &c);
}

static void t_failures(int d)
{
	struct buf b = buf(d, 8192, 0);
	struct command c;
	int f;

	cmd_make(d, &c, 1);
	work_set(&c, 0, b.va, b.va + 4096, 4096, 1);
#define ONE(m, want, what) do { set("mode", m); f = cmd_go(d, &c, MDW_CMD_IOCTL_RUN, 0, -1); check(f >= 0, what); \
	check(fence_wait(f, 20000) == (want), what ": %d", fence_wait(f, 0)); close(f); set("mode", 0); } while (0)
	ONE(1, -ETIME, "answer with an error");
	ONE(3, -EIO, "failed part");
	ONE(4, 1, "answers twice, too short and for nothing");
	ONE(6, 1, "the NPU writes over the head of the command");
	/* after that, run the same command again: the kernel must not follow the offsets that were written */
	work_set(&c, 0, 0x10000, b.va, 4096, 1);
	ONE(0, -EIO, "address that is not mapped");
	check(get("faults") == 1, "faults %ld", get("faults"));
	set("faults", 0);
	cmd_drop(d, &c); drop(d, &b);
}

/* mode 2: the command hangs and the NPU writes on. mode 5: the NPU takes no message */
static void t_hang(int mode, long mem, long mapped)
{
	struct mdw_cmd_exec_info *e;
	int d = dev(), f, f2, d2;
	struct command c;
	struct buf b = buf(d, 1 << 20, 0);

	cmd_make(d, &c, 1);
	e = (void *)c.exec.p;
	work_set(&c, 0, b.va, b.va, 1 << 20, 1);
	set("cmd_timeout", 2);
	set("mode", mode);
	f = cmd_go(d, &c, MDW_CMD_IOCTL_RUN, 0, -1);
	if (mode == 2) {
		f2 = cmd_go(d, &c, MDW_CMD_IOCTL_RUN, 0, f);	/* waits for the first */
		check(fence_wait(f, 20000) == -EIO, "hang: %d", fence_wait(f, 0));
		check(e->ret == -EIO, "report of the hang: %lld", (long long)e->ret);
		check(fence_wait(f2, 20000) < 0, "the command after the hang: %d", fence_wait(f2, 0));
		close(f2);
	} else if (f >= 0) {
		check(fence_wait(f, 20000) < 0, "no send: %d", fence_wait(f, 0));
	}
	if (f >= 0)
		close(f);
	set("mode", 0);
	check(cmd_go(d, &c, MDW_CMD_IOCTL_RUN, 0, -1) == -1, "work after a failure");
	d2 = dev();
	check(d2 == -1 && errno == EIO, "open after a failure");
	/* all goes away, but the memory must stay for the NPU that still writes */
	cmd_drop(d, &c); drop(d, &b);
	close(d);
	usleep(500000);
	check(get("mapped") > mapped || mode == 5, "the memory of the hung command is gone");
	check(get("faults") == 0, "faults after the hang %ld", get("faults"));
	set("recover", 1);
	base("after recover", mem, mapped);
	set("cmd_timeout", 30);
	d = dev();
	check(d >= 0, "open after recover");
	t_run(d, 2, -1);
	close(d);
}

/* A client dies at a random time */
static void t_kill(int times, long mem, long mapped)
{
	int i;

	set("delay_us", 3000);
	for (i = 0; i < times; i++) {
		pid_t p = fork();

		if (!p) {
			srand(i);
			fails = 0;
			for (;;)
				t_run(dev(), 5, -1);
		}
		usleep(1000 * (20 + rand() % 300));
		kill(p, SIGKILL);
		waitpid(p, NULL, 0);
	}
	set("delay_us", 100);
	base("after killed clients", mem, mapped);
	check(get("faults") == 0 && get("bad") == 0, "killed clients: faults %ld, wrong %ld", get("faults"), get("bad"));
}

/* Threads use one session at random: runs, unmaps in the middle of a run, deletes, wrong values */
static int shared;
static volatile int stop;
static unsigned long ops;
static void *fuzz(void *x)
{
	unsigned int r = (uintptr_t)x;
	struct buf b[6] = {};
	struct command c;
	int i, k, f, d = shared, hs[8];
	int64_t ids[8] = {};

	for (i = 0; i < 6; i++)
		b[i] = buf(d, 4096 << i, i & 1 ? F_MDW_MEM_HIGHADDR : 0);
	for (i = 0; i < 8; i++)
		hs[i] = -1;
	cmd_make(d, &c, 2);
	while (!stop) {
		__atomic_add_fetch(&ops, 1, __ATOMIC_RELAXED);
		i = rand_r(&r) % 6;
		k = rand_r(&r) % 8;
		switch (rand_r(&r) % 12) {
		case 0: case 1: case 2: case 3:
			work_set(&c, 0, b[i].va, b[k % 6].va, 4096, r);
			work_set(&c, 1, b[k % 6].va, b[i].va, 4096, r);
			f = cmd_go(d, &c, rand_r(&r) % 3 ? MDW_CMD_IOCTL_RUN : MDW_CMD_IOCTL_RUN_STALE, ids[k], hs[k]);
			if (hs[k] >= 0)
				close(hs[k]);
			hs[k] = f;
			ids[k] = f >= 0 ? c.id : 0;
			break;
		case 4:
			f = mem_unmap(d, b[i].h);	/* perhaps in the middle of a run */
			b[i].va = mem_map(d, b[i].h, 4096, i & 1 ? F_MDW_MEM_HIGHADDR : 0);
			break;
		case 5:
			drop(d, &b[i]);
			b[i] = buf(d, 4096 << i, i & 1 ? F_MDW_MEM_HIGHADDR : 0);
			break;
		case 6: {	/* ids of other threads too */
			union mdw_cmd_args a = { .in = { .op = MDW_CMD_IOCTL_DEL, .id = rand_r(&r) % 66 } };

			ioctl(d, APU_MDW_IOCTL_CMD, &a);
			break;
		}
		case 7:
			if (hs[k] >= 0)
				fence_wait(hs[k], rand_r(&r) % 20);
			break;
		case 8: {	/* random bytes */
			unsigned int nr[] = { APU_MDW_IOCTL_HANDSHAKE, APU_MDW_IOCTL_MEM, APU_MDW_IOCTL_CMD, APU_MDW_IOCTL_UTIL };
			uint32_t a[64];

			for (f = 0; f < 64; f++)
				a[f] = rand_r(&r) % 3 ? rand_r(&r) % 70 : rand_r(&r);
			a[0] %= 6;
			if (nr[k % 4] == APU_MDW_IOCTL_MEM && a[0] < 2)	/* would only fill the table of files */
				a[0] = 3;
			ioctl(d, nr[k % 4], a);
			break;
		}
		case 9: {	/* the command changes while the kernel reads it */
			union mdw_cmd_args a;

			cmd_fill(&c, MDW_CMD_IOCTL_ENQ, ids[k], -1);
			a = c.a;
			((uint32_t *)&a)[rand_r(&r) % (sizeof(a) / 4)] ^= 1U << rand_r(&r) % 32;
			f = ioctl(d, APU_MDW_IOCTL_CMD, &a);
			if (!f && a.out.exec.fence < 1024 && a.in.op != MDW_CMD_IOCTL_ENQ)
				ids[k] = a.out.exec.id;
			break;
		}
		default:
			memset(b[i].p, r, 4096);
		}
	}
	for (i = 0; i < 8; i++)
		if (hs[i] >= 0)
			close(hs[i]);
	cmd_drop(d, &c);
	for (i = 0; i < 6; i++)
		drop(d, &b[i]);
	return NULL;
}

static void t_random(int seconds, int chaos, long mem, long mapped)
{
	int runs = get("runs"), n = 0, bad = 0, i2;
	pthread_t t[4];
	uintptr_t i;

	fflush(stdout);
	if (!fork()) {		/* own process: file numbers that random values open or close do not matter */
		shared = dev();
		for (i = 0; i < 4; i++)
			pthread_create(&t[i], NULL, fuzz, (void *)(i + rand()));
		sleep(seconds);
		stop = 1;
		for (i = 0; i < 4; i++)
			pthread_join(t[i], NULL);
		printf("  %lu operations\n", ops);
		fflush(stdout);
		_exit(0);
	}
	for (i2 = 0; chaos && i2 < seconds / 3; i2++) {	/* the NPU hangs, writes on, and the driver recovers, while the threads work */
		FILE *f;

		usleep(800000);
		set("mode", i2 % 4 == 3 ? 5 : 2);
		usleep(1700000);
		set("mode", 0);
		f = fopen(!strncmp(P, "/sys/module/fake", 16) ? "/sys/module/fake_apu/parameters/recover" : "/sys/module/mtk_apu/parameters/recover", "w");
		if (f && fprintf(f, "1\n") > 0 && !fclose(f))
			n++;
		else
			bad++;
	}
	if (chaos) {
		check(n > seconds / 6, "only %d recoveries, %d without a failure", n, bad);
		printf("  %d recoveries\n", n);
	}
	wait(NULL);
	if (chaos) {	/* a failure right at the end */
		FILE *f = fopen(!strncmp(P, "/sys/module/fake", 16) ? "/sys/module/fake_apu/parameters/recover" : "/sys/module/mtk_apu/parameters/recover", "w");

		if (f) {
			fprintf(f, "1\n");
			fclose(f);
		}
	}
	printf("  %ld runs, %ld faults (a buffer that is unmapped before the run starts), wrong format %ld\n", get("runs") - runs, get("faults"),
	       get("bad"));
	set("faults", 0);
	set("bad", 0);
	base("after the random part", mem, mapped);
}

/* On the real NPU: a command buffer with a wrong content. The firmware must end it, and nothing else may fail */
static void t_wrong(int unit, int fill, uint32_t size)
{
	int d = dev(), f, st;
	struct mdw_cmd_exec_info *e;
	struct mdw_subcmd_exec_info *x;
	struct command c;
	struct timespec a, b;

	cmd_make(d, &c, 1);
	c.sc[0].type = unit;
	c.cbs[0][0].size = size;
	if (fill == 2)
		noise(c.cb[0].p, 4096);
	else
		memset(c.cb[0].p, fill ? 0xff : 0, 4096);
	clock_gettime(CLOCK_MONOTONIC, &a);
	f = cmd_go(d, &c, MDW_CMD_IOCTL_RUN, 0, -1);
	st = f < 0 ? 0 : fence_wait(f, 20000);
	clock_gettime(CLOCK_MONOTONIC, &b);
	e = (void *)c.exec.p;
	x = (void *)(e + 1);
	printf("unit %d, content %s, %u bytes: fence %d, result %lld, failed parts %#llx, part %d, after %ld ms\n", unit, fill == 2 ? "random" : fill ? "ff" : "0", size, st,
	       (long long)e->ret, (long long)e->sc_rets, x->ret, (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000);
	check(st, "no answer");
	if (f >= 0)
		close(f);
	cmd_drop(d, &c);
	close(d);
}

/* real: the parts that the driver itself must refuse. wrong UNIT FILL SIZE: one wrong command for the firmware */
static int real(int n, char **v)
{
	long mem;
	int d;

	P = "/sys/module/mtk_apu/parameters/";
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (n == 5) {
		srand(atoi(v[4]) + atoi(v[2]));
		t_wrong(atoi(v[2]), atoi(v[3]), atoi(v[4]));
		return !!fails;
	}
	d = dev();
	if (d < 0)
		return perror("/dev/apusys"), 1;
	t_bad(d);	/* the first command makes the memory for the VLM, which stays */
	close(d);
	usleep(300000);
	mem = get("mem_used");
	printf("base: %ld MB\n", mem);
	d = dev(); t_handshake(d); close(d); base("handshake", mem, -1);
	d = dev(); t_memory(d); close(d); base("memory", mem, -1);
	d = dev(); t_bad(d); close(d); base("bad commands", mem, -1);
	printf("RESULT: %d checks, %d failed\n", checks, fails);
	return !!fails;
}

int main(int n, char **v)
{
	int heap, d;
	long mem, mapped;

	if (n > 1 && (!strcmp(v[1], "real") || !strcmp(v[1], "wrong")))
		return real(n, v);
	heap = open("/dev/dma_heap/system", O_RDWR | O_CLOEXEC);
	d = dev();
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (d < 0)
		return perror("/dev/apusys"), 1;
	t_run(d, 1, -1);	/* makes the memory for the VLM, which stays */
	close(d);
	usleep(300000);
	mem = get("mem_used"); mapped = get("mapped");
	printf("base: %ld MB, %ld pages\n", mem, mapped);
#define T(name, call) do { printf("%s\n", name); d = dev(); call; close(d); base(name, mem, mapped); } while (0)
	if (n > 1 && strcmp(v[1], "fixed")) {
		printf("random\n"); if (!strcmp(v[1], "chaos"))
			set("cmd_timeout", 1);
		t_random(atoi(v[1]) ?: 24, !atoi(v[1]), mem, mapped);
		goto end;
	}
	T("handshake", t_handshake(d));
	T("memory", t_memory(d));
	T("run", t_run(d, 200, -1));
	T("run with a buffer of the heap", t_run(d, 10, heap));
	set("mode", 7);
	T("run with late answers", t_run(d, 3, -1));
	set("mode", 0);
	T("bad commands", t_bad(d));
	T("failures", t_failures(d));
	printf("killed clients\n"); t_kill(40, mem, mapped);
	printf("hang\n"); t_hang(2, mem, mapped);
	printf("no send\n"); t_hang(5, mem, mapped);
end:
	printf("RESULT: %d checks, %d failed\n", checks, fails);
	return !!fails;
}
