// FSEvents for Bloodwork: which folders changed, starting from a saved position. Events collect in a
// buffer that Blood empties; a byte on a pipe says there's something in it.
#include <sys/attr.h>
#include <sys/vnode.h>
#include <stdbool.h>
#include <CoreServices/CoreServices.h>
#include <dispatch/dispatch.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Past this, the oldest news is worthless: say "look at everything" instead of growing.
#define BUFFER_MAX (64u << 20)
// The lane is in the highest byte of an event's flags, where macOS has none.
#define LANES 64

static struct {
    pthread_mutex_t  mu;
    // Two per chosen place, mostly just for the first. One tells what happens, the other what happened before
    // it began, and ends with that. While macOS reads the past it can't keep up with what's new, and loses that.
    FSEventStreamRef streams[LANES], past[LANES];
    uint64_t         began[LANES];
    dispatch_queue_t queue;
    uint8_t         *buf;
    size_t           len, cap;
    bool             overflow;
    int              fds[2];
} g = { .mu = PTHREAD_MUTEX_INITIALIZER, .fds = { -1, -1 } };

// One record: u64 event id, u32 flags, u32 path length, then the path.
static void put(uint64_t id, uint32_t flags, const char *path, uint32_t n) {
    size_t need = g.len + 16u + n;
    if (need > BUFFER_MAX) { g.overflow = true; return; }
    if (need > g.cap) {
        size_t cap = g.cap ? g.cap * 2 : 65536;
        while (cap < need) cap *= 2;
        uint8_t *grown = realloc(g.buf, cap);
        if (!grown) { g.overflow = true; return; }
        g.buf = grown;
        g.cap = cap;
    }
    memcpy(g.buf + g.len, &id, 8);
    memcpy(g.buf + g.len + 8, &flags, 4);
    memcpy(g.buf + g.len + 12, &n, 4);
    memcpy(g.buf + g.len + 16, path, n);
    g.len = need;
}

enum { DONE = 0x10, LOST = 0x06, PAST_LOST = 0x800000 };

static void close_stream(FSEventStreamRef *s) {
    if (!*s) return;
    FSEventStreamStop(*s);
    FSEventStreamInvalidate(*s);
    FSEventStreamRelease(*s);
    *s = NULL;
}

static void on_events(ConstFSEventStreamRef s, void *ctx, size_t count, void *paths, const FSEventStreamEventFlags flags[], const FSEventStreamEventId ids[]) {
    (void)s;
    const uint32_t lane = (uint32_t)(uintptr_t)ctx << 24;
    char **names = paths;
    pthread_mutex_lock(&g.mu);
    bool was_empty = g.len == 0 && !g.overflow;
    for (size_t i = 0; i < count; i++) if (!(flags[i] & DONE)) put(ids[i], (flags[i] & 0x7FFFFFu) | lane, names[i], (uint32_t)strlen(names[i]));
    const bool any = g.len > 0 || g.overflow;
    pthread_mutex_unlock(&g.mu);
    if (was_empty && any) { ssize_t ignored = write(g.fds[1], "e", 1); (void)ignored; }
}

// The end says up to which event all has been told now. What's newer, or lost of that, is for the other stream.
static void on_past(ConstFSEventStreamRef s, void *ctx, size_t count, void *paths, const FSEventStreamEventFlags flags[], const FSEventStreamEventId ids[]) {
    (void)s;
    const uint64_t k = (uint64_t)(uintptr_t)ctx;
    const uint32_t lane = (uint32_t)k << 24;
    char **names = paths;
    bool done = false;
    pthread_mutex_lock(&g.mu);
    bool was_empty = g.len == 0 && !g.overflow;
    for (size_t i = 0; i < count && !done; i++) {
        done = flags[i] & DONE;
        if (done) put(g.began[k], DONE | lane, "", 0);
        else if (ids[i] <= g.began[k]) put(ids[i], (flags[i] & 0x7FFFFFu) | (flags[i] & LOST ? PAST_LOST : 0) | lane, names[i], (uint32_t)strlen(names[i]));
    }
    const bool any = g.len > 0 || g.overflow;
    pthread_mutex_unlock(&g.mu);
    if (was_empty && any) { ssize_t ignored = write(g.fds[1], "e", 1); (void)ignored; }
    if (done) close_stream(&g.past[k]);
}

