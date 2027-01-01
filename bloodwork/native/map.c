// Draws the map with WebGPU, under the ui. Blood hands over plain lists of what goes where, and
// `map.wgsl` decides how it looks. The picture is made in a texture of its own, because light has to
// add up before it's turned into display values. It's only made again when something changed, so
// drawing the ui over it costs one copy.
#include "../../pkg/ui/mac/wgpu_mac.h"
#include "../../pkg/ui/wgpu/include/webgpu/wgpu.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
uint64_t win_clock(void);
void win_together(void (*one)(void *none, size_t i), size_t count);
#define clock_gettime_nsec_np(which) win_clock()
#else
#include <dispatch/dispatch.h>
#endif

// These match the structs in map.blood and `Quad` in projects.blood.
typedef struct { float x, y, r, open, phase, turn, base, alpha; uint32_t fill, flags, port, ports, blob, blobs; float heat; uint32_t git, work; float turned, part, many; uint32_t side, dents; float wide, high; } Cell;
typedef struct { float p[8], bow[2], width, alpha; uint32_t from, to; float glow, grow, begin, span, whole, pad; } Wire;
typedef struct { float x, y, size, alpha; uint32_t icon, tint; float wide, sunk; } Mark;
typedef struct { float low[2], high[2], mid[2], span[2]; uint32_t first, count, tint, pad; } Tile;
typedef struct { float v[4]; } Quad;
_Static_assert(sizeof(Cell) == 96 && sizeof(Wire) == 80 && sizeof(Mark) == 32 && sizeof(Tile) == 48, "layout shared with Blood and the shader");

enum { TURN_NS = 620000000 };      // from one specimen to the next, and into focus again
enum { FRAME = 80 };              // bytes of `Frame` in the shader
enum { CELLS, WIRES, MARKS, SHAPES, KERNELS, TILES, IDS, LISTS };
static const uint32_t SIZE[LISTS] = { sizeof(Cell), sizeof(Wire), sizeof(Mark), sizeof(Quad), sizeof(Quad), sizeof(Tile), 4 };
typedef struct { void *data; uint64_t count, room; WGPUBuffer buf; uint64_t buf_bytes; } List;

static struct {
    List list[LISTS];
    float map_w, map_h, zoom, detail, optics, rims, grown, form, probe[3];
    uint64_t under;
    WGPUDevice device;
    WGPUTextureFormat format;
    WGPUQueue queue;
    WGPUBuffer frame, below, glass;   // the picture's settings, and those of what's out of focus
    float panes[28];            // how far the objective is turned, the panels, and slips of glass
    float away;                 // how far everything is out of focus
    int hold;                   // keep the picture that's there for the next ones: 1 to fade, 2 to focus again
    uint64_t held;              // when that was, or 0
    bool deep;                  // it was to focus again
    float turned, from;         // how far it's turned from focus now, and how far it was when that began
    WGPUBindGroupLayout layout, blur_layout, show_layout;
    // The picture, and two small soft copies that are made from each other.
    WGPUBindGroup group, below_group, blur_group[3], sunk_group[2], left_group, show_group;
    WGPUTextureView specimen, tissue, icons, scene, prior, soft[3], sunk[2], depth_of, sunk_depth;
    WGPUTexture scene_of, prior_of;
    WGPUSampler around, flat;
    WGPURenderPipeline ground, tile, cell, wire, hide, over_wire, mark, down, across, along, show, print, bokeh, compose, left;
    // What the ui draws on the map, and its panels while there's glass over them. Each has soft copies, as the picture does.
    WGPURenderPipeline thin, thin_across, thin_along, over[2];
    struct { WGPUTextureView all, soft[3]; WGPUBindGroup blur[3], show; } veil[2];
    bool drawn, veiled;         // whether this window has the map, and whether its panels are drawn apart
    uint32_t w, h;
    float scale;
    float shut, wide;           // while the first picture arrives: the lamp, and the width of the blur
    float depth;                // how far the deepest thing has gone out of focus
    bool dirty;
} M;

static const char SHADER[] = {
#embed "map.wgsl"
,
#embed "page.wgsl"
, 0 };

extern uint32_t bloodwork_icons(uint8_t *alpha, uint32_t tile, uint32_t room);

static WGPUStringView sv(const char *s) { return (WGPUStringView){ .data = s, .length = strlen(s) }; }

// ---- Pictures the shader reads. Both are made up from a fixed seed.

static uint32_t g_seed;
static float next_random(void) { g_seed = g_seed * 1664525u + 1013904223u; return (float)g_seed / 4294967296.0f; }

static uint8_t byte_of(float v) { return v <= 0 ? 0 : v >= 255 ? 255 : (uint8_t)(v + 0.5f); }

// Grain, as the light sees it: slope, thickness and curvature of a thin film with specks in it.
static void make_specimen(uint8_t *out, int size) {
    float *path = malloc(sizeof(float) * (size_t)size * (size_t)size);
    if (!path) abort();
    for (int i = 0; i < size * size; i++) path[i] = 0.5f;
    static const struct { int count; float scale, amount, shell; } KINDS[] = {
        { 120, 21, 0.12f, 0 }, { 24, 12, 0.65f, 0.26f }, { 340, 5, 0.42f, 0.35f }, { 3900, 1.6f, 0.24f, 0 } };
    g_seed = 937;
    for (int k = 0; k < 4; k++) for (int n = 0; n < KINDS[k].count; n++) {
        float cx = next_random() * (float)size, cy = next_random() * (float)size;
        float radius = KINDS[k].scale * (0.5f + next_random()), angle = next_random() * (float)M_PI;
        float dx = cosf(angle) / radius, dy = sinf(angle) / radius;
        float stretch = 1 + next_random() * 1.65f, depth = (next_random() - 0.5f) * 2 * KINDS[k].amount, shell = KINDS[k].shell;
        for (int y = (int)ceilf(cy - radius); (float)y <= cy + radius; y++) for (int x = (int)ceilf(cx - radius); (float)x <= cx + radius; x++) {
            float u = ((float)x - cx) * dx + ((float)y - cy) * dy, v = (((float)y - cy) * dx - ((float)x - cx) * dy) * stretch;
            float d = 1 - u * u - v * v;
            if (d <= 0) continue;
            path[(y + size) % size * size + (x + size) % size] += depth * (shell > 0 ? sqrtf(d) - sqrtf(fmaxf(0, d - shell)) : d);
        }
    }
    for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) {
        float at = path[y * size + x];
        float left = path[y * size + (x + size - 1) % size], right = path[y * size + (x + 1) % size];
        float above = path[(y + 1) % size * size + x], below = path[(y + size - 1) % size * size + x];
        uint8_t *p = out + (y * size + x) * 4;
        p[0] = byte_of(128 + 186 * (right - left) - 244 * (above - below));
        p[1] = byte_of(at * 255);
        p[2] = byte_of(128 + 160 * (4 * at - left - right - above - below));
        p[3] = 255;
    }
    free(path);
}

