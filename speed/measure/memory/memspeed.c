// SPDX-License-Identifier: GPL-3.0-or-later
/* memspeed <cpu>: speed of a 128 MB copy, also of the first one after a pause, and the delay of a random read. gcc -O2 -static */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sched.h>

/* So that the compiler does not leave out a copy whose result nobody reads */
#define USED(p) __asm__ volatile("" : : "r"(p) : "memory")

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

int main(int argc, char **argv)
{
	size_t size = 128 << 20, lines = size / 64, i;
	int cpu = argc > 1 ? atoi(argv[1]) : 0;
	cpu_set_t set;

	CPU_ZERO(&set); CPU_SET(cpu, &set); sched_setaffinity(0, sizeof(set), &set);
	char *a = malloc(size), *b = malloc(size);
	size_t *next = malloc(lines * sizeof(*next));
	memset(a, 1, size); memset(b, 1, size);
	for (i = 0; i < lines; i++) next[i] = i;
	for (i = lines - 1; i; i--) { /* one ring through all lines */
		size_t j = ((size_t)rand() * 32768 + rand()) % i, x = next[i];
		next[i] = next[j]; next[j] = x;
	}
	for (i = 0; i < lines; i++) *(size_t *)(a + i * 64) = next[i];
	struct timespec pause = { 0, 500000000 };
	nanosleep(&pause, NULL);
	double t = now(); memcpy(b, a, size); USED(b); double first = now() - t;
	t = now(); for (int n = 0; n < 8; n++) { memcpy(b, a, size); USED(b); } double all = now() - t;
	i = 0; t = now(); for (int n = 0; n < 2000000; n++) i = *(size_t *)(a + i * 64); double read = now() - t;
	printf("cpu%d copy %.1f GB/s, first %.1f, read %.0f ns%s\n", cpu, 8 * size / all / 1e9, size / first / 1e9, read / 2e6 * 1e9, i == 1 ? "." : "");
}
