#pragma once
namespace Extra {
inline UINT be(const BYTE *p) { return UINT(p[0]) << 24 | UINT(p[1]) << 16 | UINT(p[2]) << 8 | p[3]; }
inline void chunk(std::vector<BYTE> &png, const char *name, const BYTE *data, UINT n) {
    auto put = [&](UINT v) {
        for (int i = 24; i >= 0; i -= 8)
            png.push_back(BYTE(v >> i));
    };
    put(n);
    size_t p = png.size();
    png.insert(png.end(), name, name + 4);
    if (n) png.insert(png.end(), data, data + n);
    static constexpr auto table = [] {
        std::array<UINT, 256> t{};
        for (UINT i = 0; i < 256; ++i) {
            UINT v = i;
            for (int j = 0; j < 8; ++j)
                v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0);
            t[i] = v;
        }
        return t;
    }();
    UINT crc = ~0u;
    for (; p < png.size(); ++p)
        crc = (crc >> 8) ^ table[(crc ^ png[p]) & 255];
    put(~crc);
}
// Turn each APNG subframe into a normal in-memory PNG and composite in premultiplied space.
inline bool apng(IWICImagingFactory *factory, const Job &j, Frame &out) {
    Mapped file(j.path);
    auto b = file.bytes;
    if (!b || file.size < 53 || memcmp(b, "\x89PNG\r\n\x1a\n", 8) || be(b + 8) != 13) return false;
    UINT w = be(b + 16), h = be(b + 20), frames = 0, x = 0, y = 0, a = 0, d = 0, delay = 0, dispose = 0,
         blend = 0;
    std::vector<BYTE> canvas, png, meta;
    auto finish = [&]() {
        if (png.empty()) return true;
        if (j.cancelled() || out.delays.size() >= frames) return false;
        chunk(png, "IEND", nullptr, 0);
        Frame part;
        if (!decodeWicMemory(factory, Job{j.path, a, d, 0}, part, png) || part.w != a || part.h != d)
            return false;
        auto prev = dispose == 2 ? canvas : std::vector<BYTE>{};
        for (UINT row = 0; row < d; ++row) {
            auto dst = canvas.data() + 4 * ((y + row) * w + x);
            auto src = part.bgra.data() + 4 * row * a;
            if (!blend)
                memcpy(dst, src, a * 4);
            else
                for (UINT i = 0; i < a * 4; ++i)
                    dst[i] = BYTE(std::min(255, src[i] + (dst[i] * (255 - src[(i & ~3u) + 3]) + 127) / 255));
        }
        if (out.delays.empty())
            out.bgra = canvas;
        else
            out.animation.insert(out.animation.end(), canvas.begin(), canvas.end());
        out.delays.push_back(delay);
        if (dispose == 2) canvas.swap(prev);
        if (dispose == 1)
            for (UINT row = 0; row < d; ++row)
                memset(canvas.data() + 4 * ((y + row) * w + x), 0, a * 4);
        png.clear();
        return true;
    };
    for (size_t p = 33; p + 12 <= file.size;) {
        auto n = be(b + p);
        auto tag = b + p + 4;
        auto v = b + p + 8;
        if (n > file.size - p - 12) return false;
        p += n + 12;
        if (!memcmp(tag, "acTL", 4)) {
            if (n != 8 || frames) return false;
            frames = be(v);
            if (!w || !h || w > 8192 || h > 8192 || frames < 2 || frames > 500 ||
                uint64_t(w) * h * frames * 4 > (128u << 20))
                return false;
            canvas.resize(w * h * 4);
            out.w = out.fullW = out.width = w;
            out.h = out.fullH = out.height = h;
        } else if (!memcmp(tag, "fcTL", 4)) {
            if (!frames || n != 26 || !finish()) return false;
            a = be(v + 4);
            d = be(v + 8);
            x = be(v + 12);
            y = be(v + 16);
            if (!a || !d || a > w || d > h || x > w - a || y > h - d) return false;
            auto den = v[22] * 256 + v[23];
            delay = std::clamp((v[20] * 256 + v[21]) * 1000 / (den ? den : 100), 20, 60000);
            dispose = v[24];
            blend = v[25];
            png.assign(b, b + 8);
            BYTE header[13];
            memcpy(header, b + 16, 13);
            memcpy(header, v + 4, 8);
            chunk(png, "IHDR", header, 13);
            png.insert(png.end(), meta.begin(), meta.end());
        } else if (!memcmp(tag, "IDAT", 4)) {
            if (!frames) return false;
            if (!png.empty()) chunk(png, "IDAT", v, n);
        } else if (!memcmp(tag, "fdAT", 4)) {
            if (n < 4 || png.empty()) return false;
            chunk(png, "IDAT", v + 4, n - 4);
        } else if (!memcmp(tag, "PLTE", 4) || !memcmp(tag, "tRNS", 4)) {
            if (n > 768 || meta.size() > 1024) return false;
            chunk(meta, (const char *)tag, v, n);
        } else if (!memcmp(tag, "IEND", 4))
            return frames && finish() && out.delays.size() == frames;
    }
    return false;
}
// Foveon files without a supported raw decoder may contain SECi RGB previews.
inline bool x3fPreview(const Job &j, Frame &out) {
    Mapped file(j.path);
    auto b = file.bytes;
    size_t n = file.size;
    if (!b || n < 32 || memcmp(b, "FOVb", 4)) return false;
    auto le = [](const BYTE *p) {
        UINT v;
        memcpy(&v, p, 4);
        return v;
    };
    size_t dir = le(b + n - 4);
    if (dir > n - 12 || memcmp(b + dir, "SECd", 4)) return false;
    UINT count = le(b + dir + 8);
    if (count > 1024 || count > (n - dir - 12) / 12) return false;
    const BYTE *data = nullptr;
    UINT w = 0, h = 0, stride = 0;
    for (UINT i = 0; i < count; ++i) {
        auto entry = b + dir + 12 + i * 12;
        size_t offset = le(entry), bytes = le(entry + 4);
        if (offset > n || bytes > n - offset || bytes < 28 || memcmp(entry + 8, "IMAG", 4)) continue;
        auto p = b + offset;
        if (memcmp(p, "SECi", 4) || le(p + 8) != 2 || le(p + 12) != 3) continue;
        UINT a = le(p + 16), d = le(p + 20), pitch = le(p + 24);
        if (a > 8192 || d > 8192 || a * d > 24000000 || pitch < a * 3 || uint64_t(pitch) * d > bytes - 28 ||
            a * d <= w * h)
            continue;
        data = p + 28;
        w = a;
        h = d;
        stride = pitch;
    }
    if (!data) return false;
    out = {};
    out.previewOnly = true;
    out.width = out.fullW = out.w = w;
    out.height = out.fullH = out.h = h;
    out.bgra.resize(size_t(w) * h * 4);
    for (UINT y = 0; y < h; ++y)
        for (UINT x = 0; x < w; ++x) {
            auto p = data + y * stride + x * 3;
            auto dst = out.bgra.data() + 4 * (y * w + x);
            dst[0] = p[2];
            dst[1] = p[1];
            dst[2] = p[0];
            dst[3] = 255;
        }
    return true;
}
inline bool animated(const Job &j, const std::wstring &e) {
    if (e == L".gif" || e == L".avifs" || e == L".apng") return true;
    if (!Formats::has(L".png .webp .avif", e)) return false;
    std::ifstream in(j.path, std::ios::binary);
    char buf[8192];
    in.read(buf, sizeof(buf));
    std::string_view head(buf, size_t(in.gcount()));
    return head.find(e == L".png" ? "acTL" : e == L".webp" ? "ANIM" : "avis") != head.npos;
}
} // namespace Extra
inline bool decodeOther(IWICImagingFactory *factory, const Job &j, Frame &out) {
    auto e = Formats::ext(j.path);
    bool anim = Extra::animated(j, e);
    bool pro = Formats::has(Formats::pro, e) || e == L".tga";
    if (j.background && (anim || pro || Formats::has(Formats::raw, e))) return false;
    if (anim || pro) {
        Frame candidate;
        if ((e == L".png" || e == L".apng") ? Extra::apng(factory, j, candidate)
                                            : Extra::render(factory, j, candidate, e, anim)) {
            out = std::move(candidate);
            return true;
        }
    }
    if (j.cancelled()) return false;
    if (factory && wic(factory, j, out)) return true;
    out = {};
    if (!j.background && !pro && Extra::render(factory, j, out, e, false)) return true;
    return e == L".x3f" && Extra::x3fPreview(j, out);
}
