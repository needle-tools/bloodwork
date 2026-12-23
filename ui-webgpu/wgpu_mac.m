// Runs Blood ui's Mac window on WebGPU. shell_mac.m draws through the ui_metal_* functions of
// ui_abi.h; this file provides them over the wgpu renderer in linux/wgpu_linux.c, in place of
// metal_mac.m. SF Symbols are lowered to text runs whose face text_mac.m knows.
//
// Not provided, and reported as unsupported to the caller: custom Metal materials and shader reload,
// external textures, font features, the separate overlay layer, and colour emoji or file icons.
#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>
#include "ui_abi.h"
#include "ui_linux.h"
#include "../ui_clips.h"
#include "wgpu_mac.h"

#define FACE_SYMBOL 8u

uint64_t ui_text_offsets(UiText *t, const uint8_t *text, uint64_t len, float size_pt, uint64_t face, const uint64_t *bytes, uint64_t count, float *out);

struct UiMetal {
    UiGpu    *gpu;
    __unsafe_unretained CAMetalLayer *layer; // The view owns it and outlives this.
    bool      headless;
    TextRun  *runs;
    uint32_t  run_cap;
    uint64_t  dropped;
};

UiMetal *ui_metal_create(void *layer, uint32_t w, uint32_t h, float scale, bool headless) {
    if (!headless && !layer) return NULL;
    UiMetal *m = calloc(1, sizeof(UiMetal));
    if (!m) return NULL;
    m->headless = headless;
    UiSurface surf = { .kind = headless ? UI_SURFACE_HEADLESS : UI_SURFACE_METAL, .display = layer };
    m->gpu = ui_gpu_create(&surf, w, h, isfinite(scale) && scale > 0.0f ? scale : 2.0f);
    if (!m->gpu) { free(m); return NULL; }
    if (!headless) {
        CAMetalLayer *l = (__bridge CAMetalLayer *)layer;
        l.opaque = NO;
        l.contentsScale = scale;
        m->layer = l;
        CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        l.colorspace = srgb;
        CGColorSpaceRelease(srgb);
    }
    return m;
}

void ui_metal_destroy(UiMetal *m) {
    if (!m) return;
    ui_gpu_destroy(m->gpu);
    free(m->runs);
    free(m);
}

void ui_metal_resize(UiMetal *m, uint32_t w, uint32_t h, float scale) {
    if (!m) return;
    if (m->layer) m->layer.contentsScale = scale;
    ui_gpu_resize(m->gpu, w, h, scale);
}

// One icon as a text run whose text is the symbol's name. False when there's nothing to draw.
static bool lower_icon(const IconRun *ic, uint64_t text_len, uint32_t clip_count, TextRun *tr) {
    if ((ic->kind & UI_ICON_KIND_MASK) != UI_ICON_SYMBOL || !ic->rgba[3] || !ic->byte_len) return false;
    if ((uint64_t)ic->byte_off + ic->byte_len > text_len) return false;
    *tr = (TextRun){ .rect = ic->rect, .clip = ic->clip, .byte_off = ic->byte_off, .byte_len = ic->byte_len, .size_milli = ic->size_milli };
    tr->face = (uint8_t)(FACE_SYMBOL + (ic->weight & 3u));
    memcpy(tr->rgba, ic->rgba, 4);
    tr->align = 1u | UI_RUN_TRIM_CAP | ((ic->kind & UI_ICON_OVERLAY) ? UI_RUN_OVERLAY : 0u);
    uint32_t band = ui_icon_band(ic), ix = UI_NO_CLIP;
    if (ic->kind & UI_ICON_CLIP_INDEX) {
        memcpy(&ix, &ic->clip, sizeof(ix));
        if (ix >= clip_count) return false;
    } else if (!band) {
        return true;
    }
    // A banded run names its clip by index. Its rect is close enough to a clip of its own.
    tr->align |= (uint8_t)(UI_RUN_CLIP_INDEX | (band ? UI_RUN_BANDED : 0u));
    memcpy(&tr->clip, &ix, sizeof(ix));
    memcpy((uint8_t *)&tr->clip + sizeof(ix), &band, sizeof(band));
    return true;
}

uint64_t ui_metal_render_frame(
    UiMetal *m, const QuadInst *quads, uint32_t quad_count, const TriInst *tris, uint32_t tri_count,
    const IconRun *icons, uint32_t icon_count, const TextRun *runs, uint32_t run_count,
    const uint8_t *text, uint64_t text_len, const StrokeInst *strokes, uint32_t stroke_count,
    const ImageInst *images, uint32_t image_count, const ClipRect *clips, uint32_t clip_count,
    float sidebar_w_pt, uint32_t flags
) {
    (void)flags;
    if (!m) return 0;
    uint32_t need = run_count + icon_count, n = 0;
    if (need > m->run_cap) {
        TextRun *grown = aligned_alloc(_Alignof(TextRun), (size_t)need * 2u * sizeof(TextRun));
        if (!grown) return 0;
        free(m->runs);
        m->runs = grown;
        m->run_cap = need * 2u;
    }
    // Icons go first, so text wins when the two overlap.
    for (uint32_t i = 0; i < icon_count; i++) if (lower_icon(&icons[i], text_len, clip_count, &m->runs[n])) n++;
    if (run_count) memcpy(m->runs + n, runs, (size_t)run_count * sizeof(TextRun));
    uint64_t us = ui_gpu_render_scene(m->gpu, tris, tri_count, quads, quad_count, m->runs, n + run_count, text, text_len,
        strokes, stroke_count, images, image_count, clips, clip_count, m->headless ? sidebar_w_pt : 0.0f);
    if (!us) m->dropped++;
    return us;
}

