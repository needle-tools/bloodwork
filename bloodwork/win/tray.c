// The icon next to the clock, whose cells fill with red as the disk does, and what opens from it: the
// diagram, what grew, the last sessions, and the app. A menu of Windows can't hold a diagram that one
// points at, so it's a little window. It has a thread of its own and works while the app's window is closed.
#include "desktop.h"
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

// GDI+ has headers only for C++. These are the functions of its plain interface that are needed.
typedef struct { UINT32 version; void *debug; BOOL no_thread, no_codecs; } PlusStart;
typedef struct { float x, y; } PointF;
int WINAPI GdiplusStartup(ULONG_PTR *, const PlusStart *, void *);
int WINAPI GdipCreateFromHDC(HDC, void **);
int WINAPI GdipDeleteGraphics(void *);
int WINAPI GdipSetSmoothingMode(void *, int);
int WINAPI GdipSetPixelOffsetMode(void *, int);
int WINAPI GdipScaleWorldTransform(void *, float, float, int);
int WINAPI GdipTranslateWorldTransform(void *, float, float, int);
int WINAPI GdipCreateSolidFill(UINT32, void **);
int WINAPI GdipCreateLineBrush(const PointF *, const PointF *, UINT32, UINT32, int, void **);
int WINAPI GdipDeleteBrush(void *);
int WINAPI GdipCreatePen1(UINT32, float, int, void **);
int WINAPI GdipSetPenLineJoin(void *, int);
int WINAPI GdipSetPenDashArray(void *, const float *, int);
int WINAPI GdipDeletePen(void *);
int WINAPI GdipFillEllipse(void *, void *, float, float, float, float);
int WINAPI GdipDrawEllipse(void *, void *, float, float, float, float);
int WINAPI GdipFillRectangle(void *, void *, float, float, float, float);
int WINAPI GdipFillPolygon(void *, void *, const PointF *, int, int);
int WINAPI GdipSetClipRect(void *, float, float, float, float, int);
int WINAPI GdipResetClip(void *);
int WINAPI GdipDrawLines(void *, void *, const PointF *, int);
int WINAPI GdipCreateBitmapFromScan0(int, int, int, int, BYTE *, void **);
int WINAPI GdipGetImageGraphicsContext(void *, void **);
int WINAPI GdipCreateHICONFromBitmap(void *, HICON *);
int WINAPI GdipDisposeImage(void *);
int WINAPI GdipCreateBitmapFromStream(IStream *, void **);
int WINAPI GdipSetInterpolationMode(void *, int);
int WINAPI GdipDrawImageRectRect(void *, void *, float, float, float, float, float, float, float, float, int, const void *, void *, void *);

enum { WIDE = 332, CHART_W = 300, CHART_H = 160, PAD = 16, ROWS = 6, SESSIONS = 3, SHOWN = 40, HEAR = WM_APP + 1, FILL = WM_APP + 2, SCAN_STEPS = 24 };

static SRWLOCK g_mu = SRWLOCK_INIT;
// What Blood said last. Guarded by g_mu; the thread works on a copy of the pointers under it.
static struct { int64_t *points; uint64_t count; int64_t size; double alarm; bool busy; uint64_t shortage; wchar_t *words, *moved, *steps, *recent, *line; } g_said;
static int g_range;
// The time that was clicked in the diagram, or 0.
static double g_pin;
static HWND g_tray, g_fly;
static atomic_bool g_opened, g_asks;
static char g_session[4096];
static uint64_t g_session_len;
static UINT g_again;

// ---- Colours, of the light and the dark look

typedef struct { COLORREF back, text, quiet, faint, line, over, red; } Look;
static const Look DARK = { RGB(38, 38, 38), RGB(255, 255, 255), RGB(170, 170, 170), RGB(118, 118, 118), RGB(62, 62, 62), RGB(56, 56, 56), RGB(255, 84, 72) };
static const Look LIGHT = { RGB(249, 249, 249), RGB(26, 26, 26), RGB(96, 96, 96), RGB(146, 146, 146), RGB(222, 222, 222), RGB(236, 236, 236), RGB(214, 38, 28) };
static bool is_light(const wchar_t *which) {
    DWORD on = 1, n = sizeof on;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", which, RRF_RT_REG_DWORD, NULL, &on, &n);
    return on != 0;
}
static UINT32 argb(COLORREF c, double a) { return (UINT32)lround(a * 255) << 24 | (UINT32)GetRValue(c) << 16 | (UINT32)GetGValue(c) << 8 | GetBValue(c); }
static COLORREF mixed(COLORREF a, COLORREF b, double f) {
    f = f < 0 ? 0 : f > 1 ? 1 : f;
#define SIDE(G) (int)lround(G(a) + (G(b) - G(a)) * f)
    return RGB(SIDE(GetRValue), SIDE(GetGValue), SIDE(GetBValue));
#undef SIDE
}
static double part_of(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

static void plus_on(void) {
    static bool on;
    static ULONG_PTR token;
    if (!on) { on = true; GdiplusStartup(&token, &(PlusStart){ .version = 1 }, NULL); }
}

static void dot(void *g, double x, double y, double r, UINT32 c) { void *b = NULL; GdipCreateSolidFill(c, &b); GdipFillEllipse(g, b, (float)(x - r), (float)(y - r), (float)(r * 2), (float)(r * 2)); GdipDeleteBrush(b); }
static void bar(void *g, double x, double y, double w, double h, UINT32 c) { void *b = NULL; GdipCreateSolidFill(c, &b); GdipFillRectangle(g, b, (float)x, (float)y, (float)w, (float)h); GdipDeleteBrush(b); }

// One cell: an empty one is a faint ring, one with something in it a dot as big as `size` says, from 0
// to 1, and as red as `heat` does.
static void draw_cell(void *g, double x, double y, double r, double size, double heat, COLORREF line, COLORREF red) {
    if (size <= 0) {
        void *p = NULL;
        const double w = r * .3, q = r - w / 2;
        GdipCreatePen1(argb(line, .45), (float)w, 2, &p);
        GdipDrawEllipse(g, p, (float)(x - q), (float)(y - q), (float)(q * 2), (float)(q * 2));
        GdipDeletePen(p);
        return;
    }
    dot(g, x, y, r * (.5 + .5 * size), argb(mixed(line, red, heat), 1));
}
// Of the seven cells of the icon, with the middle one first. Red is only for a disk with next to nothing left. See
// `shortage` in growth.blood.
static double level_of(size_t i, double alarm, const double *grown, size_t many, uint64_t shortage) {
    if (shortage) return 1;
    if (i == 0) return alarm < .02 ? 0 : alarm;
    return i <= many ? grown[i - 1] : 0;
}
static bool is_red(size_t i, uint64_t shortage) { return shortage > 2 || (shortage == 2 && i < 2); }

// ---- The lists: a time and a name in the first line, then a line for each row, with tabs in between

static size_t cut(wchar_t *s, wchar_t by, wchar_t **out, size_t room) {
    size_t n = 0;
    while (s && n < room) { out[n++] = s; s = wcschr(s, by); if (s) *s++ = 0; }
    return n;
}

typedef struct { wchar_t *name, *more, *path, *note, *id; double level; int what; bool on, two, grew; } Row;
// What the flyout shows. `raw` holds the words.
typedef struct { wchar_t *raw, *words[5], *line, head[200]; size_t word_count; Row rows[ROWS], last[SESSIONS]; int row_count, last_count; double since, until; } Sheet;

static wchar_t *copied(const wchar_t *s) { return s ? _wcsdup(s) : NULL; }
static double number(const wchar_t *s) { return wcstod(s, NULL); }

static size_t dots_of(double out[ROWS]) {
    size_t n = 0;
    wchar_t *all = copied(g_said.moved), *lists[3], *lines[ROWS + 2], *f[6];
    const size_t some = all ? cut(all, 1, lists, 1) : 0, count = some ? cut(lists[0], L'\n', lines, ROWS + 2) : 0;
    for (size_t i = 1; i < count && n < ROWS; i++) if (cut(lines[i], L'\t', f, 6) == 6 && number(f[4]) > 0) out[n++] = number(f[4]) / 100;
    free(all);
    return n;
}

static int64_t now_s(void) { FILETIME t; GetSystemTimeAsFileTime(&t); return win_unix((LARGE_INTEGER){ .LowPart = t.dwLowDateTime, .HighPart = (LONG)t.dwHighDateTime }); }
static void time_text(double at, const wchar_t *day, wchar_t *out, int room) {
    LARGE_INTEGER t = { .QuadPart = ((int64_t)at + 11644473600ll) * 10000000 };
    FILETIME f = { t.LowPart, (DWORD)t.HighPart };
    SYSTEMTIME u, l, today;
    FileTimeToSystemTime(&f, &u);
    SystemTimeToTzSpecificLocalTime(NULL, &u, &l);
    GetLocalTime(&today);
    const bool same = l.wDay == today.wDay && l.wMonth == today.wMonth && l.wYear == today.wYear;
    int n = 0;
    if (!same || !day) n = GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &l, day ? day : L"ddd d MMM", out, room, NULL);
    if (same || !day) { if (n > 0) { wcscpy(out + n - 1, L", "); n++; } GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &l, NULL, out + n, room - n); }
}

