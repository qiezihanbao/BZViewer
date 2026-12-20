#include <windows.h>
#include <DirectXPackedVector.h>
#include <ultrahdr_api.h>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <memory>
#include <vector>
#include <algorithm>
#include <cmath>
// Same two-line header + little-endian RGBA32F as the external HDR raster path.
// A unit of scRGB corresponds to 80 nits; libuhdr normalizes to 203 nits.
int main(int argc, char **argv) {
    if (argc != 3) return 1;
    _setmode(_fileno(stdout), _O_BINARY);
    HANDLE file = GetStdHandle(STD_INPUT_HANDLE);
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 4 || size.QuadPart > (128ll << 20)) return 2;
    std::vector<BYTE> data(size_t(size.QuadPart));
    DWORD read = 0;
    if (!ReadFile(file, data.data(), DWORD(data.size()), &read, nullptr) || read != data.size()) return 2;
    uhdr_compressed_image_t src{data.data(),         data.size(),         data.size(),
                                UHDR_CG_UNSPECIFIED, UHDR_CT_UNSPECIFIED, UHDR_CR_UNSPECIFIED};
    std::unique_ptr<uhdr_codec_private_t, decltype(&uhdr_release_decoder)> owner(uhdr_create_decoder(),
                                                                                 uhdr_release_decoder);
    auto dec = owner.get();
    if (!dec || uhdr_dec_set_out_img_format(dec, UHDR_IMG_FMT_64bppRGBAHalfFloat).error_code ||
        uhdr_dec_set_out_color_transfer(dec, UHDR_CT_LINEAR).error_code)
        return 6;
    if (uhdr_dec_set_image(dec, &src).error_code || uhdr_dec_probe(dec).error_code) return 3;
    int w = uhdr_dec_get_image_width(dec), h = uhdr_dec_get_image_height(dec);
    if (w <= 0 || h <= 0 || int64_t(w) * h > 32000000) return 4;
    double s = std::min(
        {1., std::clamp(atoi(argv[1]), 1, 3500) / double(w), std::clamp(atoi(argv[2]), 1, 3500) / double(h)});
    if (s < 1. && uhdr_add_effect_resize(dec, std::max(1, int(w * s)), std::max(1, int(h * s))).error_code)
        return 5;
    auto err = uhdr_decode(dec);
    if (err.error_code) {
        fprintf(stderr, "%d %s", int(err.error_code), err.detail);
        return 6;
    }
    auto f = uhdr_get_decoded_image(dec);
    if (!f || !f->planes[0] || f->fmt != UHDR_IMG_FMT_64bppRGBAHalfFloat || !f->w || !f->h || f->w > 3500 ||
        f->h > 3500 || f->stride[0] < f->w)
        return 7;
    printf("%d %d 1\n%u %u 0\n", w, h, f->w, f->h);
    std::vector<float> row(4 * f->w);
    using namespace DirectX::PackedVector;
    for (unsigned y = 0; y < f->h; ++y) {
        auto p = static_cast<const HALF *>(f->planes[0]) + 4 * y * f->stride[0];
        XMConvertHalfToFloatStream(row.data(), sizeof(float), p, sizeof(HALF), row.size());
        for (unsigned i = 0; i < f->w; ++i) {
            auto dst = row.data() + 4 * i;
            float r = dst[0], g = dst[1], b = dst[2];
            if (f->cg == UHDR_CG_DISPLAY_P3) {
                dst[0] = 1.22494f * r - .22494f * g;
                dst[1] = -.042057f * r + 1.042057f * g;
                dst[2] = -.019638f * r - .078636f * g + 1.098274f * b;
            } else if (f->cg == UHDR_CG_BT_2100) {
                dst[0] = 1.66049f * r - .58764f * g - .07285f * b;
                dst[1] = -.12455f * r + 1.13290f * g - .00835f * b;
                dst[2] = -.01815f * r - .10058f * g + 1.11873f * b;
            }
            for (int c = 0; c < 3; ++c)
                dst[c] *= 203.f / 80.f;
            dst[3] = 1.f;
        }
        if (fwrite(row.data(), sizeof(float), row.size(), stdout) != row.size()) return 8;
    }
    return 0;
}