static FSEventStreamRef open_stream(FSEventStreamCallback told, void *ctx, CFArrayRef all, uint64_t since, double latency, FSEventStreamCreateFlags flags, dispatch_queue_t queue) {
    FSEventStreamContext which = { .info = ctx };
    FSEventStreamRef s = FSEventStreamCreate(NULL, told, &which, all, since, latency, flags);
    if (!s) return NULL;
    FSEventStreamSetDispatchQueue(s, queue);
    if (FSEventStreamStart(s)) return s;
    FSEventStreamInvalidate(s);
    FSEventStreamRelease(s);
    return NULL;
}

// Starts watching 'path' from event 'since', or from now when it's 0. Returns 1 when it started.
uint64_t bloodwork_events_start_lane(uint64_t lane, const uint8_t *path, size_t len, uint64_t since, uint64_t latency_ms) {
    if (lane >= LANES || g.streams[lane]) return 0;
    if (g.fds[0] < 0) {
        if (pipe(g.fds) != 0) return 0;
        for (int i = 0; i < 2; i++) { fcntl(g.fds[i], F_SETFL, O_NONBLOCK); fcntl(g.fds[i], F_SETFD, FD_CLOEXEC); }
    }
    CFStringRef p = CFStringCreateWithBytes(NULL, path, (CFIndex)len, kCFStringEncodingUTF8, false);
    if (!p) return 0;
    CFArrayRef all = CFArrayCreate(NULL, (const void **)&p, 1, &kCFTypeArrayCallBacks);
    CFRelease(p);
    if (!g.queue) g.queue = dispatch_queue_create("tools.needle.bloodwork.events", DISPATCH_QUEUE_SERIAL);
    void *which = (void *)(uintptr_t)lane;
    const double latency = (double)latency_ms / 1000.0;
    // On the queue, so the end of the past can't come before it's known which stream that is.
    __block bool fine = false;
    dispatch_sync(g.queue, ^{
        g.began[lane] = FSEventsGetCurrentEventId();
        g.streams[lane] = open_stream(on_events, which, all, since ? g.began[lane] : kFSEventStreamEventIdSinceNow, latency, kFSEventStreamCreateFlagWatchRoot, g.queue);
        if (g.streams[lane] && since) g.past[lane] = open_stream(on_past, which, all, since, latency, kFSEventStreamCreateFlagNone, g.queue);
        fine = g.streams[lane] && (!since || g.past[lane]);
        if (!fine) close_stream(&g.streams[lane]);
    });
    CFRelease(all);
    return fine;
}

uint64_t bloodwork_events_start(const uint8_t *path, size_t len, uint64_t since, uint64_t latency_ms) {
    return bloodwork_events_start_lane(0, path, len, since, latency_ms);
}

void bloodwork_events_stop_lane(uint64_t lane) {
    if (lane >= LANES || !g.streams[lane]) return;
    // The queue is serial, so after this no callback is still running.
    dispatch_sync(g.queue, ^{ close_stream(&g.streams[lane]); close_stream(&g.past[lane]); });
}

// The same place again from an earlier event. What it had still to tell comes again with that, and
// its word that everything was told isn't true any more.
uint64_t bloodwork_events_resume_lane(uint64_t lane, const uint8_t *path, size_t len, uint64_t since, uint64_t latency_ms) {
    bloodwork_events_stop_lane(lane);
    pthread_mutex_lock(&g.mu);
    size_t kept = 0;
    for (size_t at = 0; at + 16u <= g.len;) {
        uint32_t flags, n;
        memcpy(&flags, g.buf + at + 8, 4);
        memcpy(&n, g.buf + at + 12, 4);
        if (flags >> 24 != lane) { memmove(g.buf + kept, g.buf + at, 16u + n); kept += 16u + n; }
        at += 16u + n;
    }
    g.len = kept;
    pthread_mutex_unlock(&g.mu);
    return bloodwork_events_start_lane(lane, path, len, since, latency_ms);
}

