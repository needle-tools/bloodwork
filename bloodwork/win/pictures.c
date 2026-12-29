// The icons, the letters of pages, and pictures of files. What native/icons.m is on the Mac.
#include "desktop.h"
#include <initguid.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "icons.h"
#define NANOSVG_IMPLEMENTATION
#define NANOSVGRAST_IMPLEMENTATION
#include "../../.deps/nanosvg/nanosvg.h"
#include "../../.deps/nanosvg/nanosvgrast.h"

// What lies beside the program.
static bool beside(const wchar_t *name, wchar_t out[1024], char utf8[3072]) {
    DWORD n = GetModuleFileNameW(NULL, out, 1000);
    while (n && out[n - 1] != L'\\') n--;
    wcscpy(out + n, name);
    utf8[win_utf8(out, wcslen(out), (uint8_t *)utf8, 3071)] = 0;
    return GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES;
}
static const char *icon_font(void) {
    static wchar_t path[1024];
    static char utf8[3072];
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    BOOL first = FALSE;
    InitOnceBeginInitialize(&once, 0, &first, NULL);
    if (first) {
        if (!beside(L"icons.ttf", path, utf8) || !AddFontResourceExW(path, FR_PRIVATE, NULL)) fprintf(stderr, "Can't use %s\n", utf8);
        InitOnceComplete(&once, 0, NULL);
    }
    return utf8;
}
const char *ui_win_compiler(void) {
    static wchar_t path[1024];
    static char utf8[3072];
    return beside(L"dxcompiler.dll", path, utf8) ? utf8 : NULL;
}

// The ui asks for symbols by name. These are ours.
const char *ui_win_icon_font(void) { return icon_font(); }
const char *ui_win_named_icon(const uint8_t *name, uint32_t len) {
    static _Thread_local char code[4];
    for (size_t i = 0; i < sizeof ICON_AT / sizeof *ICON_AT; i++) if (strlen(ICON_AT[i].name) == len && !memcmp(ICON_AT[i].name, name, len)) {
        const unsigned c = 0xE000u + (unsigned)ICON_AT[i].at;
        code[0] = (char)(0xE0 | c >> 12); code[1] = (char)(0x80 | (c >> 6 & 0x3F)); code[2] = (char)(0x80 | (c & 0x3F)); code[3] = 0;
        return code;
    }
    return NULL;
}

// Somewhere to draw text, white on black.
typedef struct { HDC dc; HBITMAP bits; HGDIOBJ was_bits, was_font; HFONT font; uint32_t *px; int w, h; } Board;

static HFONT font_of(const wchar_t *name, int high, int weight) {
    return CreateFontW(-high, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, name);
}

static int CALLBACK found_font(const LOGFONTW *a, const TEXTMETRICW *b, DWORD c, LPARAM yes) { (void)a; (void)b; (void)c; *(bool *)yes = true; return 0; }
// The letters all of one width that the ui uses, too.
static const wchar_t *even_font(void) {
    static const wchar_t *name;
    if (!name) {
        bool there = false;
        HDC dc = GetDC(NULL);
        LOGFONTW want = { .lfCharSet = DEFAULT_CHARSET, .lfFaceName = L"Cascadia Mono" };
        EnumFontFamiliesExW(dc, &want, found_font, (LPARAM)&there, 0);
        ReleaseDC(NULL, dc);
        name = there ? L"Cascadia Mono" : L"Consolas";
    }
    return name;
}

static bool open_board(Board *b, int w, int h, HFONT font) {
    BITMAPINFO how = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = w, .biHeight = -h, .biPlanes = 1, .biBitCount = 32 } };
    *b = (Board){ .dc = CreateCompatibleDC(NULL), .font = font, .w = w, .h = h };
    b->bits = CreateDIBSection(b->dc, &how, DIB_RGB_COLORS, (void **)&b->px, NULL, 0);
    if (!b->dc || !b->bits) return false;
    b->was_bits = SelectObject(b->dc, b->bits);
    b->was_font = SelectObject(b->dc, font);
    SetTextColor(b->dc, RGB(255, 255, 255));
    SetBkMode(b->dc, TRANSPARENT);
    return true;
}
static void close_board(Board *b) {
    if (b->was_font) SelectObject(b->dc, b->was_font);
    if (b->was_bits) SelectObject(b->dc, b->was_bits);
    if (b->bits) DeleteObject(b->bits);
    if (b->dc) DeleteDC(b->dc);
    if (b->font) DeleteObject(b->font);
}
static void wipe(Board *b) { GdiFlush(); memset(b->px, 0, (size_t)b->w * (size_t)b->h * 4); }
// GDI evens out letters for black on white, which makes them thin the other way around.
static uint8_t cover(uint32_t px) { return (uint8_t)(px >> 8 & 255); }

