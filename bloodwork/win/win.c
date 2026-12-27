#include "win.h"
#include <wchar.h>
#include <shellapi.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct { void (*what)(void *); void *with; } Job;
static DWORD WINAPI run_job(void *p) { Job j = *(Job *)p; free(p); j.what(j.with); return 0; }

bool win_beside(void (*what)(void *), void *with) {
    Job *j = malloc(sizeof *j);
    if (!j) return false;
    *j = (Job){ what, with };
    HANDLE t = CreateThread(NULL, 0, run_job, j, 0, NULL);
    if (!t) { free(j); return false; }
    CloseHandle(t);
    return true;
}

// Runs `one` for each number below `count`, all at the same time, and waits for them.
typedef struct { void (*one)(void *, size_t); size_t i; } Part;
static DWORD WINAPI run_part(void *p) { Part *a = p; a->one(NULL, a->i); return 0; }
void win_together(void (*one)(void *none, size_t i), size_t count) {
    Part part[32];
    HANDLE t[32];
    DWORD n = 0;
    for (size_t i = 0; i < count; i++) {
        if (n == 32) { one(NULL, i); continue; }
        part[n] = (Part){ one, i };
        t[n] = CreateThread(NULL, 0, run_part, &part[n], 0, NULL);
        if (t[n]) n++; else one(NULL, i);
    }
    if (n) WaitForMultipleObjects(n, t, TRUE, INFINITE);
    for (DWORD i = 0; i < n; i++) CloseHandle(t[i]);
}

uint64_t win_clock(void) {
    static LARGE_INTEGER per;
    LARGE_INTEGER now;
    if (!per.QuadPart) QueryPerformanceFrequency(&per);
    QueryPerformanceCounter(&now);
    return (uint64_t)(now.QuadPart / per.QuadPart) * 1000000000u + (uint64_t)(now.QuadPart % per.QuadPart) * 1000000000u / (uint64_t)per.QuadPart;
}

wchar_t *win_wide(const uint8_t *s, size_t len) {
    wchar_t *out = malloc((len + 1) * sizeof *out);
    if (!out) return NULL;
    size_t n = 0;
    for (size_t i = 0; i < len;) {
        uint32_t c = s[i++];
        int more = c < 0x80 ? 0 : c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
        if (more < 0 || i + (size_t)more > len) { free(out); return NULL; }
        if (more) c &= 0x3Fu >> more;
        while (more--) c = c << 6 | (s[i++] & 0x3F);
        if (c >= 0x10000) { c -= 0x10000; out[n++] = (wchar_t)(0xD800 + (c >> 10)); out[n++] = (wchar_t)(0xDC00 + (c & 0x3FF)); }
        else out[n++] = (wchar_t)c;
    }
    out[n] = 0;
    return out;
}

wchar_t *win_path(const uint8_t *path, size_t len) {
    wchar_t *w = win_wide(path, len);
    if (!w) return NULL;
    size_t n = wcslen(w);
    wchar_t *out = malloc((n + 8) * sizeof *out);
    if (!out) { free(w); return NULL; }
    // The prefix lifts the limit of 260 letters, and names like `nul` or `a.` mean what they say.
    size_t at = 0;
    if (n >= 2 && w[1] == L':') { memcpy(out, L"\\\\?\\", 8); at = 4; }
    for (size_t i = 0; i < n; i++) out[at++] = w[i] == L'/' ? L'\\' : w[i];
    if (n == 2 && w[1] == L':') out[at++] = L'\\';
    out[at] = 0;
    free(w);
    return out;
}

size_t win_utf8(const wchar_t *s, size_t n, uint8_t *out, size_t room) {
    size_t at = 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00u);
        if (at + 4 > room) return 0;
        if (c < 0x80) out[at++] = (uint8_t)c;
        else if (c < 0x800) { out[at++] = (uint8_t)(0xC0 | c >> 6); out[at++] = (uint8_t)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { out[at++] = (uint8_t)(0xE0 | c >> 12); out[at++] = (uint8_t)(0x80 | (c >> 6 & 0x3F)); out[at++] = (uint8_t)(0x80 | (c & 0x3F)); }
        else { out[at++] = (uint8_t)(0xF0 | c >> 18); out[at++] = (uint8_t)(0x80 | (c >> 12 & 0x3F)); out[at++] = (uint8_t)(0x80 | (c >> 6 & 0x3F)); out[at++] = (uint8_t)(0x80 | (c & 0x3F)); }
    }
    return at;
}