// The piece of time with `t` in it, cut out of what Blood said: a list like the others. Free it.
static wchar_t *piece_at(int range, double t, double *since, double *until) {
    const wchar_t *at = g_said.steps;
    for (int i = 0; at && i < range; i++) { at = wcschr(at, 1); if (at) at++; }
    while (at && *at && *at != 1) {
        const wchar_t *end = wcschr(at, 2);
        if (!end) return NULL;
        const wchar_t *in = wcschr(at, L'\t'), *to = in ? wcschr(in + 1, L'\t') : NULL;
        // Free space is asked more often than folders are read, so for two minutes the last piece is meant.
        const bool last = !end[1] || end[1] == 1;
        if (to && to < end && t > number(at) && t <= number(to + 1) + (last ? 120 : 0)) {
            wchar_t *out = calloc((size_t)(end - at) + 1, 2);
            if (out) memcpy(out, at, (size_t)(end - at) * 2);
            *since = number(at);
            *until = number(to + 1);
            return out;
        }
        at = end + 1;
    }
    return NULL;
}

static void short_time(double at, int range, wchar_t *out, int room);
static uint64_t g_shows = 6;

// With `shown`, the list is about the piece of time it's in. That gets as many rows as the span has,
// each as high, so nothing moves while the pointer goes over the diagram.
static void fill(Sheet *s, int range, double shown) {
    *s = (Sheet){ 0 };
    const size_t a = g_said.words ? wcslen(g_said.words) + 1 : 1, b = g_said.moved ? wcslen(g_said.moved) + 1 : 1, c = g_said.recent ? wcslen(g_said.recent) + 1 : 1, d = g_said.line ? wcslen(g_said.line) + 1 : 1;
    wchar_t *piece = shown > 0 ? piece_at(range, shown, &s->since, &s->until) : NULL;
    s->raw = calloc(a + b + c + d + (piece ? wcslen(piece) + 1 : 1), 2);
    if (!s->raw) { free(piece); return; }
    wchar_t *w = s->raw, *m = w + a, *r = m + b, *l = r + c, *q = l + d, *lists[3], *lines[ROWS + 2], *f[6];
    if (g_said.words) wcscpy(w, g_said.words);
    if (g_said.moved && g_shows & 2) wcscpy(m, g_said.moved);
    if (g_said.recent && g_shows & 4) wcscpy(r, g_said.recent);
    if (g_said.line) wcscpy(l, g_said.line);
    if (piece) wcscpy(q, piece);
    free(piece);
    s->line = l;
    s->word_count = cut(w, L'\n', s->words, 5);
    const size_t many = cut(m, 1, lists, 3), count = (size_t)range < many ? cut(lists[range], L'\n', lines, ROWS + 2) : 0;
    if (count) {
        wchar_t *head[2];
        if (cut(lines[0], L'\t', head, 2) == 2 && number(head[0]) > 0) {
            wchar_t when[80];
            time_text(number(head[0]), L"ddd d MMM", when, 80);
            swprintf(s->head, 200, L"Changed most%ls%ls since %ls", *head[1] ? L" in " : L"", head[1], when);
        }
    }
    for (size_t i = 1; i < count && s->row_count < ROWS; i++) {
        if (cut(lines[i], L'\t', f, 6) != 6) continue;
        s->rows[s->row_count] = (Row){ .name = f[0], .more = f[1], .path = f[2], .note = f[3], .level = number(f[4]) / 100, .id = f[2], .what = 'z', .on = *f[2] != 0, .two = *f[3] != 0 };
        s->row_count++;
    }
    if (*s->head && !s->row_count) s->rows[s->row_count++] = (Row){ .name = L"Nothing by 50 MB or more", .more = L"", .path = L"", .note = L"" };
    // What came and went isn't in the list of the span, but the pieces need room to say so.
    int most = 0, some_rows = -1;
    const wchar_t *look = g_said.steps;
    for (int i = 0; look && i < range; i++) { look = wcschr(look, 1); if (look) look++; }
    for (; look && *look && *look != 1; look++) {
        if (*look == L'\n') some_rows++;
        if (*look == 2) { if (some_rows > most) most = some_rows; some_rows = -1; }
    }
    while (*s->head && s->row_count < (most < 3 ? most : 3)) s->rows[s->row_count++] = (Row){ .name = L"", .more = L"", .path = L"", .note = L"", .two = true };
    if (shown > 0 && s->row_count) {
        const size_t n = *q ? cut(q, L'\n', lines, ROWS + 2) : 0;
        wchar_t *head[5], from[80], to[80];
        if (n && cut(lines[0], L'\t', head, 5) == 5) {
            if (range) { time_text(s->since, NULL, from, 80); time_text(s->until, NULL, to, 80); }
            else { short_time(s->since, 0, from, 80); short_time(s->until, 0, to, 80); }
            swprintf(s->head, 200, L"%ls, %ls to %ls", head[4], from, to);
        } else { if (range) time_text(shown, NULL, from, 80); else short_time(shown, 0, from, 80); swprintf(s->head, 200, L"Nothing recorded for %ls", from); }
        for (int i = 0; i < s->row_count; i++) {
            const bool two = s->rows[i].two;
            const bool some = (size_t)i + 1 < n && cut(lines[i + 1], L'\t', f, 6) == 6;
            s->rows[i] = some ? (Row){ .name = f[0], .more = f[1], .path = f[2], .id = f[2], .note = two ? f[3] : L"", .level = number(f[4]) / 100, .what = 'z', .on = *f[2] != 0, .grew = *f[1] == L'+' }
                              : (Row){ .name = i || !n ? L"" : L"Nothing by 50 MB or more", .more = L"", .path = L"", .note = L"" };
            s->rows[i].two = two;
        }
    }
    const size_t last = *r ? cut(r, L'\n', lines, SESSIONS) : 0;
    for (size_t i = 0; i < last; i++) if (cut(lines[i], L'\t', f, 4) == 4) s->last[s->last_count++] = (Row){ .name = f[0], .more = f[1], .note = f[2], .id = f[3], .on = true, .two = *f[2] != 0 };
}