void bloodwork_events_stop(void) {
    if (!g.queue) return;
    for (uint64_t i = 0; i < LANES; i++) bloodwork_events_stop_lane(i);
    pthread_mutex_lock(&g.mu);
    g.len = 0;
    g.overflow = false;
    pthread_mutex_unlock(&g.mu);
}

// Moves whole records into 'out' and returns the bytes written. UINT64_MAX means events were lost.
uint64_t bloodwork_events_take(uint8_t *out, size_t cap) {
    char drop[64];
    pthread_mutex_lock(&g.mu);
    while (g.fds[0] >= 0 && read(g.fds[0], drop, sizeof drop) > 0) {}
    if (g.overflow) {
        g.len = 0;
        g.overflow = false;
        pthread_mutex_unlock(&g.mu);
        return UINT64_MAX;
    }
    size_t n = 0;
    while (n + 16u <= g.len) {
        uint32_t len;
        memcpy(&len, g.buf + n + 12, 4);
        if (n + 16u + len > cap) break;
        n += 16u + len;
    }
    memcpy(out, g.buf, n);
    memmove(g.buf, g.buf + n, g.len - n);
    g.len -= n;
    bool more = g.len > 0;
    pthread_mutex_unlock(&g.mu);
    if (more) { ssize_t ignored = write(g.fds[1], "e", 1); (void)ignored; }
    return n;
}

// A second stream, for the places beside the folder of the map. Whoever asks for its events does so
// now and then, so nothing is woken up for them. Same records as above.
static struct { pthread_mutex_t mu; FSEventStreamRef stream, past; uint64_t began; dispatch_queue_t queue; uint8_t *buf; size_t len, cap; bool lost; uint64_t from, at; } b = { .mu = PTHREAD_MUTEX_INITIALIZER };

static void put_beside(uint64_t id, uint32_t flags, const char *name) {
    const uint32_t n = (uint32_t)strlen(name);
    const size_t need = b.len + 16u + n;
    if (b.lost) return;
    if (need > b.cap) {
        size_t cap = b.cap ? b.cap * 2 : 65536;
        while (cap < need) cap *= 2;
        uint8_t *grown = cap > BUFFER_MAX ? NULL : realloc(b.buf, cap);
        if (!grown) { b.lost = true; return; }
        b.buf = grown;
        b.cap = cap;
    }
    memcpy(b.buf + b.len, &id, 8);
    memcpy(b.buf + b.len + 8, &flags, 4);
    memcpy(b.buf + b.len + 12, &n, 4);
    memcpy(b.buf + b.len + 16, name, n);
    b.len = need;
}

static void on_beside(ConstFSEventStreamRef s, void *ctx, size_t count, void *paths, const FSEventStreamEventFlags flags[], const FSEventStreamEventId ids[]) {
    (void)s; (void)ctx;
    pthread_mutex_lock(&b.mu);
    for (size_t i = 0; i < count; i++) if (!(flags[i] & DONE)) put_beside(ids[i], flags[i] & 0x7FFFFFu, ((char **)paths)[i]);
    pthread_mutex_unlock(&b.mu);
}

static void on_beside_past(ConstFSEventStreamRef s, void *ctx, size_t count, void *paths, const FSEventStreamEventFlags flags[], const FSEventStreamEventId ids[]) {
    (void)s; (void)ctx;
    bool done = false;
    pthread_mutex_lock(&b.mu);
    for (size_t i = 0; i < count && !done; i++) {
        done = flags[i] & DONE;
        if (done) put_beside(b.began, DONE, "");
        else if (ids[i] <= b.began) put_beside(ids[i], (flags[i] & 0x7FFFFFu) | (flags[i] & LOST ? PAST_LOST : 0), ((char **)paths)[i]);
    }
    pthread_mutex_unlock(&b.mu);
    if (done) close_stream(&b.past);
}

static void close_beside(void) { if (b.queue) dispatch_sync(b.queue, ^{ close_stream(&b.stream); close_stream(&b.past); }); }

void bloodwork_beside_from(const uint8_t *path, size_t len, uint64_t since) {
    (void)path; (void)len;
    if (!b.from || since < b.from) b.from = since;
}
uint64_t bloodwork_beside_at(const uint8_t *path, size_t len) { (void)path; (void)len; return b.at; }

