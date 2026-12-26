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
    FSEventStreamRef streams[LANES];  // one per chosen place, mostly just the first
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

static void on_events(ConstFSEventStreamRef s, void *ctx, size_t count, void *paths, const FSEventStreamEventFlags flags[], const FSEventStreamEventId ids[]) {
    (void)s;
    const uint32_t lane = (uint32_t)(uintptr_t)ctx << 24;
    char **names = paths;
    pthread_mutex_lock(&g.mu);
    bool was_empty = g.len == 0 && !g.overflow;
    for (size_t i = 0; i < count; i++) put(ids[i], (flags[i] & 0xFFFFFFu) | lane, names[i], (uint32_t)strlen(names[i]));
    pthread_mutex_unlock(&g.mu);
    if (was_empty) { ssize_t ignored = write(g.fds[1], "e", 1); (void)ignored; }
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
    FSEventStreamContext which = { .info = (void *)(uintptr_t)lane };
    FSEventStreamRef s = FSEventStreamCreate(NULL, on_events, &which, all, since ? since : kFSEventStreamEventIdSinceNow,
                                   (double)latency_ms / 1000.0, kFSEventStreamCreateFlagWatchRoot);
    CFRelease(all);
    if (!s) return 0;
    if (!g.queue) g.queue = dispatch_queue_create("tools.needle.bloodwork.events", DISPATCH_QUEUE_SERIAL);
    FSEventStreamSetDispatchQueue(s, g.queue);
    if (FSEventStreamStart(s)) { g.streams[lane] = s; return 1; }
    FSEventStreamInvalidate(s);
    FSEventStreamRelease(s);
    return 0;
}

uint64_t bloodwork_events_start(const uint8_t *path, size_t len, uint64_t since, uint64_t latency_ms) {
    return bloodwork_events_start_lane(0, path, len, since, latency_ms);
}

void bloodwork_events_stop_lane(uint64_t lane) {
    if (lane >= LANES || !g.streams[lane]) return;
    FSEventStreamStop(g.streams[lane]);
    FSEventStreamInvalidate(g.streams[lane]);
    FSEventStreamRelease(g.streams[lane]);
    g.streams[lane] = NULL;
    // The queue is serial, so after this no callback is still running.
    dispatch_sync(g.queue, ^{});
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
static struct { pthread_mutex_t mu; FSEventStreamRef stream; dispatch_queue_t queue; uint8_t *buf; size_t len, cap; bool lost; } b = { .mu = PTHREAD_MUTEX_INITIALIZER };

static void on_beside(ConstFSEventStreamRef s, void *ctx, size_t count, void *paths, const FSEventStreamEventFlags flags[], const FSEventStreamEventId ids[]) {
    (void)s; (void)ctx;
    char **names = paths;
    pthread_mutex_lock(&b.mu);
    for (size_t i = 0; i < count && !b.lost; i++) {
        const uint32_t n = (uint32_t)strlen(names[i]);
        const size_t need = b.len + 16u + n;
        if (need > b.cap) {
            size_t cap = b.cap ? b.cap * 2 : 65536;
            while (cap < need) cap *= 2;
            uint8_t *grown = cap > BUFFER_MAX ? NULL : realloc(b.buf, cap);
            if (!grown) { b.lost = true; break; }
            b.buf = grown;
            b.cap = cap;
        }
        memcpy(b.buf + b.len, &ids[i], 8);
        memcpy(b.buf + b.len + 8, &flags[i], 4);
        memcpy(b.buf + b.len + 12, &n, 4);
        memcpy(b.buf + b.len + 16, names[i], n);
        b.len = need;
    }
    pthread_mutex_unlock(&b.mu);
}

static FSEventStreamEventId close_beside(void) {
    if (!b.stream) return kFSEventStreamEventIdSinceNow;
    FSEventStreamFlushSync(b.stream);
    const FSEventStreamEventId last = FSEventStreamGetLatestEventId(b.stream);
    FSEventStreamStop(b.stream);
    FSEventStreamInvalidate(b.stream);
    FSEventStreamRelease(b.stream);
    b.stream = NULL;
    dispatch_sync(b.queue, ^{});
    return last ? last : kFSEventStreamEventIdSinceNow;
}

// Watches these folders, one per line, and no others from now on. What was heard so far stays.
uint64_t bloodwork_beside_watch(const uint8_t *lines, size_t len) {
    const FSEventStreamEventId since = close_beside();
    CFStringRef said = len ? CFStringCreateWithBytes(NULL, lines, (CFIndex)len, kCFStringEncodingUTF8, false) : NULL;
    if (!said) return 0;
    CFArrayRef all = CFStringCreateArrayBySeparatingStrings(NULL, said, CFSTR("\n"));
    b.stream = FSEventStreamCreate(NULL, on_beside, NULL, all, since, 5, kFSEventStreamCreateFlagNone);
    CFRelease(all);
    CFRelease(said);
    if (!b.stream) return 0;
    if (!b.queue) b.queue = dispatch_queue_create("tools.needle.bloodwork.beside", DISPATCH_QUEUE_SERIAL);
    FSEventStreamSetDispatchQueue(b.stream, b.queue);
    if (FSEventStreamStart(b.stream)) return 1;
    FSEventStreamInvalidate(b.stream);
    FSEventStreamRelease(b.stream);
    b.stream = NULL;
    return 0;
}

// As `bloodwork_events_take`. With `all`, what just happened is waited for.
uint64_t bloodwork_beside_take(uint8_t *out, size_t cap, uint64_t all) {
    if (all && b.stream) FSEventStreamFlushSync(b.stream);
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

uint64_t bloodwork_events_now(void) { return FSEventsGetCurrentEventId(); }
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

void bloodwork_events_poke(void) {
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
    pthread_mutex_lock(&g_linger);
    g_stir = true;
    pthread_cond_signal(&g_stirred);
    pthread_mutex_unlock(&g_linger);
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
