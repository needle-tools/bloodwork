"""Points Blood's ui package at the WebGPU renderer on macOS and Windows. Every edit must match exactly once."""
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
     ('"win/d3d12_win.c"', '"win/wgpu_win.c"'),
     ('include_dirs: ["win", "mac"]', 'include_dirs: ["win", "mac", "linux", "wgpu/include"]'),
     ('"dxguid", "user32", "gdi32"]\n', '"dxguid", "user32", "gdi32", "wgpu_native", "d3dcompiler", "opengl32", "ws2_32", "userenv", "bcrypt", "ntdll", "propsys", "runtimeobject"]\n            lib_dirs: ["wgpu/lib"]\n'),
     ('include_dirs: ["mac"]\n            c_flags: ["-std=c23", "-fobjc-arc"]',
      'include_dirs: ["mac", "linux", "wgpu/include"]\n            c_flags: ["-std=c23", "-fobjc-arc"]\n'
      '            libs: ["wgpu_native"]\n            lib_dirs: ["wgpu/lib"]'))
# Sliders in Bloodwork's green instead of Blood's red.
edit("kit/slider.blood",
     ("(ratio * 100.0).to_u64()\n    let track_color = t.subtle.with_alpha(0.32)\n    let fill_color = t.accent",
      "(ratio * 100.0).to_u64()\n    let track_color = t.subtle.with_alpha(0.32)\n    let fill_color = ui.Color.from_rgb(0xc9d6dau32, 1.0)"))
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
     ("UI_SURFACE_XCB = 2 }", "UI_SURFACE_XCB = 2, UI_SURFACE_METAL = 3, UI_SURFACE_HWND = 4, UI_SURFACE_CLEAR_HWND = 5 }"),
     ("void         *display;    // struct wl_display * or xcb_connection_t *",
      "void         *display;    // struct wl_display *, xcb_connection_t *, CAMetalLayer * or HWND"))
