// The small things the window needs from Windows: waking it, Explorer, the clipboard, file dialogs, the
// start at login and the log.
#include "win.h"
#include <initguid.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <fcntl.h>
#include <io.h>
#include <malloc.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <wchar.h>
#include "desktop.h"

extern void ui_win_ready(void);

// What the pipe is on the Mac: bytes for Blood, and the window is told that there are some.
static SRWLOCK g_mu = SRWLOCK_INIT;
static uint8_t g_said[1024];
static uint32_t g_first, g_many;
static HANDLE g_told;

static void wake(uint8_t what) {
    AcquireSRWLockExclusive(&g_mu);
    if (g_many < sizeof g_said) g_said[(g_first + g_many++) % sizeof g_said] = what;
    if (g_told) SetEvent(g_told);
    ReleaseSRWLockExclusive(&g_mu);
    ui_win_ready();
}

// Every wake draws the window again, seen or not. While nobody sees it, changes are told together.
static atomic_bool g_hush, g_later;
static void tell_later(void *none) { (void)none; Sleep(30000); if (atomic_exchange(&g_later, false)) wake('c'); }

void bloodwork_ui_send(uint8_t what) {
    if (what != 'c' || !atomic_load(&g_hush)) { wake(what); return; }
    if (!atomic_exchange(&g_later, true)) win_beside(tell_later, NULL);
}
void bloodwork_ui_hush(uint64_t on) {
    atomic_store(&g_hush, on != 0);
    if (!on && atomic_exchange(&g_later, false)) wake('c');
}
int32_t bloodwork_ui_fd(void) {
    AcquireSRWLockExclusive(&g_mu);
    if (!g_told) g_told = CreateEventW(NULL, FALSE, FALSE, NULL);
    ReleaseSRWLockExclusive(&g_mu);
    return 3;
}
uint64_t bloodwork_ui_read(uint8_t *out, uint64_t len) {
    AcquireSRWLockExclusive(&g_mu);
    uint64_t n = 0;
    while (n < len && g_many) { out[n++] = g_said[g_first]; g_first = (g_first + 1) % sizeof g_said; g_many--; }
    ReleaseSRWLockExclusive(&g_mu);
    return n;
}

wchar_t *win_shown(const uint8_t *path, uint64_t len) {
    wchar_t *at = win_path(path, len);
    if (at && !wcsncmp(at, L"\\\\?\\", 4)) memmove(at, at + 4, (wcslen(at + 4) + 1) * 2);
    return at;
}

static bool start_com(void) { HRESULT r = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE); return SUCCEEDED(r); }

void bloodwork_show_in_finder(const uint8_t *path, uint64_t len) {
    wchar_t *at = win_path(path, len);
    if (!at) return;
    // What was deleted since is shown by where it was.
    while (GetFileAttributesW(at) == INVALID_FILE_ATTRIBUTES) { wchar_t *cut = wcsrchr(at, L'\\'); if (!cut || cut < at + 7) break; *cut = 0; }
    const bool com = start_com();
    PIDLIST_ABSOLUTE item = NULL;
    if (SUCCEEDED(SHParseDisplayName(at + (wcsncmp(at, L"\\\\?\\", 4) ? 0 : 4), NULL, &item, 0, NULL))) { SHOpenFolderAndSelectItems(item, 0, NULL, 0); CoTaskMemFree((void *)item); }
    if (com) CoUninitialize();
    free(at);
}

uint64_t bloodwork_resources(uint8_t *out, uint64_t len) {
    wchar_t at[4096];
    DWORD n = GetModuleFileNameW(NULL, at, 4096);
    while (n && at[n - 1] != L'\\') n--;
    return n > 1 ? win_plain(at, n - 1, out, len) : 0;
}

static void open_with(const wchar_t *verb, const wchar_t *what, const wchar_t *with) { ShellExecuteW(NULL, verb, what, with, NULL, SW_SHOWNORMAL); }

// Opens a file as text. What usually opens it might run it instead, as with scripts.
void bloodwork_edit_file(const uint8_t *path, uint64_t len) {
    wchar_t *at = win_shown(path, len), editor[1024];
    DWORD room = 1024;
    if (at && SUCCEEDED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_EXECUTABLE, L".txt", L"open", editor, &room))) {
        const size_t n = wcslen(at) + 3;
        wchar_t *line = malloc(n * 2);
        if (line) { swprintf(line, n, L"\"%ls\"", at); open_with(L"open", editor, line); }
        free(line);
    }
    free(at);
}

void bloodwork_open_file(const uint8_t *path, uint64_t len) {
    wchar_t *at = win_shown(path, len);
    if (at) open_with(NULL, at, NULL);
    free(at);
}

// Windows has nothing that shows any file in passing, so it's opened. Nothing follows the selection.
// Windows has no preview that goes into a window, so the picture on the map stays.
void bloodwork_preview(const uint8_t *path, uint64_t len, const float *box, uint64_t count) { (void)path; (void)len; (void)box; (void)count; }
void bloodwork_quick_look(const uint8_t *path, uint64_t len, uint8_t follow) { if (!follow) bloodwork_open_file(path, len); }

