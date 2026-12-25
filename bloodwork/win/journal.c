// NTFS writes down every change to a drive in a journal, the USN journal. This follows it from a saved
// place. Changes collect in a buffer that Blood empties, as on the Mac.
#include "win.h"
#include <stdlib.h>
#include <winioctl.h>

#define BUFFER_MAX (64u << 20)
// The same as in events.blood.
enum { DONE = 0x10, RESET = 0x20, SO_FAR = 0x40 };
// What can change how much a folder's files take.
#define CARE (USN_REASON_DATA_EXTEND | USN_REASON_DATA_TRUNCATION | USN_REASON_NAMED_DATA_EXTEND | USN_REASON_NAMED_DATA_TRUNCATION | USN_REASON_FILE_CREATE \
    | USN_REASON_FILE_DELETE | USN_REASON_RENAME_OLD_NAME | USN_REASON_RENAME_NEW_NAME | USN_REASON_HARD_LINK_CHANGE | USN_REASON_COMPRESSION_CHANGE \
    | USN_REASON_STREAM_CHANGE | USN_REASON_REPARSE_POINT_CHANGE)

static struct {
    SRWLOCK mu;
    CONDITION_VARIABLE news;
    uint8_t *buf;
    size_t len, cap;
    bool overflow, poked;
    HANDLE drive, thread, end;
    bool all;           // may read everything, as an administrator
    USN from;
    DWORDLONG journal;
    uint64_t latency;
} g = { .mu = SRWLOCK_INIT, .news = CONDITION_VARIABLE_INIT };

static HANDLE open_drive(wchar_t letter, DWORD access, DWORD flags) {
    wchar_t path[] = L"\\\\.\\?:";
    path[4] = letter;
    return CreateFileW(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, flags, NULL);
}

static bool journal_of(HANDLE drive, USN_JOURNAL_DATA_V0 *j) {
    DWORD n;
    return DeviceIoControl(drive, FSCTL_QUERY_USN_JOURNAL, NULL, 0, j, sizeof *j, &n, NULL) && n >= sizeof *j;
}

static wchar_t letter_of(const uint8_t *path, size_t len) { return len >= 2 && path[1] == ':' ? (wchar_t)path[0] : 0; }

static bool state_of(wchar_t letter, USN_JOURNAL_DATA_V0 *j) {
    HANDLE d = letter ? open_drive(letter, FILE_TRAVERSE, FILE_FLAG_BACKUP_SEMANTICS) : INVALID_HANDLE_VALUE;
    if (d == INVALID_HANDLE_VALUE) return false;
    bool ok = journal_of(d, j);
    CloseHandle(d);
    return ok;
}

static void put(uint64_t id, uint32_t flags, const uint8_t *path, uint32_t n) {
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
    if (n) memcpy(g.buf + g.len + 16, path, n);
    g.len = need;
}

static void tell(uint64_t id, uint32_t flags, const uint8_t *path, uint32_t n) {
    AcquireSRWLockExclusive(&g.mu);
    put(id, flags, path, n);
    ReleaseSRWLockExclusive(&g.mu);
    WakeAllConditionVariable(&g.news);
}

// Folders that something changed in, each once. The numbers are those of their records.
typedef struct { FILE_ID_128 *ids; size_t count, slots; } Set;

static bool add(Set *s, FILE_ID_128 id) {
    static const FILE_ID_128 none;
    if ((s->count + 1) * 2 > s->slots) {
        Set big = { .slots = s->slots ? s->slots * 2 : 1024 };
        big.ids = calloc(big.slots, sizeof *big.ids);
        if (!big.ids) return false;
        for (size_t i = 0; i < s->slots; i++) if (memcmp(&s->ids[i], &none, 16)) add(&big, s->ids[i]);
        free(s->ids);
        *s = big;
    }
    uint64_t h;
    memcpy(&h, &id, 8);
    for (size_t i = (size_t)(h * 0x9E3779B97F4A7C15ull >> 20) & (s->slots - 1);; i = (i + 1) & (s->slots - 1)) {
        if (!memcmp(&s->ids[i], &none, 16)) { s->ids[i] = id; s->count++; return true; }
        if (!memcmp(&s->ids[i], &id, 16)) return true;
    }
}

