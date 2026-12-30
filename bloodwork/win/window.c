// The app's window: what a right click offers, the text of a file while it's edited, and pictures of the map.
#include "desktop.h"
#include <commctrl.h>
#include <richedit.h>
#include <richole.h>
#include <tom.h>
#include <initguid.h>
#include <wincodec.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shellapi.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

DEFINE_GUID(IID_ITextDocument_, 0x8CC497C0, 0xA1DF, 0x11CE, 0x80, 0x98, 0x00, 0xAA, 0x00, 0x47, 0xBE, 0x5D);

HWND g_window;
static POINT g_right;
static uint64_t g_choice;
enum { CHOOSE = WM_APP + 77 };
// The file under the pointer, the one the button went down on, and where. Blood says which from its own thread.
static SRWLOCK g_over_mu = SRWLOCK_INIT;
static wchar_t *g_over, *g_held;
static POINT g_held_at;

static float scale_of(void) { const UINT dpi = g_window ? GetDpiForWindow(g_window) : 96; return dpi ? (float)dpi / 96 : 1; }

// One line each: a symbol, a tab and the words. An empty line is a gap.
static void choose_now(wchar_t *lines) {
    HMENU menu = CreatePopupMenu();
    UINT n = 0;
    for (wchar_t *line = lines; line;) {
        wchar_t *end = wcschr(line, L'\n'), *words = wcschr(line, L'\t');
        if (end) *end = 0;
        if (words && (!end || words < end)) AppendMenuW(menu, MF_STRING, 1 + n, words + 1); else AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
        n++;
        line = end ? end + 1 : NULL;
    }
    free(lines);
    POINT at = g_right;
    ClientToScreen(g_window, &at);
    const int got = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, g_window, NULL);
    DestroyMenu(menu);
    if (got > 0) { g_choice = (uint64_t)(got - 1); bloodwork_ui_send('p'); }
}

// Windows moves its windows by their own title bar.
void bloodwork_grab(uint64_t clicks) { (void)clicks; }
uint64_t bloodwork_buttons_end(void) { return 0; }

void bloodwork_hold(const uint8_t *path, uint64_t len) {
    wchar_t *new = len ? win_shown(path, len) : NULL;
    AcquireSRWLockExclusive(&g_over_mu);
    wchar_t *old = g_over;
    g_over = new;
    ReleaseSRWLockExclusive(&g_over_mu);
    free(old);
}

// Runs until the file is dropped. The window is told that the button is up, right where it went down.
static void carry_now(HWND w, wchar_t *path) {
    const HRESULT ole = OleInitialize(NULL);
    PIDLIST_ABSOLUTE item = NULL;
    if (SUCCEEDED(SHParseDisplayName(path, NULL, &item, 0, NULL))) {
        IShellFolder *folder = NULL;
        PCUITEMID_CHILD child = NULL;
        IDataObject *data = NULL;
        if (SUCCEEDED(SHBindToParent(item, &IID_IShellFolder, (void **)&folder, &child))) {
            DWORD done = 0;
            if (SUCCEEDED(IShellFolder_GetUIObjectOf(folder, w, 1, &child, &IID_IDataObject, NULL, (void **)&data))) { SHDoDragDrop(w, data, NULL, DROPEFFECT_COPY | DROPEFFECT_LINK, &done); IDataObject_Release(data); }
            IShellFolder_Release(folder);
        }
        CoTaskMemFree((void *)item);
    }
    if (SUCCEEDED(ole)) OleUninitialize();
    free(path);
    DefSubclassProc(w, WM_LBUTTONUP, 0, MAKELPARAM(g_held_at.x, g_held_at.y));
}

// True for a move that belongs to a file being taken along.
static bool carries(HWND w, WPARAM a, LPARAM b) {
    if (!g_held || !(a & MK_LBUTTON)) return false;
    if (abs(GET_X_LPARAM(b) - g_held_at.x) <= GetSystemMetrics(SM_CXDRAG) && abs(GET_Y_LPARAM(b) - g_held_at.y) <= GetSystemMetrics(SM_CYDRAG)) return true;
    wchar_t *path = g_held;
    g_held = NULL;
    carry_now(w, path);
    return true;
}

