// What the files for the window share.
#pragma once
#include "win.h"
#include <shlwapi.h>

// The app's window while it's open.
extern HWND g_window;
void bloodwork_ui_send(uint8_t what);
// A path as Windows shows it. Free it.
wchar_t *win_shown(const uint8_t *path, uint64_t len);
bool win_clip(UINT kind, const void *raw, size_t n);
bool win_save_png(const wchar_t *path, const uint8_t *bgra, uint32_t w, uint32_t h);
