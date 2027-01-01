// Runs Blood ui's Windows window on WebGPU. shell_win.c draws through the ui_gpu_* functions of
// ui_win.h; this file provides them over the wgpu renderer in linux/wgpu_linux.c, in place of
// d3d12_win.c. That renderer's own functions get other names here, and it takes its letters from
// text_win.c.
//
// Not provided: external textures, and WARP, which wgpu picks by itself when there's no other device.
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

#define CLOCK_MONOTONIC 1
static int clock_gettime(int which, struct timespec *t) {
    (void)which;
    LARGE_INTEGER per, now;
    QueryPerformanceFrequency(&per);
    QueryPerformanceCounter(&now);
    t->tv_sec = now.QuadPart / per.QuadPart;
    t->tv_nsec = (long)(now.QuadPart % per.QuadPart * 1000000000ll / per.QuadPart);
    return 0;
}
// Its locks, as Windows has them.
#define pthread_mutex_t SRWLOCK
#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT
#define pthread_mutex_lock AcquireSRWLockExclusive
#define pthread_mutex_unlock ReleaseSRWLockExclusive
static int nanosleep(const struct timespec *t, void *rest) { (void)rest; Sleep((DWORD)(t->tv_sec * 1000 + t->tv_nsec / 1000000)); return 0; }

