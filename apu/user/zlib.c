/* The zlib of Debian asks glibc for the address of errno */
int *__errno(void);
int *__errno_location(void) { return __errno(); }
