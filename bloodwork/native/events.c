// FSEvents for Bloodwork: which folders changed, starting from a saved position. Events collect in a
// buffer that Blood empties; a byte on a pipe says there's something in it.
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

static struct {
    pthread_mutex_t  mu;
    FSEventStreamRef stream;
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
    (void)s; (void)ctx;
    char **names = paths;
    pthread_mutex_lock(&g.mu);
    bool was_empty = g.len == 0 && !g.overflow;
    for (size_t i = 0; i < count; i++) put(ids[i], flags[i], names[i], (uint32_t)strlen(names[i]));
    pthread_mutex_unlock(&g.mu);
    if (was_empty) { ssize_t ignored = write(g.fds[1], "e", 1); (void)ignored; }
}

// Starts watching 'path' from event 'since', or from now when it's 0. Returns 1 when it started.
uint64_t bloodwork_events_start(const uint8_t *path, size_t len, uint64_t since, uint64_t latency_ms) {
    if (g.stream) return 0;
    if (g.fds[0] < 0) {
        if (pipe(g.fds) != 0) return 0;
        for (int i = 0; i < 2; i++) { fcntl(g.fds[i], F_SETFL, O_NONBLOCK); fcntl(g.fds[i], F_SETFD, FD_CLOEXEC); }
    }
    CFStringRef p = CFStringCreateWithBytes(NULL, path, (CFIndex)len, kCFStringEncodingUTF8, false);
    if (!p) return 0;
    CFArrayRef all = CFArrayCreate(NULL, (const void **)&p, 1, &kCFTypeArrayCallBacks);
    CFRelease(p);
    g.stream = FSEventStreamCreate(NULL, on_events, NULL, all, since ? since : kFSEventStreamEventIdSinceNow,
                                   (double)latency_ms / 1000.0, kFSEventStreamCreateFlagWatchRoot);
    CFRelease(all);
    if (!g.stream) return 0;
    if (!g.queue) g.queue = dispatch_queue_create("tools.needle.bloodwork.events", DISPATCH_QUEUE_SERIAL);
    FSEventStreamSetDispatchQueue(g.stream, g.queue);
    if (FSEventStreamStart(g.stream)) return 1;
    FSEventStreamInvalidate(g.stream);
    FSEventStreamRelease(g.stream);
    g.stream = NULL;
    return 0;
}

void bloodwork_events_stop(void) {
    if (!g.stream) return;
    FSEventStreamStop(g.stream);
    FSEventStreamInvalidate(g.stream);
    FSEventStreamRelease(g.stream);
    g.stream = NULL;
    // The queue is serial, so after this no callback is still running.
    dispatch_sync(g.queue, ^{});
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

uint64_t bloodwork_events_now(void) { return FSEventsGetCurrentEventId(); }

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