static LRESULT CALLBACK window_hears(HWND w, UINT what, WPARAM a, LPARAM b, UINT_PTR id, DWORD_PTR none) {
    (void)id; (void)none;
    switch (what) {
        case WM_LBUTTONDOWN:
            free(g_held);
            AcquireSRWLockShared(&g_over_mu);
            g_held = g_over ? _wcsdup(g_over) : NULL;
            ReleaseSRWLockShared(&g_over_mu);
            g_held_at = (POINT){ GET_X_LPARAM(b), GET_Y_LPARAM(b) };
            break;
        case WM_LBUTTONUP: free(g_held); g_held = NULL; break;
        case WM_MOUSEMOVE: if (carries(w, a, b)) return 0; break;
        case WM_RBUTTONDOWN: return 0;
        case WM_RBUTTONUP: g_right = (POINT){ GET_X_LPARAM(b), GET_Y_LPARAM(b) }; bloodwork_ui_send('r'); return 0;
        case CHOOSE: choose_now((wchar_t *)b); return 0;
        case WM_ACTIVATE: bloodwork_ui_send(LOWORD(a) == WA_INACTIVE ? 'i' : 'a'); break;
        case WM_SIZE: if (a == SIZE_MINIMIZED) bloodwork_ui_send('h'); else if (a == SIZE_RESTORED || a == SIZE_MAXIMIZED) bloodwork_ui_send('v'); break;
        // Logging out or shutting down: save and leave.
        case WM_ENDSESSION: if (a) { bloodwork_ui_send('q'); Sleep(1500); } break;
        case WM_NCDESTROY: RemoveWindowSubclass(w, window_hears, 1); if (g_window == w) g_window = NULL; break;
    }
    return DefSubclassProc(w, what, a, b);
}

void ui_win_opened(HWND w) {
    if (w == g_window) return;
    g_window = w;
    SetWindowSubclass(w, window_hears, 1, 0);
    bloodwork_ui_send('v');
}

void bloodwork_right_at(float *out, uint64_t n) { if (n >= 2) { out[0] = (float)g_right.x / scale_of(); out[1] = (float)g_right.y / scale_of(); } }
uint64_t bloodwork_choice(void) { return g_choice; }
void bloodwork_choose(const uint8_t *lines, uint64_t len) {
    wchar_t *s = win_wide(lines, len);
    // Not from in here: a menu runs until something is chosen.
    if (s && !(g_window && PostMessageW(g_window, CHOOSE, 0, (LPARAM)s))) free(s);
}

// Windows gives the keyboard back by itself when a window closes.
void bloodwork_step_back(void) {}
void bloodwork_come_forward(void) {
    if (!g_window) return;
    if (IsIconic(g_window)) ShowWindow(g_window, SW_RESTORE);
    SetForegroundWindow(g_window);
}

// ---- The editor. It's the text field of Windows, so undo and input methods work as everywhere.

static HWND g_text, g_before;
static HFONT g_even;
static COLORREF ink_of(uint32_t c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }

static LRESULT CALLBACK editor_hears(HWND w, UINT what, WPARAM a, LPARAM b, UINT_PTR id, DWORD_PTR none) {
    (void)id; (void)none;
    const bool ctrl = GetKeyState(VK_CONTROL) < 0, alt = GetKeyState(VK_MENU) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    if (what == WM_KEYDOWN && a == VK_ESCAPE) { bloodwork_ui_send('X'); return 0; }
    if (what == WM_KEYDOWN && ctrl && !alt && a == 'S') { bloodwork_ui_send('S'); return 0; }
    if (what == WM_KEYDOWN && ctrl && !alt && shift && a == 'Z') { SendMessageW(w, EM_REDO, 0, 0); return 0; }
    // Only the words, not how they looked where they came from.
    if (what == WM_KEYDOWN && ctrl && !alt && a == 'V') { SendMessageW(w, EM_PASTESPECIAL, CF_UNICODETEXT, 0); return 0; }
    if (what == WM_CHAR && (a == VK_ESCAPE || a == 19)) return 0;
    if (what == WM_TIMER && a == 7) { KillTimer(w, 7); bloodwork_ui_send('E'); return 0; }
    if (what == WM_NCDESTROY) RemoveWindowSubclass(w, editor_hears, 2);
    const LRESULT said = DefSubclassProc(w, what, a, b);
    // Told once there's a pause.
    if (what == WM_CHAR || what == WM_CUT || what == WM_PASTE || what == WM_CLEAR || what == WM_UNDO || what == EM_REDO || what == EM_UNDO || what == EM_PASTESPECIAL || what == WM_IME_ENDCOMPOSITION
        || (what == WM_KEYDOWN && (a == VK_DELETE || (ctrl && (a == 'Z' || a == 'X' || a == 'Y'))))) SetTimer(w, 7, 200, NULL);
    return said;
}

void bloodwork_edit_place(float x, float y, float w, float h) {
    const float k = scale_of();
    if (g_text) SetWindowPos(g_text, HWND_TOP, (int)lroundf(x * k), (int)lroundf(y * k), (int)lroundf(w * k), (int)lroundf(h * k), SWP_NOACTIVATE);
}

