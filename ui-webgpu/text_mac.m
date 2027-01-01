// CoreText text for Blood ui's wgpu renderer on macOS: the ui_text_* half of ui_linux.h that
// linux/text_linux.c fills with HarfBuzz and FreeType. Same atlas, same GlyphInst, same layout rules
// (one line centred on its rect with an ellipsis when it overflows; runs taller than 2.2 lines wrap).
// The clip and polarity handling in ui_text_shape_band follows text_linux.c.
//
// Faces 8..11 are SF Symbols at the four system weights: such a run's text is the symbol's name.
#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#include <os/lock.h>
#include "ui_linux.h"
#include "../ui_ime.h"
#include "../ui_clips.h"

#define FONT_CAP      128u
#define FONT_ID_CAP   512u
#define GLYPH_BITS    14u
#define GLYPH_CAP     (1u << GLYPH_BITS)
#define LINE_CAP      4096u
#define LINE_TEXT_MAX 512u
#define GLYPH_MAX_PX  512
#define MAX_LINES     64u
#define FACE_SYMBOL   8u

typedef struct { uint32_t key; CTFontRef font; uint64_t used; } SizedFont;
typedef struct { uint64_t key; uint16_t x, y, w, h; int16_t bx, by; bool used; } GlyphEntry;
typedef struct {
    uint64_t  hash;
    CTLineRef line;
    uint8_t  *text;
    uint32_t  len;
    uint32_t  key;
    float     fit;   // width it was cut to, or 0 for the whole line
    float     width;
} LineEntry;

struct UiText {
    os_unfair_lock      mu;
    float               scale;
    CTFontDescriptorRef faces[UI_FACE_SLOTS];
    SizedFont           fonts[FONT_CAP];
    uint64_t            clock;
    CTFontRef           ids[FONT_ID_CAP];
    uint32_t            id_count;
    GlyphEntry          glyphs[GLYPH_CAP];
    LineEntry           lines[LINE_CAP];
    uint8_t            *atlas;
    uint32_t            shelf_x, shelf_y, shelf_h, dirty_y0, dirty_y1;
    bool                atlas_full;
};

static float srgb_to_lin(uint8_t c) {
    float s = (float)c / 255.0f;
    return s <= 0.04045f ? s / 12.92f : powf((s + 0.055f) / 1.055f, 2.4f);
}

static uint16_t size_milli_of(float pt) {
    if (!(pt > 0.0f) || !isfinite(pt)) return 0u;
    if (pt >= 1023.984375f) return 65535u;
    long long sm = llround((double)pt * 64.0);
    return (uint16_t)(sm < 1 ? 1 : sm);
}

static void forget_lines(UiText *t) {
    for (uint32_t i = 0; i < LINE_CAP; i++) {
        if (t->lines[i].line) CFRelease(t->lines[i].line);
        free(t->lines[i].text);
    }
    memset(t->lines, 0, sizeof(t->lines));
}

static void forget_glyphs(UiText *t) {
    memset(t->glyphs, 0, sizeof(t->glyphs));
    memset(t->atlas, 0, (size_t)UI_ATLAS_DIM * UI_ATLAS_DIM);
    for (uint32_t i = 0; i < t->id_count; i++) CFRelease(t->ids[i]);
    t->id_count = 0;
    t->shelf_x = 1; t->shelf_y = 1; t->shelf_h = 0;
    t->dirty_y0 = 0; t->dirty_y1 = UI_ATLAS_DIM;
    t->atlas_full = false;
}

static void forget_fonts(UiText *t) {
    for (uint32_t i = 0; i < FONT_CAP; i++) if (t->fonts[i].font) CFRelease(t->fonts[i].font);
    memset(t->fonts, 0, sizeof(t->fonts));
}

// The one the window draws with. ui_text_drawn_width measures with its fonts.
static UiText *drawn;
static os_unfair_lock drawn_mu = OS_UNFAIR_LOCK_INIT;

UiText *ui_text_create(float scale) {
    UiText *t = calloc(1, sizeof(UiText));
    if (!t) return NULL;
    t->mu = OS_UNFAIR_LOCK_INIT;
    t->atlas = calloc((size_t)UI_ATLAS_DIM * UI_ATLAS_DIM, 1);
    if (!t->atlas) { free(t); return NULL; }
    t->scale = isfinite(scale) && scale >= 0.25f ? scale : 1.0f;
    forget_glyphs(t);
    os_unfair_lock_lock(&drawn_mu);
    drawn = t;
    os_unfair_lock_unlock(&drawn_mu);
    return t;
}