// Watches these folders, one per line, and no others from now on. It's all told again from the event said
// before, or else it begins now. "Since now" would miss what happens until it's listening.
uint64_t bloodwork_beside_watch(const uint8_t *lines, size_t len) {
    close_beside();
    pthread_mutex_lock(&b.mu);
    b.len = 0;
    b.lost = false;
    pthread_mutex_unlock(&b.mu);
    b.at = b.from ? b.from : FSEventsGetCurrentEventId();
    b.from = 0;
    CFStringRef said = len ? CFStringCreateWithBytes(NULL, lines, (CFIndex)len, kCFStringEncodingUTF8, false) : NULL;
    if (!said) return 0;
    CFArrayRef all = CFStringCreateArrayBySeparatingStrings(NULL, said, CFSTR("\n"));
    if (!b.queue) b.queue = dispatch_queue_create("tools.needle.bloodwork.beside", DISPATCH_QUEUE_SERIAL);
    __block bool fine = false;
    dispatch_sync(b.queue, ^{
        b.began = FSEventsGetCurrentEventId();
        b.stream = open_stream(on_beside, NULL, all, b.began, 5, kFSEventStreamCreateFlagWatchRoot, b.queue);
        if (b.stream) b.past = open_stream(on_beside_past, NULL, all, b.at, 5, kFSEventStreamCreateFlagNone, b.queue);
        fine = b.past != NULL;
        if (!fine) close_stream(&b.stream);
    });
    CFRelease(all);
    CFRelease(said);
    return fine;
}

// As `bloodwork_events_take`. With `all`, what just happened is waited for.
uint64_t bloodwork_beside_take(uint8_t *out, size_t cap, uint64_t all) {
    // On the queue, where the one for the past closes itself. Flushing it from there would wait for itself.
    if (all) {
        __block FSEventStreamRef now = NULL, past = NULL;
        if (b.queue) dispatch_sync(b.queue, ^{ if ((now = b.stream)) FSEventStreamRetain(now); if ((past = b.past)) FSEventStreamRetain(past); });
        if (past) { FSEventStreamFlushAsync(past); FSEventStreamRelease(past); }
        if (now) { FSEventStreamFlushSync(now); FSEventStreamRelease(now); }
    }
    pthread_mutex_lock(&b.mu);
    size_t n = 0;
    const bool lost = b.lost;
    if (lost) { b.len = 0; b.lost = false; }
    while (n + 16u <= b.len) {
        uint32_t len;
        memcpy(&len, b.buf + n + 12, 4);
        if (n + 16u + len > cap) break;
        n += 16u + len;
    }
    if (n) { memcpy(out, b.buf, n); memmove(b.buf, b.buf + n, b.len - n); b.len -= n; }
    pthread_mutex_unlock(&b.mu);
    return lost ? UINT64_MAX : n;
}

uint64_t bloodwork_events_now_at(const uint8_t *path, size_t len) { (void)path; (void)len; return FSEventsGetCurrentEventId(); }

// The id of the volume's event log, 16 bytes. Saved positions only mean something in the same log.
uint64_t bloodwork_events_log_id(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    char z[1024];
    struct stat st;
    if (len >= sizeof z || cap < 16) return 0;
    memcpy(z, path, len);
    z[len] = 0;
    if (stat(z, &st) != 0) return 0;
    CFUUIDRef id = FSEventsCopyUUIDForDevice(st.st_dev);
    if (!id) return 0;
    CFUUIDBytes b = CFUUIDGetUUIDBytes(id);
    memcpy(out, &b, 16);
    CFRelease(id);
    return 1;
}

// Sleeps until events arrive, bloodwork_events_poke is called, or the time is up.
void bloodwork_events_wait(uint64_t ms) {
    struct pollfd p = { .fd = g.fds[0], .events = POLLIN };
    poll(&p, g.fds[0] < 0 ? 0 : 1, ms > 3600000 ? 3600000 : (int)ms);
}

// Counts how often someone who rests should look up early: see `rest`.
static _Atomic uint64_t g_rings;
void bloodwork_ring(void) { g_rings++; }
uint64_t bloodwork_rings(void) { return g_rings; }

