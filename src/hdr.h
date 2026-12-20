#pragma once
#include <dxgi1_6.h>
namespace HDR {
inline bool enabled(HWND hwnd) {
    auto monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, &adapter))) break;
        for (UINT j = 0;; ++j) {
            ComPtr<IDXGIOutput> output;
            ComPtr<IDXGIOutput6> output6;
            DXGI_OUTPUT_DESC1 desc{};
            if (FAILED(adapter->EnumOutputs(j, &output))) break;
            if (SUCCEEDED(output.As(&output6)) && SUCCEEDED(output6->GetDesc1(&desc)) &&
                desc.Monitor == monitor)
                return desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        }
    }
    return false;
}
inline bool configure(void *surface, bool hdr) {
    auto chain = static_cast<IDXGISwapChain1 *>(bz_chain(surface));
    DXGI_SWAP_CHAIN_DESC1 info{};
    if (!chain || FAILED(chain->GetDesc1(&info))) return false;
    DXGI_FORMAT format = hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_B8G8R8A8_UNORM;
    if (info.Format != format && FAILED(bz_format(surface, format))) {
        if (hdr) bz_format(surface, DXGI_FORMAT_B8G8R8A8_UNORM);
        return false;
    }
    ComPtr<IDXGISwapChain3> sc;
    UINT flags = 0;
    auto space = hdr ? DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709 : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    if (SUCCEEDED(chain->QueryInterface(IID_PPV_ARGS(&sc))) &&
        SUCCEEDED(sc->CheckColorSpaceSupport(space, &flags)) &&
        (flags & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) && SUCCEEDED(sc->SetColorSpace1(space)))
        return true;
    if (hdr) bz_format(surface, DXGI_FORMAT_B8G8R8A8_UNORM);
    return !hdr;
}
inline void toneMap(Frame &f) {
    f.bgra.resize(f.linear.size());
    for (size_t i = 0; i < f.linear.size(); i += 4) {
        auto v = f.linear.data() + i;
        float a = v[3];
        for (int c = 0; c < 3; ++c) {
            float x = a > 0 ? std::max(0.f, v[c] / a) : 0;
            float y = std::clamp(x * (2.51f * x + .03f) / (x * (2.43f * x + .59f) + .14f), 0.f, 1.f);
            float srgb = y <= .0031308f ? 12.92f * y : 1.055f * std::pow(y, 1.f / 2.4f) - .055f;
            f.bgra[i + 2 - c] = BYTE(255 * a * srgb + .5f);
        }
        f.bgra[i + 3] = BYTE(a * 255 + .5f);
    }
    std::vector<float>().swap(f.linear);
}
} // namespace HDR