// Growing tissue: cell walls, nuclei and stain.
static void make_tissue(uint8_t *out, int size) {
    enum { GRID = 26 };
    static struct { float x, y, size, stain, tilt; } spots[GRID * GRID];
    g_seed = 482;
    for (int i = 0; i < GRID * GRID; i++) {
        spots[i].x = (float)(i % GRID) + next_random(); spots[i].y = (float)(i / GRID) + next_random();
        spots[i].size = 0.19f + next_random() * 0.19f; spots[i].stain = next_random(); spots[i].tilt = next_random() - 0.5f;
    }
    memset(out, 0, (size_t)(size * size * 4));
    for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) {
        float u = 2 * ((float)x + 0.5f) / (float)size - 1, v = 2 * ((float)y + 0.5f) / (float)size - 1;
        if (u < -0.5f || u * u + v * v > 1) continue;
        float px = 13 + 11 * u + 0.23f * sinf(v * 17), py = 13 + 11 * v + 0.19f * cosf(u * 23);
        float nearest = 1e9f, next = 1e9f;
        int owner = 0;
        for (int b = (int)py - 1; b <= (int)py + 1; b++) for (int a = (int)px - 1; a <= (int)px + 1; a++) {
            if (a < 0 || b < 0 || a >= GRID || b >= GRID) continue;
            float ex = px - spots[b * GRID + a].x, ey = py - spots[b * GRID + a].y, d = ex * ex + ey * ey;
            if (d < nearest) { next = nearest; nearest = d; owner = b * GRID + a; } else if (d < next) next = d;
        }
        float dx = px - spots[owner].x, dy = py - spots[owner].y, slant = dx + dy * spots[owner].tilt;
        float nucleus = sqrtf(slant * slant + 1.6f * dy * dy) / spots[owner].size, wall = sqrtf(next) - sqrtf(nearest);
        uint8_t *p = out + (y * size + x) * 4;
        p[1] = byte_of(255 * fmaxf(0, 1 - wall * 7));
        p[2] = byte_of(255 * fminf(1, fmaxf(0, 2.4f - nucleus * 1.8f)));
        p[3] = byte_of(255 * (0.18f + spots[owner].stain * 0.65f + 0.15f * next_random()));
    }
}

// Uploads a picture with smaller copies of itself, so it stays calm when it's drawn small.
static WGPUTextureView upload_picture(WGPUQueue queue, uint8_t *data, uint32_t w, uint32_t h, uint32_t depth, bool smaller) {
    uint32_t levels = 1;
    if (smaller) while ((w >> levels) > 0 && (h >> levels) > 0) levels++;
    WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.size = (WGPUExtent3D){ w, h, 1 };
    td.mipLevelCount = levels;
    td.format = depth == 4 ? WGPUTextureFormat_RGBA8Unorm : WGPUTextureFormat_R8Unorm;
    td.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
    WGPUTexture texture = wgpuDeviceCreateTexture(M.device, &td);
    for (uint32_t level = 0; level < levels; level++) {
        WGPUTexelCopyTextureInfo to = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        to.texture = texture; to.mipLevel = level;
        WGPUTexelCopyBufferLayout from = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
        from.bytesPerRow = w * depth; from.rowsPerImage = h;
        WGPUExtent3D size = { w, h, 1 };
        wgpuQueueWriteTexture(queue, &to, data, (size_t)w * h * depth, &from, &size);
        uint32_t nw = w / 2, nh = h / 2;
        // In place: every average lands at or before the pixels it's made from.
        if (level + 1 < levels) for (uint32_t y = 0; y < nh; y++) for (uint32_t x = 0; x < nw; x++) for (uint32_t c = 0; c < depth; c++) {
            const uint8_t *p = data + (y * 2 * w + x * 2) * depth + c;
            data[(y * nw + x) * depth + c] = (uint8_t)((p[0] + p[depth] + p[w * depth] + p[(w + 1) * depth] + 2) / 4);
        }
        w = nw; h = nh;
    }
    WGPUTextureView view = wgpuTextureCreateView(texture, NULL);
    wgpuTextureRelease(texture);
    return view;
}

static void make_pictures(WGPUQueue queue) {
    enum { TILE = 72, ICONS = 24 };
    uint8_t *data = calloc(320 * 320, 4);
    if (!data) abort();
    make_specimen(data, 256);
    M.specimen = upload_picture(queue, data, 256, 256, 4, true);
    make_tissue(data, 320);
    M.tissue = upload_picture(queue, data, 320, 320, 4, true);
    uint32_t count = bloodwork_icons(data, TILE, ICONS);
    M.icons = upload_picture(queue, data, TILE * count, TILE, 1, false);
    free(data);
}

// ---- The pipelines

// Each pipeline takes a while, so all of them are made at the same time.
// How something takes part in what the insides of cells hide: not at all, as such an inside, as something that can be below
// one, or as something that's above all of them.
typedef enum { NO_DEPTH, HIDES, BELOW, ABOVE } Depth;
typedef struct { WGPURenderPipeline *out; WGPUShaderModule module; WGPUPipelineLayout layout; const char *vs, *fs; WGPUPrimitiveTopology shape; WGPUTextureFormat format; bool ready; Depth depth; } Making;
static struct { Making of[32]; uint32_t count; } K;
static void pipeline_in(WGPURenderPipeline *out, WGPUShaderModule module, WGPUPipelineLayout layout, const char *vs, const char *fs,
                        WGPUPrimitiveTopology shape, WGPUTextureFormat format, bool ready, Depth depth) {
    if (K.count == sizeof K.of / sizeof *K.of) abort();
    wgpuShaderModuleAddRef(module);
    wgpuPipelineLayoutAddRef(layout);
    K.of[K.count++] = (Making){ out, module, layout, vs, fs, shape, format, ready, depth };
}
static void pipeline(WGPURenderPipeline *out, WGPUShaderModule module, WGPUPipelineLayout layout, const char *vs, const char *fs,
                     WGPUPrimitiveTopology shape, WGPUTextureFormat format, bool ready) {
    pipeline_in(out, module, layout, vs, fs, shape, format, ready, NO_DEPTH);
}