// Whether macOS said in the last half minute that memory runs out. It moves memory to the disk then,
// sometimes gigabytes within seconds.
static _Atomic uint64_t g_tight;
uint8_t bloodwork_tight(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_MEMORYPRESSURE, 0, DISPATCH_MEMORYPRESSURE_WARN | DISPATCH_MEMORYPRESSURE_CRITICAL, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
        dispatch_source_set_event_handler(s, ^{ g_tight = clock_gettime_nsec_np(CLOCK_UPTIME_RAW); bloodwork_ring(); });
        dispatch_resume(s);
    });
    return g_tight && clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - g_tight < 30000000000ull;
}

void bloodwork_events_poke(void) {
    bloodwork_ring();
    if (g.fds[1] >= 0) { ssize_t ignored = write(g.fds[1], "p", 1); (void)ignored; }
}

// For a task that waits to be asked for something. A nudge that comes early isn't lost.
static pthread_mutex_t g_nap = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_nudged = PTHREAD_COND_INITIALIZER;
static bool g_awake;
static pthread_mutex_t g_doze = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_roused = PTHREAD_COND_INITIALIZER;
static bool g_up;
void bloodwork_doze(void) {
    pthread_mutex_lock(&g_doze);
    while (!g_up) pthread_cond_wait(&g_roused, &g_doze);
    g_up = false;
    pthread_mutex_unlock(&g_doze);
}
void bloodwork_rouse(void) {
    pthread_mutex_lock(&g_doze);
    g_up = true;
    pthread_cond_signal(&g_roused);
    pthread_mutex_unlock(&g_doze);
}

static pthread_mutex_t g_linger = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_stirred = PTHREAD_COND_INITIALIZER;
static bool g_stir;
void bloodwork_linger(void) {
    pthread_mutex_lock(&g_linger);
    while (!g_stir) pthread_cond_wait(&g_stirred, &g_linger);
    g_stir = false;
    pthread_mutex_unlock(&g_linger);
}
void bloodwork_stir(void) {
    bloodwork_ring();
    pthread_mutex_lock(&g_linger);
    g_stir = true;
    pthread_cond_signal(&g_stirred);
    pthread_mutex_unlock(&g_linger);
}

static pthread_mutex_t g_seek = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_sought = PTHREAD_COND_INITIALIZER;
static bool g_seeking;
void bloodwork_await(void) {
    pthread_mutex_lock(&g_seek);
    while (!g_seeking) pthread_cond_wait(&g_sought, &g_seek);
    g_seeking = false;
    pthread_mutex_unlock(&g_seek);
}
void bloodwork_beckon(void) {
    pthread_mutex_lock(&g_seek);
    g_seeking = true;
    pthread_cond_signal(&g_sought);
    pthread_mutex_unlock(&g_seek);
}

void bloodwork_nap(void) {
    pthread_mutex_lock(&g_nap);
    while (!g_awake) pthread_cond_wait(&g_nudged, &g_nap);
    g_awake = false;
    pthread_mutex_unlock(&g_nap);
}
void bloodwork_nudge(void) {
    pthread_mutex_lock(&g_nap);
    g_awake = true;
    pthread_cond_signal(&g_nudged);
    pthread_mutex_unlock(&g_nap);
}

// When a file or folder was made, in seconds since 1970, or 0 when it isn't there.
int64_t bloodwork_made(const uint8_t *path, uint64_t len) {
    char at[4096];
    struct stat s;
    if (len == 0 || len >= sizeof at) return 0;
    memcpy(at, path, len);
    at[len] = 0;
    return lstat(at, &s) == 0 ? s.st_birthtimespec.tv_sec : 0;
}

// Whether a program with this number is running.
#include <signal.h>
uint64_t bloodwork_alive(uint64_t pid) { return pid > 0 && kill((pid_t)pid, 0) == 0; }

