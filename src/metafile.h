#pragma once
// GDI+ headers in some Windows SDKs expect unqualified min/max.
namespace Gdiplus {
using std::max;
using std::min;
} // namespace Gdiplus
#include <gdiplus.h>
namespace Extra {
inline bool metafile(const Job &j, Frame &out) {
    struct Session {
        ULONG_PTR token{};
        ~Session() {
            if (token) Gdiplus::GdiplusShutdown(token);
        }
    } session;
    Gdiplus::GdiplusStartupInput options;
    options.SuppressExternalCodecs = TRUE;
    if (Gdiplus::GdiplusStartup(&session.token, &options, nullptr) != Gdiplus::Ok) return false;
    Gdiplus::Metafile source(j.path.c_str());
    if (source.GetLastStatus() != Gdiplus::Ok) return false;
    UINT w = source.GetWidth(), h = source.GetHeight();
    if (!w || !h || uint64_t(w) * h > 250000000) return false;
    double scale = std::min(
        {1., double(std::clamp(j.width, 1u, 4096u)) / w, double(std::clamp(j.height, 1u, 4096u)) / h});
    out.width = w;
    out.height = h;
    out.w = out.fullW = std::max(1u, UINT(std::round(w * scale)));
    out.h = out.fullH = std::max(1u, UINT(std::round(h * scale)));
    out.bgra.assign(size_t(out.w) * out.h * 4, 0);
    Gdiplus::Bitmap target(out.w, out.h, 4 * out.w, PixelFormat32bppPARGB, out.bgra.data());
    if (target.GetLastStatus() != Gdiplus::Ok) return false;
    Gdiplus::Graphics g(&target);
    return g.GetLastStatus() == Gdiplus::Ok &&
           g.DrawImage(&source, 0, 0, int(out.w), int(out.h)) == Gdiplus::Ok;
}
} // namespace Extra
