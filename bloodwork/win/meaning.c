// What native/meaning.c is on the Mac: starts `meaning` when somebody asks what texts are about, keeps it
// for a minute, and downloads its model with the curl that comes with Windows.
#include "win.h"
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static SRWLOCK turn = SRWLOCK_INIT;
static wchar_t *program, *model;
static HANDLE child, to, from;
static uint32_t dim;
static uint64_t used;

// Both lines of 'raw' as paths. False when there aren't two.
static bool two(const uint8_t *raw, uint64_t n, wchar_t **a, wchar_t **b) {
    const uint8_t *cut = memchr(raw, '\n', n);
    if (!cut) return false;
    *a = win_path(raw, (size_t)(cut - raw));
    *b = win_path(cut + 1, (size_t)(raw + n - cut - 1));
    if (*a && *b) return true;
    free(*a); free(*b);
    *a = *b = NULL;
    return false;
}

uint64_t bloodwork_meaning_at(const uint8_t *raw, uint64_t n) {
    wchar_t *a, *b;
    if (!two(raw, n, &a, &b)) return 0;
    AcquireSRWLockExclusive(&turn);
    free(program); free(model);
    program = a; model = b;
    bool there = GetFileAttributesW(program) != INVALID_FILE_ATTRIBUTES && GetFileAttributesW(model) != INVALID_FILE_ATTRIBUTES;
    ReleaseSRWLockExclusive(&turn);
    return there;
}

static void let_go(void) {
    if (!child) return;
    CloseHandle(to);
    CloseHandle(from);
    TerminateProcess(child, 0);
    CloseHandle(child);
    child = to = from = NULL;
}

static bool put(const void *raw, size_t n) { for (const char *p = raw; n;) { DWORD k; if (!WriteFile(to, p, n > 1 << 30 ? 1 << 30 : (DWORD)n, &k, NULL) || !k) return false; p += k; n -= k; } return true; }
static bool get(void *raw, size_t n) { for (char *p = raw; n;) { DWORD k; if (!ReadFile(from, p, n > 1 << 30 ? 1 << 30 : (DWORD)n, &k, NULL) || !k) return false; p += k; n -= k; } return true; }

// Starts a program without a window. It gets only the handles that are meant for it.
static HANDLE launch(wchar_t *line, HANDLE in, HANDLE out) {
    HANDLE pass[2] = { in, out };
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    STARTUPINFOEXW s = { .StartupInfo = { .cb = sizeof s, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = in, .hStdOutput = out }, .lpAttributeList = malloc(size) };
    PROCESS_INFORMATION p = { 0 };
    if (s.lpAttributeList && InitializeProcThreadAttributeList(s.lpAttributeList, 1, 0, &size)) {
        UpdateProcThreadAttribute(s.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass, in ? sizeof pass : 0, NULL, NULL);
        if (CreateProcessW(NULL, line, NULL, NULL, in != NULL, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &s.StartupInfo, &p)) CloseHandle(p.hThread);
        DeleteProcThreadAttributeList(s.lpAttributeList);
    }
    free(s.lpAttributeList);
    return p.hProcess;
}