void bloodwork_edit_close(void) {
    if (!g_text) return;
    HWND w = g_text;
    g_text = NULL;
    DestroyWindow(w);
    if (g_even) DeleteObject(g_even);
    g_even = NULL;
    if (g_window) SetFocus(g_before && IsWindow(g_before) ? g_before : g_window);
}

uint64_t bloodwork_edit_open(const uint8_t *raw, uint64_t len, float x, float y, float w, float h) {
    bloodwork_edit_close();
    wchar_t *words = win_wide(raw, len);
    if (!words || !g_window || !LoadLibraryExW(L"Msftedit.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32)) { free(words); return 0; }
    // The window has no picture of its own for its children to be in, so this one brings one.
    g_text = CreateWindowExW(WS_EX_LAYERED, MSFTEDIT_CLASS, L"", WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_WANTRETURN | ES_NOHIDESEL | ES_AUTOVSCROLL, 0, 0, 10, 10, g_window, NULL, GetModuleHandleW(NULL), NULL);
    if (!g_text) { free(words); return 0; }
    SetLayeredWindowAttributes(g_text, 0, 255, LWA_ALPHA);
    const float k = scale_of();
    // Paste brings no looks along, and there's room for any file.
    SendMessageW(g_text, EM_SETTEXTMODE, TM_RICHTEXT | TM_MULTILEVELUNDO, 0);
    SendMessageW(g_text, EM_EXLIMITTEXT, 0, 0x7FFFFFFE);
    SendMessageW(g_text, EM_SETBKGNDCOLOR, 0, RGB(16, 24, 21));
    SendMessageW(g_text, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM((int)(8 * k), (int)(8 * k)));
    CHARFORMAT2W how = { .cbSize = sizeof how, .dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_EFFECTS, .yHeight = 180, .crTextColor = ink_of(0xe8eee8), .szFaceName = L"Cascadia Mono" };
    SendMessageW(g_text, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&how);
    SETTEXTEX set = { ST_DEFAULT, 1200 };
    SendMessageW(g_text, EM_SETTEXTEX, (WPARAM)&set, (LPARAM)words);
    SendMessageW(g_text, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&how);
    SendMessageW(g_text, EM_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(g_text, EM_SETSEL, 0, 0);
    free(words);
    SetWindowSubclass(g_text, editor_hears, 2, 0);
    bloodwork_edit_place(x, y, w, h);
    ShowWindow(g_text, SW_SHOWNA);
    g_before = GetFocus();
    SetFocus(g_text);
    return 1;
}

// The text with the ends of lines as `\n`. The field has `\r` for them inside.
static wchar_t *edited(size_t *n) {
    GETTEXTLENGTHEX ask = { GTL_NUMCHARS | GTL_PRECISE, 1200 };
    const LRESULT most = g_text ? SendMessageW(g_text, EM_GETTEXTLENGTHEX, (WPARAM)&ask, 0) : 0;
    wchar_t *s = malloc(((size_t)most + 2) * 2);
    if (!s) return NULL;
    GETTEXTEX how = { (DWORD)(((size_t)most + 1) * 2), GT_DEFAULT, 1200, NULL, NULL };
    *n = g_text ? (size_t)SendMessageW(g_text, EM_GETTEXTEX, (WPARAM)&how, (LPARAM)s) : 0;
    for (size_t i = 0; i < *n; i++) if (s[i] == L'\r') s[i] = L'\n';
    return s;
}

uint64_t bloodwork_edit_text(uint8_t *out, uint64_t most) {
    size_t n;
    wchar_t *s = edited(&n);
    const uint64_t got = s ? win_utf8(s, n, out, most) : 0;
    free(s);
    return got;
}

uint64_t bloodwork_edit_size(void) {
    size_t n;
    wchar_t *s = edited(&n);
    // As much as it can be. The text says how much it is.
    free(s);
    return s ? n * 3 + 4 : 0;
}

// Three numbers for each colour: its first byte, the byte after its last, and the colour. In order.
void bloodwork_edit_colours(const uint32_t *runs, uint64_t count) {
    size_t n;
    wchar_t *s = edited(&n);
    IRichEditOle *ole = NULL;
    ITextDocument *doc = NULL;
    if (s && g_text) SendMessageW(g_text, EM_GETOLEINTERFACE, 0, (LPARAM)&ole);
    if (ole) ole->lpVtbl->QueryInterface(ole, &IID_ITextDocument_, (void **)&doc);
    if (doc) {
        long left;
        CHARRANGE at;
        POINT top;
        const LRESULT hears = SendMessageW(g_text, EM_GETEVENTMASK, 0, 0);
        SendMessageW(g_text, EM_EXGETSEL, 0, (LPARAM)&at);
        SendMessageW(g_text, EM_GETSCROLLPOS, 0, (LPARAM)&top);
        doc->lpVtbl->Freeze(doc, &left);
        // Colours are no step to undo.
        doc->lpVtbl->Undo(doc, tomSuspend, &left);
        SendMessageW(g_text, EM_SETEVENTMASK, 0, 0);
        CHARFORMAT2W how = { .cbSize = sizeof how, .dwMask = CFM_COLOR, .crTextColor = ink_of(0xe8eee8) };
        SendMessageW(g_text, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&how);
        // Bytes don't count like the letters of a string.
        uint64_t byte = 0;
        size_t i = 0;
#define GO_TO(to) while (byte < (to) && i < n) { const wchar_t c = s[i++]; byte += c < 0x80 ? 1 : c < 0x800 || (c >= 0xD800 && c < 0xE000) ? 2 : 3; }
        for (uint64_t r = 0; r + 2 < count; r += 3) {
            GO_TO(runs[r]);
            CHARRANGE run = { (LONG)i, 0 };
            GO_TO(runs[r + 1]);
            run.cpMax = (LONG)i;
            if (run.cpMax <= run.cpMin) continue;
            how.crTextColor = ink_of(runs[r + 2]);
            SendMessageW(g_text, EM_EXSETSEL, 0, (LPARAM)&run);
            SendMessageW(g_text, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&how);
        }
#undef GO_TO
        SendMessageW(g_text, EM_EXSETSEL, 0, (LPARAM)&at);
        SendMessageW(g_text, EM_SETSCROLLPOS, 0, (LPARAM)&top);
        SendMessageW(g_text, EM_SETEVENTMASK, 0, hears);
        doc->lpVtbl->Undo(doc, tomResume, &left);
        doc->lpVtbl->Unfreeze(doc, &left);
        doc->lpVtbl->Release(doc);
    }
    if (ole) ole->lpVtbl->Release(ole);
    free(s);
}

// ---- Pictures

// A PNG of what's in `bgra`, in memory. Free it with GlobalFree.
static HGLOBAL png_of(const uint8_t *bgra, uint32_t w, uint32_t h, size_t *size) {
    const bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    IWICImagingFactory *all = NULL;
    IWICBitmapEncoder *file = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    IStream *to = NULL;
    HGLOBAL raw = NULL;
    WICPixelFormatGUID kind = GUID_WICPixelFormat32bppBGRA;
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&all))
        && SUCCEEDED(CreateStreamOnHGlobal(NULL, FALSE, &to))
        && SUCCEEDED(IWICImagingFactory_CreateEncoder(all, &GUID_ContainerFormatPng, NULL, &file)) && SUCCEEDED(IWICBitmapEncoder_Initialize(file, to, WICBitmapEncoderNoCache))
        && SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(file, &frame, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_Initialize(frame, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_SetSize(frame, w, h))
        && SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(frame, &kind)) && SUCCEEDED(IWICBitmapFrameEncode_WritePixels(frame, h, w * 4, w * h * 4, (BYTE *)bgra))
        && SUCCEEDED(IWICBitmapFrameEncode_Commit(frame)) && SUCCEEDED(IWICBitmapEncoder_Commit(file))) {
        STATSTG about;
        if (SUCCEEDED(IStream_Stat(to, &about, STATFLAG_NONAME))) *size = (size_t)about.cbSize.QuadPart;
        GetHGlobalFromStream(to, &raw);
    }
    if (frame) IWICBitmapFrameEncode_Release(frame);
    if (file) IWICBitmapEncoder_Release(file);
    if (to) IStream_Release(to);
    if (all) IWICImagingFactory_Release(all);
    if (com) CoUninitialize();
    return raw;
}

