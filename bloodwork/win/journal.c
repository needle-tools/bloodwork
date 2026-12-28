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
} g = { .mu = SRWLOCK_INIT, .news = CONDITION_VARIABLE_INIT };

// One per drive that's followed. Its number is in the highest byte of the flags of what it tells.
#define LANES 26
typedef struct {
    HANDLE drive, thread, end;
    bool all;           // may read everything, as an administrator
    USN from;
    DWORDLONG journal;
    uint64_t latency;
    uint32_t mark;
} Lane;
static Lane g_lanes[LANES];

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

// Says whether there was room.
static bool put_in(uint8_t **buf, size_t *len, size_t *cap, uint64_t id, uint32_t flags, const uint8_t *path, uint32_t n) {
    const size_t need = *len + 16u + n;
    if (need > BUFFER_MAX) return false;
    if (need > *cap) {
        size_t more = *cap ? *cap * 2 : 65536;
        while (more < need) more *= 2;
        uint8_t *grown = realloc(*buf, more);
        if (!grown) return false;
        *buf = grown;
        *cap = more;
    }
    uint8_t *const at = *buf + *len;
    memcpy(at, &id, 8);
    memcpy(at + 8, &flags, 4);
    memcpy(at + 12, &n, 4);
    if (n) memcpy(at + 16, path, n);
    *len = need;
    return true;
}

static void put(uint64_t id, uint32_t flags, const uint8_t *path, uint32_t n) { if (!put_in(&g.buf, &g.len, &g.cap, id, flags, path, n)) g.overflow = true; }