// ---- Drawing

typedef struct { HDC dc; void *g; double k; const Look *look; HFONT font[5]; } Pen;
enum { BODY, SMALL, HEAD, TINY, STRONG };

static HFONT made(double size, int weight, double k) { return CreateFontW(-(int)lround(size * k), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); }
static double width_of(Pen *p, const wchar_t *s, int font) { SIZE z = { 0 }; SelectObject(p->dc, p->font[font]); GetTextExtentPoint32W(p->dc, s, (int)wcslen(s), &z); return z.cx / p->k; }
static void words(Pen *p, const wchar_t *s, double x, double y, double w, int font, COLORREF c, UINT how) {
    RECT r = { (LONG)lround(x * p->k), (LONG)lround(y * p->k), (LONG)lround((x + w) * p->k), (LONG)lround((y + 40) * p->k) };
    SelectObject(p->dc, p->font[font]);
    SetTextColor(p->dc, c);
    DrawTextW(p->dc, s, -1, &r, how | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

// As everywhere else in the app: a point whatever the region, and three digits.
static void bytes_text(double b, wchar_t *out, size_t room) {
    const double unit = b < 1e9 ? 1e6 : b < 1e12 ? 1e9 : 1e12, n = b / unit;
    swprintf(out, room, n < 100 && n != floor(n) ? L"%.1f %ls" : L"%.0f %ls", n, unit == 1e6 ? L"MB" : unit == 1e9 ? L"GB" : L"TB");
}

static const double SPANS[3] = { 86400, 7 * 86400, 30 * 86400 };
static const wchar_t *const SPAN_NAMES[3] = { L"Day", L"Week", L"Month" };

#define PLOT_L ((double)PAD)
#define PLOT_R ((double)WIDE - PAD - 50)

// When the sample at `over` was taken, or 0.
static double time_at(int range, double over) {
    const int64_t *v = g_said.points;
    const uint64_t n = g_said.count;
    if (!n || over < 0) return 0;
    const double now = (double)v[2 * n - 2], want = now - SPANS[range] * (1 - part_of((over - PLOT_L) / (PLOT_R - PLOT_L)));
    uint64_t at = n - 1;
    while (at > 0 && fabs((double)v[2 * at - 2] - want) <= fabs((double)v[2 * at] - want)) at--;
    return (double)v[2 * at];
}

static void short_time(double at, int range, wchar_t *out, int room) {
    LARGE_INTEGER t = { .QuadPart = ((int64_t)at + 11644473600ll) * 10000000 };
    FILETIME f = { t.LowPart, (DWORD)t.HighPart };
    SYSTEMTIME u, l;
    FileTimeToSystemTime(&f, &u);
    SystemTimeToTzSpecificLocalTime(NULL, &u, &l);
    if (range) GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &l, range == 1 ? L"ddd" : L"d MMM", out, room, NULL);
    else GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &l, NULL, out, room);
}

