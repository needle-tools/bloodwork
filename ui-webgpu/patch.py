"""Points Blood's ui package at the WebGPU renderer on macOS. Every edit must match exactly once."""
import pathlib
import sys

ui = pathlib.Path(sys.argv[1])


def edit(name, *pairs):
    path = ui / name
    text = path.read_text()
    for old, new in pairs:
        if text.count(old) != 1:
            sys.exit(f"{name}: expected one match for {old!r}, found {text.count(old)}")
        text = text.replace(old, new)
    path.write_text(text)


edit("package.blood",
     ('"mac/metal_mac.m"', '"mac/wgpu_mac.m", "mac/text_mac.m", "linux/wgpu_linux.c"'),
     ('include_dirs: ["mac"]\n            c_flags: ["-std=c23", "-fobjc-arc"]',
      'include_dirs: ["mac", "linux", "wgpu/include"]\n            c_flags: ["-std=c23", "-fobjc-arc"]\n'
      '            libs: ["wgpu_native"]\n            lib_dirs: ["wgpu/lib"]'))
# Sliders in Bloodwork's green instead of Blood's red.
edit("kit/slider.blood", ("let fill_color = t.accent", "let fill_color = ui.Color.from_rgb(0xc9d6dau32, 1.0)"))
# A shortcut for the whole window never takes a key from the text field one types in, or Enter and Space
# from a button that was reached with Tab.
edit("step.blood",
     ("priv fn bound_scope_key_slot<Msg>(w: Scene<Msg>, key: KeyIn, mods: Mods) -> Option<(u64, u32)> {\n",
      "priv fn bound_scope_key_slot<Msg>(w: Scene<Msg>, key: KeyIn, mods: Mods) -> Option<(u64, u32)> {\n"
      "    if ui.engine.focused_single_field(w) is .Some {\n"
      "        if !(ui.edit_key(key, mods) is .Pass) { return .None }\n"
      "        if !mods.cmd && !mods.ctrl && !mods.opt && (key is ui.KeyIn.Char { .. } || key is ui.KeyIn.Space || key is ui.KeyIn.Enter || key is ui.KeyIn.Up || key is ui.KeyIn.Down) { return .None }\n"
      "    }\n"),
     ("            let (kn, act): (ui.engine.FrameKind, InputAction<Msg>) = if bound_key_slot(w, key, mods) is .Some((b, i)) {",
      "            let tabbed = !reveal && !w.eph.focus.is_none() && (key is ui.KeyIn.Enter || key is ui.KeyIn.Space)\n"
      "            let bound = if tabbed { bound_owned_key_slot(w, key, mods) } else { bound_key_slot(w, key, mods) }\n"
      "            let (kn, act): (ui.engine.FrameKind, InputAction<Msg>) = if bound is .Some((b, i)) {"))
# A pinch arrives as a scroll with Command held: 100 points for each doubling or so. The ui has no
# event of its own for it.
edit("mac/shell_mac.m",
     ("                    } else if (t == NSEventTypeScrollWheel) {",
      "                    } else if (t == NSEventTypeMagnify && dst->metal_view) {\n"
      "                        NSPoint pt = [dst->metal_view convertPoint:e.locationInWindow fromView:nil];\n"
      "                        inbox_push(dst, (HostEvent){ .kind = 3u, .a = (int32_t)lround(pt.x * inv_ui * 16.0), .b = (int32_t)lround(pt.y * inv_ui * 16.0), .t_ns = ts });\n"
      "                        inbox_push(dst, (HostEvent){ .kind = 6u, .mods = pack_wheel_mods(e.modifierFlags | NSEventModifierFlagCommand, NSEventPhaseNone, NSEventPhaseNone, true),\n"
      "                            .b = (int32_t)lround(e.magnification * 1600.0), .t_ns = ts });\n"
      "                    } else if (t == NSEventTypeScrollWheel) {"))
edit("linux/ui_linux.h",
     ("UI_SURFACE_XCB = 2 }", "UI_SURFACE_XCB = 2, UI_SURFACE_METAL = 3 }"),
     ("void         *display;    // struct wl_display * or xcb_connection_t *",
      "void         *display;    // struct wl_display *, xcb_connection_t * or CAMetalLayer *"))
edit("linux/wgpu_linux.c",
     ("#define _POSIX_C_SOURCE 200809L\n", ""),
     ('#include "../ui_clips.h"\n', '#include "../ui_clips.h"\n#include "wgpu_mac.h"\n\n'
      'static UiSceneHook g_scene_hook;\nstatic void *g_scene_ctx;\n'
      'void ui_gpu_set_scene_hook(UiSceneHook fn, void *ctx) { g_scene_hook = fn; g_scene_ctx = ctx; }\n'
      '// text_mac.m measures text; this file has a fallback of the same name.\n'
      '#define ui_text_measure ui_text_measure_unused\n'),
     ("            sd.nextInChain = &xcb.chain;\n        } else {",
      "            sd.nextInChain = &xcb.chain;\n        } else if (surf->kind == UI_SURFACE_METAL && surf->display) {\n"
      "            metal.layer = surf->display;\n            sd.nextInChain = &metal.chain;\n        } else {"),
     ("        WGPUSurfaceSourceXCBWindow xcb = WGPU_SURFACE_SOURCE_XCB_WINDOW_INIT;\n",
      "        WGPUSurfaceSourceXCBWindow xcb = WGPU_SURFACE_SOURCE_XCB_WINDOW_INIT;\n"
      "        WGPUSurfaceSourceMetalLayer metal = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;\n"),
     ("WGPUBackendType_Vulkan", "WGPUBackendType_Metal"),
     # The window's sidebar material shows through where nothing is drawn. Core Animation blends
     # premultiplied pixels either way; "unpremultiplied" is only wgpu's name for a layer that isn't opaque.
     ("        if (caps.alphaModes[i] == WGPUCompositeAlphaMode_Opaque) { g->alpha_mode = WGPUCompositeAlphaMode_Opaque; break; }",
      "        if (caps.alphaModes[i] == WGPUCompositeAlphaMode_Unpremultiplied) { g->alpha_mode = WGPUCompositeAlphaMode_Unpremultiplied; break; }"),
     ("ca.clearValue = g->post_next ?",
      "ca.clearValue = g->post_next || g->alpha_mode == WGPUCompositeAlphaMode_Unpremultiplied ?"),
     ("    wgpuRenderPassEncoderSetBindGroup(rp, 0, g->frame_bg, 0, NULL);\n    const StrokeInst *s_src",
      "    if (g_scene_hook) g_scene_hook(g_scene_ctx, g->device, g->queue, rp, g->view_fmt, g->px_w, g->px_h, g->scale);\n"
      "    wgpuRenderPassEncoderSetBindGroup(rp, 0, g->frame_bg, 0, NULL);\n    const StrokeInst *s_src"))