void ui_text_destroy(UiText *t) {
    if (!t) return;
    os_unfair_lock_lock(&drawn_mu);
    if (drawn == t) drawn = NULL;
    os_unfair_lock_unlock(&drawn_mu);
    forget_lines(t);
    forget_fonts(t);
    for (uint32_t i = 0; i < t->id_count; i++) CFRelease(t->ids[i]);
    for (uint32_t i = 0; i < UI_FACE_SLOTS; i++) if (t->faces[i]) CFRelease(t->faces[i]);
    free(t->atlas);
    free(t);
}

void ui_text_set_scale(UiText *t, float scale) {
    if (!t || !isfinite(scale) || scale < 0.25f) return;
    os_unfair_lock_lock(&t->mu);
    // Fonts and lines are in points; only the rasters depend on the scale.
    if (scale != t->scale) { t->scale = scale; t->atlas_full = true; }
    os_unfair_lock_unlock(&t->mu);
}

bool ui_text_begin_frame(UiText *t) {
    if (!t) return false;
    os_unfair_lock_lock(&t->mu);
    const bool full = t->atlas_full;
    if (full) forget_glyphs(t);
    os_unfair_lock_unlock(&t->mu);
    return full;
}
// Emojis in color aren't drawn.
bool ui_text_take_color_dirty(UiText *t, uint32_t *y0, uint32_t *y1) { (void)t; (void)y0; (void)y1; return false; }
const uint8_t *ui_text_color_atlas(const UiText *t) { (void)t; return NULL; }

static CTFontDescriptorRef find_face(const uint8_t *spec, uint64_t len, uint32_t weight) {
    static const CGFloat weights[4] = { 0.0, 0.23, 0.3, 0.4 };
    if (memchr(spec, '/', (size_t)len)) {
        CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, spec, (CFIndex)len, false);
        NSArray *all = url ? CFBridgingRelease(CTFontManagerCreateFontDescriptorsFromURL(url)) : nil;
        if (url) CFRelease(url);
        return all.count ? (CTFontDescriptorRef)CFBridgingRetain(all[0]) : NULL;
    }
    NSString *name = [[NSString alloc] initWithBytes:spec length:(NSUInteger)len encoding:NSUTF8StringEncoding];
    if (!name) return NULL;
    for (int k = 0; k < 2; k++) {
        NSString *key = (__bridge NSString *)(k ? kCTFontNameAttribute : kCTFontFamilyNameAttribute);
        NSMutableDictionary *want = [@{ key: name } mutableCopy];
        if (!k) want[(__bridge NSString *)kCTFontTraitsAttribute] = @{ (__bridge NSString *)kCTFontWeightTrait: @(weights[weight > 3 ? 3 : weight]) };
        CTFontDescriptorRef d = CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)want);
        CTFontDescriptorRef got = CTFontDescriptorCreateMatchingFontDescriptor(d, (__bridge CFSetRef)[NSSet setWithObject:key]);
        CFRelease(d);
        if (got) return got;
    }
    return NULL;
}

bool ui_text_register_face(UiText *t, uint32_t face, const uint8_t *spec, uint64_t len, uint32_t weight) {
    if (!t || face < UI_FACE_USER || face >= UI_FACE_SLOTS || !spec || !len || len > 4096 || memchr(spec, 0, (size_t)len)) return false;
    @autoreleasepool {
        CTFontDescriptorRef found = find_face(spec, len, weight);
        os_unfair_lock_lock(&t->mu);
        if (t->faces[face]) CFRelease(t->faces[face]);
        t->faces[face] = found;
        forget_fonts(t);
        forget_lines(t);
        os_unfair_lock_unlock(&t->mu);
        return found != NULL;
    }
}

static CTFontRef make_font(UiText *t, uint32_t face, CGFloat pt) {
    static const CGFloat weights[4] = { 0.0, 0.23, 0.3, 0.4 };
    if (t->faces[face]) return CTFontCreateWithFontDescriptor(t->faces[face], pt, NULL);
    if (face == UI_FACE_MONO) return CTFontCreateUIFontForLanguage(kCTFontUIFontUserFixedPitch, pt, NULL);
    NSFont *f;
    if (face == UI_FACE_LIGHT) f = [NSFont systemFontOfSize:pt weight:NSFontWeightLight];
    else if (face == UI_FACE_TABULAR_MONO) f = [NSFont monospacedDigitSystemFontOfSize:pt weight:NSFontWeightRegular];
    else f = [NSFont systemFontOfSize:pt weight:weights[face < 4 ? face : 0]];
    return (CTFontRef)CFBridgingRetain(f);
}

