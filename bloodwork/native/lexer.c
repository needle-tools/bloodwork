// Runs gpu-lexer's shader (MIT, Shu Ding, https://github.com/shuding/gpu-lexer): a small learned model
// that says what each piece of source code is, whatever the language. The pieces come from lexer.blood.
// It has a device of its own, so a long file never holds up the map.
#include "../../pkg/ui/mac/wgpu_mac.h"
#include "../../pkg/ui/wgpu/include/webgpu/wgpu.h"
#ifdef _WIN32
#include "../win/win.h"
#undef OUT
#define strdup _strdup
#else
#include <pthread.h>
#endif
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

static const char CODE[] = {
#embed "../../.deps/lexer/lexer.wgsl"
, 0 };
static const uint8_t WEIGHTS[] = {
#embed "../../.deps/lexer/weights.bin"
};

typedef struct { uint32_t first, count, chunk, chunks, node, leaves; } File;
typedef struct { uint32_t first, count, file, index; } Chunk;

enum { TOKENS, OUT, HEAD, FILES, CHUNKS, LEAVES, NODES, STATE, EDGES, WEIGHT, BUFFERS };
enum { PASSES = 7, LEAF = 32, ROUND = 4096, MOST_ROUNDS = 8 };
// What each pass reads and writes, as pairs of a place in the shader and a buffer.
static const uint8_t BINDS[PASSES][9][2] = {
    { {0, TOKENS}, {2, HEAD}, {9, CHUNKS}, {12, EDGES} },
    { {2, HEAD}, {3, FILES}, {12, EDGES} },
    { {0, TOKENS}, {2, HEAD}, {3, FILES}, {4, WEIGHT}, {9, CHUNKS}, {11, STATE}, {12, EDGES} },
    { {2, HEAD}, {3, FILES}, {11, STATE} },
    { {0, TOKENS}, {2, HEAD}, {3, FILES}, {4, WEIGHT}, {5, LEAVES}, {6, NODES}, {9, CHUNKS}, {11, STATE}, {12, EDGES} },
    { {2, HEAD}, {3, FILES}, {4, WEIGHT}, {6, NODES}, {11, STATE} },
    { {0, TOKENS}, {1, OUT}, {2, HEAD}, {4, WEIGHT}, {13, WEIGHT}, {3, FILES}, {5, LEAVES}, {9, CHUNKS}, {11, STATE} },
};
static const uint8_t BIND_COUNT[PASSES] = { 4, 3, 7, 3, 9, 5, 9 };

static struct {
    WGPUInstance instance;
    WGPUAdapter adapter;
    WGPUDevice device;
    WGPUQueue queue;
    WGPUComputePipeline pass[PASSES];
    WGPUBindGroupLayout layout[PASSES];
    WGPUBuffer weights;
    uint32_t half;
    atomic_int state; // 0 not opened, 1 ready, 2 broken
} L;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static WGPUStringView text(const char *s) { return (WGPUStringView){ .data = s, .length = strlen(s) }; }
static void on_adapter(WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView m, void *u, void *v) { (void)m; (void)u; (void)v; if (s == WGPURequestAdapterStatus_Success) L.adapter = a; }
static void on_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u, void *v) { (void)m; (void)u; (void)v; if (s == WGPURequestDeviceStatus_Success) L.device = d; }
static void on_error(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u, void *v) { (void)d; (void)t; (void)m; (void)u; (void)v; atomic_store(&L.state, 2); }
static void on_map(WGPUMapAsyncStatus s, WGPUStringView m, void *u, void *v) { (void)m; (void)v; *(int *)u = s == WGPUMapAsyncStatus_Success ? 1 : 2; }

static WGPUBuffer buffer(uint64_t bytes, WGPUBufferUsage usage) {
    WGPUBufferDescriptor d = WGPU_BUFFER_DESCRIPTOR_INIT;
    d.size = bytes < 16 ? 16 : (bytes + 3) & ~(uint64_t)3;
    d.usage = usage;
    return wgpuDeviceCreateBuffer(L.device, &d);
}

// The shader without 16-bit numbers, for a GPU that hasn't got them.
static char *plain_code(void) {
    char *out = strdup(CODE + strlen("enable f16;"));
    if (!out) abort();
    for (char *p = out; (p = strstr(p, "f16")); p += 3) memcpy(p, "f32", 3);
    return out;
}

/// Gets the GPU ready. Takes a moment, so it's done on a background thread.
void bloodwork_ui_send(uint8_t what);