static void make_pipeline(const Making *k) {
    WGPUBlendState blend = {
        .color = { .operation = WGPUBlendOperation_Add, .srcFactor = k->ready ? WGPUBlendFactor_One : WGPUBlendFactor_SrcAlpha, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha },
        .alpha = { .operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha },
    };
    WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
    target.format = k->format;
    target.blend = &blend;
    target.writeMask = k->depth == HIDES ? WGPUColorWriteMask_None : WGPUColorWriteMask_All;
    WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
    frag.module = k->module;
    frag.entryPoint = sv(k->fs);
    frag.targetCount = 1;
    frag.targets = &target;
    WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    desc.layout = k->layout;
    desc.vertex.module = k->module;
    desc.vertex.entryPoint = sv(k->vs);
    desc.primitive.topology = k->shape;
    desc.primitive.cullMode = WGPUCullMode_None;
    desc.multisample.count = 1;
    desc.multisample.mask = 0xFFFFFFFFu;
    desc.fragment = &frag;
    WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
    depth.format = WGPUTextureFormat_Depth32Float;
    depth.depthWriteEnabled = k->depth == HIDES ? WGPUOptionalBool_True : WGPUOptionalBool_False;
    depth.depthCompare = k->depth == ABOVE ? WGPUCompareFunction_Always : WGPUCompareFunction_GreaterEqual;
    if (k->depth != NO_DEPTH) desc.depthStencil = &depth;
    *k->out = wgpuDeviceCreateRenderPipeline(M.device, &desc);
    wgpuShaderModuleRelease(k->module);
    wgpuPipelineLayoutRelease(k->layout);
}
static void make_one(void *none, size_t i) { (void)none; make_pipeline(&K.of[i]); }
static void make_pipelines(void) {
#ifdef _WIN32
    win_together(make_one, K.count);
#else
    dispatch_apply_f(K.count, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), NULL, make_one);
#endif
    K.count = 0;
}

static WGPUSampler sampler(WGPUAddressMode mode) {
    WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
    sd.addressModeU = sd.addressModeV = mode;
    sd.magFilter = sd.minFilter = WGPUFilterMode_Linear;
    sd.mipmapFilter = WGPUMipmapFilterMode_Linear;
    return wgpuDeviceCreateSampler(M.device, &sd);
}

#include "page.inc"

static void drop_prior(void);
static void fit_sunk(bool there);
static void fit_veil(int i, bool there);
static void drop_scene(void) {
    if (!M.scene) return;
    wgpuTextureViewRelease(M.depth_of);
    wgpuTextureViewRelease(M.scene); wgpuTextureViewRelease(M.soft[0]); wgpuTextureViewRelease(M.soft[1]); wgpuTextureViewRelease(M.soft[2]);
    for (int i = 0; i < 3; i++) wgpuBindGroupRelease(M.blur_group[i]);
    wgpuBindGroupRelease(M.show_group);
    fit_sunk(false);
    fit_veil(0, false); fit_veil(1, false);
    drop_prior();
    wgpuTextureRelease(M.scene_of);
    M.scene = NULL;
}