// What came into a folder in a span of time: whole folders where they're new, else single files, and
// all of a .git folder's new files as one. For each: bytes, when it was made, whether it's a folder,
// and its path.
#include <fts.h>
uint64_t bloodwork_born(const uint8_t *path, uint64_t len, int64_t since, int64_t until, uint8_t *out, uint64_t cap) {
    char root[4096];
    if (len == 0 || len >= sizeof root) return 0;
    memcpy(root, path, len);
    root[len] = 0;
    char *roots[] = {root, NULL};
    FTS *f = fts_open(roots, FTS_PHYSICAL | FTS_XDEV | FTS_NOCHDIR, NULL);
    if (!f) return 0;
    uint64_t at = 0, sum = 0;
    int unit = -1;  // How deep the folder is that counts as one.
    bool git = false;
    for (FTSENT *e; (e = fts_read(f));) {
        if (e->fts_info == FTS_DC || e->fts_info == FTS_DNR || e->fts_info == FTS_ERR || e->fts_info == FTS_NS) continue;
        const struct stat *s = e->fts_statp;
        const int64_t born = s->st_birthtimespec.tv_sec;
        const bool fresh = born >= since && born <= until;
        if (e->fts_info == FTS_D) {
            if (unit < 0 && e->fts_level > 0 && (fresh || strcmp(e->fts_name, ".git") == 0)) { unit = e->fts_level; sum = 0; git = !fresh; }
            continue;
        }
        uint64_t bytes;
        bool folder = false;
        if (e->fts_info == FTS_DP) {
            if (e->fts_level != unit) continue;
            unit = -1;
            bytes = sum;
            folder = true;
            if (git && bytes == 0) continue;
        } else {
            bytes = (uint64_t)s->st_blocks * 512;
            if (s->st_nlink > 1) bytes /= s->st_nlink;
            if (unit >= 0) { if (!git || fresh) sum += bytes; continue; }
            if (!fresh) continue;
        }
        const uint32_t n = e->fts_pathlen;
        if (at + 24 + n > cap) break;
        const uint32_t kind = folder;
        memcpy(out + at, &bytes, 8);
        memcpy(out + at + 8, &born, 8);
        memcpy(out + at + 16, &kind, 4);
        memcpy(out + at + 20, &n, 4);
        memcpy(out + at + 24, e->fts_path, n);
        at += 24 + n;
    }
    fts_close(f);
    return at;
}

