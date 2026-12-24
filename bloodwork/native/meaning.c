// Starts `meaning` when somebody asks what texts are about, keeps it for a minute, and lets it go. Also
// downloads its model, with the system's curl.
#include <CommonCrypto/CommonDigest.h>
#include <dispatch/dispatch.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
static pthread_mutex_t turn = PTHREAD_MUTEX_INITIALIZER;
static char program[1200], model[1200];
static pid_t child;
static int to = -1, from = -1;
static uint32_t dim;
static uint64_t used;

/// `raw` is the program and its model, one on each line. Gives 1 when both are there.
uint64_t bloodwork_meaning_at(const uint8_t *raw, uint64_t n) {
    const uint8_t *cut = memchr(raw, '\n', n);
    if (!cut || cut - raw >= 1200 || raw + n - cut - 1 >= 1200) return 0;
    pthread_mutex_lock(&turn);
    snprintf(program, sizeof program, "%.*s", (int)(cut - raw), raw);
    snprintf(model, sizeof model, "%.*s", (int)(raw + n - cut - 1), cut + 1);
    bool there = !access(program, X_OK) && !access(model, R_OK);
    pthread_mutex_unlock(&turn);
    return there;
}

static void let_go(void) {
    if (!child) return;
    close(to);
    close(from);
    // It ends once nobody writes any more. While it's busy with an answer nobody waits for, it has to be told.
    kill(child, SIGTERM);
    while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {}
    child = 0;
    to = from = -1;
}

static bool put(const void *raw, size_t n) {
    for (const char *p = raw; n;) { ssize_t k = write(to, p, n); if (k < 0 && errno == EINTR) continue; if (k <= 0) return false; p += k; n -= (size_t)k; }
    return true;
}
static bool get(void *raw, size_t n) {
    for (char *p = raw; n;) { ssize_t k = read(from, p, n); if (k < 0 && errno == EINTR) continue; if (k <= 0) return false; p += k; n -= (size_t)k; }
    return true;
}

static bool start(void) {
    if (child) return true;
    int in[2], out[2];
    if (pipe(in)) return false;
    if (pipe(out)) { close(in[0]); close(in[1]); return false; }
    posix_spawn_file_actions_t acts;
    posix_spawn_file_actions_init(&acts);
    posix_spawn_file_actions_adddup2(&acts, in[0], 0);
    posix_spawn_file_actions_adddup2(&acts, out[1], 1);
    posix_spawn_file_actions_addopen(&acts, 2, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_t how;
    posix_spawnattr_init(&how);
    posix_spawnattr_setflags(&how, POSIX_SPAWN_CLOEXEC_DEFAULT);
    char *args[] = { program, model, NULL };
    int bad = posix_spawn(&child, program, &acts, &how, args, environ);
    posix_spawn_file_actions_destroy(&acts);
    posix_spawnattr_destroy(&how);
    close(in[0]);
    close(out[1]);
    to = in[1];
    from = out[0];
    if (bad) { child = 0; close(to); close(from); return false; }
    fcntl(to, F_SETNOSIGPIPE, 1);
    fcntl(to, F_SETFD, FD_CLOEXEC);
    fcntl(from, F_SETFD, FD_CLOEXEC);
    if (!get(&dim, 4) || dim > 4096) { let_go(); return false; }
    return true;
}

/// `texts` are `many` texts, each after its length in 4 bytes. `out` gets a scale and the cells for each.
/// With none, it only gets ready. Gives how many numbers a vector has, or 0 when it can't.
uint64_t bloodwork_meaning(const uint8_t *texts, uint64_t n, uint64_t many, uint8_t *out, uint64_t cap) {
    pthread_mutex_lock(&turn);
    uint32_t now = 0xffffffffu;
    bool fine = start();
    if (fine && many) fine = many * (4 + (uint64_t)dim) <= cap && put(texts, n) && put(&now, 4) && get(out, many * (4 + (uint64_t)dim));
    if (!fine) let_go();
    uint64_t mine = ++used, size = fine ? dim : 0;
    pthread_mutex_unlock(&turn);
    if (fine) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_SEC), dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        pthread_mutex_lock(&turn);
        if (used == mine) let_go();
        pthread_mutex_unlock(&turn);
    });
    return size;
}

void bloodwork_meaning_end(void) { pthread_mutex_lock(&turn); let_go(); pthread_mutex_unlock(&turn); }

/// Starts to load `url` into `path`, or goes on with it. `raw` is both, one on each line. Gives the process, or 0.
int64_t bloodwork_fetch(const uint8_t *raw, uint64_t n) {
    char url[600], path[1200];
    const uint8_t *cut = memchr(raw, '\n', n);
    if (!cut || cut - raw >= 600 || raw + n - cut - 1 >= 1200) return 0;
    snprintf(url, sizeof url, "%.*s", (int)(cut - raw), raw);
    snprintf(path, sizeof path, "%.*s", (int)(raw + n - cut - 1), cut + 1);
    char *args[] = { "/usr/bin/curl", "-q", "-fsSL", "--proto", "=https", "--retry", "5", "-C", "-", "-o", path, url, NULL };
    posix_spawn_file_actions_t acts;
    posix_spawn_file_actions_init(&acts);
    for (int f = 0; f < 3; f++) posix_spawn_file_actions_addopen(&acts, f, "/dev/null", f ? O_WRONLY : O_RDONLY, 0);
    posix_spawnattr_t how;
    posix_spawnattr_init(&how);
    posix_spawnattr_setflags(&how, POSIX_SPAWN_CLOEXEC_DEFAULT);
    pid_t p = 0;
    int bad = posix_spawn(&p, args[0], &acts, &how, args, environ);
    posix_spawn_file_actions_destroy(&acts);
    posix_spawnattr_destroy(&how);
    return bad ? 0 : p;
}

/// -1 while it's loading, and then curl's answer: 0 when it's all there. With `stop` it ends here.
int64_t bloodwork_fetched(int64_t p, uint64_t stop) {
    int said = 0;
    if (p <= 0) return 1;
    if (stop) kill((pid_t)p, SIGTERM);
    pid_t got = waitpid((pid_t)p, &said, stop ? 0 : WNOHANG);
    if (got == 0) return -1;
    return got > 0 && WIFEXITED(said) ? WEXITSTATUS(said) : 1;
}

/// Whether the file is exactly the one that's meant. `raw` is its path and its SHA-256, one on each line.
uint64_t bloodwork_is_file(const uint8_t *raw, uint64_t n) {
    char path[1200], hex[65] = { 0 };
    const uint8_t *cut = memchr(raw, '\n', n);
    if (!cut || cut - raw >= 1200 || raw + n - cut - 1 != 64) return 0;
    snprintf(path, sizeof path, "%.*s", (int)(cut - raw), raw);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    static uint8_t piece[1 << 20];
    CC_SHA256_CTX c;
    CC_SHA256_Init(&c);
    for (size_t k; (k = fread(piece, 1, sizeof piece, f)) > 0;) CC_SHA256_Update(&c, piece, (CC_LONG)k);
    fclose(f);
    uint8_t sum[32];
    CC_SHA256_Final(sum, &c);
    for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", sum[i]);
    return !memcmp(hex, cut + 1, 64);
}
