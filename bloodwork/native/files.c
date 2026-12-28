// Files on disk with every file by name. Each name is there once, however many files have it, so a search reads the names
// and then only compares numbers. Files lie in runs, one for each folder. All of that is in one file on
// disk that's mapped, so what nobody asks for takes no memory. What changed since is with the caller.
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include "../win/win.h"
#include <io.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define MAGIC 0x3130'5345'4C49'4642ull
#define LATE 0x8000'0000u
enum { HEAD = 48 };

// How it's laid out: the head, then `starts` of names, name, size and time of each file, first file of
// each run, and the names' letters.
typedef struct { uint64_t magic, id, names, letters, files, runs; } Head;
typedef struct {
    Head h;
    const uint32_t *starts, *name, *size, *time, *run;
    const uint8_t *text;
    void *at;
    uint64_t len;
} Shelf;

static bool lay(Shelf *s) {
    if (s->len < HEAD) return false;
    memcpy(&s->h, s->at, HEAD);
    const Head h = s->h;
    if (h.magic != MAGIC || h.names >= LATE || h.runs >= LATE || h.files >= 0xFFFF'FFFFull || h.letters > 0xFFFF'FFFFull) return false;
    if (s->len != HEAD + 4 * (h.names + 1 + h.files * 3 + h.runs + 1) + h.letters) return false;
    s->starts = (const uint32_t *)((const uint8_t *)s->at + HEAD);
    s->name = s->starts + h.names + 1;
    s->size = s->name + h.files;
    s->time = s->size + h.files;
    s->run = s->time + h.files;
    s->text = (const uint8_t *)(s->run + h.runs + 1);
    // A search trusts these, so a damaged file has to be noticed here.
    uint32_t bad = s->starts[0] | s->run[0] | (s->starts[h.names] != h.letters) | (s->run[h.runs] != h.files);
    for (uint64_t i = 0; i < h.names; i++) bad |= s->starts[i] > s->starts[i + 1];
    for (uint64_t i = 0; i < h.runs; i++) bad |= s->run[i] > s->run[i + 1];
    return !bad;
}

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
    if (s->at && lay(s)) return (uint64_t)(uintptr_t)s;
    if (s->at) {
#ifdef _WIN32
        UnmapViewOfFile(s->at);
#else
        munmap(s->at, s->len);
#endif
    }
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

// Its number, and how many names, letters, files and runs it has.
void bloodwork_shelf_about(uint64_t handle, uint64_t *out, size_t n) {
    const Shelf *s = (const Shelf *)(uintptr_t)handle;
    if (n >= 5) memcpy(out, &s->h.id, 40);
}

// The files of one run: first and one past the last.
void bloodwork_shelf_run(uint64_t handle, uint64_t run, uint32_t *out, size_t n) {
    const Shelf *s = (const Shelf *)(uintptr_t)handle;
    if (n < 2 || run >= s->h.runs) return;
    memcpy(out, s->run + run, 8);
}

// Name, size and time of one file.
void bloodwork_shelf_file(uint64_t handle, uint64_t file, uint32_t *out, size_t n) {
    const Shelf *s = (const Shelf *)(uintptr_t)handle;
    if (n < 3 || file >= s->h.files) return;
    out[0] = s->name[file]; out[1] = s->size[file]; out[2] = s->time[file];
}

static bool sound(const Shelf *s, uint64_t name) { return name < s->h.names && s->starts[name] <= s->starts[name + 1] && s->starts[name + 1] <= s->h.letters; }

// Writes a name and returns its length.
uint64_t bloodwork_shelf_name(uint64_t handle, uint64_t name, uint8_t *out, size_t cap) {
    const Shelf *s = (const Shelf *)(uintptr_t)handle;
    if (!sound(s, name)) return 0;
    const uint64_t n = s->starts[name + 1] - s->starts[name];
    if (n > cap) return 0;
    memcpy(out, s->text + s->starts[name], n);
    return n;
}

// What was found in a folder, five numbers a file: where its name starts, how long it is, size, time and a hash.
// Whether that's what the run has already.
uint64_t bloodwork_shelf_same(uint64_t handle, uint64_t run, const uint32_t *rows, size_t n, const uint8_t *text, size_t len) {
    const Shelf *s = (const Shelf *)(uintptr_t)handle;
    const uint64_t count = n / 5;
    if (run >= s->h.runs || s->run[run + 1] - (uint64_t)s->run[run] != count) return 0;
    for (uint64_t i = 0, f = s->run[run]; i < count; i++, f++) {
        const uint32_t *r = rows + i * 5;
        if (f >= s->h.files || s->size[f] != r[2] || s->time[f] != r[3] || !sound(s, s->name[f])) return 0;
        const uint32_t a = s->starts[s->name[f]], b = s->starts[s->name[f] + 1];
        if (b - a != r[1] || (uint64_t)r[0] + r[1] > len || memcmp(s->text + a, text + r[0], r[1])) return 0;
    }
    return 1;
}

