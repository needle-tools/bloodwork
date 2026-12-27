// Calls that only the other system has. They're never made, but tests link them.
#include <stddef.h>
#include <stdint.h>
#ifdef _WIN32
#include <io.h>
int getattrlistbulk(int fd, void *attrs, void *out, size_t n, uint64_t how) { (void)fd; (void)attrs; (void)out; (void)n; (void)how; return -1; }
int getattrlistat(int fd, const char *path, void *attrs, void *out, size_t n, unsigned long how) { (void)fd; (void)path; (void)attrs; (void)out; (void)n; (void)how; return -1; }
int getattrlist(const char *path, void *attrs, void *out, size_t n, unsigned long how) { (void)path; (void)attrs; (void)out; (void)n; (void)how; return -1; }
int proc_listallpids(void *out, int n) { (void)out; (void)n; return 0; }
int proc_pidinfo(int pid, int kind, uint64_t arg, void *out, int n) { (void)pid; (void)kind; (void)arg; (void)out; (void)n; return 0; }
int proc_pidfdinfo(int pid, int file, int kind, void *out, int n) { (void)pid; (void)file; (void)kind; (void)out; (void)n; return 0; }
int sysctl(int *name, unsigned many, void *out, size_t *n, void *none, size_t zero) { (void)name; (void)many; (void)out; (void)n; (void)none; (void)zero; return -1; }
int mach_timebase_info(void *out) { (void)out; return -1; }
#else
uint64_t bloodwork_folder_open(const uint8_t *path, size_t len, uint64_t odd) { (void)path; (void)len; (void)odd; return 0; }
int64_t bloodwork_folder_next(uint64_t folder, uint8_t *out, size_t n) { (void)folder; (void)out; (void)n; return -1; }
void bloodwork_folder_close(uint64_t folder) { (void)folder; }
uint64_t bloodwork_volume_of(const uint8_t *path, size_t len) { (void)path; (void)len; return 0; }
uint64_t bloodwork_table_open(uint32_t letter, uint64_t *about, size_t n, uint64_t *pieces, size_t m) { (void)letter; (void)about; (void)n; (void)pieces; (void)m; return 0; }
uint64_t bloodwork_table_read(uint64_t drive, uint64_t at, uint8_t *out, size_t n) { (void)drive; (void)at; (void)out; (void)n; return 0; }
void bloodwork_table_done(void) {}
void bloodwork_table_close(uint64_t drive) { (void)drive; }
#endif