static float width_in(const uint8_t *text, uint64_t len, float size, bool mono, int weight) {
    enum { FINE = 16 };
    wchar_t *s = win_wide(text, len);
    HDC dc = CreateCompatibleDC(NULL);
    HFONT font = font_of(mono ? even_font() : L"Segoe UI", (int)lroundf(size * FINE), weight);
    SIZE box = { 0 };
    if (s && dc && font) { HGDIOBJ was = SelectObject(dc, font); GetTextExtentPoint32W(dc, s, (int)wcslen(s), &box); SelectObject(dc, was); }
    if (font) DeleteObject(font);
    if (dc) DeleteDC(dc);
    free(s);
    return (float)box.cx / FINE;
}
float bloodwork_text_width(const uint8_t *text, uint64_t len, float size, bool mono) { return width_in(text, len, size, mono, FW_NORMAL); }
float bloodwork_strong_width(const uint8_t *text, uint64_t len, float size) { return width_in(text, len, size, false, FW_MEDIUM); }

// As on the Mac: `tile * count` wide, `tile` high.
uint32_t bloodwork_icons(uint8_t *alpha, uint32_t tile, uint32_t room) {
    if (MAP_ICONS > room) return 0;
    icon_font();
    Board b;
    if (open_board(&b, (int)tile, (int)tile, font_of(L"Bloodwork Icons", (int)tile - 4, FW_NORMAL))) for (uint32_t i = 0; i < MAP_ICONS; i++) {
        const wchar_t c = (wchar_t)(0xE000 + i);
        wipe(&b);
        TextOutW(b.dc, 2, 2, &c, 1);
        GdiFlush();
        for (uint32_t y = 0; y < tile; y++) for (uint32_t x = 0; x < tile; x++) alpha[y * tile * MAP_ICONS + i * tile + x] = cover(b.px[y * tile + x]);
    }
    close_board(&b);
    return MAP_ICONS;
}

void bloodwork_letters(uint8_t *atlas, uint32_t across, uint32_t slot_w, uint32_t slot_h, uint32_t first, const uint32_t *codes, uint64_t count) {
    const int w = (int)slot_w * 2, h = (int)slot_h;
    // As big as makes its letters 0.4 of a row wide.
    HDC dc = CreateCompatibleDC(NULL);
    HFONT try = font_of(even_font(), 1000, FW_NORMAL);
    HGDIOBJ was = SelectObject(dc, try);
    SIZE one = { 550, 0 };
    GetTextExtentPoint32W(dc, L"0", 1, &one);
    SelectObject(dc, was); DeleteObject(try); DeleteDC(dc);
    Board b;
    if (open_board(&b, w, h, font_of(even_font(), (int)lround(1000 * 0.4 * slot_h / one.cx), FW_NORMAL))) {
        TEXTMETRICW m;
        GetTextMetricsW(b.dc, &m);
        SetGraphicsMode(b.dc, GM_ADVANCED);
        uint32_t slot = first;
        for (uint64_t i = 0; i < count; i++) {
            const uint32_t c = codes[i];
            const bool wide = (c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF)
                || (c >= 0xFE30 && c <= 0xFE6F) || (c >= 0xFF00 && c <= 0xFF60) || (c >= 0x1F300 && c <= 0x1FAFF) || (c >= 0x20000 && c <= 0x3FFFD);
            const uint32_t cells = wide ? 2 : 1;
            // It doesn't start in the last place of a row.
            if (wide && slot % (across / slot_w) == across / slot_w - 1) slot++;
            const size_t left = slot % (across / slot_w), top = slot / (across / slot_w);
            slot += cells;
            wchar_t s[2] = { (wchar_t)c, 0 };
            int n = 1;
            if (c >= 0x10000) { s[0] = (wchar_t)(0xD800 + ((c - 0x10000) >> 10)); s[1] = (wchar_t)(0xDC00 + ((c - 0x10000) & 0x3FF)); n = 2; }
            SIZE box;
            wipe(&b);
            GetTextExtentPoint32W(b.dc, s, n, &box);
            const double room = slot_w * cells, most = 0.4 * slot_h * cells, fit = box.cx > most * 1.08 ? most / box.cx : 1;
            // One from another font may be wider than its place.
            XFORM move = { .eM11 = (float)fit, .eM22 = (float)fit, .eDx = (float)((room - box.cx * fit) / 2), .eDy = (float)((slot_h - m.tmHeight * fit) / 2) };
            SetWorldTransform(b.dc, &move);
            TextOutW(b.dc, 0, 0, s, n);
            ModifyWorldTransform(b.dc, NULL, MWT_IDENTITY);
            GdiFlush();
            for (size_t y = 0; y < slot_h; y++) for (size_t x = 0; x < slot_w * cells; x++) atlas[(top * slot_h + y) * across + left * slot_w + x] = cover(b.px[y * (size_t)w + x]);
        }
    }
    close_board(&b);
}