bool ui_metal_register_face(UiMetal *m, uint32_t face, const uint8_t *spec, uint64_t len, uint32_t weight) {
    return m && ui_gpu_register_face(m->gpu, face, spec, len, weight);
}
uint64_t ui_metal_field_offsets(UiMetal *m, const uint8_t *text, uint64_t len, float size, uint64_t face, const uint64_t *bytes, uint64_t count, float *out, uint64_t cap) {
    if (!m || !text || !len || len > 1048576 || !bytes || !out || !count || count > cap) return 0;
    return ui_text_offsets(ui_gpu_text(m->gpu), text, len, size, face, bytes, count, out);
}
// ui_text_measure keeps its own cache of shaped lines.
bool ui_metal_measure_text_cached(UiMetal *m, const uint8_t *text, uint64_t len, float size, uint32_t weight, float *width) {
    (void)m; (void)text; (void)len; (void)size; (void)weight; (void)width;
    return false;
}
float ui_metal_measure_text(UiMetal *m, const uint8_t *text, uint64_t len, float size, uint32_t weight, const uint8_t *family, uint64_t family_len) {
    return m ? ui_text_measure(ui_gpu_text(m->gpu), 1.0f, text, len, size, weight, family, family_len) : 0.0f;
}
bool ui_metal_font_metrics(UiMetal *m, float size, uint32_t face, float out[4]) { return m && ui_text_font_metrics(ui_gpu_text(m->gpu), size, face, out); }
uint32_t ui_metal_upload_image(UiMetal *m, uint32_t image, const uint8_t *rgba, uint64_t len, uint32_t w, uint32_t h) {
    return m ? ui_gpu_upload_image(m->gpu, image, rgba, len, w, h) : 0;
}
void ui_metal_release_image(UiMetal *m, uint32_t image) { if (m) ui_gpu_release_image(m->gpu, image); }
uint64_t ui_metal_dropped_frames(UiMetal *m) { return m ? m->dropped : 0; }
uint64_t ui_metal_dropped_quads(UiMetal *m) { (void)m; return 0; }
// wgpu paces frames itself, so there's never one of ours to wait for.
uint64_t ui_metal_gpu_fence(UiMetal *m, uint64_t ticket) { (void)m; (void)ticket; return 0; }
bool ui_metal_save_png(UiMetal *m, const char *path) { return m && ui_gpu_save_png(m->gpu, path); }
bool ui_metal_screenshot(UiMetal *m, const char *path) { return m && m->headless && ui_gpu_save_png(m->gpu, path); }
uint64_t ui_metal_read_pixels(UiMetal *m, uint8_t *dst, uint64_t cap) { return m && m->headless ? ui_gpu_read_pixels(m->gpu, dst, cap) : 0; }
bool ui_metal_trace_enabled(const UiMetal *m) { (void)m; return false; }
void ui_metal_trace_sync_tx(UiMetal *m, uint32_t why, bool flushed, uint64_t ns) { (void)m; (void)why; (void)flushed; (void)ns; }

// Overlays draw last in the same pass, so they need no layer of their own.
void ui_metal_set_overlay_layer(UiMetal *m, void *layer) { (void)m; (void)layer; }
// Icons are drawn as they're asked for, and pipelines are ready once ui_metal_create returns.
void ui_metal_set_icon_ready_cb(UiMetal *m, void (*cb)(void *), void *ctx) { (void)m; (void)cb; (void)ctx; }
void ui_metal_set_shader_ready_cb(UiMetal *m, void (*cb)(void *), void *ctx) { (void)m; (void)cb; (void)ctx; }
uint64_t ui_metal_evict_icon(UiMetal *m, const uint8_t *key, uint64_t len) { (void)m; (void)key; (void)len; return 0; }

bool ui_metal_set_face_features(UiMetal *m, uint32_t face, const uint8_t *spec, uint64_t len) { (void)m; (void)face; (void)spec; (void)len; return false; }
bool ui_metal_set_external(UiMetal *m, uint32_t slot, uint32_t kind, void *object, uint32_t flags) { (void)m; (void)slot; (void)kind; (void)object; (void)flags; return false; }
bool ui_metal_upload_external(UiMetal *m, uint32_t slot, const uint8_t *px, uint64_t len, uint32_t w, uint32_t h, uint64_t row, uint32_t order) {
    (void)m; (void)slot; (void)px; (void)len; (void)w; (void)h; (void)row; (void)order;
    return false;
}
bool ui_metal_clear_external(UiMetal *m, uint32_t slot) { (void)m; (void)slot; return false; }
void ui_metal_set_post_pass(UiMetal *m, UiMetalPostPassFn fn, void *ctx) { (void)m; (void)fn; (void)ctx; }
bool ui_metal_register_material(UiMetal *m, uint32_t slot, const char *src, size_t len, const char *fn, size_t fn_len, char *err, size_t cap) {
    (void)m; (void)slot; (void)src; (void)len; (void)fn; (void)fn_len;
    if (err && cap) snprintf(err, cap, "Metal materials aren't available in the WebGPU build");
    return false;
}
bool ui_metal_reload_shaders_async(UiMetal *m, const uint8_t *src, uint64_t len) { (void)m; (void)src; (void)len; return false; }
uint64_t ui_metal_shader_reload_status(UiMetal *m, uint8_t *msg, uint64_t cap) { (void)m; (void)msg; (void)cap; return 0; }
