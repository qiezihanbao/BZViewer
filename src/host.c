#include <fluxent/flux_window.h>
#include <fluxent/flux_gfx.h>
#include "host.h"
#include <dwmapi.h>
#include <dxgi.h>
#include <d2derr.h>

static FluxWindow *win;
static void bz_apply_chrome(HWND hwnd, BOOL dark) {
    if (!hwnd) return;
    // Windows 11 documented attributes; safely ignored on Windows 10.
    COLORREF caption = dark ? RGB(0x14, 0x14, 0x16) : RGB(0xF5, 0xF5, 0xF7);
    COLORREF text = dark ? RGB(0xF5, 0xF5, 0xF7) : RGB(0x1D, 0x1D, 0x1F);
    COLORREF border = dark ? RGB(0x2E, 0x2E, 0x33) : RGB(0xD2, 0xD2, 0xD7);
    DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
    DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
}
void bz_set_dark(BOOL dark) {
    if (!win) return;
    flux_window_setdark(win, !!dark);
    bz_apply_chrome(flux_window_hwnd(win), dark);
}
HWND bz_create(BOOL hybrid, BOOL dark) {
    FluxWindowCfg cfg = {
        .title = L"BZViewer", .width = 1040, .height = 700, .dark_mode = !!dark, .resizable = true};
    void *seed = hybrid ? bz_seed_warp() : NULL;
    HRESULT hr = flux_window_create(&cfg, &win);
    bz_release_seed(seed);
    if (FAILED(hr)) return NULL;
    HWND hwnd = flux_window_hwnd(win);
    bz_apply_chrome(hwnd, dark);
    return hwnd;
}
void bz_request(void) { flux_window_redraw(win); }
int bz_run(void (*draw)(void *), void *user) {
    flux_window_onrender(win, draw, user);
    return flux_window_run(win);
}
void bz_destroy(void) { flux_window_destroy(win); }
void *bz_context(void) { return flux_gfx_d2d(flux_window_gfx(win)); }
void *bz_text(void) { return flux_gfx_dwrite(flux_window_gfx(win)); }
void *bz_active(void) { return flux_window_gfx(win); }
BOOL bz_software(void) { return flux_gfx_software(bz_active()); }
HRESULT bz_present(void) {
    FluxGfx *g = bz_active();
    HRESULT hr = bz_finish(g);
    if (hr == (HRESULT)D2DERR_RECREATE_TARGET || hr == DXGI_ERROR_DEVICE_REMOVED ||
        hr == DXGI_ERROR_DEVICE_RESET) {
        if (SUCCEEDED(flux_gfx_devicechange(g))) bz_request();
    }
    return hr;
}