// Runs once per window device. Everything made for an earlier one goes away with that device.
static void prepare(WGPUDevice device, WGPUQueue queue, WGPUTextureFormat format) {
    if (M.device == device && M.format == format) return;
    for (int i = 0; i < LISTS; i++) {
        if (M.list[i].buf) wgpuBufferRelease(M.list[i].buf);
        M.list[i].buf = NULL; M.list[i].buf_bytes = 0;
    }
    if (M.group) { wgpuBindGroupRelease(M.group); wgpuBindGroupRelease(M.below_group); }
    drop_scene();
    pages_release();
    if (M.device) {
        wgpuRenderPipelineRelease(M.ground); wgpuRenderPipelineRelease(M.tile); wgpuRenderPipelineRelease(M.cell); wgpuRenderPipelineRelease(M.hide); wgpuRenderPipelineRelease(M.over_wire);
        wgpuRenderPipelineRelease(M.wire); wgpuRenderPipelineRelease(M.mark); wgpuRenderPipelineRelease(M.show);
        wgpuRenderPipelineRelease(M.down); wgpuRenderPipelineRelease(M.across); wgpuRenderPipelineRelease(M.along); wgpuRenderPipelineRelease(M.print);
        wgpuRenderPipelineRelease(M.bokeh); wgpuRenderPipelineRelease(M.compose); wgpuRenderPipelineRelease(M.left); wgpuBufferRelease(M.below);
        wgpuRenderPipelineRelease(M.thin); wgpuRenderPipelineRelease(M.thin_across); wgpuRenderPipelineRelease(M.thin_along);
        wgpuRenderPipelineRelease(M.over[0]); wgpuRenderPipelineRelease(M.over[1]);
        wgpuBindGroupLayoutRelease(M.blur_layout); wgpuBufferRelease(M.glass);
        wgpuBindGroupLayoutRelease(M.layout); wgpuBindGroupLayoutRelease(M.show_layout); wgpuBufferRelease(M.frame);
        wgpuTextureViewRelease(M.specimen); wgpuTextureViewRelease(M.tissue); wgpuTextureViewRelease(M.icons);
        wgpuSamplerRelease(M.around); wgpuSamplerRelease(M.flat);
    }
    M.group = M.below_group = NULL; M.w = M.h = 0;
    M.device = device; M.queue = queue; M.format = format; M.dirty = true;

    WGPUShaderSourceWGSL code = WGPU_SHADER_SOURCE_WGSL_INIT;
    code.code = sv(SHADER);
    WGPUShaderModuleDescriptor md = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    md.nextInChain = &code.chain;
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(device, &md);

    WGPUBindGroupLayoutEntry e[13];
    for (uint32_t i = 0; i < 13; i++) {
        e[i] = (WGPUBindGroupLayoutEntry)WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
        e[i].binding = i;
        e[i].visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
        if (i == 0) e[i].buffer.type = WGPUBufferBindingType_Uniform;
        else if (i <= LISTS) e[i].buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        else if (i <= 10) { e[i].texture.sampleType = WGPUTextureSampleType_Float; e[i].texture.viewDimension = WGPUTextureViewDimension_2D; }
        else e[i].sampler.type = WGPUSamplerBindingType_Filtering;
    }
    WGPUBindGroupLayoutDescriptor ld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    ld.entryCount = 13; ld.entries = e;
    M.layout = wgpuDeviceCreateBindGroupLayout(device, &ld);
    WGPUBindGroupLayoutEntry s[4];
    for (uint32_t i = 0; i < 4; i++) {
        s[i] = (WGPUBindGroupLayoutEntry)WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
        s[i].binding = i; s[i].visibility = WGPUShaderStage_Fragment;
        if (i == 2) s[i].buffer.type = WGPUBufferBindingType_Uniform;
        else { s[i].texture.sampleType = WGPUTextureSampleType_Float; s[i].texture.viewDimension = WGPUTextureViewDimension_2D; }
    }
    ld.entries = s;
    ld.entryCount = 1;
    M.blur_layout = wgpuDeviceCreateBindGroupLayout(device, &ld);
    ld.entryCount = 4;
    M.show_layout = wgpuDeviceCreateBindGroupLayout(device, &ld);
    WGPUBindGroupLayout both[2] = { M.layout, M.blur_layout };
    WGPUPipelineLayoutDescriptor pd = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    pd.bindGroupLayoutCount = 1; pd.bindGroupLayouts = both;
    WGPUPipelineLayout layout = wgpuDeviceCreatePipelineLayout(device, &pd);
    pd.bindGroupLayoutCount = 2;
    WGPUPipelineLayout blur = wgpuDeviceCreatePipelineLayout(device, &pd);
    both[1] = M.show_layout;
    WGPUPipelineLayout show = wgpuDeviceCreatePipelineLayout(device, &pd);
    const WGPUTextureFormat deep = WGPUTextureFormat_RGBA16Float;
    pipeline_in(&M.ground, module, layout, "full_v", "ground_f", WGPUPrimitiveTopology_TriangleList, deep, false, BELOW);
    pipeline_in(&M.tile, module, layout, "tile_v", "tile_f", WGPUPrimitiveTopology_TriangleList, deep, false, BELOW);
    pipeline_in(&M.hide, module, layout, "hide_v", "hide_f", WGPUPrimitiveTopology_TriangleList, deep, false, HIDES);
    pipeline_in(&M.cell, module, layout, "cell_v", "cell_f", WGPUPrimitiveTopology_TriangleList, deep, false, BELOW);
    pipeline_in(&M.wire, module, layout, "wire_v", "wire_f", WGPUPrimitiveTopology_TriangleStrip, deep, false, BELOW);
    pipeline_in(&M.over_wire, module, layout, "wire_v", "wire_f", WGPUPrimitiveTopology_TriangleStrip, deep, false, ABOVE);
    pipeline_in(&M.mark, module, layout, "mark_v", "mark_f", WGPUPrimitiveTopology_TriangleList, deep, false, ABOVE);
    pipeline(&M.show, module, show, "full_v", "show_f", WGPUPrimitiveTopology_TriangleList, format, false);
    pipeline(&M.print, module, show, "full_v", "show_f", WGPUPrimitiveTopology_TriangleList, WGPUTextureFormat_BGRA8Unorm, false);
    pipeline(&M.down, module, blur, "full_v", "down_f", WGPUPrimitiveTopology_TriangleList, deep, false);
    pipeline(&M.across, module, blur, "full_v", "across_f", WGPUPrimitiveTopology_TriangleList, deep, false);
    pipeline(&M.along, module, blur, "full_v", "along_f", WGPUPrimitiveTopology_TriangleList, deep, false);
    pipeline(&M.bokeh, module, blur, "full_v", "bokeh_f", WGPUPrimitiveTopology_TriangleList, deep, true);
    pipeline_in(&M.compose, module, blur, "full_v", "below_f", WGPUPrimitiveTopology_TriangleList, deep, true, BELOW);
    pipeline_in(&M.left, module, blur, "full_v", "left_f", WGPUPrimitiveTopology_TriangleList, deep, false, ABOVE);
    pipeline(&M.thin, module, blur, "full_v", "thin_down_f", WGPUPrimitiveTopology_TriangleList, deep, true);
    pipeline(&M.thin_across, module, blur, "full_v", "thin_across_f", WGPUPrimitiveTopology_TriangleList, deep, true);
    pipeline(&M.thin_along, module, blur, "full_v", "thin_along_f", WGPUPrimitiveTopology_TriangleList, deep, true);
    pipeline(&M.over[0], module, show, "full_v", "names_f", WGPUPrimitiveTopology_TriangleList, format, true);
    pipeline(&M.over[1], module, show, "full_v", "panels_f", WGPUPrimitiveTopology_TriangleList, format, true);
    wgpuPipelineLayoutRelease(blur);
    wgpuPipelineLayoutRelease(layout);
    wgpuPipelineLayoutRelease(show);
    pages_prepare(device, queue, module, format);
    make_pipelines();
    wgpuShaderModuleRelease(module);

    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.size = FRAME; bd.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    M.frame = wgpuDeviceCreateBuffer(device, &bd);
    M.below = wgpuDeviceCreateBuffer(device, &bd);
    bd.size = sizeof M.panes;
    M.glass = wgpuDeviceCreateBuffer(device, &bd);
    M.around = sampler(WGPUAddressMode_Repeat);
    M.flat = sampler(WGPUAddressMode_ClampToEdge);
    make_pictures(queue);
}

static void upload(WGPUQueue queue) {
    bool moved = !M.group;
    for (int i = 0; i < LISTS; i++) {
        List *l = &M.list[i];
        uint64_t need = l->count * SIZE[i];
        if (!l->buf || l->buf_bytes < need) {
            if (l->buf) wgpuBufferRelease(l->buf);
            l->buf_bytes = need < 4096 ? 4800 : need * 2;
            WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
            bd.size = l->buf_bytes; bd.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
            l->buf = wgpuDeviceCreateBuffer(M.device, &bd);
            moved = true;
        }
        if (need) wgpuQueueWriteBuffer(queue, l->buf, 0, l->data, need);
    }
    if (!moved) return;
    if (M.group) { wgpuBindGroupRelease(M.group); wgpuBindGroupRelease(M.below_group); }
    WGPUBindGroupEntry e[13];
    for (uint32_t i = 0; i < 13; i++) { e[i] = (WGPUBindGroupEntry)WGPU_BIND_GROUP_ENTRY_INIT; e[i].binding = i; }
    e[0].buffer = M.frame; e[0].size = FRAME;
    for (int i = 0; i < LISTS; i++) { e[i + 1].buffer = M.list[i].buf; e[i + 1].size = M.list[i].buf_bytes; }
    e[8].textureView = M.specimen; e[9].textureView = M.tissue; e[10].textureView = M.icons;
    e[11].sampler = M.around; e[12].sampler = M.flat;
    WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    gd.layout = M.layout; gd.entryCount = 13; gd.entries = e;
    M.group = wgpuDeviceCreateBindGroup(M.device, &gd);
    e[0].buffer = M.below;
    M.below_group = wgpuDeviceCreateBindGroup(M.device, &gd);
}