#define UI_LINUX_HAS_WGPU 1
#define UI_LINUX_HAS_TEXT 1
#define UiGpu DrawGpu
#define ui_gpu_create draw_create
#define ui_gpu_resize draw_resize
#define ui_gpu_render draw_render
#define ui_gpu_render_scene draw_render_scene
#define ui_gpu_post_next draw_post_next
#define ui_gpu_register_face draw_register_face
#define ui_gpu_upload_image draw_upload_image
#define ui_gpu_release_image draw_release_image
#define ui_gpu_text draw_text
#define ui_gpu_save_png draw_save_png
#define ui_gpu_read_pixels draw_read_pixels
#define ui_gpu_destroy draw_destroy
#define ui_gpu_set_theme draw_set_theme
#define ui_gpu_set_icon_run_prefix draw_set_icon_run_prefix
#define ui_text_begin_frame ui_text_start_frame
// The same with its arguments in another order.
#define ui_text_shape_band draw_shape_band
// Which of the two that Windows has is being tried.
static bool ui_win_vulkan;
// Whether to draw with the chip that needs less power, if there are two. A laptop's is quick enough for
// the map, and a desktop has its screen on the other one.
static bool ui_win_saves_power(void) {
    SYSTEM_POWER_STATUS p;
    return getenv("BLOODWORK_INTEGRATED") || (GetSystemPowerStatus(&p) && !(p.BatteryFlag & 128));
}
static void *ui_win_module(void) { return GetModuleHandleW(NULL); }
// Whether Vulkan has a real graphics card. Asked of Vulkan itself, because wgpu ends the program when
// it has none.
static bool has_vulkan(void) {
    typedef struct { uint32_t type; const void *next; uint32_t flags; const void *app; uint32_t layers; const char *const *layer; uint32_t exts; const char *const *ext; } Make;
    HMODULE lib = LoadLibraryExW(L"vulkan-1.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) return false;
    int32_t (WINAPI *make)(const Make *, const void *, void **) = (void *)GetProcAddress(lib, "vkCreateInstance");
    int32_t (WINAPI *list)(void *, uint32_t *, void **) = (void *)GetProcAddress(lib, "vkEnumeratePhysicalDevices");
    void (WINAPI *about)(void *, uint32_t *) = (void *)GetProcAddress(lib, "vkGetPhysicalDeviceProperties");
    void (WINAPI *drop)(void *, const void *) = (void *)GetProcAddress(lib, "vkDestroyInstance");
    const char *want[] = { "VK_KHR_surface", "VK_KHR_win32_surface" };
    void *all = NULL, *card[8];
    uint32_t n = 8;
    bool found = false;
    if (!make || !list || !about || !drop || make(&(Make){ .type = 1, .exts = 2, .ext = want }, NULL, &all) != 0) return false;
    if (list(all, &n, card) >= 0) for (uint32_t i = 0; i < n; i++) {
        uint32_t said[512] = { 0 };     // VkPhysicalDeviceProperties: versions, vendor, device, then its kind
        about(card[i], said);
        found |= said[4] == 1 || said[4] == 2 || said[4] == 3;
    }
    drop(all, NULL);
    return found;
}
#include "../linux/wgpu_linux.c"
#undef UiGpu
#undef ui_gpu_create
#undef ui_gpu_resize
#undef ui_gpu_render
#undef ui_gpu_register_face
#undef ui_gpu_upload_image
#undef ui_gpu_release_image
#undef ui_gpu_text
#undef ui_gpu_save_png
#undef ui_gpu_read_pixels
#undef ui_gpu_destroy
#undef ui_gpu_set_theme
#undef ui_gpu_set_icon_run_prefix
#undef ui_text_begin_frame
#undef ui_text_shape_band

uint32_t ui_text_shape_band(UiText *t, const TextRun *runs, uint32_t run_count, const uint8_t *text, uint64_t text_len, bool overlay, uint32_t want_band,
                            GlyphInst *out, uint32_t start, uint32_t cap, ClipRect *clips, uint32_t *clip_count, uint32_t clip_cap, uint32_t frame_clips);
uint32_t draw_shape_band(UiText *t, const TextRun *runs, uint32_t run_count, const uint8_t *text, uint64_t text_len, bool overlay,
                         GlyphInst *out, uint32_t start, uint32_t cap, ClipRect *clips, uint32_t *clip_count, uint32_t clip_cap, uint32_t frame_clips, int32_t want_band) {
    if (want_band < 0) return ui_text_shape(t, runs, run_count, text, text_len, overlay, out, start, cap, clips, clip_count, clip_cap, frame_clips);
    return ui_text_shape_band(t, runs, run_count, text, text_len, overlay, (uint32_t)want_band, out, start, cap, clips, clip_count, clip_cap, frame_clips);
}

// As in ui_win.h, which can't be included next to the other renderer's header.
typedef struct { int kind; void *hwnd; bool prefer_warp, is_overlay, theme_light; } UiWinSurface;
typedef struct UiGpu { DrawGpu *draw; } UiGpu;

extern const char *ui_win_icon_font(void);
// Tells the app about its window.
extern void ui_win_opened(HWND window);
extern bool ui_text_register_face(UiText *t, uint32_t face, const uint8_t *spec, uint64_t len, uint32_t weight);
enum { UI_WIN_FACES = 256 };     // UI_FACE_SLOTS in ui_win.h

UiGpu *ui_gpu_create(const UiWinSurface *surf, uint32_t w, uint32_t h, float scale) {
    UiGpu *g = calloc(1, sizeof *g);
    if (!g) return NULL;
    // The map fills the window, so nothing has to show through, and that needs no DirectComposition.
    const UiSurface s = { .kind = !surf || !surf->hwnd ? UI_SURFACE_HEADLESS : UI_SURFACE_HWND, .display = surf ? surf->hwnd : NULL };
    // Vulkan starts in a moment. Direct3D first turns the shaders into its own kind, which takes seconds.
    ui_win_vulkan = !getenv("BLOODWORK_D3D12") && has_vulkan();
    if (ui_win_vulkan) g->draw = draw_create(&s, w, h, scale);
    if (!g->draw) { ui_win_vulkan = false; g->draw = draw_create(&s, w, h, scale); }
    if (!g->draw) { free(g); return NULL; }
    if (s.display) ui_win_opened((HWND)s.display);
    // The last face is the app's icons.
    const char *icons = ui_win_icon_font();
    ui_text_register_face(draw_text(g->draw), UI_WIN_FACES - 1, (const uint8_t *)icons, strlen(icons), 0);
    return g;
}
void ui_gpu_destroy(UiGpu *g) { if (g) { draw_destroy(g->draw); free(g); } }
bool ui_gpu_resize(UiGpu *g, uint32_t w, uint32_t h, float scale) { if (!g) return false; draw_resize(g->draw, w, h, scale); return true; }
uint64_t ui_gpu_render(UiGpu *g, const QuadInst *quads, uint32_t qn, const TriInst *tris, uint32_t tn, const TextRun *runs, uint32_t rn, const uint8_t *text, uint64_t text_len,
                       const StrokeInst *strokes, uint32_t sn, const ImageInst *images, uint32_t in, const ClipRect *clips, uint32_t cn, float sidebar, uint64_t flags) {
    (void)flags;
    return g ? draw_render_scene(g->draw, tris, tn, quads, qn, runs, rn, text, text_len, strokes, sn, images, in, clips, cn, g->draw->headless ? sidebar : 0.0f) : 0;
}
bool ui_gpu_register_face(UiGpu *g, uint32_t face, const uint8_t *spec, uint64_t len, uint32_t weight) { return g && draw_register_face(g->draw, face, spec, len, weight); }
uint32_t ui_gpu_upload_image(UiGpu *g, uint32_t image, const uint8_t *rgba, uint64_t len, uint32_t w, uint32_t h) { return g ? draw_upload_image(g->draw, image, rgba, len, w, h) : 0; }
void ui_gpu_release_image(UiGpu *g, uint32_t image) { if (g) draw_release_image(g->draw, image); }
UiText *ui_gpu_text(UiGpu *g) { return g ? draw_text(g->draw) : NULL; }
bool ui_gpu_save_png(UiGpu *g, const char *path) { return g && draw_save_png(g->draw, path); }
uint64_t ui_gpu_read_pixels(UiGpu *g, uint8_t *out, uint64_t cap) { return g ? draw_read_pixels(g->draw, out, cap) : 0; }

void ui_gpu_set_theme(UiGpu *g, bool light) { if (g) draw_set_theme(g->draw, light); }
void ui_gpu_set_icon_run_prefix(UiGpu *g, uint32_t count) { if (g) draw_set_icon_run_prefix(g->draw, count); }
// wgpu paces frames itself, and puts its picture into the window itself.
uint64_t ui_gpu_pending_fence(UiGpu *g, uint64_t token) { (void)g; (void)token; return 0; }
void *ui_gpu_frame_latency_handle(const UiGpu *g) { (void)g; return NULL; }
void ui_gpu_note_frame_latency_ready(UiGpu *g) { (void)g; }
void *ui_gpu_swapchain(UiGpu *g) { (void)g; return NULL; }
uint64_t ui_gpu_swapchain_gen(const UiGpu *g) { (void)g; return 0; }
bool ui_gpu_upload_external_pixels(UiGpu *g, uint32_t slot, const uint8_t *px, uint64_t len, uint32_t w, uint32_t h, uint32_t row, uint32_t order) { (void)g; (void)slot; (void)px; (void)len; (void)w; (void)h; (void)row; (void)order; return false; }
bool ui_gpu_clear_external_texture(UiGpu *g, uint32_t slot) { (void)g; (void)slot; return false; }
// Shaders can't be exchanged while it runs, and letters have no ClearType.
void ui_gpu_set_shader_ready_cb(UiGpu *g, void (*cb)(void *), void *ctx) { (void)g; (void)cb; (void)ctx; }
bool ui_gpu_reload_shaders_async(UiGpu *g, const uint8_t *src, uint64_t len) { (void)g; (void)src; (void)len; return false; }
uint64_t ui_gpu_shader_reload_status(UiGpu *g, uint8_t *said, uint64_t cap) { (void)g; (void)said; (void)cap; return 0; }
void ui_gpu_refresh_cleartype(void) {}
// Emojis in color aren't drawn.
bool ui_text_take_color_dirty(UiText *t, uint32_t *y0, uint32_t *y1) { (void)t; (void)y0; (void)y1; return false; }
const uint8_t *ui_text_color_atlas(const UiText *t) { (void)t; return NULL; }
bool ui_gpu_is_warp(const UiGpu *g) { (void)g; return false; }
uint64_t ui_gpu_device_removed_count(const UiGpu *g) { (void)g; return 0; }
uint64_t ui_gpu_recover_backoff_us(const UiGpu *g) { (void)g; return 0; }
bool ui_gpu_recover_device_removed(UiGpu *g) { (void)g; return false; }
uint64_t ui_gpu_debug_error_count(const UiGpu *g) { (void)g; return 0; }
