#include "decode.h"
#include <cstdio>
int wmain(int argc, wchar_t **argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
        return 2;
    int failed = 0;
    for (int i = 1; i < argc; ++i) {
        Job j{argv[i], 1280, 800, 1};
        Frame f;
        bool ok = jpeg(j, f) || decodeOther(factory.Get(), j, f);
        if (ok && f.hasGainMap) {
            Frame hdr;
            if (Extra::gainMap(j, hdr)) f = std::move(hdr);
        }
        if (!ok || (!f.linear.size() && f.bgra.size() != size_t(f.w) * f.h * 4)) ++failed;
        printf("%d %u %u %u %u %zu %u %u %.3f %u %u %u\n", int(ok), f.width, f.height, f.w, f.h,
               f.delays.size(), f.delays.empty() ? 0 : f.delays[0], f.delays.size() < 2 ? 0 : f.delays[1],
               f.linear.empty() ? 0. : *std::max_element(f.linear.begin(), f.linear.end()),
               f.bgra.empty() ? 0 : f.bgra[2], f.animation.empty() ? 0 : f.animation[1],
               f.bgra.empty() ? 0 : f.bgra[3]);
    }
    factory.Reset();
    CoUninitialize();
    return failed;
}