static WGPUTextureView target_as(WGPUTextureFormat format, uint32_t width, uint32_t height, WGPUTexture *keep) {
    WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.size = (WGPUExtent3D){ width, height, 1 };
    td.format = format;
    td.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst;
    WGPUTexture texture = wgpuDeviceCreateTexture(M.device, &td);
    WGPUTextureView view = wgpuTextureCreateView(texture, NULL);
    if (keep) *keep = texture; else wgpuTextureRelease(texture);
    return view;
}

static WGPUTextureView depth_target(uint32_t width, uint32_t height) {
    WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.size = (WGPUExtent3D){ width, height, 1 };
    td.format = WGPUTextureFormat_Depth32Float; td.usage = WGPUTextureUsage_RenderAttachment;
    WGPUTexture texture = wgpuDeviceCreateTexture(M.device, &td);
    WGPUTextureView view = wgpuTextureCreateView(texture, NULL);
    wgpuTextureRelease(texture);
    return view;
}

static WGPUTextureView target_of(uint32_t width, uint32_t height, WGPUTexture *keep) { return target_as(WGPUTextureFormat_RGBA16Float, width, height, keep); }

// What's out of focus only needs room while there is something. Half as many points each way are plenty
// for something soft.
static void fit_sunk(bool there) {
    if (there == (M.sunk[0] != NULL)) return;
    if (there) M.sunk_depth = depth_target((M.w + 1) / 2, (M.h + 1) / 2); else wgpuTextureViewRelease(M.sunk_depth);
    WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
    WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    gd.layout = M.blur_layout; gd.entryCount = 1; gd.entries = &e;
    for (int i = 0; i < 2; i++) {
        if (!there) { wgpuBindGroupRelease(M.sunk_group[i]); wgpuTextureViewRelease(M.sunk[i]); M.sunk[i] = NULL; continue; }
        e.textureView = M.sunk[i] = target_of((M.w + 1) / 2, (M.h + 1) / 2, NULL);
        M.sunk_group[i] = wgpuDeviceCreateBindGroup(M.device, &gd);
    }
}

static void fit_veil(int i, bool there) {
    if (there == (M.veil[i].all != NULL)) return;
    if (!there) {
        wgpuTextureViewRelease(M.veil[i].all); wgpuBindGroupRelease(M.veil[i].show);
        for (int k = 0; k < 3; k++) { wgpuTextureViewRelease(M.veil[i].soft[k]); wgpuBindGroupRelease(M.veil[i].blur[k]); }
        M.veil[i].all = NULL;
        return;
    }
    M.veil[i].all = target_as(M.format, M.w, M.h, NULL);
    for (int k = 0; k < 3; k++) M.veil[i].soft[k] = target_of(M.w / 4 + 1, M.h / 4 + 1, NULL);
    WGPUBindGroupEntry e[4];
    for (uint32_t k = 0; k < 4; k++) { e[k] = (WGPUBindGroupEntry)WGPU_BIND_GROUP_ENTRY_INIT; e[k].binding = k; }
    WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    gd.layout = M.blur_layout; gd.entryCount = 1; gd.entries = e;
    for (int k = 0; k < 3; k++) { e[0].textureView = k == 0 ? M.veil[i].all : M.veil[i].soft[3 - k]; M.veil[i].blur[k] = wgpuDeviceCreateBindGroup(M.device, &gd); }
    e[0].textureView = M.veil[i].all; e[1].textureView = M.veil[i].soft[0]; e[2].buffer = M.glass; e[2].size = sizeof M.panes; e[3].textureView = M.veil[i].soft[2];
    gd.layout = M.show_layout; gd.entryCount = 4;
    M.veil[i].show = wgpuDeviceCreateBindGroup(M.device, &gd);
}

// The picture from before only needs room while some of it is left.
static void fit_prior(bool there) {
    if (there == (M.prior != NULL)) return;
    if (!there) { drop_prior(); return; }
    M.prior = target_of(M.w, M.h, &M.prior_of);
    WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
    e.textureView = M.prior;
    WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    gd.layout = M.blur_layout; gd.entryCount = 1; gd.entries = &e;
    M.left_group = wgpuDeviceCreateBindGroup(M.device, &gd);
}

static void drop_prior(void) {
    if (!M.prior) return;
    wgpuBindGroupRelease(M.left_group); wgpuTextureViewRelease(M.prior); wgpuTextureRelease(M.prior_of);
    M.prior = NULL;
}

static void fit_scene(uint32_t width, uint32_t height) {
    if (M.scene && M.w == width && M.h == height) return;
    drop_scene();
    M.w = width; M.h = height; M.dirty = true;
    M.scene = target_of(width, height, &M.scene_of);
    M.depth_of = depth_target(width, height);
    M.hold = 0; M.held = 0; M.turned = 0;
    for (int i = 0; i < 3; i++) M.soft[i] = target_of(width / 4 + 1, height / 4 + 1, NULL);
    WGPUBindGroupEntry e[5];
    for (uint32_t i = 0; i < 5; i++) { e[i] = (WGPUBindGroupEntry)WGPU_BIND_GROUP_ENTRY_INIT; e[i].binding = i; }
    WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    gd.layout = M.blur_layout; gd.entryCount = 1; gd.entries = e;
    for (int i = 0; i < 3; i++) { e[0].textureView = i == 0 ? M.scene : i == 1 ? M.soft[2] : M.soft[1]; M.blur_group[i] = wgpuDeviceCreateBindGroup(M.device, &gd); }
    e[0].textureView = M.scene; e[1].textureView = M.soft[0]; e[2].buffer = M.glass; e[2].size = sizeof M.panes; e[3].textureView = M.soft[2];
    gd.layout = M.show_layout; gd.entryCount = 4;
    M.show_group = wgpuDeviceCreateBindGroup(M.device, &gd);
}

typedef struct { WGPURenderPipeline line; uint32_t corners, count, first; } Step;

static WGPURenderPassEncoder begin_in(WGPUCommandEncoder encoder, WGPUTextureView to, WGPUTextureView depth) {
    WGPURenderPassColorAttachment at = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    at.view = to; at.loadOp = WGPULoadOp_Clear; at.storeOp = WGPUStoreOp_Store;
    at.clearValue = (WGPUColor){ 0, 0, 0, 0 };
    WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rd.colorAttachmentCount = 1; rd.colorAttachments = &at;
    WGPURenderPassDepthStencilAttachment d = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
    d.view = depth; d.depthLoadOp = WGPULoadOp_Clear; d.depthStoreOp = WGPUStoreOp_Discard; d.depthClearValue = 0.0f;
    if (depth) rd.depthStencilAttachment = &d;
    return wgpuCommandEncoderBeginRenderPass(encoder, &rd);
}
static WGPURenderPassEncoder begin(WGPUCommandEncoder encoder, WGPUTextureView to) { return begin_in(encoder, to, NULL); }

