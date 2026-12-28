/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Minimal freestanding declarations for linking a standalone test binary
 * against Android's bionic libc/libdl/libm on arm64 Linux.
 */
#ifndef _GPS_USER_BIONIC_H
#define _GPS_USER_BIONIC_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef unsigned long pthread_t;

int open(const char *, int, ...);
int close(int);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
int ioctl(int, int, ...);
int vsnprintf(char *, size_t, const char *, va_list);
int snprintf(char *, size_t, const char *, ...);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
size_t strlen(const char *);
int atoi(const char *);
unsigned int sleep(unsigned int);
int usleep(unsigned int);
void _exit(int) __attribute__((noreturn));
void *dlopen(const char *, int);
void *dlsym(void *, const char *);
char *dlerror(void);
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
int mkdir(const char *, unsigned int);

struct pollfd {
	int fd;
	short events;
	short revents;
};
int poll(struct pollfd *, unsigned int, int);

#define O_RDONLY	0
#define O_RDWR		2
#define RTLD_NOW	2
#define POLLIN		1

#endif /* _GPS_USER_BIONIC_H */
