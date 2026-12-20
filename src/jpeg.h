#pragma once
#include <turbojpeg.h>
#include <span>
#include <atomic>
#include <array>
#include <memory>

struct Mapped {
    HANDLE file = INVALID_HANDLE_VALUE, mapping = nullptr;
    const BYTE *bytes = nullptr;
    size_t size = 0;
    explicit Mapped(const fs::path &path) {
        file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        LARGE_INTEGER length;
        if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &length) || length.QuadPart < 4 ||
            length.QuadPart > 512ll * 1024 * 1024)
            return;
        size = size_t(length.QuadPart);
        mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (mapping) bytes = static_cast<const BYTE *>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
        if (bytes && size >= 512 * 1024) {
            WIN32_MEMORY_RANGE_ENTRY range{const_cast<BYTE *>(bytes), std::min<size_t>(size, 2 << 20)};
            PrefetchVirtualMemory(GetCurrentProcess(), 1, &range, 0);
        }
    }
    Mapped(const Mapped &) = delete;
    ~Mapped() {
        if (bytes) UnmapViewOfFile(bytes);
        if (mapping) CloseHandle(mapping);
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }
};

struct Turbo {
    tjhandle h = tj3Init(TJINIT_DECOMPRESS);
    Turbo() {
        if (h) {
            tj3Set(h, TJPARAM_STOPONWARNING, 1);
            tj3Set(h, TJPARAM_MAXPIXELS, 250000000);
            tj3Set(h, TJPARAM_MAXMEMORY, 128);
            tj3Set(h, TJPARAM_SCANLIMIT, 128);
        }
    }
    Turbo(const Turbo &) = delete;
    ~Turbo() {
        if (h) tj3Destroy(h);
    }
};