// Says where the folders are now. One that's gone needs no word: its parent changed as well.
static void tell_folders(Set *s, USN last) {
    static const FILE_ID_128 none;
    wchar_t *path = malloc(33000 * 2);
    uint8_t *plain = malloc(99000);
    AcquireSRWLockExclusive(&g.mu);
    for (size_t i = 0; path && plain && i < s->slots; i++) {
        if (!memcmp(&s->ids[i], &none, 16)) continue;
        FILE_ID_DESCRIPTOR which = { .dwSize = sizeof which };
        uint64_t high;
        memcpy(&high, s->ids[i].Identifier + 8, 8);
        if (high) { which.Type = ExtendedFileIdType; which.ExtendedFileId = s->ids[i]; } else { which.Type = FileIdType; memcpy(&which.FileId, &s->ids[i], 8); }
        ReleaseSRWLockExclusive(&g.mu);
        HANDLE f = OpenFileById(g.drive, &which, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, FILE_FLAG_BACKUP_SEMANTICS);
        DWORD n = f == INVALID_HANDLE_VALUE ? 0 : GetFinalPathNameByHandleW(f, path, 33000, VOLUME_NAME_DOS);
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        size_t len = n && n < 33000 ? win_plain(path, n, plain, 99000) : 0;
        AcquireSRWLockExclusive(&g.mu);
        if (len) put((uint64_t)last, 0, plain, (uint32_t)len);
    }
    // Even if nothing here matters, this is how far it's been read.
    put((uint64_t)last, SO_FAR, NULL, 0);
    ReleaseSRWLockExclusive(&g.mu);
    WakeAllConditionVariable(&g.news);
    free(path);
    free(plain);
    if (s->slots) memset(s->ids, 0, s->slots * sizeof *s->ids);
    s->count = 0;
}