// The font of 'face' at a size, in points. Borrowed: the cache owns it.
static CTFontRef get_font(UiText *t, uint32_t face, uint16_t size_milli) {
    if (!size_milli) return NULL;
    if (face >= UI_FACE_SLOTS) face = 0;
    uint32_t key = (face << 16) | size_milli, cold = 0;
    for (uint32_t i = 0; i < FONT_CAP; i++) {
        SizedFont *f = &t->fonts[i];
        if (f->font && f->key == key) { f->used = ++t->clock; return f->font; }
        if (!f->font) { cold = i; break; }
        if (f->used < t->fonts[cold].used) cold = i;
    }
    CGFloat pt = fmax((CGFloat)size_milli / 64.0, 6.0);
    CTFontRef made = make_font(t, face, pt);
    if (!made) return NULL;
    SizedFont *f = &t->fonts[cold];
    if (f->font) CFRelease(f->font);
    *f = (SizedFont){ key, made, ++t->clock };
    return made;
}

static CTLineRef make_line(CTFontRef font, const uint8_t *s, uint32_t len) {
    NSString *str = [[NSString alloc] initWithBytes:s length:len encoding:NSUTF8StringEncoding];
    if (!str) return NULL;
    NSAttributedString *a = [[NSAttributedString alloc] initWithString:str attributes:@{ (__bridge NSString *)kCTFontAttributeName: (__bridge id)font }];
    return CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)a);
}

// A shaped line, retained by the cache. fit > 0 cuts it to that many points with an ellipsis.
static LineEntry *get_line(UiText *t, uint32_t face, uint16_t size_milli, const uint8_t *s, uint32_t len, float fit) {
    CTFontRef font = get_font(t, face, size_milli);
    if (!font || !len) return NULL;
    uint32_t key = (face << 16) | size_milli;
    uint64_t h = 14695981039346656037uLL ^ key;
    for (uint32_t i = 0; i < len; i++) h = (h ^ s[i]) * 1099511628211uLL;
    h = (h ^ (uint64_t)(uint32_t)lrintf(fit * 16.0f)) * 1099511628211uLL;
    uint32_t home = (uint32_t)(h >> 40);
    LineEntry *e = NULL;
    for (uint32_t k = 0; k < 4; k++) {
        LineEntry *c = &t->lines[(home + k) & (LINE_CAP - 1u)];
        if (!c->line) { e = c; break; }
        if (c->hash == h && c->key == key && c->len == len && c->fit == fit && !memcmp(c->text, s, len)) return c;
    }
    if (!e) e = &t->lines[(home + (uint32_t)(++t->clock & 3u)) & (LINE_CAP - 1u)];
    CTLineRef line = make_line(font, s, len);
    if (!line) return NULL;
    if (fit > 0.0f) {
        CTLineRef dots = make_line(font, (const uint8_t *)"\xE2\x80\xA6", 3);
        CTLineRef cut = CTLineCreateTruncatedLine(line, fit, kCTLineTruncationEnd, dots);
        if (dots) CFRelease(dots);
        if (cut) { CFRelease(line); line = cut; }
    }
    uint8_t *copy = malloc(len);
    if (!copy) { CFRelease(line); return NULL; }
    memcpy(copy, s, len);
    if (e->line) CFRelease(e->line);
    free(e->text);
    *e = (LineEntry){ h, line, copy, len, key, fit, (float)CTLineGetTypographicBounds(line, NULL, NULL, NULL) };
    return e;
}

static uint32_t font_id(UiText *t, CTFontRef f) {
    for (uint32_t i = 0; i < t->id_count; i++) if (t->ids[i] == f) return i;
    for (uint32_t i = 0; i < t->id_count; i++) if (CFEqual(t->ids[i], f)) return i;
    if (t->id_count == FONT_ID_CAP) { t->atlas_full = true; return UINT32_MAX; }
    t->ids[t->id_count] = (CTFontRef)CFRetain(f);
    return t->id_count++;
}

// The entry for 'key', or a free one with *made set. NULL when the map is saturated.
static GlyphEntry *glyph_slot(UiText *t, uint64_t key, bool *made) {
    uint32_t home = (uint32_t)((key * 0x9E3779B97F4A7C15uLL) >> (64u - GLYPH_BITS));
    for (uint32_t p = 0; p < 64u; p++) {
        GlyphEntry *e = &t->glyphs[(home + p) & (GLYPH_CAP - 1u)];
        if (!e->used) { *made = true; return e; }
        if (e->key == key) { *made = false; return e; }
    }
    t->atlas_full = true;
    return NULL;
}