// The diagram with y down, the pointer at `over` or below 0, and the piece of time at `shown` marked.
static void draw_chart(Pen *p, Sheet *s, double top_y, int range, double over, double shown) {
    const Look *L = p->look;
    const double left = PLOT_L, right = PLOT_R, top = top_y + 40, low = top_y + CHART_H - 52;
    const COLORREF line = L->text;
#define SAID(i) ((size_t)(i) < s->word_count ? s->words[i] : L"")
    words(p, SAID(0), left, top_y + 6, 170, STRONG, g_said.alarm > .5 ? L->red : L->text, DT_LEFT);
    for (int i = 0; i < 3; i++) words(p, SPAN_NAMES[i], WIDE - PAD - 46 * (3 - i), top_y + 8, 46, i == range ? HEAD : SMALL, i == range ? L->text : L->quiet, DT_RIGHT);
    bar(p->g, left, low, right - left, 1, argb(L->text, .3));
    const int64_t *v = g_said.points;
    const uint64_t n = g_said.count;
    if (!n) return;
    const double span = SPANS[range], now = (double)v[2 * n - 2], from = now - span;
    uint64_t first = n - 1;
    while (first > 0 && (double)v[2 * first] > from) first--;
    double least = INFINITY, most = -INFINITY;
    for (uint64_t i = first; i < n; i++) { least = fmin(least, (double)v[2 * i + 1]); most = fmax(most, (double)v[2 * i + 1]); }
    // Never closer than a hundredth of the disk, or noise would look like a mountain range.
    const double size = (double)g_said.size, room = fmax((most - least) * 1.25, size * .01);
    double base = (least + most - room) / 2, roof = base + room;
    // A full disk is in the picture once it's near.
    if (size - most < room) { roof = size; base = fmin(least - room * .1, size - room); }
#define X_OF(t) (left + (right - left) * part_of(((double)(t) - from) / span))
#define Y_OF(b) (low - (low - top) * ((double)(b) - base) / (roof - base))
    wchar_t said[160];
    // Lines at round amounts of free space, about three of them.
    double step = pow(10, floor(log10((roof - base) / 2)));
    if (step * 5 <= (roof - base) / 2) step *= 5; else if (step * 2 <= (roof - base) / 2) step *= 2;
    for (double spare = ceil((size - roof) / step) * step; spare < size - base; spare += step) {
        const double y = round(Y_OF(size - spare));
        if (y > low - 6) continue;
        const bool full = spare < step / 2;
        bar(p->g, left, y, right - left, 1, full ? argb(L->red, .8) : argb(L->text, .13));
        if (full) wcscpy(said, L"full"); else bytes_text(spare, said, 160);
        words(p, said, right, y - 7, WIDE - PAD - right, TINY, full ? L->red : L->quiet, DT_RIGHT);
    }
    // Times: every six hours, every day, or every Monday. Local time is a whole number of quarters away.
    for (double t = ceil(from / 900) * 900; t < now; t += 900) {
        LARGE_INTEGER at = { .QuadPart = ((int64_t)t + 11644473600ll) * 10000000 };
        FILETIME f = { at.LowPart, (DWORD)at.HighPart };
        SYSTEMTIME u, l;
        FileTimeToSystemTime(&f, &u);
        SystemTimeToTzSpecificLocalTime(NULL, &u, &l);
        if (l.wMinute || l.wHour % (range ? 24 : 6) || (range == 2 && l.wDayOfWeek != 1)) continue;
        const double x = round(X_OF(t));
        bar(p->g, x, top, 1, low - top + 3, argb(L->text, .13));
        short_time(t, range, said, 160);
        const double w = width_of(p, said, TINY);
        if (x - w / 2 >= left - 6 && x + w / 2 <= right + 8) words(p, said, x - w / 2, low + 3, w + 2, TINY, L->quiet, DT_LEFT);
    }

    // What the list is about.
    double a = 0, b = 0;
    if (shown > 0 && s->until > 0) { a = X_OF(s->since); b = fmax(X_OF(s->until), a + 3); bar(p->g, a, top - 4, b - a, low - top + 4, argb(L->red, .2)); }
    const uint64_t many = n - first;
    PointF *path = malloc((many + 2) * sizeof *path);
    if (!path) return;
    for (uint64_t i = 0; i < many; i++) path[i] = (PointF){ (float)X_OF(v[2 * (first + i)]), (float)Y_OF(v[2 * (first + i) + 1]) };
    path[many] = (PointF){ path[many - 1].x, (float)low };
    path[many + 1] = (PointF){ path[0].x, (float)low };
    void *under = NULL, *pen = NULL;
    // It's darkest at the line, so the path is what stands out.
    GdipCreateLineBrush(&(PointF){ 0, (float)top - 2 }, &(PointF){ 0, (float)low + 2 }, argb(line, .22), argb(line, .03), 3, &under);
    if (many > 1) GdipFillPolygon(p->g, under, path, (int)many + 2, 0);
    GdipDeleteBrush(under);
    GdipCreatePen1(argb(line, 1), 1.6f, 2, &pen);
    GdipSetPenLineJoin(pen, 2);
    if (many > 1) GdipDrawLines(p->g, pen, path, (int)many);
    GdipDeletePen(pen);
    if (b > a && many > 1) {
        GdipSetClipRect(p->g, (float)a - 1, (float)top - 4, (float)(b - a) + 2, (float)(low - top) + 4, 0);
        GdipCreatePen1(argb(L->red, 1), 2.2f, 2, &pen);
        GdipSetPenLineJoin(pen, 2);
        GdipDrawLines(p->g, pen, path, (int)many);
        GdipDeletePen(pen);
        GdipResetClip(p->g);
    }
    dot(p->g, path[many - 1].x, path[many - 1].y, 3, argb(g_said.alarm > .5 ? L->red : line, 1));
    free(path);

    const wchar_t *below = SAID(range + 1), *more = SAID(4);
    if (shown > 0) {
        uint64_t at = first;
        for (uint64_t i = first; i < n; i++) if (fabs((double)v[2 * i] - shown) < fabs((double)v[2 * at] - shown)) at = i;
        const double x = X_OF(v[2 * at]), y = Y_OF(v[2 * at + 1]);
        if (over >= 0) bar(p->g, x - .5, top - 4, 1, low - top + 4, argb(L->quiet, 1));
        dot(p->g, x, y, 3, argb(L->text, 1));
        wchar_t some[40], when[80];
        bytes_text(size - (double)v[2 * at + 1], some, 40);
        if (range) time_text((double)v[2 * at], NULL, when, 80); else short_time((double)v[2 * at], 0, when, 80);
        swprintf(said, 160, L"%ls free, %ls", some, when);
        below = said;
        more = s->until <= 0 ? L"" : g_pin > s->since && g_pin <= s->until ? L"Click to let go" : L"Click to keep this in the list";
    }
    words(p, below, left, low + 18, WIDE - PAD * 2, SMALL, L->text, DT_LEFT);
    words(p, more, left, low + 33, WIDE - PAD * 2, SMALL, shown <= 0 && g_said.alarm > .5 ? L->red : L->quiet, DT_LEFT);
}

// Where everything is, from the top down. `at` gets the place of each thing that can be clicked.
typedef struct { double y, h; int what; const wchar_t *id; } Spot;

static double lay(Pen *p, Sheet *s, int range, double over, double shown, int hot, Spot *spots, int *count) {
    double y = 6;
    int n = 0;
#define SPOT(high, does, name) do { if (spots) spots[n] = (Spot){ y, high, does, name }; if (p && hot == n && (does)) bar(p->g, 6, y, WIDE - 12, high, argb(p->look->over, 1)); n++; } while (0)
#define GAP() do { if (p) bar(p->g, PAD, y + 5, WIDE - PAD * 2, 1, argb(p->look->line, 1)); y += 11; } while (0)
    if (*s->line) { if (p) words(p, s->line, PAD, y + 5, WIDE - PAD * 2, SMALL, p->look->quiet, DT_LEFT); y += 26; }
    if (p) draw_chart(p, s, y, range, over, shown);
    y += CHART_H + 4;
    if (*s->head) {
        if (p) words(p, s->head, PAD, y + 3, WIDE - PAD * 2, HEAD, p->look->quiet, DT_LEFT);
        y += 24;
    }
    for (int pass = 0; pass < 2; pass++) {
        const int many = pass ? s->last_count : s->row_count;
        if (pass && many) { GAP(); if (p) words(p, L"Recent sessions", PAD, y + 1, WIDE - PAD * 2, HEAD, p->look->quiet, DT_LEFT); y += 22; }
        for (int i = 0; i < many; i++) {
            Row *r = pass ? &s->last[i] : &s->rows[i];
            const double high = r->two ? SHOWN : 26;
            wchar_t ago[40];
            const wchar_t *more = r->more;
            bool now = false;
            if (pass) {
                const long t = (long)(now_s() - (int64_t)number(r->more));
                now = t < 120;
                if (now) wcscpy(ago, L"now"); else if (t < 3600) swprintf(ago, 40, L"%ld min", t / 60); else if (t < 86400) swprintf(ago, 40, L"%ld h", t / 3600); else swprintf(ago, 40, L"%ld d", t / 86400);
                more = ago;
            }
            SPOT(high, r->on ? (pass ? 'n' : r->what) : 0, r->id);
            if (p) {
                const double wide = width_of(p, more, BODY);
                if (pass) draw_cell(p->g, PAD + 5, y + 13, 3, now ? 1 : 0, 0, now ? p->look->text : p->look->faint, p->look->red);
                else if (*more) draw_cell(p->g, PAD + 5, y + 13, 4.5, r->level, 0, p->look->text, p->look->red);
                words(p, r->name, PAD + 20, y + 3, WIDE - PAD * 2 - 32 - wide, BODY, p->look->text, DT_LEFT);
                words(p, more, WIDE - PAD - wide - 2, y + 3, wide + 2, BODY, r->grew ? p->look->red : p->look->quiet, DT_RIGHT);
                if (*r->note) words(p, r->note, PAD + 20, y + 20, WIDE - PAD * 2 - 20, SMALL, p->look->quiet, DT_LEFT | DT_PATH_ELLIPSIS);
            }
            y += high;
        }
    }
    GAP();
    SPOT(30, 'o', NULL);
    if (p) words(p, L"Open Bloodwork", PAD, y + 5, 200, BODY, p->look->text, DT_LEFT);
    y += 30;
    SPOT(30, 's', NULL);
    if (p) words(p, L"Settings…", PAD, y + 5, 200, BODY, p->look->text, DT_LEFT);
    y += 30;
    GAP();
    SPOT(30, 'q', NULL);
    if (p) words(p, L"Quit Bloodwork", PAD, y + 5, 200, BODY, p->look->text, DT_LEFT);
    y += 36;
    if (count) *count = n;
    return y;
#undef SPOT
#undef GAP
}

