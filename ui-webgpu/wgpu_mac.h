// Lets an app draw its own WebGPU content under the ui's, in the same render pass.
#pragma once
#include <stdint.h>
#include "../wgpu/include/webgpu/webgpu.h"

// Called on the presenting thread at the start of every frame's pass. 'format' is the colour target;
// width and height are in pixels. The hook sets its own pipeline, bind groups and scissor, and must
// leave the scissor covering the whole target.
typedef void (*UiSceneHook)(void *ctx, WGPUDevice device, WGPUQueue queue, WGPURenderPassEncoder pass,
                            WGPUTextureFormat format, uint32_t width, uint32_t height, float scale);
void ui_gpu_set_scene_hook(UiSceneHook fn, void *ctx);

// Called before each layer of the ui: 0 for what's drawn first, and one more for every box with `frost`
// that isn't an overlay, up to 2. Returns the pass that the layer is drawn into: `pass`, or another one after ending
// that. The last layer has to end up in `view`, which is what the window shows.
typedef WGPURenderPassEncoder (*UiLayerHook)(void *ctx, WGPUCommandEncoder encoder, WGPURenderPassEncoder pass,
                                             WGPUTextureView view, int layer);
void ui_gpu_set_layer_hook(UiLayerHook fn, void *ctx);