// Reserves w x h texels. Never wipes mid-frame: placed glyphs already name their texels.
static bool place(UiText *t, uint32_t w, uint32_t h, uint32_t *x, uint32_t *y) {
    if (t->shelf_x + w + 1u >= UI_ATLAS_DIM) { t->shelf_x = 1u; t->shelf_y += t->shelf_h + 1u; t->shelf_h = 0u; }
    if (t->shelf_y + h + 1u >= UI_ATLAS_DIM) { t->atlas_full = true; return false; }
    *x = t->shelf_x; *y = t->shelf_y;
    t->shelf_x += w + 1u;
    if (h > t->shelf_h) t->shelf_h = h;
    if (*y < t->dirty_y0) t->dirty_y0 = *y;
    if (*y + h > t->dirty_y1) t->dirty_y1 = *y + h;
    return true;
}

// An alpha-only context whose pixels are the atlas texels at (x, y).
static CGContextRef atlas_context(UiText *t, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    return CGBitmapContextCreate(t->atlas + (size_t)y * UI_ATLAS_DIM + x, w, h, 8, UI_ATLAS_DIM, NULL, (CGBitmapInfo)kCGImageAlphaOnly);
}

static const GlyphEntry *raster(UiText *t, CTFontRef font, uint32_t id, CGGlyph gid, uint32_t sub) {
    uint64_t key = ((uint64_t)id << 18) | ((uint64_t)gid << 2) | sub;
    bool made = false;
    GlyphEntry *e = glyph_slot(t, key, &made);
    if (!e || !made) return e;
    CGRect r = CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &gid, NULL, 1);
    CGFloat sc = t->scale;
    int x0 = (int)floor(r.origin.x * sc) - 1, y0 = (int)floor(r.origin.y * sc) - 1;
    int x1 = (int)ceil((r.origin.x + r.size.width) * sc) + 2, y1 = (int)ceil((r.origin.y + r.size.height) * sc) + 1;
    if (CGRectIsEmpty(r) || x1 - x0 > GLYPH_MAX_PX || y1 - y0 > GLYPH_MAX_PX) {
        *e = (GlyphEntry){ .key = key, .used = true };
        return e;
    }
    uint32_t w = (uint32_t)(x1 - x0), h = (uint32_t)(y1 - y0), ax, ay;
    if (!place(t, w, h, &ax, &ay)) return NULL;
    CGContextRef c = atlas_context(t, ax, ay, w, h);
    if (!c) return NULL;
    CGContextSetShouldSmoothFonts(c, false);
    CGContextSetShouldSubpixelPositionFonts(c, true);
    CGContextSetShouldSubpixelQuantizeFonts(c, false);
    CGContextTranslateCTM(c, (CGFloat)-x0 + 0.25 * sub, -y0);
    CGContextScaleCTM(c, sc, sc);
    CGPoint at = CGPointZero;
    CTFontDrawGlyphs(font, &gid, &at, 1, c);
    CGContextRelease(c);
    *e = (GlyphEntry){ key, (uint16_t)ax, (uint16_t)ay, (uint16_t)w, (uint16_t)h, (int16_t)x0, (int16_t)y1, true };
    return e;
}

// Lets the app draw icons of its own by name. A name it doesn't know is a system symbol.
NSImage *(*ui_named_icon)(NSString *name);

