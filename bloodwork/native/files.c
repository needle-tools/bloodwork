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

// The memory of these numbers is needed no more, and nobody reads them again. macOS keeps large pieces for a long time after they
// were freed and counts them for the app. Windows gives them back by itself.
static void let_go(void *at, size_t bytes) {
#ifdef __APPLE__
    const uintptr_t page = (uintptr_t)getpagesize(), from = ((uintptr_t)at + page - 1) / page * page, to = ((uintptr_t)at + bytes) / page * page;
    if (at && from < to) madvise((void *)from, to - from, MADV_FREE_REUSABLE);
#else
    (void)at; (void)bytes;
#endif
}
void bloodwork_let_go_1(uint8_t *at, size_t n) { let_go(at, n); }
void bloodwork_let_go_4(uint32_t *at, size_t n) { let_go(at, n * 4); }
void bloodwork_let_go_8(uint64_t *at, size_t n) { let_go(at, n * 8); }