// Moves whole records into 'out', and returns their bytes.
static size_t take_from(uint8_t *buf, size_t *left, uint8_t *out, size_t cap) {
    size_t n = 0;
    while (n + 16u <= *left) {
        uint32_t len;
        memcpy(&len, buf + n + 12, 4);
        if (n + 16u + len > cap) break;
        n += 16u + len;
    }
    if (n) { memcpy(out, buf, n); memmove(buf, buf + n, *left - n); *left -= n; }
    return n;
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

// Notes the folders of the changes in what was read.
static void collect(Set *s, const uint8_t *raw, DWORD n) {
    for (size_t p = sizeof(USN); p + sizeof(USN_RECORD_COMMON_HEADER) <= n;) {
        const USN_RECORD_COMMON_HEADER *h = (const void *)(raw + p);
        if (!h->RecordLength) break;
        FILE_ID_128 up = { 0 };
        if (h->MajorVersion == 2) memcpy(&up, &((const USN_RECORD_V2 *)h)->ParentFileReferenceNumber, 8);
        else if (h->MajorVersion == 3) up = ((const USN_RECORD_V3 *)h)->ParentFileReferenceNumber;
        if (h->MajorVersion == 2 || h->MajorVersion == 3) add(s, up);
        p += h->RecordLength;
    }
}

// Where a folder is now, or 0 when it's gone.
static size_t place_of(HANDLE drive, FILE_ID_128 id, wchar_t path[33000], uint8_t plain[99000]) {
    FILE_ID_DESCRIPTOR which = { .dwSize = sizeof which };
    uint64_t high;
    memcpy(&high, id.Identifier + 8, 8);
    if (high) { which.Type = ExtendedFileIdType; which.ExtendedFileId = id; } else { which.Type = FileIdType; memcpy(&which.FileId, &id, 8); }
    HANDLE f = OpenFileById(drive, &which, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, FILE_FLAG_BACKUP_SEMANTICS);
    if (f == INVALID_HANDLE_VALUE) return 0;
    const DWORD n = GetFinalPathNameByHandleW(f, path, 33000, VOLUME_NAME_DOS);
    CloseHandle(f);
    return n && n < 33000 ? win_plain(path, n, plain, 99000) : 0;
}

// Says where the folders are now. One that's gone needs no word: its parent changed as well.
static void tell_folders(const Lane *l, Set *s, USN last) {
    static const FILE_ID_128 none;
    wchar_t *path = malloc(33000 * 2);
    uint8_t *plain = malloc(99000);
    AcquireSRWLockExclusive(&g.mu);
    for (size_t i = 0; path && plain && i < s->slots; i++) {
        if (!memcmp(&s->ids[i], &none, 16)) continue;
        ReleaseSRWLockExclusive(&g.mu);
        const size_t len = place_of(l->drive, s->ids[i], path, plain);
        AcquireSRWLockExclusive(&g.mu);
        if (len) put((uint64_t)last, l->mark, plain, (uint32_t)len);
    }
    // Even if nothing here matters, this is how far it's been read.
    put((uint64_t)last, SO_FAR | l->mark, NULL, 0);
    ReleaseSRWLockExclusive(&g.mu);
    WakeAllConditionVariable(&g.news);
    free(path);
    free(plain);
    if (s->slots) memset(s->ids, 0, s->slots * sizeof *s->ids);
    s->count = 0;
}

static DWORD WINAPI follow(void *which) {
    Lane *const l = which;
    enum { ROOM = 1 << 20 };
    uint8_t *raw = malloc(ROOM);
    Set set = { 0 };
    USN at = l->from, was = 0;
    USN_JOURNAL_DATA_V0 j;
    bool caught_up = false;
    USN goal = journal_of(l->drive, &j) ? j.NextUsn : at;
    OVERLAPPED o = { .hEvent = CreateEventW(NULL, TRUE, FALSE, NULL) };
    while (raw && o.hEvent) {
        if (!caught_up && at >= goal) {
            if (set.count) tell_folders(l, &set, at);
            tell((uint64_t)at, DONE | l->mark, NULL, 0);
            caught_up = true;
        }
        READ_USN_JOURNAL_DATA_V1 ask = { .StartUsn = at, .ReasonMask = CARE, .BytesToWaitFor = caught_up ? 1 : 0, .UsnJournalID = l->journal, .MinMajorVersion = 2, .MaxMajorVersion = 3 };
        DWORD n = 0;
        ResetEvent(o.hEvent);
        BOOL ok = DeviceIoControl(l->drive, l->all ? FSCTL_READ_USN_JOURNAL : FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &ask, sizeof ask, raw, ROOM, NULL, &o);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            HANDLE both[2] = { l->end, o.hEvent };
            if (WaitForMultipleObjects(2, both, FALSE, INFINITE) == WAIT_OBJECT_0) { CancelIoEx(l->drive, &o); GetOverlappedResult(l->drive, &o, &n, TRUE); break; }
            ok = TRUE;
        }
        if (ok) ok = GetOverlappedResult(l->drive, &o, &n, TRUE);
        if (!ok || n < sizeof(USN)) {
            // Its start was cut off, or it was deleted and made again.
            tell((uint64_t)at, RESET | l->mark, NULL, 0);
            if (!state_of(L'\0', &j) && !journal_of(l->drive, &j)) break;
            l->journal = j.UsnJournalID;
            at = j.NextUsn;
            goal = at;
            continue;
        }
        was = at;
        memcpy(&at, raw, sizeof at);
        collect(&set, raw, n);
        if (!caught_up) { if (at == was) { goal = at; } continue; }
        // What comes in the next moment is told together, so a busy folder is listed once.
        if (WaitForSingleObject(l->end, (DWORD)l->latency) == WAIT_OBJECT_0) break;
        for (int i = 0; i < 64; i++) {
            READ_USN_JOURNAL_DATA_V1 more = ask;
            more.StartUsn = at;
            more.BytesToWaitFor = 0;
            ResetEvent(o.hEvent);
            ok = DeviceIoControl(l->drive, l->all ? FSCTL_READ_USN_JOURNAL : FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &more, sizeof more, raw, ROOM, NULL, &o) || GetLastError() == ERROR_IO_PENDING;
            if (!ok || !GetOverlappedResult(l->drive, &o, &n, TRUE) || n <= sizeof(USN)) { if (ok && n == sizeof(USN)) memcpy(&at, raw, sizeof at); break; }
            memcpy(&at, raw, sizeof at);
            collect(&set, raw, n);
        }
        if (set.count) tell_folders(l, &set, at);
    }
    if (o.hEvent) CloseHandle(o.hEvent);
    free(raw);
    free(set.ids);
    return 0;
}

static bool open_lane(Lane *l, wchar_t letter, USN_JOURNAL_DATA_V0 *j) {
    l->all = true;
    l->drive = open_drive(letter, GENERIC_READ, FILE_FLAG_OVERLAPPED);
    if (l->drive == INVALID_HANDLE_VALUE) { l->all = false; l->drive = open_drive(letter, FILE_TRAVERSE, FILE_FLAG_OVERLAPPED | FILE_FLAG_BACKUP_SEMANTICS); }
    if (l->drive == INVALID_HANDLE_VALUE) return false;
    if (journal_of(l->drive, j)) return true;
    CloseHandle(l->drive);
    return false;
}