typedef struct { uint8_t *data; uint32_t w, h; } Shot;

static bool ends_in(const wchar_t *path, const wchar_t *end) { const size_t n = wcslen(path), k = wcslen(end); return n >= k && !_wcsicmp(path + n - k, end); }

static Shot *drawing(const wchar_t *path, float *size, int most) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER n;
    Shot *p = NULL;
    if (f == INVALID_HANDLE_VALUE) return NULL;
    char *text = GetFileSizeEx(f, &n) && n.QuadPart < 32 << 20 ? malloc((size_t)n.QuadPart + 1) : NULL;
    DWORD got = 0;
    if (text && ReadFile(f, text, (DWORD)n.QuadPart, &got, NULL)) {
        text[got] = 0;
        NSVGimage *image = nsvgParse(text, "px", 96);
        NSVGrasterizer *r = image && image->width > 0 && image->height > 0 && image->shapes ? nsvgCreateRasterizer() : NULL;
        if (r) {
            const float fit = (float)most / fmaxf(image->width, image->height);
            const int w = (int)fmaxf(1, roundf(image->width * fit)), h = (int)fmaxf(1, roundf(image->height * fit));
            uint8_t *data = calloc((size_t)w * (size_t)h, 4);
            p = data ? malloc(sizeof *p) : NULL;
            if (p) {
                nsvgRasterize(r, image, 0, 0, fit, data, w, h, w * 4);
                for (size_t i = 0; i < (size_t)w * (size_t)h; i++) for (int k = 0; k < 3; k++) data[i * 4 + k] = (uint8_t)(data[i * 4 + k] * data[i * 4 + 3] / 255);
                *p = (Shot){ data, (uint32_t)w, (uint32_t)h };
                size[0] = image->width; size[1] = image->height;
            } else free(data);
            nsvgDeleteRasterizer(r);
        }
        if (image) nsvgDelete(image);
    }
    free(text);
    CloseHandle(f);
    return p;
}

#define DROP(p) do { if (p) (p)->lpVtbl->Release(p); } while (0)

