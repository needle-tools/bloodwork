// The pages of files on the map. Included by map.c, which draws them on top of everything else in the
// specimen. What a page says goes to the GPU once and stays there until its place is needed.

// These match the structs in page.blood and desk.blood.
typedef struct { uint32_t row, at, slot, tint; } Stroke;
typedef struct { uint32_t slot, plate, index, first, count, card; } Go;
_Static_assert(sizeof(Stroke) == 16 && sizeof(Go) == 24, "layout shared with Blood and the shader");
typedef struct { uint8_t *data; uint32_t w, h; } Shot;

enum { PAGES = 42, SLOT_W = 32, SLOT_H = 64, ATLAS_W = 1024, ATLAS_H = 2048, NUMS = 1024 * 16 };
static struct {
    struct { Stroke *data; uint64_t count; Shot *picture; WGPUBuffer buf; WGPUTextureView view; WGPUBindGroup group; bool lost; } page[PAGES];
    uint8_t *atlas;
    WGPUTextureView letters, blank;
    WGPUBuffer nums;
    WGPUBindGroupLayout layout;
    WGPURenderPipeline stroke, plate, card_stroke, card_plate;
    float card[4];              // what of the window the card beside the steps has for a page
    float values[NUMS / 4];
    Go *steps;
    uint64_t count, room;
    bool fresh;                 // there are letters the GPU doesn't have yet
} P;

extern void bloodwork_letters(uint8_t *atlas, uint32_t across, uint32_t slot_w, uint32_t slot_h, uint32_t first, const uint32_t *codes, uint64_t count);

void bloodwork_picture_drop(uint64_t handle) {
    Shot *p = (Shot *)(uintptr_t)handle;
    if (p) { free(p->data); free(p); }
}

static void page_forget(int i) {
    if (P.page[i].group) wgpuBindGroupRelease(P.page[i].group);
    if (P.page[i].buf) wgpuBufferRelease(P.page[i].buf);
    if (P.page[i].view) wgpuTextureViewRelease(P.page[i].view);
    P.page[i].group = NULL; P.page[i].buf = NULL; P.page[i].view = NULL;
}

// Puts a page in one of the places. Takes over the picture.
void bloodwork_page_put(uint32_t i, const Stroke *strokes, uint64_t count, uint64_t picture) {
    if (i >= PAGES) return;
    page_forget((int)i);
    free(P.page[i].data);
    bloodwork_picture_drop((uint64_t)(uintptr_t)P.page[i].picture);
    P.page[i].data = count ? malloc(count * sizeof *strokes) : NULL;
    if (count && !P.page[i].data) abort();
    if (count) memcpy(P.page[i].data, strokes, count * sizeof *strokes);
    P.page[i].count = count; P.page[i].picture = (Shot *)(uintptr_t)picture; P.page[i].lost = false;
    M.dirty = true;
}

// Letters for the atlas, from place `first` on.
void bloodwork_page_letters(uint32_t first, const uint32_t *codes, uint64_t count) {
    if (!P.atlas) {
        P.atlas = calloc(ATLAS_W, ATLAS_H);
        if (!P.atlas) abort();
        uint32_t plain[96];
        for (uint32_t i = 0; i < 95; i++) plain[i] = 32 + i;
        plain[95] = 0x25AF;
        bloodwork_letters(P.atlas, ATLAS_W, SLOT_W, SLOT_H, 0, plain, 96);
    }
    if (count) bloodwork_letters(P.atlas, ATLAS_W, SLOT_W, SLOT_H, first, codes, count);
    P.fresh = true;
}