uint64_t bloodwork_events_start_lane(uint64_t lane, const uint8_t *path, size_t len, uint64_t since, uint64_t latency_ms) {
    if (lane >= LANES || g_lanes[lane].thread) return 0;
    Lane *const l = &g_lanes[lane];
    l->mark = (uint32_t)lane << 24;
    const wchar_t letter = letter_of(path, len);
    USN_JOURNAL_DATA_V0 j;
    if (!letter) return 0;
    if (!open_lane(l, letter, &j)) return 0;
    l->journal = j.UsnJournalID;
    l->latency = latency_ms;
    l->from = since ? (USN)since : j.NextUsn;
    // What it no longer knows can't be told.
    if (l->from < j.FirstUsn || l->from > j.NextUsn) { tell((uint64_t)j.NextUsn, RESET | l->mark, NULL, 0); l->from = j.NextUsn; }
    l->end = CreateEventW(NULL, TRUE, FALSE, NULL);
    l->thread = CreateThread(NULL, 0, follow, l, 0, NULL);
    return l->thread != NULL;
}

uint64_t bloodwork_events_start(const uint8_t *path, size_t len, uint64_t since, uint64_t latency_ms) {
    return bloodwork_events_start_lane(0, path, len, since, latency_ms);
}

void bloodwork_events_stop_lane(uint64_t lane) {
    if (lane >= LANES || !g_lanes[lane].thread) return;
    Lane *const l = &g_lanes[lane];
    SetEvent(l->end);
    WaitForSingleObject(l->thread, INFINITE);
    CloseHandle(l->thread);
    CloseHandle(l->end);
    CloseHandle(l->drive);
    l->thread = NULL;
}

uint64_t bloodwork_events_resume_lane(uint64_t lane, const uint8_t *path, size_t len, uint64_t since, uint64_t latency_ms) {
    bloodwork_events_stop_lane(lane);
    return bloodwork_events_start_lane(lane, path, len, since, latency_ms);
}

void bloodwork_events_stop(void) {
    for (uint64_t i = 0; i < LANES; i++) bloodwork_events_stop_lane(i);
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
        n = take_from(g.buf, &g.len, out, cap);
    }
    ReleaseSRWLockExclusive(&g.mu);
    return n;
}

uint64_t bloodwork_events_log_id(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    USN_JOURNAL_DATA_V0 j;
    const wchar_t letter = letter_of(path, len);
    if (cap < 16 || !state_of(letter, &j)) return 0;
    const uint64_t which = (uint64_t)letter;
    memcpy(out, &j.UsnJournalID, 8);
    memcpy(out + 8, &which, 8);
    return 1;
}

// The drive's table is read as it is on the drive, and what was changed just now is still on its way there.
// So this is a little while ago: what's in the journal from there on is looked at once more.
static uint64_t now_of(wchar_t letter) {
    USN_JOURNAL_DATA_V0 j;
    if (!state_of(letter, &j)) return 0;
    enum { BACK = 1 << 20 };
    // Records never cross a page, so one begins there.
    USN at = (j.NextUsn - BACK) & ~4095ll;
    return (uint64_t)(at > j.FirstUsn ? at : j.FirstUsn);
}
uint64_t bloodwork_events_now_at(const uint8_t *path, size_t len) { return now_of(letter_of(path, len)); }

void bloodwork_events_wait(uint64_t ms) {
    AcquireSRWLockExclusive(&g.mu);
    const uint64_t until = GetTickCount64() + ms;
    while (!g.len && !g.poked && !g.overflow) {
        const uint64_t now = GetTickCount64();
        if (now >= until || !SleepConditionVariableSRW(&g.news, &g.mu, (DWORD)(until - now < 3600000 ? until - now : 3600000), 0)) break;
    }
    ReleaseSRWLockExclusive(&g.mu);
}

static volatile LONG64 g_rings;
void bloodwork_ring(void) { InterlockedIncrement64(&g_rings); }
uint64_t bloodwork_rings(void) { return (uint64_t)InterlockedCompareExchange64(&g_rings, 0, 0); }
uint8_t bloodwork_tight(void) { return 0; }

void bloodwork_events_poke(void) {
    bloodwork_ring();
    AcquireSRWLockExclusive(&g.mu);
    g.poked = true;
    ReleaseSRWLockExclusive(&g.mu);
    WakeAllConditionVariable(&g.news);
}

// The places beside the folder of the map. The journal keeps what changed until someone asks, so nothing
// has to listen: each time it's read from where it was left. Only the thread that looks around does this.
typedef struct { uint8_t *real, *given; size_t real_len, given_len; } Spot;
typedef struct { Lane lane; bool open, fresh; USN at, from; } Side;
static struct {
    Side sides[26];     // one per drive
    Spot *spots;
    size_t count;
    uint8_t *buf;
    size_t len, cap;
} b;