void bloodwork_lexer_open(void) {
    pthread_mutex_lock(&g_lock);
    if (atomic_load(&L.state) != 0) goto done;
    L.instance = wgpuCreateInstance(NULL);
    if (!L.instance) goto broken;
    WGPURequestAdapterCallbackInfo ac = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    ac.mode = WGPUCallbackMode_AllowProcessEvents; ac.callback = on_adapter;
    WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    wgpuInstanceRequestAdapter(L.instance, &options, ac);
    for (int i = 0; i < 100 && !L.adapter; i++) wgpuInstanceProcessEvents(L.instance);
    if (!L.adapter) goto broken;
    bool half = wgpuAdapterHasFeature(L.adapter, WGPUFeatureName_ShaderF16);
    L.half = half ? 2 : 4;
    WGPUFeatureName feature = WGPUFeatureName_ShaderF16;
    WGPUDeviceDescriptor dd = WGPU_DEVICE_DESCRIPTOR_INIT;
    dd.requiredFeatureCount = half ? 1 : 0; dd.requiredFeatures = &feature;
    dd.uncapturedErrorCallbackInfo.callback = on_error;
    WGPURequestDeviceCallbackInfo dc = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
    dc.mode = WGPUCallbackMode_AllowProcessEvents; dc.callback = on_device;
    wgpuAdapterRequestDevice(L.adapter, &dd, dc);
    for (int i = 0; i < 100 && !L.device; i++) wgpuInstanceProcessEvents(L.instance);
    if (!L.device) goto broken;
    L.queue = wgpuDeviceGetQueue(L.device);

    char *plain = half ? NULL : plain_code();
    WGPUShaderSourceWGSL code = WGPU_SHADER_SOURCE_WGSL_INIT;
    code.code = text(half ? CODE : plain);
    WGPUShaderModuleDescriptor md = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    md.nextInChain = &code.chain;
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(L.device, &md);
    free(plain);
    if (atomic_load(&L.state) == 2) goto broken;
    for (int i = 0; i < PASSES; i++) {
        char name[2] = { (char)('a' + i), 0 };
        WGPUComputePipelineDescriptor pd = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
        pd.compute.module = module; pd.compute.entryPoint = text(name);
        L.pass[i] = wgpuDeviceCreateComputePipeline(L.device, &pd);
        if (!L.pass[i] || atomic_load(&L.state) == 2) goto broken;
        L.layout[i] = wgpuComputePipelineGetBindGroupLayout(L.pass[i], 0);
    }
    wgpuShaderModuleRelease(module);
    L.weights = buffer(sizeof WEIGHTS, WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst);
    wgpuQueueWriteBuffer(L.queue, L.weights, 0, WEIGHTS, sizeof WEIGHTS);
    if (atomic_load(&L.state) == 0) atomic_store(&L.state, 1);
    goto done;
broken:
    atomic_store(&L.state, 2);
done:
    pthread_mutex_unlock(&g_lock);
}

#ifdef _WIN32
static void open_beside(void *none) { (void)none; bloodwork_lexer_open(); bloodwork_ui_send('l'); }
static void begin_beside(void) { win_beside(open_beside, NULL); }
#else
static void *open_beside(void *none) { (void)none; bloodwork_lexer_open(); bloodwork_ui_send('l'); return NULL; }
static void begin_beside(void) { pthread_t t; if (pthread_create(&t, NULL, open_beside, NULL) == 0) pthread_detach(t); }
#endif

// The first question gets it ready in the background, since many never open a file. The window hears
// when it's there.
uint64_t bloodwork_lexer_ready(void) {
    static atomic_flag asked = ATOMIC_FLAG_INIT;
    if (atomic_load(&L.state) == 0 && !atomic_flag_test_and_set(&asked)) {
        begin_beside();
    }
    return atomic_load(&L.state) == 1;
}

static uint32_t groups(uint32_t n) { return n < 65535 ? n : 65535; }

