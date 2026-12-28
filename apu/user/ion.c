/* The old memory interface of Android. No program here needs it: each call fails, as on a kernel without ION */
#define NO(name) int name(void) { return -1; }
NO(ion_open) NO(ion_close) NO(ion_alloc) NO(ion_alloc_fd) NO(ion_free) NO(ion_share) NO(ion_map) NO(ion_import) NO(ion_sync_fd)
NO(ion_custom_ioctl) NO(ion_query_heap_cnt) NO(ion_query_get_heaps) NO(ion_sync_fd_partial)
int ion_is_legacy(int fd) { return 0; }
int ion_is_using_modular_heaps(int fd) { return 1; }