// Only split 8-bit sequential, single-scan images at complete iMCU row resets.
// Parse only the IFD0 orientation tag; unusual EXIF goes through WIC. Never guess a Huffman bit offset.
struct Scan {
    size_t heightAt{}, data{};
    unsigned restart{};
    bool baseline = false, exif = false, mpf = false;
    static bool needsRotation(std::span<const BYTE> t) {
        if (t.size() < 8) return true;
        const bool le = t[0] == 'I' && t[1] == 'I';
        if (!le && !(t[0] == 'M' && t[1] == 'M')) return true;
        auto shortAt = [&](size_t i) -> unsigned {
            return le ? t[i] + 256u * t[i + 1] : t[i + 1] + 256u * t[i];
        };
        if (shortAt(2) != 42) return true;
        size_t pos = le ? shortAt(4) + (shortAt(6) << 16) : shortAt(6) + (shortAt(4) << 16);
        if (pos + 2 > t.size()) return true;
        auto count = shortAt(pos);
        pos += 2;
        if (count > (t.size() - pos) / 12) return true;
        for (unsigned i = 0; i < count; i++, pos += 12)
            if (shortAt(pos) == 274) return shortAt(pos + 2) != 3 || shortAt(pos + 8) != 1;
        return false;
    }
    explicit Scan(std::span<const BYTE> s) {
        for (size_t p = 2; p + 4 <= s.size();) {
            if (s[p++] != 255) return;
            while (p < s.size() && s[p] == 255)
                ++p;
            if (p + 3 > s.size()) return;
            int tag = s[p++];
            size_t n = s[p] * 256u + s[p + 1];
            if (n < 2 || n > s.size() - p) return;
            if (tag == 0xe2 && n >= 6 && !memcmp(s.data() + p + 2, "MPF\0", 4)) mpf = true;
            if (tag == 0xe1 && n >= 8 && !memcmp(s.data() + p + 2, "Exif\0\0", 6))
                exif |= needsRotation(s.subspan(p + 8, n - 8));
            if (tag == 0xc0 && n == 17 && s[p + 2] == 8 && s[p + 7] == 3) {
                heightAt = p + 3;
                baseline = true;
            }
            if (tag == 0xdd && n == 4) restart = s[p + 2] * 256u + s[p + 3];
            if (tag == 0xda) {
                if (n == 12 && s[p + 2] == 3) data = p + n;
                return;
            }
            p += n;
        }
    }
};
inline int concurrency() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    if (GlobalMemoryStatusEx(&m) && (m.dwMemoryLoad >= 85 || m.ullAvailPhys < (1024ull << 20))) return 1;
    return std::clamp(int(std::thread::hardware_concurrency() / 3), 1, 4);
}
inline bool stripes(std::span<const BYTE> s, const Scan &scan, Frame &f, int sub, tjscalingfactor factor) {
    if (!scan.baseline || !scan.restart || !scan.data || scan.data > 262144 || s.size() > (64u << 20) ||
        f.w * f.h > 12000000 || f.w * f.h < 200000)
        return false;
    const UINT mw = tjMCUWidth[sub], mh = tjMCUHeight[sub], cols = (f.width + mw - 1) / mw;
    if (scan.restart % cols) return false;
    const UINT stride = scan.restart / cols * mh;
    const UINT count = (f.height + stride - 1) / stride;
    int threads = std::min(concurrency(), int(count / 4));
    if (threads < 2) return false;
    std::vector<size_t> boundaries{scan.data};
    // Store starts of entropy segments. RST numbering must be continuous through EOI.
    size_t p = scan.data;
    while (p < s.size()) {
        auto ff = static_cast<const BYTE *>(memchr(s.data() + p, 255, s.size() - p));
        if (!ff || ff == s.data() + s.size() - 1) return false;
        p = size_t(ff - s.data()) + 2;
        BYTE tag = ff[1];
        if (!tag) continue;
        if (tag == 0xd9) {
            boundaries.push_back(p);
            break;
        }
        if (tag != 0xd0 + ((boundaries.size() - 1) & 7) || boundaries.size() >= count) return false;
        boundaries.push_back(p);
    }
    if (boundaries.size() != count + 1) return false;
    std::atomic_bool good = true;
    auto part = [&](int i) {
        try {
            UINT a = count * i / threads, b = count * (i + 1) / threads;
            UINT lo = a ? a - 1 : a,
                 hi = std::min(count, b + 1); // one reset interval of chroma context on each side
            UINT rows = std::min(f.height, hi * stride) - lo * stride;
            std::vector<BYTE> buf(scan.data + boundaries[hi] - boundaries[lo]);
            memcpy(buf.data(), s.data(), scan.data);
            memcpy(buf.data() + scan.data, s.data() + boundaries[lo], boundaries[hi] - boundaries[lo]);
            buf[scan.heightAt] = BYTE(rows >> 8);
            buf[scan.heightAt + 1] = BYTE(rows);
            for (UINT k = lo + 1; k < hi; k++)
                buf[scan.data + boundaries[k] - boundaries[lo] - 1] = BYTE(0xd0 + ((k - lo - 1) & 7));
            buf.back() = 0xd9;
            Turbo t;
            UINT pitch = f.w * 4, scaledStride = TJSCALED(stride, factor);
            auto pixels = std::make_unique_for_overwrite<BYTE[]>(size_t(pitch) * TJSCALED(rows, factor));
            if (!t.h || tj3DecompressHeader(t.h, buf.data(), buf.size()) ||
                tj3Get(t.h, TJPARAM_JPEGHEIGHT) != int(rows) ||
                tj3Get(t.h, TJPARAM_JPEGWIDTH) != int(f.width) || tj3SetScalingFactor(t.h, factor) ||
                tj3Decompress8(t.h, buf.data(), buf.size(), pixels.get(), pitch, TJPF_BGRA)) {
                good = false;
                return;
            }
            UINT first = a * scaledStride, last = std::min(f.h, b * scaledStride);
            memcpy(f.bgra.data() + size_t(first) * pitch,
                   pixels.get() + size_t(a - lo) * scaledStride * pitch, size_t(last - first) * pitch);
        } catch (...) {
            good = false;
        }
    };
    {
        std::vector<std::jthread> workers;
        for (int i = 1; i < threads; i++)
            workers.emplace_back(part, i);
        part(0);
    }
    if (good) f.parts = threads;
    return good;
}