static void draw_all(HDC dc, double k, const Look *look, double x, Sheet *s, int range, double over, double shown, int hot) {
    plus_on();
    Pen p = { .dc = dc, .k = k, .look = look, .font = { made(13, FW_NORMAL, k), made(11.5, FW_NORMAL, k), made(11.5, FW_SEMIBOLD, k), made(10, FW_NORMAL, k), made(13, FW_SEMIBOLD, k) } };
    POINT was;
    SetViewportOrgEx(dc, (int)lround(x * k), 0, &was);
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ font = GetCurrentObject(dc, OBJ_FONT);
    GdipCreateFromHDC(dc, &p.g);
    GdipSetSmoothingMode(p.g, 4);
    GdipSetPixelOffsetMode(p.g, 4);
    GdipScaleWorldTransform(p.g, (float)k, (float)k, 0);
    lay(&p, s, range, over, shown, hot, NULL, NULL);
    GdipDeleteGraphics(p.g);
    SelectObject(dc, font);
    for (int i = 0; i < 5; i++) DeleteObject(p.font[i]);
    SetViewportOrgEx(dc, was.x, was.y, NULL);
}

// ---- The icon

// The cell in the middle is the disk, and fills as that does. The six around it are the rows below the
// diagram, clockwise from the top. `scan` from 0 to 1 is how away around the light is while all is read, or below 0.
static void draw_icon(void *g, double size, double alarm, const double *grown, size_t many, uint64_t shortage, double scan, COLORREF line, COLORREF red) {
    const double u = size / 18, r = 2.6 * u, away = 6.2 * u, mid = size / 2;
    for (int i = 0; i < 6; i++) {
        const double turn = M_PI / 2 - i * M_PI / 3, x = mid + cos(turn) * away, y = mid - sin(turn) * away;
        if (scan >= 0) {
            const double ago = fmod(scan - i / 6.0 + 1, 1), light = fmax(exp(-ago * 4.5), exp(-(1 - ago) * 16));
            dot(g, x, y, r * (.5 + .5 * light), argb(line, .28 + .72 * light));
        } else draw_cell(g, x, y, r, level_of((size_t)i + 1, alarm, grown, many, shortage), is_red((size_t)i + 1, shortage), line, red);
    }
    if (scan >= 0) { const double beat = .5 - .5 * cos(scan * 4 * M_PI); dot(g, mid, mid, r * (.55 + .4 * beat), argb(line, .5 + .5 * beat)); }
    else draw_cell(g, mid, mid, r, level_of(0, alarm, grown, many, shortage), is_red(0, shortage), line, red);
}

// The same for the taskbar, put together from the drawings of tools/make-dock-icon.py: the slide, and below it a
// row each of empty, filled and red cells.
static void draw_big_icon(void *g, double size, double alarm, const double *grown, size_t many, uint64_t shortage) {
    enum { SLIDE = 512, BOX = 168 };
    static const uint8_t raw[] = {
#embed "../native/dock.png"
    };
    static void *all;
    if (!all) { IStream *from = SHCreateMemStream(raw, sizeof raw); if (!from || GdipCreateBitmapFromStream(from, &all) != 0) { all = NULL; return; } }
    // The slide has room for a shadow around it, which the taskbar doesn't want.
    const float k = (float)(size / 424), off = (float)(size / 2 - 256 * (size / 424)), box = BOX * k;
    GdipSetInterpolationMode(g, 7);
    GdipDrawImageRectRect(g, all, off, off, SLIDE * k, SLIDE * k, 0, 0, SLIDE, SLIDE, 2, NULL, NULL, NULL);
    for (size_t i = 0; i < 7; i++) {
        const double turn = M_PI / 2 - ((double)i - 1) * M_PI / 3, away = i ? 122 : 0;
        const int row = is_red(i, shortage) ? 2 : level_of(i, alarm, grown, many, shortage) > 0 ? 1 : 0;
        GdipDrawImageRectRect(g, all, off + (float)(256 + cos(turn) * away - BOX / 2) * k, off + (float)(256 - sin(turn) * away - BOX / 2) * k, box, box,
            (float)i * BOX, (float)(SLIDE + row * BOX), BOX, BOX, 2, NULL, NULL, NULL);
    }
}

// The window has it in the taskbar and in Alt+Tab.
static void show_big_icon(const double *grown, size_t many) {
    static HICON shown;
    static double was[ROWS + 2];
    static HWND on;
    AcquireSRWLockShared(&g_mu);
    double now[ROWS + 2] = { round(g_said.alarm * 50), (double)g_said.shortage };
    const double alarm = g_said.alarm;
    ReleaseSRWLockShared(&g_mu);
    for (size_t i = 0; i < many; i++) now[i + 2] = grown[i];
    const HWND w = g_window;
    if (!w || (w == on && memcmp(now, was, sizeof now) == 0)) return;
    plus_on();
    const int size = GetSystemMetricsForDpi(SM_CXICON, GetDpiForWindow(w)) * 2;
    void *bits = NULL, *g = NULL;
    HICON icon = NULL;
    if (GdipCreateBitmapFromScan0(size, size, 0, 0x26200A, NULL, &bits) != 0) return;
    GdipGetImageGraphicsContext(bits, &g);
    draw_big_icon(g, size, alarm, grown, many, (uint64_t)now[1]);
    GdipDeleteGraphics(g);
    GdipCreateHICONFromBitmap(bits, &icon);
    GdipDisposeImage(bits);
    if (!icon) return;
    memcpy(was, now, sizeof was); on = w;
    SendMessageTimeoutW(w, WM_SETICON, ICON_BIG, (LPARAM)icon, SMTO_ABORTIFHUNG, 500, NULL);
    if (shown) DestroyIcon(shown);
    shown = icon;
}