edit("linux/wgpu_linux.c",
     ("#define _POSIX_C_SOURCE 200809L\n", ""),
     # wgpu_win.c brings the same locks.
     ("#include <pthread.h>\n#include <stdatomic.h>\n", "#ifndef _WIN32\n#include <pthread.h>\n#endif\n#include <stdatomic.h>\n"),
     ('#include "../ui_clips.h"\n', '#include "../ui_clips.h"\n#include "wgpu_mac.h"\n\n'
      'static UiSceneHook g_scene_hook;\nstatic void *g_scene_ctx;\n'
      'void ui_gpu_set_scene_hook(UiSceneHook fn, void *ctx) { g_scene_hook = fn; g_scene_ctx = ctx; }\n'
      'static UiLayerHook g_layer_hook;\nstatic void *g_layer_ctx;\n'
      'void ui_gpu_set_layer_hook(UiLayerHook fn, void *ctx) { g_layer_hook = fn; g_layer_ctx = ctx; }\n'
      '// The frame that is being drawn, and which of its layers.\n'
      'static struct { WGPUCommandEncoder encoder; WGPURenderPassEncoder pass; WGPUTextureView view; WGPUBindGroup group; int layer; } g_drawing;\n'
      'static WGPURenderPassEncoder reach_layer(int layer) {\n'
      '    while (g_drawing.layer < layer) {\n'
      '        g_drawing.layer++;\n'
      '        if (!g_layer_hook) continue;\n'
      '        g_drawing.pass = g_layer_hook(g_layer_ctx, g_drawing.encoder, g_drawing.pass, g_drawing.view, g_drawing.layer);\n'
      '        wgpuRenderPassEncoderSetBindGroup(g_drawing.pass, 0, g_drawing.group, 0, NULL);\n'
      '    }\n'
      '    return g_drawing.pass;\n'
      '}\n'
      '// text_mac.m measures text; this file has a fallback of the same name.\n'
      '#define ui_text_measure ui_text_measure_unused\n'),
     ("            sd.nextInChain = &xcb.chain;\n        } else {",
      "            sd.nextInChain = &xcb.chain;\n        } else if (surf->kind == UI_SURFACE_METAL && surf->display) {\n"
      "            metal.layer = surf->display;\n            sd.nextInChain = &metal.chain;\n"
      "        } else if ((surf->kind == UI_SURFACE_HWND || surf->kind == UI_SURFACE_CLEAR_HWND) && surf->display) {\n"
      "            win.hwnd = surf->display;\n            \n#ifdef _WIN32\n            win.hinstance = ui_win_module();\n#endif\n            sd.nextInChain = &win.chain;\n        } else {"),
     ("        WGPUSurfaceSourceXCBWindow xcb = WGPU_SURFACE_SOURCE_XCB_WINDOW_INIT;\n",
      "        WGPUSurfaceSourceXCBWindow xcb = WGPU_SURFACE_SOURCE_XCB_WINDOW_INIT;\n"
      "        WGPUSurfaceSourceMetalLayer metal = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;\n"
      "        WGPUSurfaceSourceWindowsHWND win = WGPU_SURFACE_SOURCE_WINDOWS_HWND_INIT;\n"),
     ("    g->instance = acquire_instance();\n",
      "#ifdef _WIN32\n"
      "    // Each window has its own, because they don't all present in the same way.\n"
      "    WGPUInstanceDescriptor idesc = WGPU_INSTANCE_DESCRIPTOR_INIT;\n"
      "    // Through DirectComposition when the window's own material shows through where nothing is drawn.\n"
      "    WGPUInstanceExtras how = { .chain.sType = (WGPUSType)WGPUSType_InstanceExtras, .backends = WGPUInstanceBackend_DX12, .dx12ShaderCompiler = WGPUDx12Compiler_Fxc,\n"
      "        .dx12PresentationSystem = surf && surf->kind == UI_SURFACE_CLEAR_HWND ? WGPUDx12SwapchainKind_DxgiFromVisual : WGPUDx12SwapchainKind_DxgiFromHwnd };\n"
      "    // The compiler that Windows has takes half a minute for the map. The one beside the program is quick.\n"
      "    extern const char *ui_win_compiler(void);\n"
      "    const char *quick = ui_win_compiler();\n"
      "    if (quick) { how.dx12ShaderCompiler = WGPUDx12Compiler_Dxc; how.dxcPath = (WGPUStringView){ quick, strlen(quick) }; how.dxcMaxShaderModel = WGPUDxcMaxShaderModel_V6_5; }\n"
      "    if (ui_win_vulkan) how.backends = WGPUInstanceBackend_Vulkan;\n"
      "    idesc.nextInChain = &how.chain;\n"
      "    g->instance = wgpuCreateInstance(&idesc);\n"
      "#else\n"
      "    g->instance = acquire_instance();\n"
      "#endif\n"),
     ("    if (g->instance) release_instance();\n",
      "#ifdef _WIN32\n    if (g->instance) wgpuInstanceRelease(g->instance);\n#else\n    if (g->instance) release_instance();\n#endif\n"),
     ("WGPUBackendType_Vulkan;", "\n#ifdef _WIN32\n        ui_win_vulkan ? WGPUBackendType_Vulkan : WGPUBackendType_D3D12;\n#else\n        WGPUBackendType_Metal;\n#endif"),
     # Before a window opens, it looks for a card. That has to be with what draws here, not with Vulkan.
     ("            .backends = WGPUInstanceBackend_Vulkan,\n",
      "#ifdef _WIN32\n            .backends = ui_win_vulkan ? WGPUInstanceBackend_Vulkan : WGPUInstanceBackend_DX12,\n#else\n            .backends = WGPUInstanceBackend_Metal,\n#endif\n"),
     ("            fprintf(stderr, \"ui wgpu: no Vulkan graphics adapter; install a Vulkan driver and \"\n"
      "                            \"loader (libvulkan.so.1)\\n\");\n",
      "            fprintf(stderr, \"ui wgpu: no graphics card that can draw here\\n\");\n"),
     # Of two graphics cards, the one that draws the map without a delay.
     ("    aopts.compatibleSurface = g->surface;\n", "    aopts.compatibleSurface = g->surface;\n#ifdef _WIN32\n    aopts.powerPreference = ui_win_saves_power() ? WGPUPowerPreference_LowPower : WGPUPowerPreference_HighPerformance;\n#endif\n"),
     # The window's sidebar material shows through where nothing is drawn. Core Animation blends
     # premultiplied pixels either way; "unpremultiplied" is only wgpu's name for a layer that isn't opaque.
     ("        if (mode == WGPUCompositeAlphaMode_Opaque) g->alpha_mode = mode;\n",
      "        if (mode == WGPUCompositeAlphaMode_Unpremultiplied) g->alpha_mode = mode;\n"),
     ("ca.clearValue = (transparent || g->post_next) ?",
      "ca.clearValue = (transparent || g->post_next || g->alpha_mode == WGPUCompositeAlphaMode_Unpremultiplied) ?"),
     ("    wgpuRenderPassEncoderSetBindGroup(rp, 0, g->frame_bg, 0, NULL);\n    draw_layer(g, rp, 0u, base_q,",
      "    if (g_scene_hook) g_scene_hook(g_scene_ctx, g->device, g->queue, rp, g->view_fmt, g->px_w, g->px_h, g->scale);\n"
      "    wgpuRenderPassEncoderSetBindGroup(rp, 0, g->frame_bg, 0, NULL);\n"
      "    g_drawing.encoder = enc; g_drawing.pass = rp; g_drawing.view = view; g_drawing.group = g->frame_bg; g_drawing.layer = -1;\n"
      "    rp = reach_layer(0);\n    draw_layer(g, rp, 0u, base_q,"),
     ("    draw_layer(g, rp, base_q, ov_q,", "    rp = reach_layer(3);\n    draw_layer(g, rp, base_q, ov_q,"),
     ("    for (uint32_t b = ui_band_mask_next(mask, 0u); b <= UI_MAX_DRAW_BAND; b = ui_band_mask_next(mask, b + 1u)) {\n",
      "    for (uint32_t b = ui_band_mask_next(mask, 0u); b <= UI_MAX_DRAW_BAND; b = ui_band_mask_next(mask, b + 1u)) {\n"
      "        rp = reach_layer(b >= 192u ? 3 : b >= 160u ? 2 : b >= 64u ? 1 : 0);\n"))