static uint32_t hash(const uint8_t *p, size_t n) {
    uint64_t h = 0x9E37'79B9'7F4A'7C15ull ^ n;
    while (n >= 8) { uint64_t w; memcpy(&w, p, 8); h = (h ^ w) * 0xFF51'AFD7'ED55'8CCDull; h ^= h >> 32; p += 8; n -= 8; }
    uint64_t w = 0;
    memcpy(&w, p, n);
    h = (h ^ w) * 0xC4CE'B9FE'1A85'EC53ull;
    return (uint32_t)(h ^ h >> 32);
}
// ---- Searching ----

// The loops are in `hunt.blood`. This only passes on what's mapped.
typedef void Marker(const uint32_t *starts, size_t n, const uint8_t *text, size_t letters, uint64_t from, uint64_t to, const uint8_t *ask, size_t len, const uint64_t *table, size_t slots, uint64_t want, uint32_t *out, size_t room);
typedef void Fitter(const uint32_t *name, size_t files, const uint32_t *size, size_t n_size, const uint32_t *time, size_t n_time, const uint32_t *runs, size_t n_runs, uint64_t from, uint64_t to, uint64_t shift,
                         const uint32_t *dir_of, size_t n_of, const uint32_t *at, size_t n_at, const uint32_t *folders, size_t n_folders, const uint16_t *ready, size_t n_ready, const uint32_t *marks, size_t n_marks,
                         const uint32_t *want, size_t n_want, uint64_t *out, size_t room, uint64_t *sums, size_t n_sums);

void bloodwork_shelf_names(uint64_t handle, uint64_t from, uint64_t to, const uint8_t *ask, size_t len, const uint64_t *table, size_t slots, uint64_t want, uint32_t *out, size_t room, Marker *go) {
    const Shelf *s = (const Shelf *)(uintptr_t)handle;
    go(s->starts, s->h.names + 1, s->text, s->h.letters, from, to, ask, len, table, slots, want, out, room);
}
void bloodwork_shelf_files(uint64_t handle, uint64_t from, uint64_t to, uint64_t shift, const uint32_t *dir_of, size_t n_of, const uint32_t *at, size_t n_at, const uint32_t *folders, size_t n_folders,
                           const uint16_t *ready, size_t n_ready, const uint32_t *marks, size_t n_marks, const uint32_t *want, size_t n_want, uint64_t *out, size_t room, uint64_t *sums, size_t n_sums, Fitter *go) {
    const Shelf *s = (const Shelf *)(uintptr_t)handle;
    go(s->name, s->h.files, s->size, s->h.files, s->time, s->h.files, s->run, s->h.runs + 1, from, to, shift, dir_of, n_of, at, n_at, folders, n_folders, ready, n_ready, marks, n_marks, want, n_want, out, room, sums, n_sums);
}

// ---- Writing a new one ----

typedef struct { FILE *f; bool ok; } Pen;
static void ink(Pen *p, const void *what, size_t n) { if (n && fwrite(what, 1, n, p->f) != n) p->ok = false; }

// Puts everything together in one file: the runs of `order`, one for each folder, each as it stands in a shelf or among
// the late ones. `number` is what it's called by. Nothing may change meanwhile. Returns 1 when all of it is on disk.
uint64_t bloodwork_shelf_write(const uint8_t *path, size_t len, uint64_t number, uint64_t handle, uint64_t runs, const uint32_t *order, size_t n_order,
                               const uint32_t *starts, size_t n_starts, const uint8_t *text, size_t letters, const uint32_t *name, const uint32_t *size, const uint32_t *time, size_t files, const uint32_t *lines, size_t n_lines) {
    const Shelf *s = (const Shelf *)(uintptr_t)handle;
    const uint64_t old = s ? s->h.names : 0, late = n_starts ? n_starts - 1 : 0, all = old + late;
    uint32_t *to = malloc((all + 1) * 4), *from = malloc((all + 1) * 4), *slots = NULL, *buf = malloc(1 << 20);
    uint64_t room = 1024;
    while (room < all * 2) room *= 2;
    slots = calloc(room, 4);
    uint64_t ok = 0;
    (void)letters;
    FILE *f = NULL;
#ifdef _WIN32
    wchar_t *at = win_path(path, len);
    if (at) f = _wfopen(at, L"wb");
    free(at);
#else
    char at[4096];
    if (len < sizeof at) { memcpy(at, path, len); at[len] = 0; f = fopen(at, "wb"); }
#endif
    if (!to || !from || !slots || !buf || !f) goto done;
    setvbuf(f, NULL, _IOFBF, 1 << 20);
    memset(to, 0xFF, (all + 1) * 4);
    Head h = { .magic = MAGIC, .id = number, .runs = n_order };
#define RUN(i) const uint32_t r_ = order[i]; const bool l_ = r_ != 0xFFFF'FFFFu && (r_ & LATE); uint64_t a_ = 0, b_ = 0; \
    if (l_) { const uint32_t *q = lines + (uint64_t)(r_ & ~LATE) * 4; if ((uint64_t)(r_ & ~LATE) * 4 + 4 <= n_lines && (uint64_t)q[0] + q[1] <= files) { a_ = q[0]; b_ = a_ + q[1]; } } \
    else if (r_ != 0xFFFF'FFFFu && s && r_ >= runs && r_ - runs < s->h.runs) { a_ = s->run[r_ - runs]; b_ = s->run[r_ - runs + 1]; }
#define NAME_OF(k) (l_ ? old + name[k] : (uint64_t)s->name[k])
#define TEXT_OF(k, p, n) const uint8_t *p = (k) < old ? s->text + s->starts[k] : text + starts[(k) - old]; const uint32_t n = (k) < old ? s->starts[(k) + 1] - s->starts[k] : starts[(k) - old + 1] - starts[(k) - old]
    for (size_t i = 0; i < n_order; i++) {
        RUN(i)
        h.files += b_ - a_;
        for (uint64_t k = a_; k < b_; k++) {
            const uint64_t m = NAME_OF(k);
            if (m >= all || to[m] != 0xFFFF'FFFFu) continue;
            TEXT_OF(m, p, n);
            uint64_t q = hash(p, n) & (room - 1);
            for (; slots[q]; q = (q + 1) & (room - 1)) {
                const uint64_t o = from[slots[q] - 1];
                TEXT_OF(o, p2, n2);
                if (n2 == n && !memcmp(p, p2, n)) break;
            }
            if (slots[q]) { to[m] = slots[q] - 1; continue; }
            from[h.names] = (uint32_t)m;
            to[m] = (uint32_t)h.names++;
            slots[q] = (uint32_t)h.names;
            h.letters += n;
        }
    }
    if (h.letters > 0xFFFF'FFFFull || h.files >= 0xFFFF'FFFFull) goto done;
    Pen p = { f, true };
    ink(&p, &h, HEAD);
    uint32_t sum = 0;
    ink(&p, &sum, 4);
    for (uint64_t i = 0; i < h.names; i++) { TEXT_OF((uint64_t)from[i], q, n); (void)q; sum += n; ink(&p, &sum, 4); }
    for (int part = 0; part < 3; part++) for (size_t i = 0; i < n_order; i++) {
        RUN(i)
        if (part) { const uint32_t *w = part == 1 ? (l_ ? size : s ? s->size : NULL) : (l_ ? time : s ? s->time : NULL); if (w) ink(&p, w + a_, (b_ - a_) * 4); }
        else for (uint64_t k = a_; k < b_; k++) { const uint64_t m = NAME_OF(k); ink(&p, &to[m < all ? m : 0], 4); }
    }
    sum = 0;
    ink(&p, &sum, 4);
    for (size_t i = 0; i < n_order; i++) { RUN(i) sum += (uint32_t)(b_ - a_); ink(&p, &sum, 4); }
    for (uint64_t i = 0; i < h.names; i++) { TEXT_OF((uint64_t)from[i], q, n); ink(&p, q, n); }
    ok = p.ok && !fflush(f);
#ifndef _WIN32
    // It's too big to be checked at every start, so it has to be all there before anything refers to it.
    if (ok && fcntl(fileno(f), F_BARRIERFSYNC) < 0) ok = !fsync(fileno(f));
#else
    if (ok) ok = !_commit(_fileno(f));
#endif
done:
    if (f && fclose(f)) ok = 0;
    free(to); free(from); free(slots); free(buf);
    return ok;
}

// Addresses that stay good while nothing changes, for writing without holding up everyone else.
uint64_t bloodwork_address(const uint32_t *p, size_t n) { return n ? (uint64_t)(uintptr_t)p : 0; }
uint64_t bloodwork_address_text(const uint8_t *p, size_t n) { return n ? (uint64_t)(uintptr_t)p : 0; }
uint64_t bloodwork_shelf_write_at(const uint8_t *path, size_t len, uint64_t number, uint64_t handle, uint64_t runs, const uint32_t *order, size_t n_order, const uint64_t *w, size_t n) {
    if (n < 10) return 0;
#define P(i) (const void *)(uintptr_t)w[i]
    return bloodwork_shelf_write(path, len, number, handle, runs, order, n_order, P(0), w[1], P(2), w[3], P(4), P(5), P(6), w[7], P(8), w[9]);
}