size_t win_plain(const wchar_t *path, size_t n, uint8_t *out, size_t room) {
    if (n >= 4 && !wcsncmp(path, L"\\\\?\\", 4)) { path += 4; n -= 4; }
    size_t len = win_utf8(path, n, out, room);
    for (size_t i = 0; i < len; i++) if (out[i] == '\\') out[i] = '/';
    // `C:/` is `C:` here, so that a path never ends in a slash.
    while (len > 1 && out[len - 1] == '/') len--;
    return len;
}

int64_t win_unix(LARGE_INTEGER t) { return t.QuadPart / 10000000 - 11644473600ll; }

// Shells of Windows don't say where they are, as the ones on a Mac do. UTF-8 for what's printed.
// `program --ask-database FILE STATEMENTS` prints what a database answers, as the sqlite3 program of
// a Mac does. Windows has only the library.
static int print_row(void *none, int n, char **value, char **name) {
    (void)none; (void)name;
    for (int i = 0; i < n; i++) { if (i) putchar('|'); if (value[i]) fputs(value[i], stdout); }
    putchar('\n');
    return 0;
}
static int ask_database(const wchar_t *file, const wchar_t *what, bool only_read) {
    HMODULE lib = LoadLibraryExW(L"winsqlite3.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) return 3;
    int (*open)(const char *, void **, int, const char *) = (void *)GetProcAddress(lib, "sqlite3_open_v2");
    int (*wait)(void *, int) = (void *)GetProcAddress(lib, "sqlite3_busy_timeout");
    int (*run)(void *, const char *, int (*)(void *, int, char **, char **), void *, char **) = (void *)GetProcAddress(lib, "sqlite3_exec");
    int (*shut)(void *) = (void *)GetProcAddress(lib, "sqlite3_close");
    if (!open || !wait || !run || !shut) return 3;
    const size_t n = wcslen(what) * 3 + 1;
    char path[8192], *text = malloc(n), *wrong = NULL;
    void *db = NULL;
    path[win_utf8(file, wcslen(file), (uint8_t *)path, sizeof path - 1)] = 0;
    text[win_utf8(what, wcslen(what), (uint8_t *)text, n - 1)] = 0;
    _setmode(_fileno(stdout), _O_BINARY);
    bool fine = open(path, &db, only_read ? 1 : 2 | 4, NULL) == 0;
    if (fine) { wait(db, 2000); fine = run(db, text, print_row, NULL, &wrong) == 0; }
    if (wrong) fprintf(stderr, "%s\n", wrong);
    if (db) shut(db);
    fflush(stdout);
    return fine ? 0 : 1;
}

__attribute__((constructor)) static void set_up(void) {
    int count = 0;
    wchar_t **words = CommandLineToArgvW(GetCommandLineW(), &count), self[4096];
    if (words && count == 4 && !wcsncmp(words[1], L"--ask-database", 14)) ExitProcess((UINT)ask_database(words[2], words[3], wcscmp(words[1], L"--ask-database-to-write")));
    LocalFree(words);
    const DWORD len = GetModuleFileNameW(NULL, self, 4096);
    if (len && len < 4096) SetEnvironmentVariableW(L"BLOODWORK_SELF", self);
    wchar_t at[4096];
    const DWORD n = GetCurrentDirectoryW(4096, at);
    if (n && n < 4096) SetEnvironmentVariableW(L"PWD", at);
    // A double click brings a console of its own on older systems, which nobody wants to see.
    DWORD here[2];
    if (count == 1 && GetConsoleProcessList(here, 2) == 1) FreeConsole();
    if (GetConsoleWindow()) SetConsoleOutputCP(CP_UTF8);
}

// Behind everyone else's work and reading.
void bloodwork_yield_way(uint64_t on) { (void)SetThreadPriority(GetCurrentThread(), on ? THREAD_MODE_BACKGROUND_BEGIN : THREAD_MODE_BACKGROUND_END); }
