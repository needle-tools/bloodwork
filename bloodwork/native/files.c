// Files on disk that are mapped, so what nobody asks for takes no memory. What's in them is up to `stock.blood`.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include "../win/win.h"
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <dlfcn.h>
#include <libproc.h>
#include <mach/vm_statistics.h>
#include <malloc/malloc.h>
#include <sys/resource.h>
#endif

typedef struct { void *at; uint64_t len; } Shelf;

uint64_t bloodwork_shelf_open(const uint8_t *path, size_t len) {
    Shelf *s = calloc(1, sizeof *s);
    if (!s) return 0;
#ifdef _WIN32
    wchar_t *at = win_path(path, len);
    HANDLE f = at ? CreateFileW(at, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE;
    free(at);
    LARGE_INTEGER n = { 0 };
    if (f != INVALID_HANDLE_VALUE) {
        HANDLE m = GetFileSizeEx(f, &n) && n.QuadPart ? CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL) : NULL;
        if (m) { s->at = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0); CloseHandle(m); }
        CloseHandle(f);
    }
    s->len = s->at ? (uint64_t)n.QuadPart : 0;
#else
    char at[4096];
    if (len < sizeof at) {
        memcpy(at, path, len);
        at[len] = 0;
        int f = open(at, O_RDONLY | O_CLOEXEC);
        struct stat i;
        if (f >= 0 && !fstat(f, &i) && i.st_size > 0) {
            void *p = mmap(NULL, (size_t)i.st_size, PROT_READ, MAP_PRIVATE, f, 0);
            if (p != MAP_FAILED) { s->at = p; s->len = (uint64_t)i.st_size; }
        }
        if (f >= 0) close(f);
    }
#endif
    if (s->at) return (uint64_t)(uintptr_t)s;
    free(s);
    return 0;
}

void bloodwork_shelf_close(uint64_t handle) {
    Shelf *s = (Shelf *)(uintptr_t)handle;
    if (!s) return;
#ifdef _WIN32
    UnmapViewOfFile(s->at);
#else
    munmap(s->at, s->len);
#endif
    free(s);
}

// Copies what's from 'at' on. Returns how much that was, which is less at the end of the file.
uint64_t bloodwork_shelf_copy(uint64_t handle, uint64_t at, uint8_t *out, size_t room) {
    Shelf *s = (Shelf *)(uintptr_t)handle;
    if (!s || at >= s->len) return 0;
    uint64_t n = s->len - at < room ? s->len - at : room;
    memcpy(out, (const uint8_t *)s->at + at, (size_t)n);
    return n;
}

// macOS keeps large pieces of memory for minutes after they were freed, and counts them for the app. So whatever this app frees goes
// through here, and large pieces are given back at once. Windows does that by itself.
#ifdef __APPLE__
#define PAGE ((size_t)0x4000)
static void (*free_it)(void *);
__attribute__((constructor)) static void find_free(void) { free_it = (void (*)(void *))dlsym(RTLD_NEXT, "free"); }
void free(void *at) {
    // Large pieces begin with a page, and hardly anything else does. Putting new memory in the same place counts right from then on.
    // Saying that the old one may be reused doesn't: what's written there later isn't counted at all.
    if (((uintptr_t)at & (PAGE - 1)) == 0 && at) {
        const size_t bytes = malloc_size(at);
        if (bytes >= 1 << 20) mmap(at, bytes / PAGE * PAGE, PROT_READ | PROT_WRITE, MAP_FIXED | MAP_ANON | MAP_PRIVATE, VM_MAKE_TAG(VM_MEMORY_MALLOC_LARGE), 0);
    }
    if (!free_it) find_free();
    free_it(at);
}
#endif

// What the system counts for the app, in bytes. 0 where nobody asks.
uint64_t bloodwork_held(void) {
#ifdef __APPLE__
    struct rusage_info_v4 r;
    return proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r) == 0 ? r.ri_phys_footprint : 0;
#else
    return 0;
#endif
}