inline bool jpeg(const Job &job, Frame &f) {
    auto ext = job.path.extension().wstring();
    if (!_wcsicmp(ext.c_str(), L".png") || !_wcsicmp(ext.c_str(), L".bmp") ||
        !_wcsicmp(ext.c_str(), L".gif") || !_wcsicmp(ext.c_str(), L".tif") ||
        !_wcsicmp(ext.c_str(), L".tiff"))
        return false;
    Mapped file(job.path);
    if (!file.bytes || file.bytes[0] != 255 || file.bytes[1] != 216) return false;
    std::span<const BYTE> src(file.bytes, file.size);
    Scan scan(src);
    if (scan.exif) return false;
    Turbo t;
    auto d = t.h;
    if (!d || tj3Set(d, TJPARAM_SAVEMARKERS, 4) || tj3DecompressHeader(d, file.bytes, file.size) ||
        tj3Get(d, TJPARAM_PRECISION) != 8 || tj3Get(d, TJPARAM_LOSSLESS))
        return false;
    const int sub = tj3Get(d, TJPARAM_SUBSAMP), cs = tj3Get(d, TJPARAM_COLORSPACE);
    if (sub < 0 || sub >= TJ_NUMSAMP || cs == TJCS_CMYK || cs == TJCS_YCCK) return false;
    f.width = tj3Get(d, TJPARAM_JPEGWIDTH);
    f.height = tj3Get(d, TJPARAM_JPEGHEIGHT);
    if (!f.width || !f.height || uint64_t(f.width) * f.height > 250000000) return false;
    const double scale = std::min({1., double(job.width) / f.width, double(job.height) / f.height});
    int n = 0;
    auto factors = tj3GetScalingFactors(&n);
    tjscalingfactor factor{1, 1};
    for (int i = 0; i < n; i++) {
        auto sf = factors[i];
        double r = double(sf.num) / sf.denom;
        if (r >= scale - .00001 && r < double(factor.num) / factor.denom) factor = sf;
    }
    if (tj3SetScalingFactor(d, factor)) return false;
    f.w = TJSCALED(f.width, factor);
    f.h = TJSCALED(f.height, factor);
    f.fullW = f.w;
    f.fullH = f.h;
    if (job.view.active) {
        auto v = job.view;
        UINT unit = TJSCALED(tjMCUWidth[sub], factor);
        UINT x = UINT(std::clamp(v.x0, 0.f, 1.f) * f.w), y = UINT(std::clamp(v.y0, 0.f, 1.f) * f.h);
        f.x = (x > 64 ? (x - 64) / unit * unit : 0);
        f.y = y > 64 ? y - 64 : 0;
        UINT right = std::min(f.w, UINT(std::clamp(v.x1, 0.f, 1.f) * f.w) + 65),
             bottom = std::min(f.h, UINT(std::clamp(v.y1, 0.f, 1.f) * f.h) + 65);
        if (right <= f.x || bottom <= f.y) return false;
        f.w = right - f.x;
        f.h = bottom - f.y;
        if (tj3SetCroppingRegion(d, {int(f.x), int(f.y), int(f.w), int(f.h)})) return false;
    }
    if (f.w > 8192 || f.h > 8192 || uint64_t(f.w) * f.h > 24000000) return false;
    size_t size = 0;
    if (!tj3GetICCProfile(d, nullptr, &size) && size && size <= 4194304) {
        BYTE *profile = nullptr;
        if (!tj3GetICCProfile(d, &profile, &size) && profile) {
            std::unique_ptr<BYTE, decltype(&tj3Free)> guard(profile, tj3Free);
            f.icc.assign(profile, profile + size);
        }
    }
    f.bgra.resize(size_t(f.w) * f.h * 4);
    f.hasGainMap = scan.mpf;
    f.turbo = true;
    if (!job.view.active && !job.background && job.parallel && stripes(src, scan, f, sub, factor))
        return true;
    return tj3Decompress8(d, file.bytes, file.size, f.bgra.data(), int(f.w) * 4, TJPF_BGRA) == 0;
}