# A box with frost that isn't an overlay starts another layer, and is glass over everything before it. With less than
# full frost it's no glass: the app draws something of its own there. Layers begin at fixed bands, 64, 160 and 192, which
# is how the renderer knows them.
edit("gpu/encode.blood",
     ("        let at_card_end = bands.card_open < card_n\n",
      "        if i < n && shown.style[i].frost > 0.0 && !shown.style[i].overlay {\n"
      "            emit_sidecars_before(decl, shown, theme, gctx, i, mut bands, mut fb, mut trace)\n"
      "            bands.base.band = std.num.max<u32>(std.num.min<u32>(bands.base.band + 1u32, ui.engine.MAX_DRAW_BAND), if bands.base.band < 64u32 { 64u32 } else if shown.style[i].frost < 1.0 { 160u32 } else { 192u32 })\n"
      "            bands.base.count = 0u32\n"
      "        }\n"
      "        let at_card_end = bands.card_open < card_n\n"))
# wgpu makes its own DirectComposition target for the window, so the shell leaves that to it. And a file
# descriptor to wait for is on Windows a call of ui_win_ready from any thread.
edit("win/shell_win.c",
     ("            BloodDCompTarget *target = NULL;\n            BloodDCompVisual *visual = NULL;\n",
      "            UiWinSurface clear = { .kind = UI_WIN_SURFACE_DCOMP, .hwnd = hwnd, .prefer_warp = s->prefer_warp };\n"
      "            s->gpu = ui_gpu_create(&clear, s->w_pt, s->h_pt, effective_scale(s));\n"
      "            if (s->gpu) { (void)dcomp_dev->lpVtbl->Release(dcomp_dev); return true; }\n"
      "            BloodDCompTarget *target = NULL;\n            BloodDCompVisual *visual = NULL;\n"),
     ("// 44. blood_ui_watch_fd (unsupported on Windows; returns 0 cleanly)\n"
      "uint64_t blood_ui_watch_fd(uint64_t host, int32_t fd, uint32_t event_kind) {\n"
      "    (void)host; (void)fd; (void)event_kind;\n    return 0uLL;\n",
      "// One watch: what the app waits for besides its windows.\n"
      "static struct { SRWLOCK mu; uint64_t host, id; uint32_t kind; int32_t fd; bool armed, ready; } g_watch = { .mu = SRWLOCK_INIT };\n"
      "static void tell_watch(void) {\n"
      "    AcquireSRWLockExclusive(&g_watch.mu);\n"
      "    uint64_t host = g_watch.host;\n"
      "    bool now = host && g_watch.armed && g_watch.ready;\n"
      "    HostEvent ev = { .kind = g_watch.kind, .a = g_watch.fd, .t_ns = mono_ns() };\n"
      "    if (now) g_watch.armed = g_watch.ready = false;\n"
      "    ReleaseSRWLockExclusive(&g_watch.mu);\n"
      "    if (!now) return;\n"
      "    BORROW_SHELL(s, host);\n"
      "    if (s && push_event_shell(s, ev)) signal_wake(s);\n"
      "}\n"
      "void ui_win_ready(void) {\n"
      "    AcquireSRWLockExclusive(&g_watch.mu);\n    g_watch.ready = true;\n    ReleaseSRWLockExclusive(&g_watch.mu);\n    tell_watch();\n"
      "}\n"
      "uint64_t blood_ui_watch_fd(uint64_t host, int32_t fd, uint32_t event_kind) {\n"
      "    AcquireSRWLockExclusive(&g_watch.mu);\n"
      "    g_watch.host = host; g_watch.fd = fd; g_watch.kind = event_kind; g_watch.armed = g_watch.ready = true;\n"
      "    uint64_t id = ++g_watch.id;\n"
      "    ReleaseSRWLockExclusive(&g_watch.mu);\n"
      "    tell_watch();\n    return id;\n"),
     ("// 45. blood_ui_rearm_fd (unsupported on Windows; returns 0 cleanly)\nuint64_t blood_ui_rearm_fd(uint64_t watch) {\n    (void)watch;\n    return 0uLL;\n",
      "uint64_t blood_ui_rearm_fd(uint64_t watch) {\n"
      "    AcquireSRWLockExclusive(&g_watch.mu);\n    bool ok = watch == g_watch.id && g_watch.host;\n    if (ok) g_watch.armed = true;\n    ReleaseSRWLockExclusive(&g_watch.mu);\n"
      "    if (ok) tell_watch();\n    return ok;\n"),
     ("// 46. blood_ui_unwatch_fd (unsupported on Windows; returns 0 cleanly)\nuint64_t blood_ui_unwatch_fd(uint64_t watch) {\n    (void)watch;\n    return 0uLL;\n",
      "uint64_t blood_ui_unwatch_fd(uint64_t watch) {\n"
      "    AcquireSRWLockExclusive(&g_watch.mu);\n    bool ok = watch == g_watch.id && g_watch.host;\n    if (ok) g_watch.host = 0;\n    ReleaseSRWLockExclusive(&g_watch.mu);\n    return ok;\n"))