static void run(WGPURenderPassEncoder p, const Step *steps, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (!steps[i].count) continue;
        wgpuRenderPassEncoderSetPipeline(p, steps[i].line);
        wgpuRenderPassEncoderDraw(p, steps[i].corners, steps[i].count, 0, steps[i].first);
    }
}

// Fills `to` with one of the full-screen steps.
static void fill(WGPUCommandEncoder encoder, WGPUTextureView to, WGPURenderPipeline how, WGPUBindGroup settings, WGPUBindGroup from) {
    WGPURenderPassEncoder p = begin(encoder, to);
    wgpuRenderPassEncoderSetPipeline(p, how);
    wgpuRenderPassEncoderSetBindGroup(p, 0, settings, 0, NULL);
    wgpuRenderPassEncoderSetBindGroup(p, 1, from, 0, NULL);
    wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
}

// Counts cells that came or went from one frame to the next while they were easy to see, for the trace.
static uint32_t popped(const Cell *a, uint64_t an, const Cell *b, uint64_t bn) {
    uint32_t n = 0;
    for (uint64_t i = 0; i < an; i++) {
        if (a[i].alpha < 0.3f || a[i].r < 6 || a[i].x < 200 || a[i].y < 200 || a[i].x > M.map_w - 200 || a[i].y > M.map_h - 200) continue;
        bool there = false;
        for (uint64_t k = 0; k < bn && !there; k++)
            there = a[i].phase == b[k].phase && a[i].fill == b[k].fill;
        n += !there;
    }
    return n;
}
static uint32_t g_popped;

// With BLOODWORK_TRACE set, says every second how many frames were drawn, how many of those had a new
// picture, and the longest wait between two.
static void trace_frame(bool fresh) {
    static int on = -1;
    static uint64_t since, last, worst;
    static uint32_t frames, made;
    if (on < 0) on = getenv("BLOODWORK_TRACE") != NULL;
    if (!on) return;
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (last && now - last > worst) worst = now - last;
    last = now; frames++; made += fresh;
    if (now - since < 1000000000ull) return;
    if (since) fprintf(stderr, "frames=%u new=%u in %.2fs, longest gap %.1fms, popped %u\n", frames, made, (double)(now - since) / 1e9, (double)worst / 1e6, g_popped);
    g_popped = 0;
    since = now; frames = made = 0; worst = 0;
}

// With BLOODWORK_GPU set, makes a picture 60 times, waiting for each, and says how long one takes from start
// to finish. That happens whenever the number of cells has changed since. True while it should be made again.
static bool time_gpu(uint64_t since) {
    static int on = -1;
    static uint32_t took[256], count;
    static uint64_t cells;
    if (on < 0) on = getenv("BLOODWORK_GPU") != NULL;
    if (!on) return false;
    if (M.list[CELLS].count != cells) { cells = M.list[CELLS].count; count = 0; }
    if (count >= 60) return false;
    wgpuDevicePoll(M.device, true, NULL);
    took[count++ % 256] = (uint32_t)((clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - since) / 1000);
    if (count < 60) return true;
    uint32_t least = UINT32_MAX, sum = 0;
    for (uint32_t i = count - 20; i < count; i++) { sum += took[i % 256]; if (took[i % 256] < least) least = took[i % 256]; }
    fprintf(stderr, "picture %ux%u: %u us, at best %u us, sunk %.2f, %llu cells\n", M.w, M.h, sum / 20, least, (double)M.depth, (unsigned long long)M.list[CELLS].count);
    return false;
}

static float eased(float from, float to, float x) {
    const float t = x <= from ? 0 : x >= to ? 1 : (x - from) / (to - from);
    return t * t * (3 - 2 * t);
}

// How much of the picture from before is left `part` of the way, and how far out of focus everything is.
// When another specimen comes under the objective, that happens where neither of them can be made out.
static float left_at(float part) { return M.deep ? 1 - eased(0.32f, 0.56f, part) : 1 - eased(0, 1, part); }
static float turned_at(float part) {
    if (!M.deep) return fmaxf(2.2f * part * (1 - part), M.from * (1 - eased(0, 1, part)));
    return part < 0.4f ? M.from + (1 - M.from) * eased(0, 0.36f, part) : 1 - eased(0.48f, 1, part);
}