// The bytes in a folder that no other file shares: what's free for sure once it's deleted. Files with
// several names are left out.
static int64_t frees_in(int dir) {
  struct attrlist want = {.bitmapcount = ATTR_BIT_MAP_COUNT,
                          .commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME | ATTR_CMN_OBJTYPE,
                          .fileattr = ATTR_FILE_LINKCOUNT,
                          .forkattr = ATTR_CMNEXT_PRIVATESIZE};
  char *room = malloc(65536);
  int64_t sum = 0;
  int n;
  while (room && (n = getattrlistbulk(dir, &want, room, 65536, FSOPT_ATTR_CMN_EXTENDED | FSOPT_NOFOLLOW)) > 0) {
    char *entry = room;
    for (int i = 0; i < n; i++) {
      uint32_t size;
      memcpy(&size, entry, 4);
      char *p = entry + 4;
      attribute_set_t has;
      memcpy(&has, p, sizeof has);
      p += sizeof has;
      attrreference_t ref = {0};
      char *name = p;
      if (has.commonattr & ATTR_CMN_NAME) { memcpy(&ref, p, sizeof ref); name = p + ref.attr_dataoffset; p += sizeof ref; }
      fsobj_type_t type = 0;
      if (has.commonattr & ATTR_CMN_OBJTYPE) { memcpy(&type, p, sizeof type); p += sizeof type; }
      uint32_t links = 1;
      if (has.fileattr & ATTR_FILE_LINKCOUNT) { memcpy(&links, p, 4); p += 4; }
      if (type == VDIR) {
        int sub = openat(dir, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (sub >= 0) { sum += frees_in(sub); close(sub); }
      } else if ((has.forkattr & ATTR_CMNEXT_PRIVATESIZE) && links == 1) {
        off_t own;
        memcpy(&own, p, sizeof own);
        sum += own;
      }
      entry += size;
    }
  }
  free(room);
  return sum;
}

int64_t bloodwork_frees(const uint8_t *path, uint64_t len) {
  char at[4096];
  if (len >= sizeof at) return 0;
  memcpy(at, path, len);
  at[len] = 0;
  int dir = open(at, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dir < 0) return 0;
  int64_t sum = frees_in(dir);
  close(dir);
  return sum;
}

// Bytes free on the disk of 'path', or -1. Much cheaper than what macOS says could be freed, so it can
// be asked every other second.
#include <sys/mount.h>
int64_t bloodwork_free_now(const uint8_t *path, uint64_t len) {
    char at[4096];
    struct statfs s;
    if (len >= sizeof at) return -1;
    memcpy(at, path, len);
    at[len] = 0;
    return statfs(at, &s) == 0 ? (int64_t)s.f_bavail * s.f_bsize : -1;
}

// What each program had written and how much memory it had when that was last noted.
#include <libproc.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/snapshot.h>
#include <time.h>
typedef struct { uint64_t start, wrote, memory; pid_t pid; } Was;
static struct { Was *all; int n; time_t at; } g_was;

static int by_pid(const void *a, const void *b) {
    const pid_t x = ((const Was *)a)->pid, y = ((const Was *)b)->pid;
    return (x > y) - (x < y);
}

static size_t say(uint8_t *out, size_t cap, size_t at, const char *what, const char *name, uint64_t bytes, const char *path) {
    char line[2 * PROC_PIDPATHINFO_MAXSIZE];
    const int n = snprintf(line, sizeof line, "%s\t%s\t%llu\t%s", what, name, (unsigned long long)bytes, path);
    if (n < 0 || (size_t)n >= sizeof line || at + (size_t)n + 1 > cap) return at;
    // A name can have anything in it.
    for (int i = (int)strlen(what) + 1, tabs = 0; i < n; i++) {
        if (line[i] == '\t' && tabs < 2 && (size_t)i >= strlen(what) + 1 + strlen(name)) { tabs++; continue; }
        if ((unsigned char)line[i] < 32) line[i] = ' ';
    }
    line[n] = '\n';
    memcpy(out + at, line, (size_t)n + 1);
    return at + (size_t)n + 1;
}

static const char *name_of(pid_t pid, char path[PROC_PIDPATHINFO_MAXSIZE]) {
    if (proc_pidpath(pid, path, PROC_PIDPATHINFO_MAXSIZE) <= 0) return "";
    const char *cut = strrchr(path, '/');
    return cut ? cut + 1 : path;
}

// The biggest file made since 'since' that a program is writing: its bytes, and whether it has no name anymore.
static uint64_t open_file(pid_t pid, time_t since, char path[MAXPATHLEN], bool *gone) {
    const int room = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, NULL, 0);
    struct proc_fdinfo *fds = room > 0 ? malloc((size_t)room) : NULL;
    const int n = fds ? proc_pidinfo(pid, PROC_PIDLISTFDS, 0, fds, room) / (int)sizeof *fds : 0;
    uint64_t most = 0;
    for (int i = 0; i < n; i++) {
        struct vnode_fdinfowithpath v;
        if (fds[i].proc_fdtype != PROX_FDTYPE_VNODE) continue;
        if (proc_pidfdinfo(pid, fds[i].proc_fd, PROC_PIDFDVNODEPATHINFO, &v, sizeof v) < (int)sizeof v) continue;
        const struct vinfo_stat *s = &v.pvip.vip_vi.vi_stat;
        const uint64_t bytes = (uint64_t)s->vst_blocks * 512;
        if (!(v.pfi.fi_openflags & FWRITE) || !S_ISREG(s->vst_mode) || s->vst_birthtime < since || bytes <= most) continue;
        most = bytes;
        *gone = s->vst_nlink == 0;
        strlcpy(path, v.pvip.vip_path, MAXPATHLEN);
    }
    free(fds);
    return most;
}