static HICON icon_now(double scan) {
    plus_on();
    const int size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    const bool light = is_light(L"SystemUsesLightTheme");
    void *bits = NULL, *g = NULL;
    HICON icon = NULL;
    double grown[ROWS];
    AcquireSRWLockShared(&g_mu);
    const size_t many = dots_of(grown);
    if (GdipCreateBitmapFromScan0(size, size, 0, 0x26200A, NULL, &bits) == 0) {
        GdipGetImageGraphicsContext(bits, &g);
        GdipSetSmoothingMode(g, 4);
        GdipSetPixelOffsetMode(g, 4);
        draw_icon(g, size, g_said.alarm, grown, many, g_said.shortage, scan, light ? RGB(20, 20, 20) : RGB(255, 255, 255), RGB(255, 59, 48));
        GdipDeleteGraphics(g);
        GdipCreateHICONFromBitmap(bits, &icon);
        GdipDisposeImage(bits);
    }
    ReleaseSRWLockShared(&g_mu);
    return icon;
}

static void show_icon(double scan) {
    static HICON shown;
    static bool there;
    NOTIFYICONDATAW d = { .cbSize = sizeof d, .hWnd = g_tray, .uID = 1, .uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP, .uCallbackMessage = HEAR, .uVersion = NOTIFYICON_VERSION_4 };
    double grown[ROWS];
    AcquireSRWLockShared(&g_mu);
    const size_t n = dots_of(grown);
    wchar_t *free_ = copied(g_said.words);
    ReleaseSRWLockShared(&g_mu);
    show_big_icon(grown, n);
    if (free_ && wcschr(free_, L'\n')) *wcschr(free_, L'\n') = 0;
    if (scan >= 0) wcscpy(d.szTip, L"Bloodwork, scanning");
    else swprintf(d.szTip, 128, n == 1 ? L"%.60ls\n%zu place grew lately" : n ? L"%.60ls\n%zu places grew lately" : L"%.60ls\nNothing grew much lately", free_ ? free_ : L"Bloodwork", n);
    free(free_);
    d.hIcon = icon_now(scan);
    if (there && !Shell_NotifyIconW(NIM_MODIFY, &d)) there = false;
    if (!there) { there = Shell_NotifyIconW(NIM_ADD, &d); if (there) Shell_NotifyIconW(NIM_SETVERSION, &d); }
    if (shown) DestroyIcon(shown);
    shown = d.hIcon;
}

// ---- The flyout

static struct { Sheet sheet; Spot spots[24]; int count, hot; double over, k; } F = { .hot = -1, .over = -1 };

// The time the list is about, or 0 when it's about all of the diagram.
static double time_shown(void) { return F.over >= 0 ? time_at(g_range, F.over) : g_pin; }

static void refill(void) {
    AcquireSRWLockShared(&g_mu);
    free(F.sheet.raw);
    fill(&F.sheet, g_range, time_shown());
    const double high = lay(NULL, &F.sheet, g_range, -1, 0, -1, F.spots, &F.count);
    ReleaseSRWLockShared(&g_mu);
    // It grows upwards, away from the taskbar.
    RECT r;
    GetWindowRect(g_fly, &r);
    const int w = (int)lround(WIDE * F.k), h = (int)lround(high * F.k);
    HMONITOR m = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
    MONITORINFO about = { .cbSize = sizeof about };
    GetMonitorInfoW(m, &about);
    const bool below = r.top - about.rcWork.top < about.rcWork.bottom - r.bottom;
    const int y = below ? r.top : (int)fmax(about.rcWork.top, r.bottom - h);
    SetWindowPos(g_fly, HWND_TOPMOST, r.left, y, w, h, SWP_NOACTIVATE);
    InvalidateRect(g_fly, NULL, FALSE);
}

static void hide(void) { ShowWindow(g_fly, SW_HIDE); }