static DWORD WINAPI follow(void *none) {
    (void)none;
    enum { ROOM = 1 << 20 };
    uint8_t *raw = malloc(ROOM);
    Set set = { 0 };
    USN at = g.from, was = 0;
    USN_JOURNAL_DATA_V0 j;
    bool caught_up = false;
    USN goal = journal_of(g.drive, &j) ? j.NextUsn : at;
    OVERLAPPED o = { .hEvent = CreateEventW(NULL, TRUE, FALSE, NULL) };
    while (raw && o.hEvent) {
        if (!caught_up && at >= goal) {
            if (set.count) tell_folders(&set, at);
            tell((uint64_t)at, DONE, NULL, 0);
            caught_up = true;
        }
        READ_USN_JOURNAL_DATA_V1 ask = { .StartUsn = at, .ReasonMask = CARE, .BytesToWaitFor = caught_up ? 1 : 0, .UsnJournalID = g.journal, .MinMajorVersion = 2, .MaxMajorVersion = 3 };
        DWORD n = 0;
        ResetEvent(o.hEvent);
        BOOL ok = DeviceIoControl(g.drive, g.all ? FSCTL_READ_USN_JOURNAL : FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &ask, sizeof ask, raw, ROOM, NULL, &o);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            HANDLE both[2] = { g.end, o.hEvent };
            if (WaitForMultipleObjects(2, both, FALSE, INFINITE) == WAIT_OBJECT_0) { CancelIoEx(g.drive, &o); GetOverlappedResult(g.drive, &o, &n, TRUE); break; }
            ok = TRUE;
        }
        if (ok) ok = GetOverlappedResult(g.drive, &o, &n, TRUE);
        if (!ok || n < sizeof(USN)) {
            // Its start was cut off, or it was deleted and made again.
            tell((uint64_t)at, RESET, NULL, 0);
            if (!state_of(L'\0', &j) && !journal_of(g.drive, &j)) break;
            g.journal = j.UsnJournalID;
            at = j.NextUsn;
            goal = at;
            continue;
        }
        was = at;
        memcpy(&at, raw, sizeof at);
        for (size_t p = sizeof(USN); p + sizeof(USN_RECORD_COMMON_HEADER) <= n;) {
            const USN_RECORD_COMMON_HEADER *h = (const void *)(raw + p);
            if (!h->RecordLength) break;
            FILE_ID_128 up = { 0 };
            if (h->MajorVersion == 2) memcpy(&up, &((const USN_RECORD_V2 *)h)->ParentFileReferenceNumber, 8);
            else if (h->MajorVersion == 3) up = ((const USN_RECORD_V3 *)h)->ParentFileReferenceNumber;
            if (h->MajorVersion == 2 || h->MajorVersion == 3) add(&set, up);
            p += h->RecordLength;
        }
        if (!caught_up) { if (at == was) { goal = at; } continue; }
        // What comes in the next moment is told together, so a busy folder is listed once.
        if (WaitForSingleObject(g.end, (DWORD)g.latency) == WAIT_OBJECT_0) break;
        for (int i = 0; i < 64; i++) {
            READ_USN_JOURNAL_DATA_V1 more = ask;
            more.StartUsn = at;
            more.BytesToWaitFor = 0;
            ResetEvent(o.hEvent);
            ok = DeviceIoControl(g.drive, g.all ? FSCTL_READ_USN_JOURNAL : FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &more, sizeof more, raw, ROOM, NULL, &o) || GetLastError() == ERROR_IO_PENDING;
            if (!ok || !GetOverlappedResult(g.drive, &o, &n, TRUE) || n <= sizeof(USN)) { if (ok && n == sizeof(USN)) memcpy(&at, raw, sizeof at); break; }
            memcpy(&at, raw, sizeof at);
            for (size_t p = sizeof(USN); p + sizeof(USN_RECORD_COMMON_HEADER) <= n;) {
                const USN_RECORD_COMMON_HEADER *h = (const void *)(raw + p);
                if (!h->RecordLength) break;
                FILE_ID_128 up = { 0 };
                if (h->MajorVersion == 2) memcpy(&up, &((const USN_RECORD_V2 *)h)->ParentFileReferenceNumber, 8);
                else if (h->MajorVersion == 3) up = ((const USN_RECORD_V3 *)h)->ParentFileReferenceNumber;
                if (h->MajorVersion == 2 || h->MajorVersion == 3) add(&set, up);
                p += h->RecordLength;
            }
        }
        if (set.count) tell_folders(&set, at);
    }
    if (o.hEvent) CloseHandle(o.hEvent);
    free(raw);
    free(set.ids);
    return 0;
}

uint64_t bloodwork_events_start(const uint8_t *path, size_t len, uint64_t since, uint64_t latency_ms) {
    if (g.thread) return 0;
    const wchar_t letter = letter_of(path, len);
    USN_JOURNAL_DATA_V0 j;
    if (!letter) return 0;
    g.all = true;
    g.drive = open_drive(letter, GENERIC_READ, FILE_FLAG_OVERLAPPED);
    if (g.drive == INVALID_HANDLE_VALUE) { g.all = false; g.drive = open_drive(letter, FILE_TRAVERSE, FILE_FLAG_OVERLAPPED | FILE_FLAG_BACKUP_SEMANTICS); }
    if (g.drive == INVALID_HANDLE_VALUE) return 0;
    if (!journal_of(g.drive, &j)) { CloseHandle(g.drive); return 0; }
    g.journal = j.UsnJournalID;
    g.latency = latency_ms;
    g.from = since ? (USN)since : j.NextUsn;
    // What it no longer knows can't be told.
    if (g.from < j.FirstUsn || g.from > j.NextUsn) { tell((uint64_t)j.NextUsn, RESET, NULL, 0); g.from = j.NextUsn; }
    g.end = CreateEventW(NULL, TRUE, FALSE, NULL);
    g.thread = CreateThread(NULL, 0, follow, NULL, 0, NULL);
    return g.thread != NULL;
}