static const GlyphEntry *raster_symbol(UiText *t, const TextRun *tr, const uint8_t *s, uint32_t len) {
    static const CGFloat weights[4] = { 0.0, 0.23, 0.3, 0.4 };
    uint64_t key = 14695981039346656037uLL ^ (((uint64_t)tr->face << 16) | tr->size_milli);
    for (uint32_t i = 0; i < len; i++) key = (key ^ s[i]) * 1099511628211uLL;
    key |= 1uLL << 63; // glyph keys stay below this bit
    bool made = false;
    GlyphEntry *e = glyph_slot(t, key, &made);
    if (!e || !made) return e;
    *e = (GlyphEntry){ .key = key, .used = true };
    NSString *name = [[NSString alloc] initWithBytes:s length:len encoding:NSUTF8StringEncoding];
    NSImage *img = name && ui_named_icon ? ui_named_icon(name) : nil;
    if (img) img.size = NSMakeSize(tr->size_milli / 64.0, tr->size_milli / 64.0);
    else img = [(name ? [NSImage imageWithSystemSymbolName:name accessibilityDescription:nil] : nil) imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:tr->size_milli / 64.0 weight:weights[(tr->face - FACE_SYMBOL) & 3u]]];
    if (!img) return e;
    uint32_t w = (uint32_t)ceil(img.size.width * t->scale), h = (uint32_t)ceil(img.size.height * t->scale), ax, ay;
    if (!w || !h || w > GLYPH_MAX_PX || h > GLYPH_MAX_PX) return e;
    if (!place(t, w, h, &ax, &ay)) { e->used = false; return NULL; }
    // Drawn in colour first: vector images leave nothing in a bitmap that only has alpha.
    uint8_t *rgba = calloc((size_t)w * h, 4);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef c = rgba ? CGBitmapContextCreate(rgba, w, h, 8, (size_t)w * 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast) : NULL;
    CGColorSpaceRelease(space);
    if (!c) { free(rgba); return e; }
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:NO];
    [img drawInRect:NSMakeRect(0, 0, w, h) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1.0];
    [NSGraphicsContext restoreGraphicsState];
    CGContextRelease(c);
    for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) t->atlas[(size_t)(ay + y) * UI_ATLAS_DIM + ax + x] = rgba[((size_t)y * w + x) * 4 + 3];
    free(rgba);
    e->x = (uint16_t)ax; e->y = (uint16_t)ay; e->w = (uint16_t)w; e->h = (uint16_t)h;
    return e;
}

typedef struct {
    blood_f16x4 color;
    uint32_t    clip_ix, n, cap;
    GlyphInst  *out;
    float       shift_x, shift_y, loose;
} Emit;

static void emit_entry(Emit *em, const GlyphEntry *e, float x, float y) {
    if (!e || !e->w || em->n >= em->cap || !isfinite(x) || !isfinite(y)) return;
    float inv = 1.0f / (float)UI_ATLAS_DIM;
    GlyphInst *g = &em->out[em->n++];
    g->pos = (blood_f32x2){ x, y };
    g->color = em->color;
    g->size = (blood_f16x2){ (_Float16)e->w, (_Float16)e->h };
    g->uv_pos = (blood_f16x2){ (_Float16)((float)e->x * inv), (_Float16)((float)e->y * inv) };
    g->uv_size = (blood_f16x2){ (_Float16)((float)e->w * inv), (_Float16)((float)e->h * inv) };
    g->clip_ix = em->clip_ix;
}

// Draws a line from pen ox on baseline base, both in pixels.
static void emit_line(UiText *t, Emit *em, CTLineRef line, float ox, float base) {
    CFArrayRef runs = CTLineGetGlyphRuns(line);
    for (CFIndex k = 0; k < CFArrayGetCount(runs); k++) {
        CTRunRef run = CFArrayGetValueAtIndex(runs, k);
        CTFontRef font = CFDictionaryGetValue(CTRunGetAttributes(run), kCTFontAttributeName);
        CFIndex n = CTRunGetGlyphCount(run);
        if (!font || n <= 0) continue;
        uint32_t id = font_id(t, font);
        if (id == UINT32_MAX) return;
        CGGlyph gs[256];
        CGPoint ps[256];
        for (CFIndex at = 0; at < n; at += 256) {
            CFIndex m = n - at < 256 ? n - at : 256;
            CTRunGetGlyphs(run, CFRangeMake(at, m), gs);
            CTRunGetPositions(run, CFRangeMake(at, m), ps);
            for (CFIndex i = 0; i < m; i++) {
                // At rest a glyph sits on a whole pixel in one of four subpixel bins. In motion it
                // moves by its shift and lets go of that rounding by 'loose'.
                float gx = ox + (float)ps[i].x * t->scale, gy = base - (float)ps[i].y * t->scale;
                float fl = floorf(gx), sy = roundf(gy);
                uint32_t sub = (uint32_t)floorf((gx - fl) * 4.0f) & 3u;
                const GlyphEntry *e = raster(t, font, id, gs[i], sub);
                if (!e) continue;
                emit_entry(em, e, fl + (float)e->bx + em->shift_x + em->loose * (gx - fl - 0.25f * (float)sub),
                           sy - (float)e->by + em->shift_y + em->loose * (gy - sy));
            }
        }
    }
}

