// Lists folders, and says a few other things about files.
#include "win.h"
#include <stdlib.h>
#include <winioctl.h>

enum { SHARE = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, ROOM = 1 << 16 };

// With administrator rights, Windows lets a backup read every folder, whoever it belongs to. That has to be asked for.
static void ask_for_all(void) {
    static LONG asked;
    if (InterlockedExchange(&asked, 1)) return;
    HANDLE mine;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &mine)) return;
    TOKEN_PRIVILEGES want = { .PrivilegeCount = 1, .Privileges[0].Attributes = SE_PRIVILEGE_ENABLED };
    if (LookupPrivilegeValueW(NULL, L"SeBackupPrivilege", &want.Privileges[0].Luid)) AdjustTokenPrivileges(mine, FALSE, &want, 0, NULL, NULL);
    CloseHandle(mine);
}

typedef struct { HANDLE dir; bool odd, first, done, top; _Alignas(8) uint8_t room[ROOM]; const uint8_t *next; } Listing;

// What's 'odd' has files with several names or streams, which are looked at one by one.
uint64_t bloodwork_folder_open(const uint8_t *path, size_t len, uint64_t odd) {
    ask_for_all();
    // Its files are in no listing, so an empty one would be wrong.
    if (len >= 10 && !memcmp(path + 1, ":/$Extend", 9) && (len == 10 || path[10] == '/')) return 0;
    wchar_t *at = win_path(path, len);
    if (!at) return 0;
    HANDLE dir = CreateFileW(at, FILE_LIST_DIRECTORY, SHARE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    free(at);
    if (dir == INVALID_HANDLE_VALUE) return 0;
    Listing *l = malloc(sizeof *l);
    if (!l) { CloseHandle(dir); return 0; }
    l->dir = dir; l->odd = odd != 0; l->first = true; l->done = false; l->next = NULL;
    wchar_t kind[16];
    l->top = len == 2 && GetVolumeInformationByHandleW(dir, NULL, 0, NULL, NULL, NULL, kind, 16) && !wcscmp(kind, L"NTFS");
    return (uint64_t)(uintptr_t)l;
}

// All that a file takes, and under how many names.
static void look_closely(HANDLE near_it, LARGE_INTEGER id, uint64_t *bytes, uint32_t *links) {
    FILE_ID_DESCRIPTOR which = { .dwSize = sizeof which, .Type = FileIdType, .FileId = id };
    HANDLE f = OpenFileById(near_it, &which, FILE_READ_ATTRIBUTES, SHARE, NULL, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT);
    if (f == INVALID_HANDLE_VALUE) return;
    FILE_STANDARD_INFO plain;
    if (GetFileInformationByHandleEx(f, FileStandardInfo, &plain, sizeof plain)) *links = plain.NumberOfLinks ? plain.NumberOfLinks : 1;
    _Alignas(8) uint8_t room[8192];
    if (GetFileInformationByHandleEx(f, FileStreamInfo, room, sizeof room)) {
        uint64_t sum = 0;
        for (const uint8_t *p = room;;) {
            const FILE_STREAM_INFO *s = (const void *)p;
            // A short stream is part of the file's record.
            const bool own = s->StreamNameLength == 14 && !memcmp(s->StreamName, L"::$DATA", 14);
            if (own || s->StreamAllocationSize.QuadPart >= 4096) sum += (uint64_t)s->StreamAllocationSize.QuadPart;
            if (!s->NextEntryOffset) break;
            p += s->NextEntryOffset;
        }
        *bytes = sum;
    }
    CloseHandle(f);
}

// The next entries: for each its length in this list, 1 for a file or 2 for a folder, how many names it has,
// how long its name is, its bytes, when it changed, and its name. Returns how many bytes that is, 0 at the end, and -1 when it fails.
int64_t bloodwork_folder_next(uint64_t handle, uint8_t *out, size_t cap) {
    Listing *l = (Listing *)(uintptr_t)handle;
    size_t at = 0;
    if (l->top) {
        // What NTFS keeps for itself, as table.blood has it. A listing leaves it out.
        static const uint32_t own[4] = { 40, 2, 1, 7 };
        if (cap < 40) return -1;
        memset(out, 0, 40);
        memcpy(out, own, 16);
        memcpy(out + 32, "$Extend", 7);
        at = 40;
        l->top = false;
    }
    while (!l->done) {
        if (!l->next) {
            BOOL ok = GetFileInformationByHandleEx(l->dir, l->first ? FileIdBothDirectoryRestartInfo : FileIdBothDirectoryInfo, l->room, ROOM);
            l->first = false;
            if (!ok) {
                l->done = true;
                // An empty drive has no files, which isn't a mistake.
                DWORD why = GetLastError();
                return why == ERROR_NO_MORE_FILES || why == ERROR_FILE_NOT_FOUND ? (int64_t)at : -1;
            }
            l->next = l->room;
        }
        const FILE_ID_BOTH_DIR_INFO *e = (const void *)l->next;
        const size_t letters = e->FileNameLength / 2;
        if (at + 32 + letters * 3 + 12 > cap) return (int64_t)at;
        l->next = e->NextEntryOffset ? l->next + e->NextEntryOffset : NULL;
        if (e->FileName[0] == L'.' && (letters == 1 || (letters == 2 && e->FileName[1] == L'.'))) continue;
        const bool dir = e->FileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        // Behind a link is something that's counted where it is. Files kept in a cloud look like links, but aren't.
        if (dir && (e->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(e->EaSize)) continue;
        uint32_t links = 1, kind = dir ? 2 : 1;
        // A folder says its number there.
        uint64_t bytes = dir ? (uint64_t)e->FileId.QuadPart : (uint64_t)e->AllocationSize.QuadPart;
        if (l->odd && !dir) look_closely(l->dir, e->FileId, &bytes, &links);
        const uint32_t n = (uint32_t)win_utf8(e->FileName, letters, out + at + 32, cap - at - 32), all = (32 + n + 7) & ~7u;
        const int64_t changed = win_unix(e->LastWriteTime);
        const uint64_t time = changed < 0 ? 0 : changed > UINT32_MAX ? UINT32_MAX : (uint64_t)changed;
        memcpy(out + at, &all, 4);
        memcpy(out + at + 4, &kind, 4);
        memcpy(out + at + 8, &links, 4);
        memcpy(out + at + 12, &n, 4);
        memcpy(out + at + 16, &bytes, 8);
        memcpy(out + at + 24, &time, 8);
        at += all;
    }
    return (int64_t)at;
}

void bloodwork_folder_close(uint64_t handle) {
    Listing *l = (Listing *)(uintptr_t)handle;
    CloseHandle(l->dir);
    free(l);
}

// The number of the volume a path is on, or 0 when there's nothing.
uint64_t bloodwork_volume_of(const uint8_t *path, size_t len) {
    ask_for_all();
    wchar_t *at = win_path(path, len);
    if (!at) return 0;
    HANDLE f = CreateFileW(at, FILE_READ_ATTRIBUTES, SHARE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(at);
    if (f == INVALID_HANDLE_VALUE) return 0;
    BY_HANDLE_FILE_INFORMATION info;
    uint64_t n = GetFileInformationByHandle(f, &info) ? (uint64_t)info.dwVolumeSerialNumber | 1ull << 32 : 0;
    CloseHandle(f);
    return n;
}

int64_t bloodwork_made(const uint8_t *path, uint64_t len) {
    wchar_t *at = win_path(path, len);
    WIN32_FILE_ATTRIBUTE_DATA d;
    BOOL ok = at && GetFileAttributesExW(at, GetFileExInfoStandard, &d);
    free(at);
    return ok ? win_unix((LARGE_INTEGER){ .LowPart = d.ftCreationTime.dwLowDateTime, .HighPart = (LONG)d.ftCreationTime.dwHighDateTime }) : 0;
}

uint64_t bloodwork_alive(uint64_t pid) {
    HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)pid);
    if (!p) return GetLastError() == ERROR_ACCESS_DENIED;
    bool there = WaitForSingleObject(p, 0) == WAIT_TIMEOUT;
    CloseHandle(p);
    return there;
}

typedef struct { int64_t since, until; uint8_t *out; uint64_t cap, at; bool born, full; int64_t frees; } Walk;

// Goes through a folder. 'whole' sums it up as one, and 'fresh' leaves out what's older in there.
static uint64_t walk(Walk *w, wchar_t *path, size_t n, size_t room, bool whole, bool fresh) {
    if (n + 262 > room) return 0;
    memcpy(path + n, L"\\*", 6);
    WIN32_FIND_DATAW e;
    HANDLE f = FindFirstFileExW(path, FindExInfoBasic, &e, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    uint64_t sum = 0;
    if (f == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!wcscmp(e.cFileName, L".") || !wcscmp(e.cFileName, L"..")) continue;
        const size_t k = wcslen(e.cFileName);
        path[n] = L'\\';
        memcpy(path + n + 1, e.cFileName, (k + 1) * 2);
        const bool dir = e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        if (dir && (e.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(e.dwReserved0)) continue;
        const int64_t made = win_unix((LARGE_INTEGER){ .LowPart = e.ftCreationTime.dwLowDateTime, .HighPart = (LONG)e.ftCreationTime.dwHighDateTime });
        const bool now = made >= w->since && made <= w->until, git = dir && !wcscmp(e.cFileName, L".git");
        uint64_t bytes = 0;
        if (dir) {
            const bool one = !whole && w->born && (now || git);
            bytes = walk(w, path, n + 1 + k, room, whole || one, whole ? fresh : git && !now);
            if (whole || !w->born) { sum += bytes; continue; }
            if (!one || (git && !now && !bytes)) continue;
        } else {
            DWORD high = 0, low = GetCompressedFileSizeW(path, &high);
            bytes = low == INVALID_FILE_SIZE && GetLastError() ? 0 : ((uint64_t)high << 32 | low);
            // A drive gives out space in pieces of 4 KB.
            bytes = (bytes + 4095) & ~4095ull;
            if (whole || !w->born) { if (!fresh || now) sum += bytes; continue; }
            if (!now) continue;
        }
        path[n + 1 + k] = 0;
        uint32_t kind = dir;
        const size_t len = w->at + 24 < w->cap ? win_plain(path, n + 1 + k, w->out + w->at + 24, w->cap - w->at - 24) : 0;
        if (!len) { w->full = true; break; }
        const uint32_t len32 = (uint32_t)len;
        memcpy(w->out + w->at, &bytes, 8);
        memcpy(w->out + w->at + 8, &made, 8);
        memcpy(w->out + w->at + 16, &kind, 4);
        memcpy(w->out + w->at + 20, &len32, 4);
        w->at += 24 + len;
    } while (!w->full && FindNextFileW(f, &e));
    FindClose(f);
    return sum;
}

static uint64_t walk_from(Walk *w, const uint8_t *path, uint64_t len) {
    enum { MOST = 33000 };
    wchar_t *at = win_path(path, len), *room = malloc(MOST * 2);
    uint64_t sum = 0;
    if (at && room && wcslen(at) < MOST) {
        size_t n = wcslen(at);
        while (n && at[n - 1] == L'\\') n--;
        memcpy(room, at, n * 2);
        sum = walk(w, room, n, MOST, false, false);
    }
    free(at);
    free(room);
    return sum;
}

uint64_t bloodwork_born(const uint8_t *path, uint64_t len, int64_t since, int64_t until, uint8_t *out, uint64_t cap) {
    Walk w = { .since = since, .until = until, .out = out, .cap = cap, .born = true };
    walk_from(&w, path, len);
    return w.at;
}

int64_t bloodwork_frees(const uint8_t *path, uint64_t len) { Walk w = { 0 }; return (int64_t)walk_from(&w, path, len); }

// How much fits on the drive, and what's free on it.
uint64_t bloodwork_disk_room(const uint8_t *path, uint64_t len, uint8_t *out, uint64_t room) {
    wchar_t *at = win_path(path, len);
    ULARGE_INTEGER mine, size, free_;
    BOOL ok = at && room >= 16 && GetDiskFreeSpaceExW(at, &mine, &size, &free_);
    free(at);
    if (!ok) return 0;
    memcpy(out, &size, 8);
    memcpy(out + 8, &mine, 8);
    return 1;
}

int64_t bloodwork_free_now(const uint8_t *path, uint64_t len) {
    wchar_t *at = win_path(path, len);
    ULARGE_INTEGER mine;
    BOOL ok = at && GetDiskFreeSpaceExW(at, &mine, NULL, NULL);
    free(at);
    return ok ? (int64_t)mine.QuadPart : -1;
}

// Which programs used the disk isn't known here yet.
uint64_t bloodwork_busiest(const uint8_t *disk, uint64_t len, uint64_t fresh, uint8_t *out, uint64_t cap) { (void)disk; (void)len; (void)fresh; (void)out; (void)cap; return 0; }