void bloodwork_browse(const uint8_t *url, uint64_t len) {
    if (len < 8 || (memcmp(url, "https://", 8) && memcmp(url, "http://", 7))) return;
    wchar_t *at = win_wide(url, len);
    if (at) open_with(L"open", at, NULL);
    free(at);
}

bool win_clip(UINT kind, const void *raw, size_t n) {
    HGLOBAL all = GlobalAlloc(GMEM_MOVEABLE, n);
    if (!all) return false;
    void *to = GlobalLock(all);
    if (!to) { GlobalFree(all); return false; }
    memcpy(to, raw, n);
    GlobalUnlock(all);
    // Another program may have it open for a moment.
    for (int i = 0; i < 10; i++) {
        if (OpenClipboard(g_window)) {
            EmptyClipboard();
            const bool ok = SetClipboardData(kind, all) != NULL;
            CloseClipboard();
            if (!ok) GlobalFree(all);
            return ok;
        }
        Sleep(10);
    }
    GlobalFree(all);
    return false;
}

void bloodwork_copy_text(const uint8_t *p, uint64_t n) {
    wchar_t *text = win_wide(p, n);
    if (text) win_clip(CF_UNICODETEXT, text, (wcslen(text) + 1) * 2);
    free(text);
}

// A folder, a snapshot to open, or where to save one. Returns the path's length, or 0 when cancelled.
static uint64_t ask(int kind, uint8_t *out, uint64_t room) {
    static const COMDLG_FILTERSPEC shot[] = { { L"Bloodwork", L"*.bloodwork" } };
    const bool com = start_com();
    IFileDialog *d = NULL;
    uint64_t n = 0;
    if (SUCCEEDED(CoCreateInstance(kind == 2 ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&d))) {
        FILEOPENDIALOGOPTIONS how = 0;
        IFileDialog_GetOptions(d, &how);
        IFileDialog_SetOptions(d, how | FOS_FORCEFILESYSTEM | (kind == 0 ? FOS_PICKFOLDERS : 0));
        if (kind == 0) IFileDialog_SetOkButtonLabel(d, L"Measure");
        else { IFileDialog_SetFileTypes(d, 1, shot); IFileDialog_SetDefaultExtension(d, L"bloodwork"); }
        if (kind == 2) {
            SYSTEMTIME t;
            wchar_t name[64];
            GetLocalTime(&t);
            swprintf(name, 64, L"Projects %04d-%02d-%02d.bloodwork", t.wYear, t.wMonth, t.wDay);
            IFileDialog_SetFileName(d, name);
        }
        IShellItem *item = NULL;
        wchar_t *at = NULL;
        if (SUCCEEDED(IFileDialog_Show(d, g_window)) && SUCCEEDED(IFileDialog_GetResult(d, &item))) {
            if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &at))) { n = win_plain(at, wcslen(at), out, room); CoTaskMemFree(at); }
            IShellItem_Release(item);
        }
        IFileDialog_Release(d);
    }
    if (com) CoUninitialize();
    return n;
}
uint64_t bloodwork_choose_folder(uint8_t *out, uint64_t room) { return ask(0, out, room); }
uint64_t bloodwork_choose_shot(uint8_t *out, uint64_t room) { return ask(1, out, room); }
uint64_t bloodwork_choose_save(uint8_t *out, uint64_t room) { return ask(2, out, room); }

static const wchar_t RUN[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
uint64_t bloodwork_login(void) { return RegGetValueW(HKEY_CURRENT_USER, RUN, L"Bloodwork", RRF_RT_REG_SZ, NULL, NULL, NULL) == ERROR_SUCCESS; }
void bloodwork_login_toggle(void) {
    if (bloodwork_login()) { RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN, L"Bloodwork"); return; }
    wchar_t at[1024], line[1100];
    DWORD n = GetModuleFileNameW(NULL, at, 1024);
    if (!n || n >= 1024) return;
    swprintf(line, 1100, L"\"%ls\" --hidden", at);
    RegSetKeyValueW(HKEY_CURRENT_USER, RUN, L"Bloodwork", REG_SZ, line, (DWORD)(wcslen(line) + 1) * 2);
}

