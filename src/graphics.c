// Built in place of the pinned FluXent graphics TU. Keep private types local:
// only this adapter needs access to the device cache and composition target.
#include "bz_flux.inc"
#include "host.h"

// Called on the worker, without touching the UI's FluxCompositor or g_shared_dev.
// Use a separate multithread-capable factory; UI takes exclusive ownership on join.
HRESULT bz_prepare_gpu(UINT width, UINT height, UINT dpi, void **out, UINT *vendor) {
    *out = NULL;
    FluxGfx *g = calloc(1, sizeof(*g));
    if (!g) return E_OUTOFMEMORY;
    FluxGfxDevice *dev = g->dev = calloc(1, sizeof(*dev));
    if (!dev) {
        free(g);
        return E_OUTOFMEMORY;
    }
    dev->refcount = 1;
    g->surface_w = width;
    g->surface_h = height;
    g->dpi = (FluxDpi){(float)dpi, (float)dpi};
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                        D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = graphics_create_hardware_device(dev, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels);
    if (SUCCEEDED(hr)) hr = graphics_bind_dxgi(dev);
    IDXGIAdapter *adapter = NULL;
    IDXGIAdapter1 *info = NULL;
    DXGI_ADAPTER_DESC1 desc;
    if (SUCCEEDED(hr)) hr = IDXGIDevice_GetAdapter(dev->dxgi_device, &adapter);
    if (SUCCEEDED(hr)) hr = IDXGIAdapter_QueryInterface(adapter, &IID_IDXGIAdapter1, (void **)&info);
    if (SUCCEEDED(hr)) hr = IDXGIAdapter1_GetDesc1(info, &desc);
    if (SUCCEEDED(hr) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) hr = DXGI_ERROR_UNSUPPORTED;
    if (SUCCEEDED(hr)) *vendor = desc.VendorId;
    FLUX_RELEASE(info);
    FLUX_RELEASE(adapter);
    if (SUCCEEDED(hr))
        hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, &IID_ID2D1Factory1, NULL,
                               (void **)&dev->d2d_factory);
    if (SUCCEEDED(hr)) hr = ID2D1Factory1_CreateDevice(dev->d2d_factory, dev->dxgi_device, &dev->d2d_device);
    if (SUCCEEDED(hr)) hr = create_surface_context(g);
    if (SUCCEEDED(hr)) hr = graphics_create_composition_swap_chain(g, width, height);
    if (SUCCEEDED(hr)) hr = graphics_create_d2d_target(g);
    // Even on failure the UI owns cleanup: flux_gfx_destroy accesses g_shared_dev.
    *out = g;
    return hr;
}

void bz_discard_gpu(void *candidate) { flux_gfx_destroy(candidate); }

HRESULT bz_gpu_context(void *candidate, void *active, void **context) {
    FluxGfx *g = candidate, *old = active;
    if (!old->window_target || old->hwnd_mode || old->composition_mode || !old->software ||
        old->dev != g_shared_dev || old->dev->refcount != 1 || !flux_gfx_current(old))
        return E_UNEXPECTED;
    flux_gfx_setdpi(g, old->dpi);
    if (old->surface_w != g->surface_w || old->surface_h != g->surface_h) {
        HRESULT hr = flux_gfx_resize(g, old->surface_w, old->surface_h);
        if (FAILED(hr)) return hr;
    }
    *context = g->d2d_context;
    return S_OK;
}

// Unlike the void framework wrapper, never publish a failed EndDraw or Present.
HRESULT bz_finish(void *surface) {
    FluxGfx *g = surface;
    HRESULT hr = ID2D1RenderTarget_EndDraw((ID2D1RenderTarget *)g->d2d_context, NULL, NULL);
    if (SUCCEEDED(hr)) hr = IDXGISwapChain1_Present(g->swap_chain, 0, 0);
    if (hr == S_OK) g->has_presented = true;
    return hr;
}

HRESULT bz_publish(void *candidate, void *active) {
    FluxGfx *g = candidate, *live = active;
    if (!g->has_presented || !flux_gfx_current(g)) return E_FAIL;
    // Windows.UI.Composition replaces the root brush in one update. No detach,
    // second DesktopWindowTarget or empty Present. On error the old brush remains.
    HRESULT hr = flux_wintarget_setswapchain(live->window_target, (IUnknown *)g->swap_chain);
    if (FAILED(hr)) return hr;
    FluxGfx old = *live;
    g->dev->generation = g->dev_generation = old.dev_generation + 1;
    g->dev->compositor = old.dev->compositor;
    old.dev->compositor = NULL;
    g->dev->dwrite_factory = old.dev->dwrite_factory;
    old.dev->dwrite_factory = NULL;
    g->window_target = old.window_target;
    old.window_target = NULL;
    g->hwnd = old.hwnd;
    g->redraw_cb = old.redraw_cb;
    g->redraw_ctx = old.redraw_ctx;
    g_shared_dev = g->dev;
    *live = *g;
    *g = old; // caller now retires the previous resources instead of the candidate
    return S_OK;
}

// Seed the single-window cache for flux_gfx_create without changing process environment.
void *bz_seed_warp(void) {
    HRESULT hr;
    return gfx_device_acquire(true, &hr);
}
void bz_release_seed(void *seed) { gfx_device_release(seed); }
void *bz_root(void) { return flux_graphics_compositionroot(bz_active()); }
void *bz_chain(void *surface) {
    FluxGfx *g = surface;
    return g->swap_chain;
}
HRESULT bz_format(void *surface, UINT format) {
    FluxGfx *g = surface;
    ID2D1DeviceContext_SetTarget(g->d2d_context, NULL);
    FLUX_RELEASE(g->d2d_target);
    HRESULT hr =
        IDXGISwapChain1_ResizeBuffers(g->swap_chain, 0, g->surface_w, g->surface_h, (DXGI_FORMAT)format, 0);
    g->has_presented = false;
    HRESULT target = graphics_create_d2d_target(g);
    return FAILED(hr) ? hr : target;
}