static void draw(void *ctx, WGPUDevice device, WGPUQueue queue, WGPURenderPassEncoder pass, WGPUTextureFormat format,
                 uint32_t width, uint32_t height, float scale) {
    (void)ctx;
    // The settings window has no map. The main one is never as narrow.
    M.drawn = (float)width / scale >= 750;
    if (!M.drawn) return;
    prepare(device, queue, format);
    fit_scene(width, height);
    trace_frame(M.dirty);
    while (M.dirty) {
        // The closer the view, the thinner the slice that's in focus.
        const float near = M.zoom < 0.3f ? 0.3f : M.zoom > 3 ? 3 : M.zoom;
        const float blur_to = M.wide > 0 ? 7.4f * M.wide * powf(near, 0.3f) : 0.8f + M.depth * 7.4f * powf(near, 0.3f);
        float frame[FRAME / 4] = { (float)width / scale, (float)height / scale, scale,
            format == WGPUTextureFormat_BGRA8UnormSrgb || format == WGPUTextureFormat_RGBA8UnormSrgb,
            M.map_w, M.map_h, M.zoom, M.detail, M.optics, M.rims, M.grown, 0, blur_to, M.shut };
        const uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        // While it still goes out of focus, a fade has nothing to add.
        if (M.hold == 1 && M.held && M.deep && now - M.held < TURN_NS / 2) M.hold = 0;
        const bool hold = M.hold != 0;
        if (hold) { M.deep = M.hold == 2; M.from = M.turned; M.held = now; M.hold = 0; }
        const float part = M.held ? (float)(now - M.held) / (M.deep ? (float)TURN_NS : 3.0e8f) : 1.0f;
        if (part >= 1.0f) M.held = 0;
        const float left = part >= 1.0f ? 0.0f : left_at(part);
        M.turned = part >= 1.0f ? 0.0f : turned_at(part);
        fit_prior(left > 0.0f);
        M.panes[0] = M.turned; M.panes[1] = M.away;
        frame[2] = scale; frame[11] = 0; frame[14] = left; frame[15] = M.form;
        memcpy(frame + 16, M.probe, sizeof M.probe);
        wgpuQueueWriteBuffer(queue, M.frame, 0, frame, sizeof frame);
        frame[2] = scale * 0.5f; frame[11] = 1;
        wgpuQueueWriteBuffer(queue, M.below, 0, frame, sizeof frame);
        wgpuQueueWriteBuffer(queue, M.glass, 0, M.panes, sizeof M.panes);
        M.scale = scale;
        upload(queue);
        pages_upload(queue);
        WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device, NULL);
        if (hold) {
            WGPUTexelCopyTextureInfo old = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT, copy = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            old.texture = M.scene_of; copy.texture = M.prior_of;
            const WGPUExtent3D all = { M.w, M.h, 1 };
            wgpuCommandEncoderCopyTextureToTexture(encoder, &old, &copy, &all);
        }
        // Wires run under the cells they join. Their ends sit on top.
        uint32_t wires = (uint32_t)M.list[WIRES].count, under = (uint32_t)M.under;
        const Step ground = { M.ground, 3, 1, 0 }, compose = { M.compose, 3, 1, 0 };
        // Enough corners for the cell with the most sides.
        uint32_t sides = 14;
        for (uint64_t i = 0; i < M.list[CELLS].count; i++) {
            const uint32_t n = ((const uint32_t *)M.list[CELLS].data)[i * SIZE[CELLS] / 4 + 20] >> 24;
            if (n > sides) sides = n;
        }
        const uint32_t corners = 3 * (sides - 2);
        const Step things[] = {
            { M.hide, corners, (uint32_t)M.list[CELLS].count, 0 }, { M.tile, 6, (uint32_t)M.list[TILES].count, 0 }, { M.wire, 82, under, 0 },
            { M.cell, corners, (uint32_t)M.list[CELLS].count, 0 }, { M.over_wire, 82, wires - under, under }, { M.mark, 6, (uint32_t)M.list[MARKS].count, 0 },
        };
        const size_t many = sizeof things / sizeof *things;
        WGPURenderPassEncoder p;
        // What's out of focus is drawn on its own, softened, and laid under everything that's sharp.
        const bool sunk = M.depth > 0.003f;
        fit_sunk(sunk);
        if (sunk) {
            p = begin_in(encoder, M.sunk[0], M.sunk_depth);
            wgpuRenderPassEncoderSetBindGroup(p, 0, M.below_group, 0, NULL);
            run(p, things, many);
            wgpuRenderPassEncoderEnd(p);
            wgpuRenderPassEncoderRelease(p);
            fill(encoder, M.sunk[1], M.bokeh, M.below_group, M.sunk_group[0]);
        }
        p = begin_in(encoder, M.scene, M.depth_of);
        wgpuRenderPassEncoderSetBindGroup(p, 0, M.group, 0, NULL);
        run(p, things, 1);
        run(p, &ground, 1);
        if (sunk) { wgpuRenderPassEncoderSetBindGroup(p, 1, M.sunk_group[1], 0, NULL); run(p, &compose, 1); }
        run(p, things + 1, many - 1);
        pages_draw(p, false);
        if (left > 0.0f) {
            wgpuRenderPassEncoderSetBindGroup(p, 0, M.group, 0, NULL);
            wgpuRenderPassEncoderSetBindGroup(p, 1, M.left_group, 0, NULL);
            run(p, &(Step){ M.left, 3, 1, 0 }, 1);
        }
        wgpuRenderPassEncoderEnd(p);
        wgpuRenderPassEncoderRelease(p);
        fill(encoder, M.soft[2], M.down, M.group, M.blur_group[0]);
        fill(encoder, M.soft[1], M.across, M.group, M.blur_group[1]);
        fill(encoder, M.soft[0], M.along, M.group, M.blur_group[2]);
        // Goes to the GPU before the pass that's open now, which reads the result.
        WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, NULL);
        wgpuQueueSubmit(queue, 1, &commands);
        wgpuCommandBufferRelease(commands);
        wgpuCommandEncoderRelease(encoder);
        M.dirty = time_gpu(now);
    }
    wgpuRenderPassEncoderSetScissorRect(pass, 0, 0, width, height);
    wgpuRenderPassEncoderSetBindGroup(pass, 0, M.group, 0, NULL);
    wgpuRenderPassEncoderSetBindGroup(pass, 1, M.show_group, 0, NULL);
    wgpuRenderPassEncoderSetPipeline(pass, M.show);
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
}

// Lays one layer of the ui over what's there: sharp, or as soft as the glass above it makes it.
static WGPURenderPassEncoder lay(WGPUCommandEncoder encoder, WGPUTextureView view, int i) {
    fill(encoder, M.veil[i].soft[2], M.thin, M.group, M.veil[i].blur[0]);
    fill(encoder, M.veil[i].soft[1], M.thin_across, M.group, M.veil[i].blur[1]);
    fill(encoder, M.veil[i].soft[0], M.thin_along, M.group, M.veil[i].blur[2]);
    WGPURenderPassColorAttachment at = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    at.view = view; at.loadOp = WGPULoadOp_Load; at.storeOp = WGPUStoreOp_Store;
    WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rd.colorAttachmentCount = 1; rd.colorAttachments = &at;
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(encoder, &rd);
    wgpuRenderPassEncoderSetBindGroup(p, 0, M.group, 0, NULL);
    wgpuRenderPassEncoderSetBindGroup(p, 1, M.veil[i].show, 0, NULL);
    run(p, &(Step){ M.over[i], 3, 1, 0 }, 1);
    return p;
}

// The ui comes in layers: names on the map, panels, and what lies on top of those. Glass softens everything that's
// below it, so names and panels are drawn apart first. Panels only are while a slip is over them. Between the last
// two is the page on a card, over all lists and cards.
static WGPURenderPassEncoder layer(void *ctx, WGPUCommandEncoder encoder, WGPURenderPassEncoder pass, WGPUTextureView view, int at) {
    (void)ctx;
    if (!M.drawn) return pass;
    if (at == 2) { pages_draw_card(pass, M.w, M.h, M.scale); return pass; }
    if (at == 3 && !M.veiled) return pass;
    if (at == 1) M.veiled = M.panes[15] > 0.002f || M.panes[26] > 0.002f;
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
    if (at == 0) { fit_veil(0, true); return begin(encoder, M.veil[0].all); }
    pass = lay(encoder, view, at == 3);
    if (at == 3 || !M.veiled) return pass;
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
    fit_veil(1, true);
    return begin(encoder, M.veil[1].all);
}

static void take(int which, const void *from, uint64_t count) {
    List *l = &M.list[which];
    if (count > l->room) {
        void *data = realloc(l->data, count * 2 * SIZE[which]);
        if (!data) abort();
        l->data = data;
        l->room = count * 2;
    }
    if (count) memcpy(l->data, from, count * SIZE[which]);
    l->count = count;
}