void bloodwork_events_stop(void) {
    if (!g.thread) return;
    SetEvent(g.end);
    WaitForSingleObject(g.thread, INFINITE);
    CloseHandle(g.thread);
    CloseHandle(g.end);
    CloseHandle(g.drive);
    g.thread = NULL;
    AcquireSRWLockExclusive(&g.mu);
    g.len = 0;
    g.overflow = false;
    ReleaseSRWLockExclusive(&g.mu);
}

uint64_t bloodwork_events_take(uint8_t *out, size_t cap) {
    AcquireSRWLockExclusive(&g.mu);
    g.poked = false;
    size_t n = 0;
    if (g.overflow) { g.len = 0; g.overflow = false; n = SIZE_MAX; }
    else {
        while (n + 16u <= g.len) {
            uint32_t len;
            memcpy(&len, g.buf + n + 12, 4);
            if (n + 16u + len > cap) break;
            n += 16u + len;
        }
        if (n) { memcpy(out, g.buf, n); memmove(g.buf, g.buf + n, g.len - n); g.len -= n; }
    }
    ReleaseSRWLockExclusive(&g.mu);
    return n;
}

static wchar_t g_letter;
uint64_t bloodwork_events_log_id(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    USN_JOURNAL_DATA_V0 j;
    g_letter = letter_of(path, len);
    if (cap < 16 || !state_of(g_letter, &j)) return 0;
    const uint64_t which = (uint64_t)g_letter;
    memcpy(out, &j.UsnJournalID, 8);
    memcpy(out + 8, &which, 8);
    return 1;
}

// The drive's table is read as it is on the drive, and what was changed just now is still on its way there.
// So this is a little while ago: what's in the journal from there on is looked at once more.
uint64_t bloodwork_events_now(void) {
    USN_JOURNAL_DATA_V0 j;
    if (!state_of(g_letter, &j)) return 0;
    enum { BACK = 1 << 20 };
    // Records never cross a page, so one begins there.
    USN at = (j.NextUsn - BACK) & ~4095ll;
    return (uint64_t)(at > j.FirstUsn ? at : j.FirstUsn);
}

void bloodwork_events_wait(uint64_t ms) {
    AcquireSRWLockExclusive(&g.mu);
    const uint64_t until = GetTickCount64() + ms;
    while (!g.len && !g.poked && !g.overflow) {
        const uint64_t now = GetTickCount64();
        if (now >= until || !SleepConditionVariableSRW(&g.news, &g.mu, (DWORD)(until - now < 3600000 ? until - now : 3600000), 0)) break;
    }
    ReleaseSRWLockExclusive(&g.mu);
}

void bloodwork_events_poke(void) {
    AcquireSRWLockExclusive(&g.mu);
    g.poked = true;
    ReleaseSRWLockExclusive(&g.mu);
    WakeAllConditionVariable(&g.news);
}

// Mostly the map has the whole drive here, so there's little beside it. That's read as it's needed.
uint64_t bloodwork_beside_watch(const uint8_t *lines, size_t len) { (void)lines; (void)len; return 0; }
uint64_t bloodwork_beside_take(uint8_t *out, size_t cap, uint64_t all) { (void)out; (void)cap; (void)all; return 0; }

// For tasks that wait to be asked for something. A nudge that comes early isn't lost.
#define BELL(wait, ring) \
    static struct { SRWLOCK mu; CONDITION_VARIABLE rung; bool on; } g_##wait = { SRWLOCK_INIT, CONDITION_VARIABLE_INIT, false }; \
    void bloodwork_##wait(void) { AcquireSRWLockExclusive(&g_##wait.mu); while (!g_##wait.on) SleepConditionVariableSRW(&g_##wait.rung, &g_##wait.mu, INFINITE, 0); g_##wait.on = false; ReleaseSRWLockExclusive(&g_##wait.mu); } \
    void bloodwork_##ring(void) { AcquireSRWLockExclusive(&g_##wait.mu); g_##wait.on = true; ReleaseSRWLockExclusive(&g_##wait.mu); WakeConditionVariable(&g_##wait.rung); }
BELL(nap, nudge)
BELL(doze, rouse)
BELL(linger, stir)