/// Says what each token is: the kind in the low four bits, how sure in the high four. `tokens` has two
/// words for each. Returns 0 when it can't.
uint64_t bloodwork_lexer_run(const uint32_t *tokens, uint64_t words, uint8_t *out, uint64_t out_len) {
    const uint32_t count = (uint32_t)(words / 2);
    if (count == 0 || out_len < count || atomic_load(&L.state) != 1) return 0;
    pthread_mutex_lock(&g_lock);
    const uint32_t chunks = (count + LEAF - 1) / LEAF;
    uint32_t leaves = 1;
    while (leaves < chunks) leaves *= 2;
    const uint32_t nodes = leaves * 2 - 1;
    const File file = { 0, count, 0, chunks, 0, leaves };
    Chunk *list = malloc(sizeof(Chunk) * chunks);
    if (!list) abort();
    for (uint32_t i = 0; i < chunks; i++) list[i] = (Chunk){ i * LEAF, count - i * LEAF < LEAF ? count - i * LEAF : LEAF, 0, i };

    const WGPUBufferUsage in = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
    const uint64_t out_bytes = (count + 3) & ~3u;
    const uint64_t wide = (uint64_t)chunks * 512, tall = (uint64_t)nodes * 128;
    WGPUBuffer b[BUFFERS] = {
        [TOKENS] = buffer(words * 4, in),
        [OUT] = buffer(out_bytes, in | WGPUBufferUsage_CopySrc),
        [HEAD] = buffer(16, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst),
        [FILES] = buffer(sizeof file, in),
        [CHUNKS] = buffer(sizeof(Chunk) * chunks, in),
        [LEAVES] = buffer((uint64_t)count * 32 * L.half, WGPUBufferUsage_Storage),
        [NODES] = buffer((uint64_t)nodes * 32 * L.half, WGPUBufferUsage_Storage),
        [STATE] = buffer(wide > tall ? wide : tall, WGPUBufferUsage_Storage),
        [EDGES] = buffer((uint64_t)chunks * 8, WGPUBufferUsage_Storage),
        [WEIGHT] = L.weights,
    };
    WGPUBuffer back = buffer(out_bytes, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst);
    wgpuQueueWriteBuffer(L.queue, b[TOKENS], 0, tokens, words * 4);
    wgpuQueueWriteBuffer(L.queue, b[FILES], 0, &file, sizeof file);
    wgpuQueueWriteBuffer(L.queue, b[CHUNKS], 0, list, sizeof(Chunk) * chunks);

    WGPUBindGroup group[PASSES];
    for (int i = 0; i < PASSES; i++) {
        WGPUBindGroupEntry e[9];
        for (int k = 0; k < BIND_COUNT[i]; k++) {
            e[k] = (WGPUBindGroupEntry)WGPU_BIND_GROUP_ENTRY_INIT;
            e[k].binding = BINDS[i][k][0];
            e[k].buffer = b[BINDS[i][k][1]];
            // The weights are also read four at a time, and there isn't a whole number of fours.
            e[k].size = e[k].binding == 13 ? wgpuBufferGetSize(e[k].buffer) & ~(uint64_t)15 : wgpuBufferGetSize(e[k].buffer);
        }
        WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        gd.layout = L.layout[i]; gd.entryCount = BIND_COUNT[i]; gd.entries = e;
        group[i] = wgpuDeviceCreateBindGroup(L.device, &gd);
    }

    // The last pass is the long one, so it goes in rounds, and other work on the GPU fits in between.
    const uint32_t step = chunks / MOST_ROUNDS + 1 > ROUND ? chunks / MOST_ROUNDS + 1 : ROUND;
    const uint32_t each[PASSES - 1] = { (chunks + 63) / 64, 1, chunks, 4, chunks, 1 };
    for (uint32_t from = 0; from < chunks; from += step) {
        const uint32_t to = chunks - from < step ? chunks : from + step;
        const uint32_t head[4] = { 1, from, from ? to : chunks, nodes };
        wgpuQueueWriteBuffer(L.queue, b[HEAD], 0, head, sizeof head);
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(L.device, NULL);
        WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, NULL);
        for (int i = from ? PASSES - 1 : 0; i < PASSES; i++) {
            const uint32_t n = i == PASSES - 1 ? to - from : each[i];
            wgpuComputePassEncoderSetPipeline(pass, L.pass[i]);
            wgpuComputePassEncoderSetBindGroup(pass, 0, group[i], 0, NULL);
            wgpuComputePassEncoderDispatchWorkgroups(pass, groups(n), (n + groups(n) - 1) / groups(n), 1);
        }
        wgpuComputePassEncoderEnd(pass);
        wgpuComputePassEncoderRelease(pass);
        if (to == chunks) wgpuCommandEncoderCopyBufferToBuffer(enc, b[OUT], 0, back, 0, wgpuBufferGetSize(back));
        WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, NULL);
        wgpuQueueSubmit(L.queue, 1, &cmd);
        wgpuCommandBufferRelease(cmd);
        wgpuCommandEncoderRelease(enc);
    }
    int mapped = 0;
    WGPUBufferMapCallbackInfo mc = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    mc.mode = WGPUCallbackMode_AllowProcessEvents; mc.callback = on_map; mc.userdata1 = &mapped;
    wgpuBufferMapAsync(back, WGPUMapMode_Read, 0, wgpuBufferGetSize(back), mc);
    for (int i = 0; i < 100 && !mapped; i++) wgpuDevicePoll(L.device, true, NULL);
    // Still pending would mean the callback can write to `mapped` later, so take the device out of use.
    if (mapped == 1) { memcpy(out, wgpuBufferGetConstMappedRange(back, 0, out_bytes), count); wgpuBufferUnmap(back); }
    else atomic_store(&L.state, 2);
    for (int i = 0; i < PASSES; i++) wgpuBindGroupRelease(group[i]);
    for (int i = 0; i < WEIGHT; i++) wgpuBufferRelease(b[i]);
    wgpuBufferRelease(back);
    free(list);
    const bool good = atomic_load(&L.state) == 1;
    pthread_mutex_unlock(&g_lock);
    return good;
}