static Side *side_of(const uint8_t *path, size_t len) {
    const wchar_t c = letter_of(path, len) & ~32;
    return c >= 'A' && c <= 'Z' ? &b.sides[c - 'A'] : NULL;
}

void bloodwork_beside_from(const uint8_t *path, size_t len, uint64_t since) {
    Side *s = side_of(path, len);
    if (s && !s->open && (!s->from || (USN)since < s->from)) s->from = (USN)since;
}
uint64_t bloodwork_beside_at(const uint8_t *path, size_t len) { const Side *s = side_of(path, len); return s ? (uint64_t)s->at : 0; }

// How the drive calls a folder, whose given name may be a short one or written another way.
static size_t real_of(const uint8_t *given, size_t len, uint8_t plain[99000]) {
    wchar_t *path = malloc(33000 * 2);
    size_t n = 0;
    const int wide = path ? MultiByteToWideChar(CP_UTF8, 0, (const char *)given, (int)len, path, 32000) : 0;
    if (wide > 0) {
        path[wide] = 0;
        HANDLE f = CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            const DWORD got = GetFinalPathNameByHandleW(f, path, 33000, VOLUME_NAME_DOS);
            CloseHandle(f);
            if (got && got < 33000) n = win_plain(path, got, plain, 99000);
        }
    }
    free(path);
    return n;
}

// 1 when every one of these folders, one per line, is on a drive that writes down what changes.
uint64_t bloodwork_beside_watch(const uint8_t *lines, size_t len) {
    for (size_t i = 0; i < b.count; i++) { free(b.spots[i].real); free(b.spots[i].given); }
    b.count = 0;
    bool used[26] = { 0 }, fine = len > 0;
    uint8_t *plain = malloc(99000);
    for (size_t i = 0; plain && fine && i < len;) {
        size_t end = i;
        while (end < len && lines[end] != '\n') end++;
        const size_t n = real_of(lines + i, end - i, plain);
        // One that isn't there has nothing to tell.
        if (n) {
            Side *s = side_of(plain, n);
            Spot *more = realloc(b.spots, (b.count + 1) * sizeof *more);
            if (more) b.spots = more;
            Spot p = { malloc(n), malloc(end - i), n, end - i };
            USN_JOURNAL_DATA_V0 j;
            // A folder that's really on another drive counts there, and nobody would ask for that.
            if (!s || !more || !p.real || !p.given || s != side_of(lines + i, end - i) || (!s->open && !open_lane(&s->lane, (wchar_t)plain[0], &j))) { free(p.real); free(p.given); fine = false; break; }
            memcpy(p.real, plain, n);
            memcpy(p.given, lines + i, end - i);
            b.spots[b.count++] = p;
            if (!s->open) {
                s->open = true;
                s->lane.journal = j.UsnJournalID;
                s->at = s->from ? s->from : (USN)now_of((wchar_t)plain[0]);
                s->fresh = s->from != 0;
                s->from = 0;
            }
            used[s - b.sides] = true;
        }
        i = end + 1;
    }
    free(plain);
    for (int i = 0; i < 26; i++) if (b.sides[i].open && (!fine || !used[i])) { CloseHandle(b.sides[i].lane.drive); b.sides[i] = (Side){ 0 }; }
    for (int i = 0; i < 26; i++) b.sides[i].from = 0;
    if (!fine) b.len = 0;
    return fine && b.count;
}

static bool tell_beside(USN at, uint32_t flags, const uint8_t *path, size_t n) { return put_in(&b.buf, &b.len, &b.cap, (uint64_t)at, flags, path, (uint32_t)n); }

