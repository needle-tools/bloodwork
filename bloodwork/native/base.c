// Asks a database of SQLite, which macOS and Windows both come with. It's looked up while running, so there's
// nothing to link.
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static void *part_of(const char *name) {
    static HMODULE lib;
    if (!lib) lib = LoadLibraryExW(L"winsqlite3.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return lib ? (void *)GetProcAddress(lib, name) : NULL;
}
#else
#include <dlfcn.h>
static void *part_of(const char *name) {
    void *lib = dlopen("/usr/lib/libsqlite3.dylib", RTLD_LAZY | RTLD_LOCAL);
    return lib ? dlsym(lib, name) : NULL;
}
#endif

typedef struct { uint8_t *data; uint64_t len, room; bool full; } Told;

static void tell(Told *t, const void *data, uint64_t len) {
    if (t->len + len > t->room) {
        const uint64_t room = (t->len + len) * 2 + 65536;
        uint8_t *more = realloc(t->data, room);
        if (!more) { t->full = true; return; }
        t->data = more; t->room = room;
    }
    memcpy(t->data + t->len, data, len);
    t->len += len;
}

// Runs the statements and keeps the first value of every row, each with a line break behind it. 0 when it can't.
// It's only read, unless `write` is 1.
uint64_t bloodwork_base_ask(const uint8_t *path, uint64_t path_len, const uint8_t *what, uint64_t what_len, uint64_t write) {
    int (*open)(const char *, void **, int, const char *) = (void *)part_of("sqlite3_open_v2");
    int (*wait)(void *, int) = (void *)part_of("sqlite3_busy_timeout");
    int (*prepare)(void *, const char *, int, void **, const char **) = (void *)part_of("sqlite3_prepare_v2");
    int (*step)(void *) = (void *)part_of("sqlite3_step");
    const void *(*text)(void *, int) = (void *)part_of("sqlite3_column_text");
    int (*bytes)(void *, int) = (void *)part_of("sqlite3_column_bytes");
    int (*finish)(void *) = (void *)part_of("sqlite3_finalize");
    int (*shut)(void *) = (void *)part_of("sqlite3_close");
    if (!open || !wait || !prepare || !step || !text || !bytes || !finish || !shut) return 0;
    char *file = malloc(path_len + 1), *all = malloc(what_len + 1);
    Told *t = calloc(1, sizeof *t);
    if (!file || !all || !t) abort();
    memcpy(file, path, path_len); file[path_len] = 0;
    memcpy(all, what, what_len); all[what_len] = 0;
    void *base = NULL;
    bool fine = open(file, &base, write ? 2 | 4 : 1, NULL) == 0;
    if (fine) wait(base, 2000);
    for (const char *at = all; fine && *at;) {
        void *ask = NULL;
        fine = prepare(base, at, -1, &ask, &at) == 0;
        if (!fine || !ask) continue;
        int got;
        while ((got = step(ask)) == 100) {
            const void *value = text(ask, 0);
            if (value) tell(t, value, (uint64_t)bytes(ask, 0));
            tell(t, "\n", 1);
        }
        fine = got == 101;
        finish(ask);
    }
    if (base) shut(base);
    free(file); free(all);
    if (!fine || t->full) { free(t->data); free(t); return 0; }
    return (uint64_t)(uintptr_t)t;
}

uint64_t bloodwork_base_size(uint64_t told) { return ((Told *)(uintptr_t)told)->len; }

// Hands it over, and forgets it.
void bloodwork_base_take(uint64_t told, uint8_t *into, uint64_t room) {
    Told *t = (Told *)(uintptr_t)told;
    if (t->len) memcpy(into, t->data, t->len < room ? t->len : room);
    free(t->data); free(t);
}

// How often someone has typed something else to look for. Whoever still looks for what was there before can stop.
static _Atomic uint64_t g_asked;
void bloodwork_ask_anew(void) { atomic_fetch_add(&g_asked, 1); }
uint64_t bloodwork_asked(void) { return atomic_load(&g_asked); }
