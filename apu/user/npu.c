/* The stock Android libraries for the NPU, from the outside:
 *   npu session                              libapu_mdw.so: a session, its answers, memory of many sizes
 *   npu dla MODEL OUT TIMES [INPUT]...       runs a compiled model through libneuron_runtime. No input file: a fixed pattern
 *   npu model TIMES [SIZE] [OPTIONS]         a model of our own through libneuron_adapter, and the same on the CPU
 *   npu compile FILE [SIZE] [OPTIONS]        only compiles that model, and writes the .dla
 */
#include "../../fingerprint/user/bionic.h"
#include <arm_neon.h>

int printf(const char *, ...);
int fflush(void *);
void *malloc(size_t);
void *calloc(size_t, size_t);
void free(void *);
off_t lseek(int, off_t, int);
#include <time.h>
int clock_gettime(int, struct timespec *);
int posix_memalign(void **, size_t, size_t);
#include <bits/pthreadtypes.h>
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);

#define DIE(...) do { printf(__VA_ARGS__); printf("\n"); fflush(NULL); _exit(1); } while (0)
static void *lib(const char *n) { void *l = dlopen(n, RTLD_NOW | 0x100); if (!l) DIE("%s", dlerror()); return l; }
static void *sym(void *l, const char *n) { void *s = dlsym(l, n); if (!s) DIE("%s", dlerror()); return s; }
static double now(void) { struct timespec t; clock_gettime(1, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void put(const char *f, const void *p, size_t n)
{
	int d = open(f, O_WRONLY | O_CREAT | O_TRUNC, 0644);

	if (d < 0 || write(d, p, n) != (ssize_t)n)
		DIE("%s: not written", f);
	close(d);
}

/* A fault in a stock library: the calls, as library+offset */
static void where(unsigned long p)
{
	static char m[1 << 20];
	int f = open("/proc/self/maps", O_RDONLY), n = 0, i;
	char *l, *e;

	while (f >= 0 && (i = read(f, m + n, sizeof(m) - 1 - n)) > 0)
		n += i;
	close(f);
	m[n] = 0;
	for (l = m; *l; l = e + 1) {
		unsigned long from = strtoull(l, &e, 16), to = strtoull(e + 1, &e, 16), ofs = strtoull(e + 6, NULL, 16);

		for (e = l; *e && *e != '\n'; e++)
			;
		if (!*e)
			break;
		*e = 0;
		if (p >= from && p < to) {
			for (l = e; l > m && l[-1] != ' '; l--)
				;
			printf("  %s: offset %#lx in the file\n", l, p - from + ofs);
			return;
		}
	}
	printf("  %#lx\n", p);
}
#include <signal.h>
#include <ucontext.h>
static void crash(int sig, siginfo_t *si, void *x)
{
	unsigned long *fp, pc[2];
	mcontext_t *m = &((ucontext_t *)x)->uc_mcontext;
	int i;

	printf("signal %d at %p\n", sig, si->si_addr);
	pc[0] = m->pc, pc[1] = m->regs[30];
	fp = (void *)m->regs[29];
	for (i = 0; i < 40; i++) {
		unsigned long p = i < 2 ? pc[i] : 0;

		if (i >= 2) {
			if (!fp || (unsigned long)fp & 7)
				break;
			p = fp[1];
			fp = (void *)fp[0];
		}
		p &= (1ul << 48) - 1;	/* without the signature */
		where(p);
		fflush(NULL);
	}
	_exit(3);
}

/* ---- session ---- */
static int session(void)
{
	void *l = lib("libapu_mdw.so"), *s, *p[64];
	void *(*create)(void) = sym(l, "apusysSession_createInstance"), *(*alloc)(void *, uint32_t, uint32_t, int, uint64_t) = sym(l, "apusysSession_memAlloc");
	int (*del)(void *) = sym(l, "apusysSession_deleteInstance"), (*release)(void *, void *) = sym(l, "apusysSession_memFree");
	int (*flush)(void *, void *) = sym(l, "apusysSession_memFlush"), (*inval)(void *, void *) = sym(l, "apusysSession_memInvalidate");
	uint32_t (*num)(void *, int) = sym(l, "apusysSession_queryDeviceNum");
	uint64_t (*info)(void *, void *, int) = sym(l, "apusysSession_memGetInfoFromHostPtr"), (*query)(void *, int) = sym(l, "apusysSession_queryInfo");
	int i, k, round, bad = 0;

	for (round = 0; round < 20; round++) {
		s = create();
		if (!s)
			DIE("no session");
		if (!round) {
			for (i = 0; i < 16; i++)
				if (num(s, i))
					printf("unit %d: %u cores\n", i, num(s, i));
			for (i = 0; i < 8; i++)
				printf("info %d: %#llx\n", i, (unsigned long long)query(s, i));
		}
		for (i = 0; i < 64; i++) {
			uint32_t size = 4096u << i % 11;

			p[i] = alloc(s, size, 4096, 0, i & 1 ? 1 : 0);	/* cached or not */
			if (!p[i])
				DIE("buffer %d of %u bytes", i, size);
			if (!round && i < 4)
				printf("buffer %d: %p, info %#llx %#llx %#llx %#llx\n", i, p[i], (unsigned long long)info(s, p[i], 0), (unsigned long long)info(s, p[i], 1),
				       (unsigned long long)info(s, p[i], 2), (unsigned long long)info(s, p[i], 3));
			for (k = 0; k < 4096; k += 64)
				bad += ((uint8_t *)p[i])[k] != 0;
			memset(p[i], i, size);
			bad += flush(s, p[i]) != 0;
			bad += inval(s, p[i]) != 0;
			bad += ((uint8_t *)p[i])[size - 1] != i;
		}
		for (i = round & 1; i < 64; i++)	/* half of the sessions end with a buffer that is not free */
			bad += release(s, p[i]) != 0;
		bad += del(s) != 0;
	}
	printf("20 sessions, 1280 buffers, %d errors\n", bad);
	return !!bad;
}

/* ---- a compiled model ---- */
struct env { uint32_t device, cores; uint8_t threads, raw_in, raw_out; };
struct attr { int fd; };
static int dla(int n, char **v)
{
	void *l = lib(getenv("RUNTIME") ?: "libneuron_runtime.so"), *r = NULL, *out[32], *in[32];
	int (*create)(const struct env *, void **) = sym(l, "NeuronRuntime_create"), (*load)(void *, const char *) = sym(l, "NeuronRuntime_loadNetworkFromFile");
	int (*count_in)(void *, size_t *) = sym(l, "NeuronRuntime_getInputNumber"), (*count_out)(void *, size_t *) = sym(l, "NeuronRuntime_getOutputNumber");
	int (*size_in)(void *, uint64_t, size_t *) = sym(l, "NeuronRuntime_getInputSize"), (*size_out)(void *, uint64_t, size_t *) = sym(l, "NeuronRuntime_getOutputSize");
	int (*set_in)(void *, uint64_t, const void *, size_t, struct attr) = sym(l, "NeuronRuntime_setInput");
	int (*set_out)(void *, uint64_t, void *, size_t, struct attr) = sym(l, "NeuronRuntime_setOutput");
	int (*run)(void *) = sym(l, "NeuronRuntime_inference");
	void (*release)(void *) = sym(l, "NeuronRuntime_release");
	struct env e = { 4, getenv("CORES") ? strtoull(getenv("CORES"), NULL, 10) : 0, 1, 0, 0 };
	size_t ni = 0, no = 0, si[32], so[32], i, k;
	int ret, t, times = strtoull(v[2], NULL, 10), differ = 0;
	uint64_t sum0 = 0, sums[2] = { 0, 0 };
	int alt = !!getenv("ALT"), p;	/* ALT: each second run has the inverted input, so an old result shows */
	double t0, first = 0, sum = 0, max = 0;
	char name[256];
	uint8_t *keep[2][32];
	uint64_t ref = getenv("REF") ? strtoull(getenv("REF"), NULL, 16) : 0;	/* the right result, if the first run can be wrong */

	uint64_t *all = calloc(times, sizeof(*all));

	ret = create(&e, &r);
	printf("create: %d\n", ret);
	if (ret)
		return 1;
	ret = load(r, v[0]);
	printf("load %s: %d\n", v[0], ret);
	if (ret)
		return 1;
	if (count_in(r, &ni) || count_out(r, &no) || ni > 32 || no > 32)
		DIE("inputs %zu, outputs %zu", ni, no);
	for (i = 0; i < ni; i++) {
		size_in(r, i, &si[i]);
		posix_memalign(&in[i], 4096, si[i] + 4096);
		for (k = 0; k < si[i]; k++)
			((uint8_t *)in[i])[k] = (k * 31 >> 3) + (k >> 7);
		if ((int)i + 3 < n) {
			int f = open(v[i + 3], O_RDONLY);
			size_t done = 0;
			ssize_t x;

			while (f >= 0 && done < si[i] && (x = read(f, in[i] + done, si[i] - done)) > 0)
				done += x;
			if (done != si[i])
				DIE("%s: %zu bytes, the model wants %zu", v[i + 3], done, si[i]);
			close(f);
		}
		ret = set_in(r, i, in[i], si[i], (struct attr) { -1 });
		printf("input %zu: %zu bytes, %d\n", i, si[i], ret);
	}
	for (i = 0; i < no; i++) {
		size_out(r, i, &so[i]);
		posix_memalign(&out[i], 4096, so[i] + 4096);
		ret = set_out(r, i, out[i], so[i], (struct attr) { -1 });
		printf("output %zu: %zu bytes, %d\n", i, so[i], ret);
	}
	for (t = 0; t < times; t++) {
		uint64_t s = 1469598103934665603ull;

		if (getenv("WAIT"))
			usleep(strtoull(getenv("WAIT"), NULL, 10));

		for (i = 0; i < no; i++)
			memset(out[i], 0xa5 + (getenv("FILL") ? t : 0), so[i]);
		p = alt ? t & 1 : 0;
		for (i = 0; i < ni && alt && t; i++) {
			for (k = 0; k < si[i]; k++)
				((uint8_t *)in[i])[k] ^= 0xff;
			set_in(r, i, in[i], si[i], (struct attr) { -1 });
		}
		if (getenv("SET")) {
			for (i = 0; i < ni && strtoull(getenv("SET"), NULL, 10) & 1; i++)
				set_in(r, i, in[i], si[i], (struct attr) { -1 });
			for (i = 0; i < no && strtoull(getenv("SET"), NULL, 10) & 2; i++)
				set_out(r, i, out[i], so[i], (struct attr) { -1 });
		}
		t0 = now();
		ret = run(r);
		t0 = now() - t0;
		if (ret)
			DIE("run %d: error %d after %.1f ms", t, ret, t0);
		for (i = 0; i < no; i++)
			for (k = 0; k < so[i]; k++)
				s = (s ^ ((uint8_t *)out[i])[k]) * 1099511628211ull;
		if (!t)
			first = t0;
		else
			sum += t0, max = t0 > max ? t0 : max;
		if (t <= alt)
			sums[p] = !t && ref ? ref : s;
		sum0 = sums[0];
		differ += s != sums[p];
		if (all)
			all[t] = s;
		for (i = 0; i < no; i++) {	/* where it differs from the first run */
			size_t bad = 0, at = 0, a5 = 0;
			int big = 0;

			if (t <= alt)
				memcpy(keep[p][i] = malloc(so[i]), out[i], so[i]);
			for (k = 0; k < so[i]; k++) {
				int x = keep[p][i][k] - ((uint8_t *)out[i])[k];

				a5 += ((uint8_t *)out[i])[k] == 0xa5 + (getenv("FILL") ? t : 0);
				x = x < 0 ? -x : x;
				if (x && !bad++)
					at = k;
				big = x > big ? x : big;
			}
			if (bad && t >= 12 && i == 0 && differ < 40)
				printf("run %d: hash %016llx, %zu bytes differ, first at %zu, largest %d, %.2f ms\n", t, (unsigned long long)s, bad, at, big, t0);
			if ((bad && t < 12) || (!t && getenv("SHOW")))
				printf("run %d, output %zu: %zu bytes differ, first at %zu, largest %d, %zu bytes have the fill value\n", t, i, bad, at, big, a5);
		}
	}
	printf("%d runs: first %.2f ms, then mean %.2f ms, longest %.2f ms. Hash %016llx, %d runs with another result\n", times, first,
	       times > 1 ? sum / (times - 1) : 0, max, (unsigned long long)sum0, differ);
	for (p = 0; all && p <= alt; p++) {	/* the most frequent result is the right one, also if the first run was wrong */
		int best = 0, kinds = 0, n = 0, a, b, c;
		uint64_t top = 0;

		for (a = p; a < times; a += 1 + alt, n++) {
			for (b = p; b < a && all[b] != all[a]; b += 1 + alt)
				;
			if (b < a)
				continue;
			kinds++;
			for (c = 0, b = a; b < times; b += 1 + alt)
				c += all[b] == all[a];
			if (c > best)
				best = c, top = all[a];
		}
		printf("input %d: %d of %d runs differ from the most frequent result %016llx, %d different results\n", p, n - best, n, (unsigned long long)top, kinds);
	}
	for (i = 0; i < no; i++) {
		snprintf(name, sizeof(name), "%s.%zu", v[1], i);
		put(name, out[i], so[i]);
	}
	release(r);
	return !!differ;
}

/* ---- our own model: 3 convolutions of 3x3 with 8 bits, each with C channels ---- */
struct type { int32_t type; uint32_t n; const uint32_t *dim; float scale; int32_t zero; };
enum { INT32 = 1, T_INT32 = 4, T_U8 = 5, CONV = 3 };
#define C 32
#define L 3
static int S = 128;
static const float s_in = 0.02f, s_w = 0.004f, s_out[L] = { 0.05f, 0.08f, 0.1f };
static const int z_in = 128, z_w = 120, z_out[L] = { 0, 0, 110 };
static uint8_t w[L][C * 3 * 3 * C];
static int32_t b[L][C];

static void weights(void)
{
	uint32_t r = 1, i, k;

	for (k = 0; k < L; k++) {
		for (i = 0; i < sizeof(w[0]); i++)
			w[k][i] = 90 + ((r = r * 1103515245 + 12345) >> 16) % 61;
		for (i = 0; i < C; i++)
			b[k][i] = (int)(((r = r * 1103515245 + 12345) >> 16) % 8001) - 4000;
	}
}

struct job { const uint8_t *in; uint8_t *out; int layer, from, to; };
static void *conv(void *x)
{
	struct job *j = x;
	int k = j->layer, zi = k ? z_out[k - 1] : z_in, y, x1, o, dy, dx, c;
	float m = (k ? s_out[k - 1] : s_in) * s_w / s_out[k];

	for (y = j->from; y < j->to; y++)
		for (x1 = 0; x1 < S; x1++)
			for (o = 0; o < C; o++) {
				int32x4_t acc = vdupq_n_s32(0);
				int32_t a;
				float f;

				for (dy = 0; dy < 3; dy++)
					for (dx = 0; dx < 3; dx++) {
						const uint8_t *wp = &w[k][((o * 3 + dy) * 3 + dx) * C], *ip;

						if (y + dy < 1 || y + dy > S || x1 + dx < 1 || x1 + dx > S)
							continue;	/* the border has the value 0 */
						ip = &j->in[((y + dy - 1) * S + x1 + dx - 1) * C];
						for (c = 0; c < C; c += 8) {
							int16x8_t p = vreinterpretq_s16_u16(vsubl_u8(vld1_u8(ip + c), vdup_n_u8(zi)));
							int16x8_t q = vreinterpretq_s16_u16(vsubl_u8(vld1_u8(wp + c), vdup_n_u8(z_w)));

							acc = vmlal_s16(acc, vget_low_s16(p), vget_low_s16(q));
							acc = vmlal_high_s16(acc, p, q);
						}
					}
				a = vaddvq_s32(acc) + b[k][o];
				f = a * m;
				a = (int)(f < 0 ? f - 0.5f : f + 0.5f) + z_out[k];
				if (a < (k < L - 1 ? z_out[k] : 0))	/* the first layers have a ReLU */
					a = k < L - 1 ? z_out[k] : 0;
				j->out[(y * S + x1) * C + o] = a > 255 ? 255 : a;
			}
	return NULL;
}

static void on_cpu(const uint8_t *in, uint8_t *out, int threads)
{
	static uint8_t *t[2];
	int k, i;

	for (k = 0; k < 2; k++)
		if (!t[k])
			t[k] = malloc(S * S * C);
	for (k = 0; k < L; k++) {
		pthread_t p[8];
		struct job j[8];

		for (i = 0; i < threads; i++) {
			j[i] = (struct job) { k ? t[k - 1] : in, k == L - 1 ? out : t[k], k, S * i / threads, S * (i + 1) / threads };
			pthread_create(&p[i], NULL, conv, &j[i]);
		}
		for (i = 0; i < threads; i++)
			pthread_join(p[i], NULL);
	}
}

/* RATE=n: at most n runs in a second, for the current of the same work on the NPU and the CPU */
static void rate(int run)
{
	static double t0;
	const char *r = getenv("RATE");
	double wait;

	if (!run)
		t0 = now();
	wait = r ? t0 + run * 1e3 / strtoull(r, NULL, 10) - now() : 0;
	if (wait > 0)
		usleep(wait * 1e3);
}

static volatile sig_atomic_t stop;	/* SIGTERM: end after this run and show the result */
static void on_stop(int s) { stop = 1; }

static int model(const char *file, int times, const char *size, const char *options)
{
	void *l = lib("libneuron_adapter_mgvi.so"), *m, *c, *e, *d, *mdla = NULL;
	int (*version)(void *) = sym(l, "Neuron_getVersion"), (*count)(uint32_t *) = sym(l, "Neuron_getDeviceCount");
	int (*device)(uint32_t, void **) = sym(l, "Neuron_getDevice"), (*name)(void *, const char **) = sym(l, "NeuronDevice_getName");
	int (*m_new)(void **) = sym(l, "NeuronModel_create"), (*add)(void *, const struct type *) = sym(l, "NeuronModel_addOperand");
	int (*value)(void *, int32_t, const void *, size_t) = sym(l, "NeuronModel_setOperandValue");
	int (*op)(void *, int32_t, uint32_t, const uint32_t *, uint32_t, const uint32_t *) = sym(l, "NeuronModel_addOperation");
	int (*io)(void *, uint32_t, const uint32_t *, uint32_t, const uint32_t *) = sym(l, "NeuronModel_identifyInputsAndOutputs");
	int (*m_end)(void *) = sym(l, "NeuronModel_finish"), (*c_new)(void *, void **, uint32_t, void **) = sym(l, "NeuronCompilation_createForDevices");
	int (*c_opt)(void *, const char *) = sym(l, "NeuronCompilation_setOptimizationString"), (*c_end)(void *) = sym(l, "NeuronCompilation_finish");
	int (*c_size)(void *, size_t *) = sym(l, "NeuronCompilation_getCompiledNetworkSize"), (*c_get)(void *, void *, size_t) = sym(l, "NeuronCompilation_storeCompiledNetwork");
	int (*e_new)(void *, void **) = sym(l, "NeuronExecution_create"), (*e_in)(void *, int32_t, const struct type *, const void *, size_t) = sym(l, "NeuronExecution_setInput");
	int (*e_out)(void *, int32_t, const struct type *, void *, size_t) = sym(l, "NeuronExecution_setOutput"), (*run)(void *) = sym(l, "NeuronExecution_compute");
	uint32_t dim[4] = { 1, 0, 0, C }, wdim[4] = { C, 3, 3, C }, bdim[1] = { C }, id = 0, last = 0, n, i, k;
	struct { uint8_t major, minor, patch; } ver = {};
	size_t bytes, left[8] = {};
	uint8_t *in = NULL, *in2 = NULL, *out = NULL, *ref, *right[2], *want[2];	/* each second run has the inverted input, so an old result shows */
	int wrong = 0, look, looked = 0, each = getenv("CHECK") ? (int)strtoull(getenv("CHECK"), NULL, 10) : 1;	/* CHECK=16: look at each 16th pair of results only, for less heat of the CPU */
	const char *text;
	double t0, sum = 0, first = 0, max = 0, cpu;
	int t, ret, worst = 0;
#define DO(what) do { ret = what; if (ret) DIE("%s: error %d", #what, ret); } while (0)

	if (size)
		S = strtoull(size, NULL, 10);
	dim[1] = dim[2] = S;
	bytes = (size_t)S * S * C;
	weights();
	version(&ver);
	printf("adapter %u.%u.%u\n", ver.major, ver.minor, ver.patch);
	ret = count(&n);
	printf("devices: %u (%d)\n", ret ? 0 : n, ret);
	for (i = 0; !ret && i < n; i++)
		if (!device(i, &d) && !name(d, &text)) {
			printf("  %s\n", text);
			if (!strcmp(text, "mtk-mdla"))
				mdla = d;
		}
	if (!mdla)
		DIE("no device mtk-mdla");
	DO(m_new(&m));
	DO(add(m, &(struct type) { T_U8, 4, dim, s_in, z_in }));
	id++;
	for (k = 0; k < L; k++) {
		static const int32_t pad_etc[7] = { 1, 1, 1, 1, 1, 1 };
		static const int32_t relu[L] = { 1, 1, 0 };
		uint32_t args[10] = { last }, res;

		DO(add(m, &(struct type) { T_U8, 4, wdim, s_w, z_w }));
		DO(value(m, id, w[k], sizeof(w[k])));
		args[1] = id++;
		DO(add(m, &(struct type) { T_INT32, 1, bdim, (k ? s_out[k - 1] : s_in) * s_w, 0 }));
		DO(value(m, id, b[k], sizeof(b[k])));
		args[2] = id++;
		for (i = 0; i < 7; i++) {
			DO(add(m, &(struct type) { INT32, 0, NULL, 0, 0 }));
			DO(value(m, id, i < 6 ? &pad_etc[i] : &relu[k], 4));
			args[3 + i] = id++;
		}
		DO(add(m, &(struct type) { T_U8, 4, dim, s_out[k], z_out[k] }));
		res = id++;
		DO(op(m, CONV, 10, args, 1, &res));
		last = res;
	}
	DO(io(m, 1, (uint32_t[]) { 0 }, 1, &last));
	DO(m_end(m));
	t0 = now();
	DO(c_new(m, &mdla, 1, &c));
	if (options)
		DO(c_opt(c, options));
	DO(c_end(c));
	printf("compiled in %.0f ms\n", now() - t0);
	if (file) {
		uint8_t *p;

		DO(c_size(c, &bytes));
		p = malloc(bytes);
		DO(c_get(c, p, bytes));
		put(file, p, bytes);
		printf("%s: %zu bytes\n", file, bytes);
		return 0;
	}
	posix_memalign((void **)&in, 4096, bytes); posix_memalign((void **)&out, 4096, bytes);
	ref = malloc(bytes);
	for (i = 0; i < bytes; i++)
		in[i] = 128 + (int)((i * 2654435761u >> 26) & 63) - 32;
	on_cpu(in, ref, 4);
	t0 = now();
	for (t = 0; t < 5 && each <= 1; t++)
		on_cpu(in, ref, 4);
	cpu = (now() - t0) / 5;
	want[0] = ref;
	want[1] = malloc(bytes); right[0] = malloc(bytes); right[1] = malloc(bytes);
	posix_memalign((void **)&in2, 4096, bytes);
	for (i = 0; i < bytes; i++)
		in2[i] = in[i] ^ 0xff;
	on_cpu(in2, want[1], 4);
	signal(SIGTERM, on_stop);
	for (t = 0; t < times && !stop; t++) {
		rate(t);
		look = each <= 1 || t < 2 || t / 2 % each == 0 || stop;
		if (look)
			memset(out, 0xa5, bytes);
		DO(e_new(c, &e));
		DO(e_in(e, 0, NULL, t & 1 ? in2 : in, bytes));
		DO(e_out(e, 0, NULL, out, bytes));
		t0 = now();
		DO(run(e));
		t0 = now() - t0;
		((void (*)(void *))sym(l, "NeuronExecution_free"))(e);
		if (!t)
			first = t0;
		else
			sum += t0, max = t0 > max ? t0 : max;
		ref = want[t & 1];
		if (t < 2)
			memcpy(right[t], out, bytes);
		looked += look;
		wrong += look && memcmp(right[t & 1], out, bytes);
		if (t < 2 || (look && (t >= times - 2 || stop)))
			for (i = 0; i < bytes; i++) {
				int x = out[i] > ref[i] ? out[i] - ref[i] : ref[i] - out[i];

				left[x > 7 ? 7 : x]++;
				worst = x > worst ? x : worst;
			}
	}
	times = t;
	printf("NPU: %d runs, first %.2f ms, then mean %.2f ms, longest %.2f ms. CPU, 4 threads: %.2f ms\n", times, first, times > 1 ? sum / (times - 1) : 0, max, cpu);
	printf("%d of %d runs differ from the first run with the same input\n", wrong, looked);
	printf("difference to the CPU: 0: %zu, 1: %zu, 2: %zu, 3 or more: %zu, largest %d\n", left[0], left[1], left[2], left[3] + left[4] + left[5] + left[6] + left[7], worst);
	return worst > 2 || wrong;
}

/* Only the CPU, for its current: npu cpu SECONDS [SIZE] */
static int cpu_only(int seconds)
{
	size_t bytes = (size_t)S * S * C, i;
	uint8_t *in = malloc(bytes), *out = malloc(bytes);
	double t0 = now();
	uint64_t sum = 0;
	int n = 0;

	weights();
	for (i = 0; i < bytes; i++)
		in[i] = 128 + (int)((i * 2654435761u >> 26) & 63) - 32;
	while (now() - t0 < seconds * 1e3) {
		rate(n);
		on_cpu(in, out, 4);
		n++;
	}
	for (i = 0; i < bytes; i++)
		sum += out[i];
	printf("CPU: %d runs, %.2f ms each, mean value %.1f\n", n, (now() - t0) / n, (double)sum / bytes);
	return 0;
}

static int run_all(int n, char **v)
{
	int r = 2;

	static struct { int flags; void *fn; unsigned long mask; void *restore; } k;	/* bionic, 64 bits */
	k.flags = SA_SIGINFO; k.fn = crash;
	int sigaction_(int, const void *, void *) asm("sigaction");
	sigaction_(SIGSEGV, &k, NULL); sigaction_(SIGABRT, &k, NULL); sigaction_(SIGBUS, &k, NULL); sigaction_(SIGILL, &k, NULL);

	if (n > 1 && !strcmp(v[1], "session"))
		r = session();
	else if (n > 4 && !strcmp(v[1], "dla"))
		r = dla(n - 2, v + 2);
	else if (n > 2 && !strcmp(v[1], "model"))
		r = model(NULL, strtoull(v[2], NULL, 10), n > 3 ? v[3] : NULL, n > 4 ? v[4] : NULL);
	else if (n > 2 && !strcmp(v[1], "compile"))
		r = model(v[2], 0, n > 3 ? v[3] : NULL, n > 4 ? v[4] : NULL);
	else if (n > 2 && !strcmp(v[1], "cpu")) {
		if (n > 3)
			S = strtoull(v[3], NULL, 10);
		r = cpu_only(strtoull(v[2], NULL, 10));
	}
	else
		printf("npu session | dla MODEL OUT TIMES [INPUT]... | model TIMES [SIZE] [OPTIONS] | compile FILE [SIZE] [OPTIONS] | cpu SECONDS [SIZE]\n");
	fflush(NULL);
	return r;
}
static int main_(int n, char **v, char **e) { return run_all(n, v); }

/* The start of a bionic program without the NDK, as in fingerprint/user/fphal.c */
struct structors { void (**preinit)(void), (**init)(void), (**fini)(void); size_t n[3]; };
void __libc_init(void *, void (*)(void), int (*)(int, char **, char **), const struct structors *) __attribute__((noreturn));
__attribute__((used, noreturn)) static void start(void *raw)
{
	static const struct structors none;

	__libc_init(raw, 0, main_, &none);
}
asm(".globl _start\n_start: mov x29, #0\nmov x30, #0\nmov x0, sp\nb start\n");