bool win_save_png(const wchar_t *path, const uint8_t *bgra, uint32_t w, uint32_t h) {
    size_t n = 0;
    HGLOBAL raw = png_of(bgra, w, h, &n);
    HANDLE f = raw ? CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
    DWORD k = 0;
    const bool ok = f != INVALID_HANDLE_VALUE && WriteFile(f, GlobalLock(raw), (DWORD)n, &k, NULL) && k == n;
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (raw) GlobalFree(raw);
    return ok;
}

extern uint8_t *bloodwork_map_pixels(uint32_t *width, uint32_t *height, float *scale);

static void put_line(HDC dc, const wchar_t *s, double x, double y, double w, double size, int weight, COLORREF color, double k) {
    HFONT font = CreateFontW(-(int)lround(size * k), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
    HGDIOBJ was = SelectObject(dc, font);
    RECT box = { (LONG)lround(x * k), (LONG)lround(y * k), (LONG)lround((x + w) * k), (LONG)lround((y + size * 1.6) * k) };
    SetTextColor(dc, color);
    DrawTextW(dc, s, -1, &box, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX | DT_NOCLIP);
    SelectObject(dc, was);
    DeleteObject(font);
}

// Puts a picture of the map on the clipboard: the part between `left` and `right`, its names and a
// line about what it shows. Each line of `labels` is x, y, width, size and colour, then the text.
uint64_t bloodwork_copy_picture(const uint8_t *labels, uint64_t labels_len, const uint8_t *about, uint64_t about_len, float left, float right) {
    uint32_t w = 0, h = 0;
    float k = 1;
    uint8_t *data = bloodwork_map_pixels(&w, &h, &k), *part = NULL;
    if (!data) return 0;
    BITMAPINFO how = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = (LONG)w, .biHeight = -(LONG)h, .biPlanes = 1, .biBitCount = 32 } };
    HDC dc = CreateCompatibleDC(NULL);
    uint8_t *px = NULL;
    HBITMAP bits = CreateDIBSection(dc, &how, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    bool ok = false;
    if (bits) {
        HGDIOBJ was = SelectObject(dc, bits);
        memcpy(px, data, (size_t)w * h * 4);
        SetBkMode(dc, TRANSPARENT);
        wchar_t *all = win_wide(labels, labels_len), *line = win_wide(about, about_len);
        for (wchar_t *at = all; at && *at;) {
            wchar_t *end = wcschr(at, L'\n');
            if (end) *end = 0;
            double x, y, wide, size;
            unsigned rgb;
            int used = 0;
            if (swscanf(at, L"%lf\t%lf\t%lf\t%lf\t%u\t%n", &x, &y, &wide, &size, &rgb, &used) == 5 && used) put_line(dc, at + used, x, y, wide, size, FW_SEMIBOLD, ink_of(rgb), k);
            at = end ? end + 1 : NULL;
        }
        const double high = h / k;
        put_line(dc, L"Bloodwork", left, high - 52, right - left, 17, FW_BOLD, RGB(255, 255, 255), k);
        if (line) put_line(dc, line, left, high - 29, right - left, 12, FW_MEDIUM, RGB(178, 204, 194), k);
        free(all); free(line);
        GdiFlush();
        const uint32_t from = (uint32_t)fmax(0, left * k), to = (uint32_t)fmin(w, right * k), pw = to > from ? to - from : 0;
        part = malloc(sizeof(BITMAPINFOHEADER) + (size_t)pw * h * 4);
        if (part && pw) {
            uint8_t *rows = part + sizeof(BITMAPINFOHEADER);
            for (uint32_t y = 0; y < h; y++) memcpy(rows + (size_t)y * pw * 4, px + ((size_t)y * w + from) * 4, pw * 4);
            for (size_t i = 0; i < (size_t)pw * h; i++) rows[i * 4 + 3] = 255;
            // For checking the picture without touching anyone's clipboard.
            const wchar_t *file = _wgetenv(L"BLOODWORK_PICTURE");
            if (file) ok = win_save_png(file, rows, pw, h);
            else {
                size_t n = 0;
                HGLOBAL png = png_of(rows, pw, h, &n);
                // Old programs only know the plain kind, which goes from the bottom up.
                BITMAPINFOHEADER head = { .biSize = sizeof head, .biWidth = (LONG)pw, .biHeight = (LONG)h, .biPlanes = 1, .biBitCount = 32, .biSizeImage = pw * h * 4 };
                memcpy(part, &head, sizeof head);
                uint8_t *row = malloc(pw * 4);
                for (uint32_t y = 0; row && y < h / 2; y++) { uint8_t *a = rows + (size_t)y * pw * 4, *b = rows + (size_t)(h - 1 - y) * pw * 4; memcpy(row, a, pw * 4); memcpy(a, b, pw * 4); memcpy(b, row, pw * 4); }
                free(row);
                ok = win_clip(CF_DIB, part, sizeof head + (size_t)pw * h * 4);
                if (ok && png && OpenClipboard(g_window)) { if (SetClipboardData(RegisterClipboardFormatW(L"PNG"), png)) png = NULL; CloseClipboard(); }
                if (png) GlobalFree(png);
            }
        }
        SelectObject(dc, was);
        DeleteObject(bits);
    }
    DeleteDC(dc);
    free(part); free(data);
    return ok;
}