static void show(void) {
    static ULONGLONG closed;
    // The click that closes it is on the icon, too.
    if (IsWindowVisible(g_fly)) { hide(); closed = GetTickCount64(); return; }
    if (GetTickCount64() - closed < 200) return;
    NOTIFYICONIDENTIFIER who = { .cbSize = sizeof who, .hWnd = g_tray, .uID = 1 };
    RECT icon;
    POINT at;
    if (FAILED(Shell_NotifyIconGetRect(&who, &icon))) { GetCursorPos(&at); icon = (RECT){ at.x, at.y, at.x, at.y }; }
    MONITORINFO about = { .cbSize = sizeof about };
    HMONITOR m = MonitorFromRect(&icon, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(m, &about);
    SetWindowPos(g_fly, HWND_TOPMOST, icon.left, icon.top, 10, 10, SWP_NOACTIVATE);
    F.k = GetDpiForWindow(g_fly) / 96.0;
    AcquireSRWLockShared(&g_mu);
    free(F.sheet.raw);
    g_pin = 0;
    fill(&F.sheet, g_range, 0);
    const double high = lay(NULL, &F.sheet, g_range, -1, 0, -1, NULL, NULL);
    ReleaseSRWLockShared(&g_mu);
    const int w = (int)lround(WIDE * F.k), h = (int)lround(high * F.k), gap = (int)lround(12 * F.k);
    int x = (icon.left + icon.right - w) / 2, y = icon.top > (about.rcWork.top + about.rcWork.bottom) / 2 ? about.rcWork.bottom - h - gap : about.rcWork.top + gap;
    x = (int)fmin(fmax(x, about.rcWork.left + gap), about.rcWork.right - w - gap);
    SetWindowPos(g_fly, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
    const BOOL dark = !is_light(L"AppsUseLightTheme");
    const DWORD round = 2;
    DwmSetWindowAttribute(g_fly, 20, &dark, sizeof dark);
    DwmSetWindowAttribute(g_fly, 33, &round, sizeof round);
    F.hot = -1; F.over = -1;
    refill();
    atomic_store(&g_opened, true);
    atomic_store(&g_asks, true);
    ShowWindow(g_fly, SW_SHOW);
    SetForegroundWindow(g_fly);
}

static void pick(int i) {
    if (i < 0 || i >= F.count || !F.spots[i].what) return;
    if (F.spots[i].id) { AcquireSRWLockExclusive(&g_mu); g_session_len = win_utf8(F.spots[i].id, wcslen(F.spots[i].id), (uint8_t *)g_session, sizeof g_session); ReleaseSRWLockExclusive(&g_mu); }
    hide();
    // Only a program in front may put another window there, and that's this one now.
    AllowSetForegroundWindow(GetCurrentProcessId());
    bloodwork_ui_send((uint8_t)F.spots[i].what);
}

static LRESULT CALLBACK fly_hears(HWND w, UINT what, WPARAM a, LPARAM b) {
    const double x = GET_X_LPARAM(b) / (F.k > 0 ? F.k : 1), y = GET_Y_LPARAM(b) / (F.k > 0 ? F.k : 1), top = 6 + (F.sheet.line && *F.sheet.line ? 26 : 0);
    switch (what) {
        case WM_ACTIVATE: if (LOWORD(a) == WA_INACTIVE) hide(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC to = BeginPaint(w, &ps), dc = CreateCompatibleDC(to);
            RECT r;
            GetClientRect(w, &r);
            HBITMAP bits = CreateCompatibleBitmap(to, r.right, r.bottom);
            HGDIOBJ was = SelectObject(dc, bits);
            const Look *look = is_light(L"AppsUseLightTheme") ? &LIGHT : &DARK;
            HBRUSH back = CreateSolidBrush(look->back);
            FillRect(dc, &r, back);
            DeleteObject(back);
            AcquireSRWLockShared(&g_mu);
            draw_all(dc, F.k, look, 0, &F.sheet, g_range, F.over, time_shown(), F.hot);
            ReleaseSRWLockShared(&g_mu);
            BitBlt(to, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
            SelectObject(dc, was);
            DeleteObject(bits);
            DeleteDC(dc);
            EndPaint(w, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            int hot = -1;
            for (int i = 0; i < F.count; i++) if (F.spots[i].what && y >= F.spots[i].y && y < F.spots[i].y + F.spots[i].h) hot = i;
            const double over = y > top + 30 && y < top + CHART_H - 36 ? x : -1;
            const bool moved = over != F.over;
            if (hot != F.hot || moved) { F.hot = hot; F.over = over; if (moved) refill(); else InvalidateRect(w, NULL, FALSE); }
            TrackMouseEvent(&(TRACKMOUSEEVENT){ sizeof(TRACKMOUSEEVENT), TME_LEAVE, w, 0 });
            return 0;
        }
        case WM_MOUSELEAVE: F.hot = -1; F.over = -1; refill(); return 0;
        case WM_LBUTTONUP:
            for (int i = 0; i < 3; i++) if (y >= top && y < top + 30 && x >= WIDE - PAD - 46 * (3 - i) && x < WIDE - PAD - 46 * (2 - i)) { g_range = i; g_pin = 0; refill(); return 0; }
            if (F.over >= 0) { if (F.sheet.until > 0) g_pin = g_pin > F.sheet.since && g_pin <= F.sheet.until ? 0 : time_shown(); refill(); return 0; }
            pick(F.hot);
            return 0;
        case WM_KEYDOWN:
            if (a == VK_ESCAPE) hide();
            if (a == VK_RETURN) pick(F.hot);
            if (a == VK_LEFT || a == VK_RIGHT) { g_range = (g_range + (a == VK_RIGHT ? 1 : 2)) % 3; g_pin = 0; refill(); }
            if ((a == VK_DOWN || a == VK_UP) && F.count) { for (int i = 0; i < F.count; i++) { F.hot = (F.hot + (a == VK_DOWN ? 1 : F.hot < 0 ? 0 : F.count - 1) + F.count) % F.count; if (F.spots[F.hot].what) break; } InvalidateRect(w, NULL, FALSE); }
            return 0;
    }
    return DefWindowProcW(w, what, a, b);
}

static LRESULT CALLBACK tray_hears(HWND w, UINT what, WPARAM a, LPARAM b) {
    static int step;
    if (what == HEAR) { if (LOWORD(b) == NIN_SELECT || LOWORD(b) == NIN_KEYSELECT || LOWORD(b) == WM_CONTEXTMENU) show(); return 0; }
    // Explorer started again, and has forgotten the icon.
    if (what == g_again && g_again) { show_icon(-1); return 0; }
    if (what == FILL || (what == WM_SETTINGCHANGE && b && !wcscmp((const wchar_t *)b, L"ImmersiveColorSet"))) {
        AcquireSRWLockShared(&g_mu);
        const bool busy = g_said.busy;
        ReleaseSRWLockShared(&g_mu);
        BOOL moves = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moves, 0);
        if (busy) { if (moves) SetTimer(w, 1, 66, NULL); show_icon((double)step / SCAN_STEPS); } else { KillTimer(w, 1); show_icon(-1); }
        if (IsWindowVisible(g_fly)) refill();
        return 0;
    }
    if (what == WM_TIMER) { step = (step + 1) % SCAN_STEPS; show_icon((double)step / SCAN_STEPS); return 0; }
    if (what == WM_ENDSESSION && a) { bloodwork_ui_send('q'); Sleep(1500); }
    return DefWindowProcW(w, what, a, b);
}

static void live(void *none) {
    (void)none;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HINSTANCE me = GetModuleHandleW(NULL);
    WNDCLASSEXW a = { .cbSize = sizeof a, .lpfnWndProc = tray_hears, .hInstance = me, .lpszClassName = L"BloodworkTray" }, b = { .cbSize = sizeof b, .style = CS_DROPSHADOW, .lpfnWndProc = fly_hears, .hInstance = me, .hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW), .lpszClassName = L"BloodworkFlyout" };
    RegisterClassExW(&a);
    RegisterClassExW(&b);
    g_again = RegisterWindowMessageW(L"TaskbarCreated");
    HWND tray = CreateWindowExW(WS_EX_TOOLWINDOW, a.lpszClassName, L"Bloodwork", WS_POPUP, 0, 0, 0, 0, NULL, NULL, me, NULL);
    g_fly = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, b.lpszClassName, L"Bloodwork", WS_POPUP, 0, 0, 10, 10, NULL, NULL, me, NULL);
    g_tray = tray;
    PostMessageW(tray, FILL, 0, 0);
    for (MSG m; GetMessageW(&m, NULL, 0, 0) > 0;) { TranslateMessage(&m); DispatchMessageW(&m); }
}

static void leave(void) { if (g_tray) Shell_NotifyIconW(NIM_DELETE, &(NOTIFYICONDATAW){ .cbSize = sizeof(NOTIFYICONDATAW), .hWnd = g_tray, .uID = 1 }); }
void bloodwork_tray_open(uint64_t window) { (void)window; atexit(leave); win_beside(live, NULL); }

static void take(wchar_t **into, const uint8_t *raw, uint64_t n) { free(*into); *into = win_wide(raw, n); }
static void tell(void) { if (g_tray) PostMessageW(g_tray, FILL, 0, 0); }

void bloodwork_tray_status(const uint8_t *line, uint64_t len, uint64_t busy) {
    AcquireSRWLockExclusive(&g_mu); take(&g_said.line, line, len); g_said.busy = busy != 0; ReleaseSRWLockExclusive(&g_mu); tell();
}
void bloodwork_tray_growth(const uint8_t *points, uint64_t points_len, int64_t size, double alarm, uint64_t shortage, const uint8_t *said, uint64_t said_len) {
    AcquireSRWLockExclusive(&g_mu);
    free(g_said.points);
    g_said.points = malloc(points_len + 16);
    g_said.count = g_said.points ? points_len / 16 : 0;
    if (g_said.count) memcpy(g_said.points, points, points_len);
    g_said.size = size; g_said.alarm = alarm; g_said.shortage = shortage;
    take(&g_said.words, said, said_len);
    ReleaseSRWLockExclusive(&g_mu);
    tell();
}
void bloodwork_tray_movers(const uint8_t *lists, uint64_t len) { AcquireSRWLockExclusive(&g_mu); take(&g_said.moved, lists, len); ReleaseSRWLockExclusive(&g_mu); tell(); }
void bloodwork_tray_steps(const uint8_t *lists, uint64_t len) { AcquireSRWLockExclusive(&g_mu); take(&g_said.steps, lists, len); ReleaseSRWLockExclusive(&g_mu); tell(); }
void bloodwork_tray_recent(const uint8_t *lines, uint64_t len) { AcquireSRWLockExclusive(&g_mu); take(&g_said.recent, lines, len); ReleaseSRWLockExclusive(&g_mu); tell(); }
void bloodwork_tray_shows(uint64_t which) { AcquireSRWLockExclusive(&g_mu); g_shows = which; ReleaseSRWLockExclusive(&g_mu); tell(); }
uint64_t bloodwork_tray_opened(void) { return atomic_exchange(&g_opened, false); }
uint64_t bloodwork_tray_asks(void) { return atomic_exchange(&g_asks, false); }
uint64_t bloodwork_tray_session(uint8_t *out, uint64_t room) {
    AcquireSRWLockShared(&g_mu);
    const uint64_t n = g_session_len <= room ? g_session_len : 0;
    memcpy(out, g_session, n);
    ReleaseSRWLockShared(&g_mu);
    return n;
}

// The icon at several stages, and the flyout as it is now for each span, on dark and on light.
uint64_t bloodwork_tray_preview(const uint8_t *path, uint64_t len) {
    const double k = 2, wide = WIDE * 3 + 40;
    Sheet s[3];
    double high = 0;
    double picked[3] = { 0 };
    // The first two with their biggest change picked.
    const wchar_t *at = g_said.steps;
    for (int i = 0; at && i < 2; i++) {
        double most = 0;
        for (; *at && *at != 1; at = wcschr(at, 2) + 1) {
            const wchar_t *to = wcschr(wcschr(at, L'\t') + 1, L'\t') + 1, *came = wcschr(to, L'\t') + 1;
            if (fabs(number(came)) > most) { most = fabs(number(came)); picked[i] = number(to); }
        }
        if (*at) at++;
    }
    for (int i = 0; i < 3; i++) { fill(&s[i], i, picked[i]); high = fmax(high, lay(NULL, &s[i], i, -1, 0, -1, NULL, NULL)); }
    const int w = (int)(wide * k), h = (int)((high + 120) * k);
    BITMAPINFO how = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = w, .biHeight = -h * 2, .biPlanes = 1, .biBitCount = 32 } };
    HDC dc = CreateCompatibleDC(NULL);
    uint8_t *px = NULL;
    HBITMAP bits = CreateDIBSection(dc, &how, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    bool ok = false;
    if (bits) {
        HGDIOBJ was = SelectObject(dc, bits);
        plus_on();
        for (int light = 0; light < 2; light++) {
            const Look *look = light ? &LIGHT : &DARK;
            RECT all = { 0, light * h, w, (light + 1) * h };
            HBRUSH back = CreateSolidBrush(look->back);
            FillRect(dc, &all, back);
            DeleteObject(back);
            void *g = NULL;
            GdipCreateFromHDC(dc, &g);
            GdipSetSmoothingMode(g, 4);
            GdipSetPixelOffsetMode(g, 4);
            static const double shown[8][8] = { { 0 }, { 0, .2 }, { 0, .5, .3, .2 }, { .2, .65, .4 }, { .8, 1, .8, .6, .4, .3, .2 }, { [7] = 1 }, { [7] = 2 }, { [7] = 3 } };
            for (int i = 0; i < 12; i++) for (int little = 0; little < 2; little++) {
                GdipTranslateWorldTransform(g, (float)(little ? 1140 + i * 48 : 24 + i * 88), (float)(light * h + (little ? 36 : 20)), 1);
                draw_icon(g, little ? 32 : 72, i < 8 ? shown[i][0] : 0, i < 8 ? shown[i] + 1 : NULL, i < 8 ? 6 : 0, i < 8 ? (uint64_t)shown[i][7] : 0, i < 8 ? -1 : (i - 8) / 4.0, look->text, RGB(255, 59, 48));
                if (i < 8 && !little) { GdipTranslateWorldTransform(g, 0, (float)(h - 110), 1); draw_big_icon(g, 80, shown[i][0], shown[i] + 1, 6, (uint64_t)shown[i][7]); GdipTranslateWorldTransform(g, 0, (float)(110 - h), 1); }
                GdipTranslateWorldTransform(g, (float)-(little ? 1140 + i * 48 : 24 + i * 88), (float)-(light * h + (little ? 36 : 20)), 1);
            }
            GdipDeleteGraphics(g);
            for (int i = 0; i < 3; i++) {
                HDC part = CreateCompatibleDC(dc);
                const int pw = (int)(WIDE * k), ph = (int)(high * k);
                HBITMAP own = CreateCompatibleBitmap(dc, pw, ph);
                HGDIOBJ old = SelectObject(part, own);
                RECT r = { 0, 0, pw, ph };
                HBRUSH b = CreateSolidBrush(look->back);
                FillRect(part, &r, b);
                DeleteObject(b);
                draw_all(part, k, look, 0, &s[i], i, -1, picked[i], i == 0 ? 0 : -1);
                BitBlt(dc, (int)((10 + i * (WIDE + 10)) * k), light * h + (int)(56 * k), pw, ph, part, 0, 0, SRCCOPY);
                SelectObject(part, old);
                DeleteObject(own);
                DeleteDC(part);
            }
        }
        GdiFlush();
        for (size_t i = 0; i < (size_t)w * (size_t)h * 2; i++) px[i * 4 + 3] = 255;
        wchar_t *to = win_path(path, len);
        ok = to && win_save_png(to, px, (uint32_t)w, (uint32_t)h * 2);
        free(to);
        SelectObject(dc, was);
        DeleteObject(bits);
    }
    DeleteDC(dc);
    for (int i = 0; i < 3; i++) free(s[i].raw);
    return ok;
}