// Where all pages are now, and what to draw of them, in order.
void bloodwork_pages_set(const float *lanes, uint64_t lane_count, const float *plates, uint64_t plate_count, const Go *steps, uint64_t count) {
    if (lane_count) memcpy(P.values, lanes, (lane_count < 2048 ? lane_count : 2048) * 4);
    if (plate_count) memcpy(P.values + 2048, plates, (plate_count < 2048 ? plate_count : 2048) * 4);
    if (count > P.room) { P.steps = realloc(P.steps, count * 2 * sizeof *steps); if (!P.steps) abort(); P.room = count * 2; }
    if (count) memcpy(P.steps, steps, count * sizeof *steps);
    if (count || P.count) M.dirty = true;
    P.count = count;
}

void bloodwork_page_card(const float *box, uint64_t count) { if (count == 4) memcpy(P.card, box, sizeof P.card); }

// 1 when this page went away with the window's device and has to be put again.
uint64_t bloodwork_page_lost(uint32_t i) { return i < PAGES && P.page[i].lost; }

static void pages_release(void) {
    for (int i = 0; i < PAGES; i++) { if (P.page[i].buf) P.page[i].lost = true; page_forget(i); }
    if (!P.layout) return;
    if (P.letters) wgpuTextureViewRelease(P.letters);
    wgpuTextureViewRelease(P.blank); wgpuBufferRelease(P.nums); wgpuBindGroupLayoutRelease(P.layout);
    wgpuRenderPipelineRelease(P.stroke); wgpuRenderPipelineRelease(P.plate);
    wgpuRenderPipelineRelease(P.card_stroke); wgpuRenderPipelineRelease(P.card_plate);
    P.letters = NULL; P.layout = NULL;
}

static void pages_prepare(WGPUDevice device, WGPUQueue queue, WGPUShaderModule module, WGPUTextureFormat format) {
    WGPUBindGroupLayoutEntry e[4];
    for (uint32_t i = 0; i < 4; i++) {
        e[i] = (WGPUBindGroupLayoutEntry)WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
        e[i].binding = i; e[i].visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
        if (i == 0) e[i].buffer.type = WGPUBufferBindingType_Uniform;
        else if (i == 1) e[i].buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        else { e[i].texture.sampleType = WGPUTextureSampleType_Float; e[i].texture.viewDimension = WGPUTextureViewDimension_2D; }
    }
    WGPUBindGroupLayoutDescriptor ld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    ld.entryCount = 4; ld.entries = e;
    P.layout = wgpuDeviceCreateBindGroupLayout(device, &ld);
    WGPUBindGroupLayout both[2] = { M.layout, P.layout };
    WGPUPipelineLayoutDescriptor pd = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    pd.bindGroupLayoutCount = 2; pd.bindGroupLayouts = both;
    WGPUPipelineLayout layout = wgpuDeviceCreatePipelineLayout(device, &pd);
    pipeline_in(&P.stroke, module, layout, "stroke_v", "stroke_f", WGPUPrimitiveTopology_TriangleList, WGPUTextureFormat_RGBA16Float, false, ABOVE);
    pipeline_in(&P.plate, module, layout, "plate_v", "plate_f", WGPUPrimitiveTopology_TriangleList, WGPUTextureFormat_RGBA16Float, false, ABOVE);
    pipeline(&P.card_stroke, module, layout, "stroke_v", "stroke_card_f", WGPUPrimitiveTopology_TriangleList, format, false);
    pipeline(&P.card_plate, module, layout, "plate_v", "plate_card_f", WGPUPrimitiveTopology_TriangleList, format, false);
    wgpuPipelineLayoutRelease(layout);
    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.size = NUMS; bd.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    P.nums = wgpuDeviceCreateBuffer(device, &bd);
    uint8_t none[4] = { 0 };
    P.blank = upload_picture(queue, none, 1, 1, 4, false);
    if (P.atlas) P.fresh = true;
}