// Puts a new text in a file's place in one go. The new file gets what the old one allowed, and a link stays one.
uint64_t bloodwork_replace_file(const uint8_t *path, uint64_t path_len, const uint8_t *raw, uint64_t len) {
    wchar_t *given = win_path(path, path_len), *at = malloc(33000 * 2);
    uint64_t done = 0;
    DWORD why = 0;
    HANDLE f = given && at ? CreateFileW(given, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE;
    if (f == INVALID_HANDLE_VALUE) why = GetLastError();
    else {
        const DWORD n = GetFinalPathNameByHandleW(f, at, 32900, VOLUME_NAME_DOS);
        CloseHandle(f);
        if (n && n < 32900) {
            wchar_t *beside = malloc((n + 32) * 2);
            if (beside) {
                swprintf(beside, n + 32, L"%ls.%lu.new", at, GetCurrentProcessId());
                HANDLE to = CreateFileW(beside, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
                if (to == INVALID_HANDLE_VALUE) why = GetLastError();
                else {
                    bool ok = true;
                    for (uint64_t i = 0; ok && i < len;) { DWORD k = 0; ok = WriteFile(to, raw + i, len - i > 1 << 30 ? 1 << 30 : (DWORD)(len - i), &k, NULL) && k; i += k; }
                    ok = ok && FlushFileBuffers(to);
                    if (!ok) why = GetLastError();
                    CloseHandle(to);
                    done = ok && ReplaceFileW(at, beside, NULL, REPLACEFILE_IGNORE_MERGE_ERRORS, NULL, NULL);
                    if (ok && !done) why = GetLastError();
                    if (!done) DeleteFileW(beside);
                }
                free(beside);
            }
        }
    }
    free(given);
    free(at);
    if (done) return 1;
    return why == ERROR_ACCESS_DENIED || why == ERROR_WRITE_PROTECT ? 2 : why == ERROR_DISK_FULL || why == ERROR_HANDLE_DISK_FULL ? 3 : why == ERROR_FILE_NOT_FOUND || why == ERROR_PATH_NOT_FOUND ? 4 : 0;
}

// Only when what's written would be lost: in a terminal it stays there. One old file is kept.
void bloodwork_keep_log(const uint8_t *path, uint64_t len) {
    if (GetFileType(GetStdHandle(STD_ERROR_HANDLE)) != FILE_TYPE_UNKNOWN) return;
    wchar_t *at = win_path(path, len), old[1024];
    WIN32_FILE_ATTRIBUTE_DATA had;
    if (!at) return;
    if (GetFileAttributesExW(at, GetFileExInfoStandard, &had) && had.nFileSizeLow > 1 << 20) { swprintf(old, 1024, L"%ls.old", at); MoveFileExW(at, old, MOVEFILE_REPLACE_EXISTING); }
    SECURITY_ATTRIBUTES mine = { sizeof mine, NULL, FALSE };
    HANDLE f = CreateFileW(at, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &mine, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    free(at);
    if (f == INVALID_HANDLE_VALUE) return;
    SetStdHandle(STD_ERROR_HANDLE, f);
    const int fd = _open_osfhandle((intptr_t)f, _O_APPEND | _O_BINARY);
    if (fd >= 0 && (_fileno(stderr) >= 0 || freopen("NUL", "w", stderr))) { _dup2(fd, _fileno(stderr)); setvbuf(stderr, NULL, _IONBF, 0); }
    SYSTEMTIME t;
    GetSystemTime(&t);
    fprintf(stderr, "%04d-%02d-%02dT%02d:%02d:%02dZ Bloodwork started\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
}

// Held until the process ends, however it ends.
uint64_t bloodwork_only_one(const uint8_t *path, uint64_t len) {
    wchar_t *at = win_path(path, len);
    HANDLE f = at ? CreateFileW(at, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
    free(at);
    // Without the file there's nothing to protect either.
    return f != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION;
}

int64_t bloodwork_zone(void) {
    TIME_ZONE_INFORMATION z;
    const DWORD kind = GetTimeZoneInformation(&z);
    return -60ll * (z.Bias + (kind == TIME_ZONE_ID_DAYLIGHT ? z.DaylightBias : kind == TIME_ZONE_ID_STANDARD ? z.StandardBias : 0));
}

void bloodwork_trim(void) { _heapmin(); }

// Nothing here can fetch a newer version yet, so there's no version to compare.
uint64_t bloodwork_updates(void) { return 0; }
void bloodwork_update(void) {}
uint64_t bloodwork_update_on(void) { return 0; }
void bloodwork_update_toggle(void) {}
uint64_t bloodwork_install_on(void) { return 0; }
void bloodwork_install_toggle(void) {}
uint64_t bloodwork_update_ready(void) { return 0; }
uint64_t bloodwork_newest(uint8_t *out, uint64_t room) { (void)out; (void)room; return 0; }

// The version that app.ps1 has put into the program.
uint64_t bloodwork_version(uint8_t *out, uint64_t room) {
    HRSRC at = FindResourceW(NULL, MAKEINTRESOURCEW(1), (LPCWSTR)RT_VERSION);
    HGLOBAL held = at ? LoadResource(NULL, at) : NULL;
    const uint8_t *raw = held ? LockResource(held) : NULL;
    for (DWORD i = 0; raw && i + sizeof(VS_FIXEDFILEINFO) <= SizeofResource(NULL, at); i += 4) {
        const VS_FIXEDFILEINFO *v = (const void *)(raw + i);
        if (v->dwSignature != 0xFEEF04BD) continue;
        const int n = snprintf((char *)out, room, "%u.%u.%u", HIWORD(v->dwFileVersionMS), LOWORD(v->dwFileVersionMS), HIWORD(v->dwFileVersionLS));
        return n > 0 && (uint64_t)n < room ? (uint64_t)n : 0;
    }
    return 0;
}

uint8_t bloodwork_may_read_all(void) { return 1; }