static void emit_single(UiText *t, Emit *em, CTFontRef font, const uint8_t *s, const TextRun *tr) {
    LineEntry *l = get_line(t, tr->face, tr->size_milli, s, tr->byte_len, 0.0f);
    if (!l) return;
    if (l->width > tr->rect[2] + 1.0f && tr->rect[2] > 20.0f) {
        l = get_line(t, tr->face, tr->size_milli, s, tr->byte_len, tr->rect[2]);
        if (!l) return;
    }
    float ox = tr->rect[0], slack = tr->rect[2] - l->width;
    uint8_t al = tr->align & 0x03u;
    if (slack > 0.0f && al == 1) ox += slack * 0.5f;
    if (slack > 0.0f && al == 2) ox += slack;
    float rise = (tr->align & UI_RUN_TRIM_CAP) ? (float)CTFontGetCapHeight(font) : (float)(CTFontGetAscent(font) - CTFontGetDescent(font));
    emit_line(t, em, l->line, ox * t->scale, (tr->rect[1] + (tr->rect[3] + rise) * 0.5f) * t->scale);
}

static void emit_wrapped(UiText *t, Emit *em, CTFontRef font, const uint8_t *s, const TextRun *tr) {
    NSString *str = [[NSString alloc] initWithBytes:s length:tr->byte_len encoding:NSUTF8StringEncoding];
    if (!str) return;
    NSAttributedString *a = [[NSAttributedString alloc] initWithString:str attributes:@{ (__bridge NSString *)kCTFontAttributeName: (__bridge id)font }];
    CTTypesetterRef ts = CTTypesetterCreateWithAttributedString((__bridge CFAttributedStringRef)a);
    if (!ts) return;
    float desc = (float)CTFontGetDescent(font), pitch = (float)CTFontGetAscent(font) + desc + (float)CTFontGetLeading(font);
    float base = tr->rect[1] + pitch - desc;
    CFIndex at = 0, end = (CFIndex)str.length;
    for (uint32_t lines = 0; at < end && lines < MAX_LINES; lines++) {
        if (base + desc > tr->rect[1] + tr->rect[3] + 0.5f) break;
        CFIndex n = CTTypesetterSuggestLineBreak(ts, at, tr->rect[2]);
        if (n <= 0) break;
        CTLineRef line = CTTypesetterCreateLine(ts, CFRangeMake(at, n));
        if (line) { emit_line(t, em, line, tr->rect[0] * t->scale, base * t->scale); CFRelease(line); }
        at += n;
        base += pitch;
    }
    CFRelease(ts);
}

uint32_t ui_text_shape(UiText *t, const TextRun *runs, uint32_t run_count, const uint8_t *text, uint64_t text_len, bool overlay,
                       GlyphInst *out, uint32_t start, uint32_t cap, ClipRect *clips, uint32_t *clip_count, uint32_t clip_cap, uint32_t frame_clips) {
    return ui_text_shape_band(t, runs, run_count, text, text_len, overlay, out, start, cap, clips, clip_count, clip_cap, frame_clips, -1);
}

static bool finite4(blood_f32x4 r) { return isfinite(r[0]) && isfinite(r[1]) && isfinite(r[2]) && isfinite(r[3]); }