static void pages_upload(WGPUQueue queue) {
    if (!P.count) return;
    wgpuQueueWriteBuffer(queue, P.nums, 0, P.values, sizeof P.values);
    if (P.fresh) {
        P.fresh = false;
        if (P.letters) wgpuTextureViewRelease(P.letters);
        // Its smaller copies are made in place, so it's a copy that goes.
        uint8_t *data = malloc(ATLAS_W * ATLAS_H);
        if (!data) abort();
        memcpy(data, P.atlas, ATLAS_W * ATLAS_H);
        P.letters = upload_picture(queue, data, ATLAS_W, ATLAS_H, 1, true);
        free(data);
        for (int i = 0; i < PAGES; i++) if (P.page[i].group) { wgpuBindGroupRelease(P.page[i].group); P.page[i].group = NULL; }
    }
    for (uint64_t k = 0; k < P.count; k++) {
        const uint32_t i = P.steps[k].slot;
        if (i >= PAGES || P.page[i].group || P.page[i].lost || !P.letters) continue;
        if (!P.page[i].buf) {
            WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
            bd.size = P.page[i].count ? P.page[i].count * sizeof(Stroke) : sizeof(Stroke); bd.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
            P.page[i].buf = wgpuDeviceCreateBuffer(M.device, &bd);
            if (P.page[i].count) wgpuQueueWriteBuffer(queue, P.page[i].buf, 0, P.page[i].data, bd.size);
            free(P.page[i].data); P.page[i].data = NULL;
        }
        if (P.page[i].picture) {
            P.page[i].view = upload_picture(queue, P.page[i].picture->data, P.page[i].picture->w, P.page[i].picture->h, 4, true);
            bloodwork_picture_drop((uint64_t)(uintptr_t)P.page[i].picture); P.page[i].picture = NULL;
        }
        WGPUBindGroupEntry e[4];
        for (uint32_t n = 0; n < 4; n++) { e[n] = (WGPUBindGroupEntry)WGPU_BIND_GROUP_ENTRY_INIT; e[n].binding = n; }
        e[0].buffer = P.nums; e[0].size = NUMS;
        e[1].buffer = P.page[i].buf; e[1].size = wgpuBufferGetSize(P.page[i].buf);
        e[2].textureView = P.letters; e[3].textureView = P.page[i].view ? P.page[i].view : P.blank;
        WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        gd.layout = P.layout; gd.entryCount = 4; gd.entries = e;
        P.page[i].group = wgpuDeviceCreateBindGroup(M.device, &gd);
    }
}

static void pages_draw(WGPURenderPassEncoder p, bool card) {
    uint32_t bound = PAGES;
    for (uint64_t k = 0; k < P.count; k++) {
        const Go *g = &P.steps[k];
        if ((g->card != 0) != card || g->slot >= PAGES || !P.page[g->slot].group) continue;
        if (bound != g->slot) { bound = g->slot; wgpuRenderPassEncoderSetBindGroup(p, 1, P.page[bound].group, 0, NULL); }
        wgpuRenderPassEncoderSetPipeline(p, card ? (g->plate ? P.card_plate : P.card_stroke) : g->plate ? P.plate : P.stroke);
        // The first corner says which lane or plate it is.
        wgpuRenderPassEncoderDraw(p, 6, g->plate ? 1 : g->count, g->index * 6, g->plate ? 0 : g->first);
    }
}

// The page on the card. Only what's in its box is drawn.
static void pages_draw_card(WGPURenderPassEncoder p, uint32_t width, uint32_t height, float scale) {
    const float x = fmaxf(0, P.card[0] * scale), y = fmaxf(0, P.card[1] * scale);
    const float right = fminf((float)width, (P.card[0] + P.card[2]) * scale), low = fminf((float)height, (P.card[1] + P.card[3]) * scale);
    if (right - x < 1 || low - y < 1) return;
    wgpuRenderPassEncoderSetBindGroup(p, 0, M.group, 0, NULL);
    wgpuRenderPassEncoderSetScissorRect(p, (uint32_t)x, (uint32_t)y, (uint32_t)(right - x), (uint32_t)(low - y));
    pages_draw(p, true);
    wgpuRenderPassEncoderSetScissorRect(p, 0, 0, width, height);
}
