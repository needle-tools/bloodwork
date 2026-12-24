// Reads files packed with zstd piece by piece. Codex packs its older transcripts.
#include "../../.deps/zstd/zstddeclib.c"
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include "../win/win.h"
#include <io.h>
#define read(file, to, n) _read(file, to, (unsigned)(n))
#define close _close
typedef ptrdiff_t ssize_t;
static int open_file(const uint8_t *path, uint64_t len) {
    wchar_t *at = win_path(path, len);
    int file = at ? _wopen(at, _O_RDONLY | _O_BINARY | _O_NOINHERIT) : -1;
    free(at);
    return file;
}
#else
#include <unistd.h>
static int open_file(const uint8_t *path, uint64_t len) {
    char at[4096];
    if (len == 0 || len >= sizeof at) return -1;
    memcpy(at, path, len);
    at[len] = 0;
    return open(at, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
}
#endif

typedef struct {
    int file;
    ZSTD_DStream *z;
    ZSTD_inBuffer in;
    size_t cap;
    size_t left;
} Unpack;

uint64_t bloodwork_unpack_open(const uint8_t *path, uint64_t len) {
    int file = open_file(path, len);
    if (file < 0) return 0;
    Unpack *u = calloc(1, sizeof *u);
    if (u) {
        u->file = file;
        u->cap = 1 << 20;
        u->in.src = malloc(u->cap);
        u->z = ZSTD_createDStream();
        u->left = 1;
        if (u->in.src && u->z && !ZSTD_isError(ZSTD_initDStream(u->z))) return (uint64_t)(uintptr_t)u;
        ZSTD_freeDStream(u->z);
        free((void *)u->in.src);
        free(u);
    }
    close(file);
    return 0;
}

// The next bytes: how many, 0 at the end, or -1 when it's damaged or cut off.
int64_t bloodwork_unpack_next(uint64_t handle, uint8_t *out, uint64_t cap) {
    Unpack *u = (Unpack *)(uintptr_t)handle;
    ZSTD_outBuffer to = {out, cap, 0};
    while (to.pos < to.size) {
        if (u->in.pos == u->in.size) {
            ssize_t n = read(u->file, (void *)u->in.src, u->cap);
            if (n < 0) return -1;
            if (n == 0) return to.pos > 0 ? (int64_t)to.pos : u->left ? -1 : 0;
            u->in.size = (size_t)n;
            u->in.pos = 0;
        }
        u->left = ZSTD_decompressStream(u->z, &to, &u->in);
        if (ZSTD_isError(u->left)) return -1;
    }
    return (int64_t)to.pos;
}

void bloodwork_unpack_close(uint64_t handle) {
    Unpack *u = (Unpack *)(uintptr_t)handle;
    ZSTD_freeDStream(u->z);
    free((void *)u->in.src);
    close(u->file);
    free(u);
}