// Reads what was written down since the last time. False when it's too much to tell.
static bool read_side(Side *s, wchar_t letter) {
    enum { ROOM = 1 << 20, ALL_OF_IT = 1 };
    const uint8_t drive[2] = { (uint8_t)letter, ':' };
    USN_JOURNAL_DATA_V0 j;
    bool fine = true;
    if (!journal_of(s->lane.drive, &j)) return true;
    if (j.UsnJournalID != s->lane.journal || s->at < j.FirstUsn || s->at > j.NextUsn) {
        // What it no longer knows can't be told, so all of the drive's places are read again.
        s->lane.journal = j.UsnJournalID;
        s->at = j.NextUsn;
        fine = tell_beside(s->at, ALL_OF_IT, drive, 2);
    }
    uint8_t *raw = malloc(ROOM), *plain = malloc(99000);
    wchar_t *path = malloc(33000 * 2);
    OVERLAPPED o = { .hEvent = CreateEventW(NULL, TRUE, FALSE, NULL) };
    Set set = { 0 };
    while (raw && o.hEvent && s->at < j.NextUsn) {
        READ_USN_JOURNAL_DATA_V1 ask = { .StartUsn = s->at, .ReasonMask = CARE, .UsnJournalID = s->lane.journal, .MinMajorVersion = 2, .MaxMajorVersion = 3 };
        DWORD n = 0;
        ResetEvent(o.hEvent);
        const bool begun = DeviceIoControl(s->lane.drive, s->lane.all ? FSCTL_READ_USN_JOURNAL : FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &ask, sizeof ask, raw, ROOM, NULL, &o) || GetLastError() == ERROR_IO_PENDING;
        if (!begun || !GetOverlappedResult(s->lane.drive, &o, &n, TRUE) || n < sizeof(USN)) {
            s->at = j.NextUsn;
            fine = fine && tell_beside(s->at, ALL_OF_IT, drive, 2);
            break;
        }
        USN next;
        memcpy(&next, raw, sizeof next);
        collect(&set, raw, n);
        if (next <= s->at) break;
        s->at = next;
    }
    static const FILE_ID_128 none;
    for (size_t i = 0; path && plain && i < set.slots; i++) {
        if (!memcmp(&set.ids[i], &none, 16)) continue;
        const size_t n = place_of(s->lane.drive, set.ids[i], path, plain);
        for (size_t k = 0; n && k < b.count; k++) {
            const Spot *p = &b.spots[k];
            if (n < p->real_len || memcmp(plain, p->real, p->real_len) || (n > p->real_len && plain[p->real_len] != '/')) continue;
            const size_t rest = n - p->real_len;
            uint8_t *name = malloc(p->given_len + rest + 1);
            if (!name) { fine = false; break; }
            memcpy(name, p->given, p->given_len);
            memcpy(name + p->given_len, plain + p->real_len, rest);
            fine = fine && tell_beside(s->at, 0, name, p->given_len + rest);
            free(name);
        }
    }
    fine = fine && raw && plain && path && o.hEvent;
    if (o.hEvent) CloseHandle(o.hEvent);
    free(raw);
    free(plain);
    free(path);
    free(set.ids);
    return fine;
}

// As `bloodwork_events_take`. Without `all` nobody waits for it, and it's only read before the journal forgets.
uint64_t bloodwork_beside_take(uint8_t *out, size_t cap, uint64_t all) {
    enum { MUCH = 8 << 20 };
    static bool done;
    if (!b.len && !done) {
        bool fine = true, first = false;
        for (int i = 0; i < 26; i++) {
            Side *s = &b.sides[i];
            USN_JOURNAL_DATA_V0 j;
            if (!s->open || (!all && !s->fresh && journal_of(s->lane.drive, &j) && j.NextUsn - s->at < MUCH && s->at >= j.FirstUsn)) continue;
            first = first || s->fresh;
            s->fresh = false;
            fine = read_side(s, (wchar_t)('A' + i)) && fine;
        }
        if (first) fine = tell_beside(0, DONE, NULL, 0) && fine;
        if (!fine) { b.len = 0; done = true; return UINT64_MAX; }
    }
    const size_t n = take_from(b.buf, &b.len, out, cap);
    // Whoever asks goes on until there's nothing, and then what's new by then can wait.
    done = n > 0;
    return n;
}

// For tasks that wait to be asked for something. A nudge that comes early isn't lost.
#define BELL(wait, ring) \
    static struct { SRWLOCK mu; CONDITION_VARIABLE rung; bool on; } g_##wait = { SRWLOCK_INIT, CONDITION_VARIABLE_INIT, false }; \
    void bloodwork_##wait(void) { AcquireSRWLockExclusive(&g_##wait.mu); while (!g_##wait.on) SleepConditionVariableSRW(&g_##wait.rung, &g_##wait.mu, INFINITE, 0); g_##wait.on = false; ReleaseSRWLockExclusive(&g_##wait.mu); } \
    void bloodwork_##ring(void) { AcquireSRWLockExclusive(&g_##wait.mu); g_##wait.on = true; ReleaseSRWLockExclusive(&g_##wait.mu); WakeConditionVariable(&g_##wait.rung); }
BELL(nap, nudge)
BELL(doze, rouse)
BELL(linger, stir)
BELL(await, beckon)
BELL(await_site, want_site)