// Reads a picture, or what Explorer shows for a file, to at most `most` points a side. Gives a handle
// for the map and the picture's own size, or 0. Slow, so not for the ui's thread.
static uint64_t shot_of(wchar_t *path, const uint8_t *bytes, uint64_t len, bool any, uint64_t most, float *size) {
    const int MOST = most > 2048 ? 2048 : (int)most;
    IWICStream *held = NULL;
    Shot *p = NULL;
    const bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    IWICImagingFactory *all = NULL;
    IWICBitmapDecoder *file = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICMetadataQueryReader *about = NULL;
    IWICBitmap *shown = NULL;
    IWICBitmapScaler *scaled = NULL;
    IWICFormatConverter *plain = NULL;
    IWICBitmapFlipRotator *turned = NULL;
    IWICBitmapSource *from = NULL;
    UINT w = 0, h = 0;
    WICBitmapTransformOptions turn = WICBitmapTransformRotate0;
    if (path && ends_in(path, L".svg")) { p = drawing(path, size, MOST); goto done; }
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&all))) goto done;
    if (any) {
        IShellItemImageFactory *item = NULL;
        HBITMAP bits = NULL;
        // Only a picture of what's inside. An icon for the kind of file says nothing.
        if (SUCCEEDED(SHCreateItemFromParsingName(path, NULL, &IID_IShellItemImageFactory, (void **)&item))) {
            if (SUCCEEDED(item->lpVtbl->GetImage(item, (SIZE){ MOST / 2, MOST / 2 }, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &bits))) {
                IWICImagingFactory_CreateBitmapFromHBITMAP(all, bits, NULL, WICBitmapUsePremultipliedAlpha, &shown);
                DeleteObject(bits);
            }
            DROP(item);
        }
        from = (IWICBitmapSource *)shown;
    } else {
        if (!path && (FAILED(IWICImagingFactory_CreateStream(all, &held)) || FAILED(IWICStream_InitializeFromMemory(held, (BYTE *)bytes, (DWORD)len)))) goto done;
        if (FAILED(path ? IWICImagingFactory_CreateDecoderFromFilename(all, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &file) : IWICImagingFactory_CreateDecoderFromStream(all, (IStream *)held, NULL, WICDecodeMetadataCacheOnDemand, &file)) || FAILED(IWICBitmapDecoder_GetFrame(file, 0, &frame))) goto done;
        from = (IWICBitmapSource *)frame;
        // How the camera was held.
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(IWICBitmapFrameDecode_GetMetadataQueryReader(frame, &about)) && SUCCEEDED(IWICMetadataQueryReader_GetMetadataByName(about, L"System.Photo.Orientation", &v)) && v.vt == VT_UI2) {
            static const WICBitmapTransformOptions held[9] = { WICBitmapTransformRotate0, WICBitmapTransformRotate0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180, WICBitmapTransformFlipVertical,
                WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate90, WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate270 };
            if (v.uiVal < 9) turn = held[v.uiVal];
        }
        PropVariantClear(&v);
    }
    if (!from || FAILED(from->lpVtbl->GetSize(from, &w, &h)) || !w || !h) goto done;
    const double fit = fmin(1, MOST / fmax(w, h));
    const UINT pw = (UINT)fmax(1, round(w * fit)), ph = (UINT)fmax(1, round(h * fit));
    if (FAILED(IWICImagingFactory_CreateBitmapScaler(all, &scaled)) || FAILED(IWICBitmapScaler_Initialize(scaled, from, pw, ph, WICBitmapInterpolationModeFant))) goto done;
    if (FAILED(IWICImagingFactory_CreateFormatConverter(all, &plain))
        || FAILED(IWICFormatConverter_Initialize(plain, (IWICBitmapSource *)scaled, &GUID_WICPixelFormat32bppPRGBA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) goto done;
    if (FAILED(IWICImagingFactory_CreateBitmapFlipRotator(all, &turned)) || FAILED(IWICBitmapFlipRotator_Initialize(turned, (IWICBitmapSource *)plain, turn))) goto done;
    const bool over = turn & WICBitmapTransformRotate90;
    const UINT tw = over ? ph : pw, th = over ? pw : ph;
    uint8_t *data = calloc((size_t)tw * th, 4);
    if (data && SUCCEEDED(IWICBitmapFlipRotator_CopyPixels(turned, NULL, tw * 4, tw * th * 4, data)) && (p = malloc(sizeof *p))) {
        *p = (Shot){ data, tw, th };
        size[0] = (float)(over ? h : w); size[1] = (float)(over ? w : h);
    } else free(data);
done:
    DROP(turned); DROP(plain); DROP(scaled); DROP(shown); DROP(about); DROP(frame); DROP(file); DROP(held); DROP(all);
    if (com) CoUninitialize();
    free(path);
    return (uint64_t)(uintptr_t)p;
}

uint64_t bloodwork_picture_read(const uint8_t *raw, uint64_t len, bool any, uint64_t most, float *size, uint64_t room) {
    wchar_t *path = win_shown(raw, len);
    if (room < 2 || !path) { free(path); return 0; }
    return shot_of(path, NULL, 0, any, most, size);
}

// The same for a picture that isn't in a file of its own.
uint64_t bloodwork_picture_of(const uint8_t *bytes, uint64_t len, float *size, uint64_t room) {
    return room < 2 || !len || len > UINT32_MAX ? 0 : shot_of(NULL, bytes, len, false, 2048, size);
}

void bloodwork_picture_drop(uint64_t handle);
// A small picture as a square of colours, not multiplied by how clear they are. It's in the middle when it isn't square.
uint64_t bloodwork_small_icon(const uint8_t *bytes, uint64_t len, uint64_t side, uint8_t *out, uint64_t room) {
    if (!len || !side || side > 512 || room < side * side * 4) return 0;
    float size[2] = { 0 };
    Shot *p = (Shot *)(uintptr_t)bloodwork_picture_of(bytes, len, size, 2);
    if (!p) return 0;
    memset(out, 0, side * side * 4);
    const double fit = (double)side / (p->w > p->h ? p->w : p->h), left = (side - p->w * fit) / 2, top = (side - p->h * fit) / 2;
    for (uint64_t y = 0; y < side; y++) for (uint64_t x = 0; x < side; x++) {
        // The average of all points that fall into this one.
        const double x0 = fmax(0, (x - left) / fit), x1 = fmin(p->w, (x + 1 - left) / fit), y0 = fmax(0, (y - top) / fit), y1 = fmin(p->h, (y + 1 - top) / fit);
        double sum[4] = { 0 }, all = 0;
        for (uint32_t j = (uint32_t)y0; j < y1 && j < p->h; j++) for (uint32_t i = (uint32_t)x0; i < x1 && i < p->w; i++) {
            const double part = (fmin(i + 1, x1) - fmax(i, x0)) * (fmin(j + 1, y1) - fmax(j, y0));
            if (part <= 0) continue;
            for (int c = 0; c < 4; c++) sum[c] += part * p->data[((size_t)j * p->w + i) * 4 + c];
            all += part;
        }
        if (all <= 0 || sum[3] <= 0) continue;
        uint8_t *to = out + (y * side + x) * 4;
        for (int c = 0; c < 3; c++) to[c] = (uint8_t)fmin(255, sum[c] * 255 / sum[3] + 0.5);
        to[3] = (uint8_t)fmin(255, sum[3] / all + 0.5);
    }
    bloodwork_picture_drop((uint64_t)(uintptr_t)p);
    return 1;
}