# Like ui_text_begin_frame, and says whether the atlas starts over.
edit("win/text_win.c",
     ("void ui_text_begin_frame(UiText *t) {\n", "bool ui_text_start_frame(UiText *t) {\n    if (!t || !t->atlas_full) return false;\n    forget_glyphs(t);\n    return true;\n}\n\nvoid ui_text_begin_frame(UiText *t) {\n"))
# Symbols with names of the app come from a font of the app.
edit("win/shell_win.c",
     ("static const char *win_lookup_symbol(const uint8_t *name, uint32_t len, const UiText *txt, bool has_icon_face, uint8_t *out_face) {\n",
      "extern const char *ui_win_named_icon(const uint8_t *name, uint32_t len);\n"
      "static const char *win_lookup_symbol(const uint8_t *name, uint32_t len, const UiText *txt, bool has_icon_face, uint8_t *out_face) {\n"
      "    const char *ours = ui_win_named_icon(name, len);\n"
      "    if (ours) { *out_face = UI_FACE_SLOTS - 1u; return ours; }\n"))
# An image shows the app as it was asked for. The keys that the test script presses would change that.
edit("win/shell_win.c",
     ("    int step = s->script_step++;\n    switch (step) {\n", "    int step = s->script_step++ + 7;\n    switch (step) {\n"),
     ("default: ev.kind = step < s->script_len ?", "default: ev.kind = step - 7 < s->script_len ?"))
# The buttons of the window share a row with the app's own, so what's pressed there has to reach the app. macOS would
# move the window instead, and the app does that itself. The system asks views in its title bar how much of them it
# has to leave alone, and takes none for an answer unless they say so.
edit("mac/shell_mac.m",
     ("- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }",
      "- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }\n- (BOOL)mouseDownCanMoveWindow { return NO; }\n- (NSRect)_opaqueRectForWindowMoveWhenInTitlebar { return self.bounds; }"),
     ("- (BOOL)wantsUpdateLayer { return YES; }\n- (NSView *)hitTest:(NSPoint)point {",
      "- (BOOL)wantsUpdateLayer { return YES; }\n- (BOOL)mouseDownCanMoveWindow { return NO; }\n- (NSView *)hitTest:(NSPoint)point {"),
     ("win.toolbarStyle = NSWindowToolbarStyleUnified;", "win.toolbarStyle = NSWindowToolbarStyleUnifiedCompact;"))
# For tests that use the app as a person would, without a window.
edit("mac/shell_mac.m",
     ("static uint64_t poll_headless_shell(\n", '#include "drive.inc"\n\nstatic uint64_t poll_headless_shell(\n'),
     ("        return poll_headless_shell(host, s, wait_ms, ev_buf, ev_cap, on_live, ctx);", "        drive_headless(host, s->metal);\n        return poll_headless_shell(host, s, wait_ms, ev_buf, ev_cap, on_live, ctx);"))