static bool start(void) {
    if (child) return true;
    if (!program || !model) return false;
    SECURITY_ATTRIBUTES pass = { sizeof pass, NULL, TRUE };
    HANDLE in = NULL, out = NULL;
    if (!CreatePipe(&in, &to, &pass, 1 << 20)) return false;
    if (!CreatePipe(&from, &out, &pass, 1 << 20)) { CloseHandle(in); CloseHandle(to); return false; }
    SetHandleInformation(to, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(from, HANDLE_FLAG_INHERIT, 0);
    size_t n = wcslen(program) + wcslen(model) + 8;
    wchar_t *line = malloc(n * 2);
    // Programs that aren't made for it don't understand the long form of a path.
    if (line) { swprintf(line, n, L"\"%ls\" \"%ls\"", wcsncmp(program, L"\\\\?\\", 4) ? program : program + 4, wcsncmp(model, L"\\\\?\\", 4) ? model : model + 4); child = launch(line, in, out); }
    free(line);
    CloseHandle(in);
    CloseHandle(out);
    if (!child) { CloseHandle(to); CloseHandle(from); return false; }
    if (!get(&dim, 4) || dim > 4096) { let_go(); return false; }
    return true;
}

static void end_later(void *mine) {
    Sleep(60000);
    AcquireSRWLockExclusive(&turn);
    if (used == (uint64_t)(uintptr_t)mine) let_go();
    ReleaseSRWLockExclusive(&turn);
}

uint64_t bloodwork_meaning(const uint8_t *texts, uint64_t n, uint64_t many, uint8_t *out, uint64_t cap) {
    AcquireSRWLockExclusive(&turn);
    uint32_t now = 0xffffffffu;
    bool fine = start();
    if (fine && many) fine = many * (4 + (uint64_t)dim) <= cap && put(texts, n) && put(&now, 4) && get(out, many * (4 + (uint64_t)dim));
    if (!fine) let_go();
    uint64_t mine = ++used, size = fine ? dim : 0;
    ReleaseSRWLockExclusive(&turn);
    if (fine) win_beside(end_later, (void *)(uintptr_t)mine);
    return size;
}

void bloodwork_meaning_end(void) { AcquireSRWLockExclusive(&turn); let_go(); ReleaseSRWLockExclusive(&turn); }

int64_t bloodwork_fetch(const uint8_t *raw, uint64_t n) {
    const uint8_t *cut = memchr(raw, '\n', n);
    if (!cut || cut - raw >= 600) return 0;
    wchar_t *url = win_wide(raw, (size_t)(cut - raw)), *path = win_wide(cut + 1, (size_t)(raw + n - cut - 1)), system[MAX_PATH];
    size_t room = 900 + (path ? wcslen(path) : 0) + MAX_PATH;
    wchar_t *line = malloc(room * 2);
    HANDLE p = NULL;
    if (url && path && line && GetSystemDirectoryW(system, MAX_PATH)) {
        swprintf(line, room, L"\"%ls\\curl.exe\" -q -fsSL --proto =https --retry 5 -C - -o \"%ls\" \"%ls\"", system, path, url);
        p = launch(line, NULL, NULL);
    }
    free(url); free(path); free(line);
    return (int64_t)(intptr_t)p;
}

int64_t bloodwork_fetched(int64_t handle, uint64_t stop) {
    HANDLE p = (HANDLE)(intptr_t)handle;
    DWORD said = 1;
    if (!p) return 1;
    if (stop) { TerminateProcess(p, 1); WaitForSingleObject(p, 5000); }
    if (WaitForSingleObject(p, 0) == WAIT_TIMEOUT) return -1;
    GetExitCodeProcess(p, &said);
    CloseHandle(p);
    return stop ? 1 : (int64_t)said;
}

uint64_t bloodwork_is_file(const uint8_t *raw, uint64_t n) {
    const uint8_t *cut = memchr(raw, '\n', n);
    if (!cut || raw + n - cut - 1 != 64) return 0;
    wchar_t *path = win_path(raw, (size_t)(cut - raw));
    HANDLE f = path ? CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL) : INVALID_HANDLE_VALUE;
    free(path);
    if (f == INVALID_HANDLE_VALUE) return 0;
    BCRYPT_HASH_HANDLE h = NULL;
    uint8_t *piece = malloc(1 << 20), sum[32];
    bool ok = piece && BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, NULL, 0, NULL, 0, 0) >= 0;
    for (DWORD k; ok && (ok = ReadFile(f, piece, 1 << 20, &k, NULL)) && k;) ok = BCryptHashData(h, piece, k, 0) >= 0;
    ok = ok && BCryptFinishHash(h, sum, 32, 0) >= 0;
    if (h) BCryptDestroyHash(h);
    free(piece);
    CloseHandle(f);
    char hex[65] = { 0 };
    for (int i = 0; ok && i < 32; i++) snprintf(hex + i * 2, 3, "%02x", sum[i]);
    return ok && !memcmp(hex, cut + 1, 64);
}