uint32_t ui_text_shape_band(UiText *t, const TextRun *runs, uint32_t run_count, const uint8_t *text, uint64_t text_len, bool overlay,
                            GlyphInst *out, uint32_t start, uint32_t cap, ClipRect *clips, uint32_t *clip_count, uint32_t clip_cap,
                            uint32_t frame_clips, int32_t want_band) {
    if (!t || !runs || !text || !out || !clips || !clip_count || want_band > (int32_t)UI_MAX_DRAW_BAND) return 0;
    Emit em = { .out = out, .n = start, .cap = cap };
    os_unfair_lock_lock(&t->mu);
    @autoreleasepool {
        for (uint32_t i = 0; i < run_count; i++) {
            const TextRun *tr = &runs[i];
            if (((tr->align & UI_RUN_OVERLAY) != 0) != overlay) continue;
            if (want_band >= 0 && ui_run_band(tr) != (uint32_t)want_band) continue;
            if (!tr->size_milli || !tr->byte_len || (uint64_t)tr->byte_off + tr->byte_len > text_len) continue;
            if (!finite4(tr->rect) || !(tr->rect[2] > 1.0f) || !(tr->rect[3] > 1.0f) || !tr->rgba[3]) continue;
            float sx = isfinite(tr->shift[0]) ? tr->shift[0] : 0.0f, sy = isfinite(tr->shift[1]) ? tr->shift[1] : 0.0f;
            em.shift_x = sx * t->scale;
            em.shift_y = sy * t->scale;
            em.loose = isfinite(tr->loose) ? fminf(fmaxf(tr->loose, 0.0f), 1.0f) : 0.0f;

            // A run is clipped to its rect, where it's drawn, cut by its own or its named clip.
            bool indexed = (tr->align & UI_RUN_CLIP_INDEX) != 0u;
            bool banded = indexed && (tr->align & UI_RUN_BANDED) != 0u;
            ClipRect named = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
            blood_f32x4 cut = { 0, 0, 0, 0 };
            bool has_cut = false;
            if (indexed) {
                uint32_t ix = 0u;
                memcpy(&ix, &tr->clip, sizeof(ix));
                if (!(banded && ix == UI_NO_CLIP)) {
                    if (ix >= frame_clips || ix >= clip_cap) continue;
                    named = clips[ix];
                    cut = named.rect;
                }
            } else {
                cut = tr->clip;
            }
            if (!finite4(cut)) continue;
            has_cut = cut[0] != 0.0f || cut[1] != 0.0f || cut[2] != 0.0f || cut[3] != 0.0f;
            float x0 = tr->rect[0] + sx, y0 = tr->rect[1] + sy, x1 = x0 + tr->rect[2], y1 = y0 + tr->rect[3];
            if (tr->face >= FACE_SYMBOL && tr->face < FACE_SYMBOL + 4u) { x0 -= 4.0f; y0 -= 4.0f; x1 += 4.0f; y1 += 4.0f; }
            if (has_cut) {
                x0 = fmaxf(x0, cut[0]); y0 = fmaxf(y0, cut[1]);
                x1 = fminf(x1, cut[0] + cut[2]); y1 = fminf(y1, cut[1] + cut[3]);
            }
            if (!(x1 - x0 > 0.5f) || !(y1 - y0 > 0.5f) || *clip_count >= clip_cap) continue;
            uint32_t slot = (*clip_count)++;
            em.clip_ix = slot;
            float cy = y0, ch = y1 - y0;
            if (isfinite(tr->fade_y) && tr->fade_y > 0.0f && has_cut && cut[2] > 0.0f && cut[3] > 0.0f) {
                em.clip_ix |= ((uint32_t)lrintf(fminf(255.0f, tr->fade_y) * 64.0f) & 0x3FFFu) << 16;
                cy = cut[1]; ch = cut[3];
            }
            if (indexed && has_cut) clips[slot] = ui_clip_intersect_aabb(named, x0, cy, x1 - x0, ch);
            else clips[slot] = (ClipRect){ .rect = { x0, cy, x1 - x0, ch }, .radii = { 0, 0, 0, 0 } };
            em.clip_ix |= ((tr->align & UI_RUN_ON_LIGHT) ? 1u : ((tr->align & UI_RUN_ON_DARK) ? 2u : 0u)) << 30;
            float a = (float)tr->rgba[3] / 255.0f;
            em.color = (blood_f16x4){ (_Float16)(srgb_to_lin(tr->rgba[0]) * a), (_Float16)(srgb_to_lin(tr->rgba[1]) * a),
                                      (_Float16)(srgb_to_lin(tr->rgba[2]) * a), (_Float16)a };

            const uint8_t *s = text + tr->byte_off;
            if (tr->face >= FACE_SYMBOL && tr->face < FACE_SYMBOL + 4u) {
                const GlyphEntry *e = raster_symbol(t, tr, s, tr->byte_len);
                if (e) emit_entry(&em, e, roundf((tr->rect[0] + tr->rect[2] * 0.5f) * t->scale - e->w * 0.5f) + em.shift_x,
                                  roundf((tr->rect[1] + tr->rect[3] * 0.5f) * t->scale - e->h * 0.5f) + em.shift_y);
                continue;
            }
            CTFontRef font = get_font(t, tr->face, tr->size_milli);
            if (!font) continue;
            if (!(tr->align & UI_RUN_TRIM_CAP) && tr->rect[3] > (float)tr->size_milli / 64.0f * 2.2f) emit_wrapped(t, &em, font, s, tr);
            else emit_single(t, &em, font, s, tr);
        }
    }
    os_unfair_lock_unlock(&t->mu);
    return em.n - start;
}

bool ui_text_take_dirty(UiText *t, uint32_t *y0, uint32_t *y1) {
    if (!t || t->dirty_y1 <= t->dirty_y0) return false;
    *y0 = t->dirty_y0;
    *y1 = t->dirty_y1 > UI_ATLAS_DIM ? UI_ATLAS_DIM : t->dirty_y1;
    t->dirty_y0 = UI_ATLAS_DIM;
    t->dirty_y1 = 0;
    return true;
}

