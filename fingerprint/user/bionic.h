/* The few libc declarations these programs need. There is no Android NDK here:
 * they are built with the Debian compiler and linked against the bionic libraries. */
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <sys/types.h>

int open(const char *, int, ...);
int close(int);
int isatty(int);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
int ioctl(int, int, ...);
long syscall(long, ...);
int vsnprintf(char *, size_t, const char *, va_list);
int snprintf(char *, size_t, const char *, ...);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
unsigned long long strtoull(const char *, char **, int);
char *getenv(const char *);
int setenv(const char *, const char *, int);
void _exit(int) __attribute__((noreturn));
int fork(void);
int execve(const char *, char *const *, char *const *);
int waitpid(int, int *, int);
int pipe(int *);
int dup2(int, int);
int usleep(unsigned int);
int rename(const char *, const char *);
int fsync(int);
void *dlopen(const char *, int);
void *dlsym(void *, const char *);
char *dlerror(void);
struct pollfd { int fd; short events, revents; };
int poll(struct pollfd *, unsigned int, int);
extern char **environ;

#define O_RDONLY 0
#define O_WRONLY 1
#define O_CREAT 0100
#define O_TRUNC 01000
#define POLLIN 1
#define RTLD_NOW 2