// Called on the thread that also presents, before the frame that shows it. The first `under` wires go
// below the cells.
void bloodwork_map_set(const Cell *cells, uint64_t cell_count, const Wire *wires, uint64_t wire_count, uint64_t under,
                  const Mark *marks, uint64_t mark_count, float map_w, float map_h) {
    static int trace = -1;
    if (trace < 0) trace = getenv("BLOODWORK_TRACE") != NULL;
    // Going over to the other map swaps all of them, under a fade.
    if (trace && !M.hold && !M.held) g_popped += popped(cells, cell_count, M.list[CELLS].data, M.list[CELLS].count) + popped(M.list[CELLS].data, M.list[CELLS].count, cells, cell_count);
    take(CELLS, cells, cell_count);
    take(WIRES, wires, wire_count);
    take(MARKS, marks, mark_count);
    uint32_t deepest = 0;
    for (uint64_t i = 0; i < cell_count; i++) if (cells[i].alpha > 0.03f && cells[i].flags >> 24 > deepest) deepest = cells[i].flags >> 24;
    for (uint64_t i = 0; i < wire_count; i++) {
        const uint32_t part = wires[i].from >> 24 > wires[i].to >> 24 ? wires[i].from >> 24 : wires[i].to >> 24;
        if (part > deepest) deepest = part;
    }
    M.depth = (float)deepest / 255;
    M.under = under; M.map_w = map_w; M.map_h = map_h;
    M.dirty = true;
    ui_gpu_set_scene_hook(draw, NULL);
    ui_gpu_set_layer_hook(layer, NULL);
}

// Where the line under the pointer swells, and how much.
void bloodwork_map_probe(float x, float y, float much) {
    if (M.probe[0] != x || M.probe[1] != y || M.probe[2] != much) M.dirty = true;
    M.probe[0] = x; M.probe[1] = y; M.probe[2] = much;
}
void bloodwork_map_look(float optics, float rims, float grown, float form) { M.optics = optics; M.rims = rims; M.grown = grown; M.form = form; M.dirty = true; }

// Sockets, bumps and nuclei. They stay until the projects change.
void bloodwork_map_shapes(const Quad *shapes, uint64_t count) { take(SHAPES, shapes, count); M.dirty = true; }

// The membranes: circles that pull the skin out, and rectangles that each list the circles near them.
void bloodwork_map_skin(const Quad *kernels, uint64_t kernel_count, const Tile *tiles, uint64_t tile_count,
                   const uint32_t *ids, uint64_t id_count, float zoom, float detail) {
    take(KERNELS, kernels, kernel_count);
    take(TILES, tiles, tile_count);
    take(IDS, ids, id_count);
    M.zoom = zoom; M.detail = detail;
    M.dirty = true;
}

// The panels: how wide the left one is, how much of it is there, and the same for the right one. Then
// the card: where it is and its size, how much of it is there, how round its corners are, how much a file
// fills the view, and how much of the card lies over the panels. Then
// where a sheet and a tooltip are, and the same two numbers for each of them.
void bloodwork_map_glass(const Quad *panels, uint64_t count) {
    if (count) memcpy(M.panes + 4, panels, (count < 6 ? count : 6) * sizeof *panels);
    M.dirty = true;
}

// How far everything is out of focus, and how much of the captions at the top and bottom is
// there, and of the taller ruler at the bottom.
void bloodwork_map_focus(float away, float captions, float low) { M.away = away; M.panes[2] = captions; M.panes[3] = low; M.dirty = true; }

void bloodwork_map_lamp(float shut, float wide, bool on) { M.shut = on ? shut : 0; M.wide = on ? wide : 0; M.dirty = true; }

// The picture that's there now makes room for the next ones: it fades, or goes out of focus and they come
// into it.
void bloodwork_map_hold(bool deep) { if (M.scene) { if (deep) M.hold = 2; else if (!M.hold) M.hold = 1; M.dirty = true; } }

static void copied(WGPUMapAsyncStatus status, WGPUStringView message, void *ok, void *unused) {
    (void)message; (void)unused;
    *(bool *)ok = status == WGPUMapAsyncStatus_Success;
}

// The map as it is now without panels, as rows of BGRA. The caller frees it. NULL before the first frame.
uint8_t *bloodwork_map_pixels(uint32_t *width, uint32_t *height, float *scale) {
    if (!M.scene) return NULL;
    WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.size = (WGPUExtent3D){ M.w, M.h, 1 };
    td.format = WGPUTextureFormat_BGRA8Unorm;
    td.usage = WGPUTextureUsage_CopySrc | WGPUTextureUsage_RenderAttachment;
    WGPUTexture texture = wgpuDeviceCreateTexture(M.device, &td);
    WGPUTextureView view = wgpuTextureCreateView(texture, NULL);
    const uint32_t row = (M.w * 4 + 255) / 256 * 256;
    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.size = (uint64_t)row * M.h; bd.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(M.device, &bd);
    const float none[28] = { 0 };
    wgpuQueueWriteBuffer(M.queue, M.glass, 0, none, sizeof none);
    // The colours come out as display values here, whatever the window's format is.
    const float plain = 0;
    wgpuQueueWriteBuffer(M.queue, M.frame, 12, &plain, sizeof plain);
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(M.device, NULL);
    fill(encoder, view, M.print, M.group, M.show_group);
    WGPUTexelCopyTextureInfo from = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    from.texture = texture;
    WGPUTexelCopyBufferInfo to = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
    to.buffer = buffer; to.layout.bytesPerRow = row; to.layout.rowsPerImage = M.h;
    wgpuCommandEncoderCopyTextureToBuffer(encoder, &from, &to, &td.size);
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, NULL);
    wgpuQueueSubmit(M.queue, 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    bool ok = false;
    WGPUBufferMapCallbackInfo call = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    call.mode = WGPUCallbackMode_AllowProcessEvents; call.callback = copied; call.userdata1 = &ok;
    wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, bd.size, call);
    wgpuDevicePoll(M.device, true, NULL);
    uint8_t *out = ok ? malloc((size_t)M.w * 4 * M.h) : NULL;
    const uint8_t *data = ok ? wgpuBufferGetConstMappedRange(buffer, 0, bd.size) : NULL;
    if (out && data) for (uint32_t y = 0; y < M.h; y++) memcpy(out + (size_t)y * M.w * 4, data + (size_t)y * row, (size_t)M.w * 4);
    wgpuBufferRelease(buffer); wgpuTextureViewRelease(view); wgpuTextureRelease(texture);
    M.dirty = true;
    *width = M.w; *height = M.h; *scale = M.scale;
    return out;
}