const uint8_t *ui_text_atlas(const UiText *t) { return t ? t->atlas : NULL; }

float ui_text_measure(UiText *t, float scale, const uint8_t *text, uint64_t len, float size_pt, uint32_t weight, const uint8_t *family, uint64_t family_len) {
    (void)scale;
    uint16_t sm = size_milli_of(size_pt);
    if (!t || !text || !len || len > 1048576u || !sm) return 0.0f;
    @autoreleasepool {
        CTFontRef own = NULL;
        if (family && family_len && family_len <= 4096u) {
            CTFontDescriptorRef d = find_face(family, family_len, weight);
            if (d) { own = CTFontCreateWithFontDescriptor(d, fmax(sm / 64.0, 6.0), NULL); CFRelease(d); }
        }
        os_unfair_lock_lock(&t->mu);
        float w = 0.0f;
        if (!own && len <= LINE_TEXT_MAX) {
            LineEntry *l = get_line(t, weight, sm, text, (uint32_t)len, 0.0f);
            if (l) w = l->width;
        } else {
            CTFontRef f = own ? own : get_font(t, weight, sm);
            CTLineRef l = f ? make_line(f, text, (uint32_t)len) : NULL;
            if (l) { w = (float)CTLineGetTypographicBounds(l, NULL, NULL, NULL); CFRelease(l); }
        }
        os_unfair_lock_unlock(&t->mu);
        if (own) CFRelease(own);
        return w;
    }
}

// How wide a line is in the font the window draws it with, or less than 0 when no window draws yet. With a font of
// its own, CoreText now and then leaves out the spacing of small letters while another thread draws.
float ui_text_drawn_width(const uint8_t *text, uint64_t len, float size_pt, uint32_t face) {
    uint16_t sm = size_milli_of(size_pt);
    float w = -1.0f;
    @autoreleasepool {
        os_unfair_lock_lock(&drawn_mu);
        if (drawn && sm && len <= UINT32_MAX) {
            os_unfair_lock_lock(&drawn->mu);
            CTFontRef f = get_font(drawn, face, sm);
            CTLineRef l = f && len ? make_line(f, text, (uint32_t)len) : NULL;
            w = l ? (float)CTLineGetTypographicBounds(l, NULL, NULL, NULL) : 0.0f;
            if (l) CFRelease(l);
            os_unfair_lock_unlock(&drawn->mu);
        }
        os_unfair_lock_unlock(&drawn_mu);
    }
    return w;
}

bool ui_text_font_metrics(UiText *t, float size_pt, uint32_t face, float out[4]) {
    uint16_t sm = size_milli_of(size_pt);
    if (!t || !out || !sm) return false;
    os_unfair_lock_lock(&t->mu);
    CTFontRef f = get_font(t, face, sm);
    if (f) {
        out[0] = (float)CTFontGetAscent(f);
        out[1] = (float)CTFontGetDescent(f);
        out[2] = (float)CTFontGetLeading(f);
        out[3] = (float)CTFontGetCapHeight(f);
    }
    os_unfair_lock_unlock(&t->mu);
    return f != NULL;
}

// Caret x offsets, in points, at each UTF-8 byte position of one line.
uint64_t ui_text_offsets(UiText *t, const uint8_t *text, uint64_t len, float size_pt, uint64_t face, const uint64_t *bytes, uint64_t count, float *out) {
    uint16_t sm = size_milli_of(size_pt);
    if (!t || !sm || face >= UI_FACE_SLOTS) return 0;
    uint64_t done = 0;
    @autoreleasepool {
        os_unfair_lock_lock(&t->mu);
        CTFontRef f = get_font(t, (uint32_t)face, sm);
        CTLineRef line = f ? make_line(f, text, (uint32_t)len) : NULL;
        os_unfair_lock_unlock(&t->mu);
        if (!line) return 0;
        uint64_t pos = 0;
        CFIndex units = 0;
        for (; done < count && bytes[done] >= pos && bytes[done] <= len; done++) {
            for (; pos < bytes[done]; pos++) if ((text[pos] & 0xC0u) != 0x80u) units += text[pos] >= 0xF0u ? 2 : 1;
            out[done] = (float)CTLineGetOffsetForStringIndex(line, units, NULL);
        }
        CFRelease(line);
    }
    return done == count ? count : 0;
}