// Who used the disk since this was last asked with 'fresh', a line for each: what, a name, bytes and a path.
// "memory" is the program whose memory grew most, "wrote" the one that wrote most, "file" and "gone" the
// file it's writing, and "snapshots" how many the disk has. Only programs of this user can be asked.
uint64_t bloodwork_busiest(const uint8_t *disk, uint64_t len, uint64_t fresh, uint8_t *out, uint64_t cap) {
    const int guess = proc_listallpids(NULL, 0) + 64;
    pid_t *pids = calloc((size_t)guess, sizeof *pids);
    Was *now = calloc((size_t)guess, sizeof *now);
    const int count = pids && now ? proc_listallpids(pids, guess * (int)sizeof *pids) : 0;
    const time_t since = g_was.at;
    Was hungry = { 0 }, busy = { 0 };
    uint64_t grew = 0;
    int n = 0;
    for (int i = 0; i < count; i++) {
        struct rusage_info_v4 r;
        if (pids[i] <= 0 || proc_pid_rusage(pids[i], RUSAGE_INFO_V4, (rusage_info_t *)&r) != 0) continue;
        const Was w = { r.ri_proc_start_abstime, r.ri_logical_writes, r.ri_phys_footprint, pids[i] };
        now[n++] = w;
        const Was *old = g_was.n ? bsearch(&w, g_was.all, (size_t)g_was.n, sizeof w, by_pid) : NULL;
        if (old && old->start != w.start) old = NULL;
        const uint64_t wrote = w.wrote - (old && old->wrote < w.wrote ? old->wrote : old ? w.wrote : 0);
        const uint64_t more = w.memory - (old && old->memory < w.memory ? old->memory : old ? w.memory : 0);
        if (more > grew) { grew = more; hungry = w; }
        if (wrote > busy.wrote) { busy = w; busy.wrote = wrote; }
    }
    free(pids);
    size_t at = 0;
    char path[PROC_PIDPATHINFO_MAXSIZE];
    // The first time there's nothing to compare with.
    if (since && hungry.pid) at = say(out, cap, at, "memory", name_of(hungry.pid, path), hungry.memory, "");
    if (since && busy.pid) {
        char file[MAXPATHLEN] = "";
        bool gone = false;
        const char *name = name_of(busy.pid, path);
        // One that was already open then may have grown a lot since.
        const uint64_t bytes = open_file(busy.pid, since - 600, file, &gone);
        at = say(out, cap, at, "wrote", name, busy.wrote, "");
        if (bytes) at = say(out, cap, at, gone ? "gone" : "file", name, bytes, file);
    }
    if (fresh && now) {
        qsort(now, (size_t)n, sizeof *now, by_pid);
        free(g_was.all);
        g_was.all = now;
        g_was.n = n;
        g_was.at = time(NULL);
    } else free(now);
    char root[4096];
    if (len < sizeof root) {
        memcpy(root, disk, len);
        root[len] = 0;
        const int dir = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        struct attrlist want = { .bitmapcount = ATTR_BIT_MAP_COUNT, .commonattr = ATTR_BULK_REQUIRED };
        char some[4096];
        uint64_t held = 0;
        bool known = dir >= 0;
        for (int k; known && (k = fs_snapshot_list(dir, &want, some, sizeof some, 0)) != 0; held += (uint64_t)k) if (k < 0) known = false;
        if (dir >= 0) close(dir);
        if (known) at = say(out, cap, at, "snapshots", "", held, "");
    }
    return at;
}

// Files that are only in a cloud, such as those of Google Drive or iCloud, stay there. Opening one would
// download it, and wait for that for as long as it takes. Now it fails, for programs started from here too.
__attribute__((constructor)) static void leave_clouds_alone(void) {
    setiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_PROCESS, IOPOL_MATERIALIZE_DATALESS_FILES_OFF);
}

// On the efficiency cores, and behind everyone else's reading.
#include <sys/resource.h>
void bloodwork_yield_way(uint64_t on) { (void)setpriority(PRIO_DARWIN_THREAD, 0, on ? PRIO_DARWIN_BG : 0); }

static pthread_mutex_t g_icons = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_icon = PTHREAD_COND_INITIALIZER;
static bool g_wanted;
/// The same for whoever gets the icons of websites.
void bloodwork_await_site(void) {
    pthread_mutex_lock(&g_icons);
    while (!g_wanted) pthread_cond_wait(&g_icon, &g_icons);
    g_wanted = false;
    pthread_mutex_unlock(&g_icons);
}
void bloodwork_want_site(void) {
    pthread_mutex_lock(&g_icons);
    g_wanted = true;
    pthread_cond_signal(&g_icon);
    pthread_mutex_unlock(&g_icons);
}
