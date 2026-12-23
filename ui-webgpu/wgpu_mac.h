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
