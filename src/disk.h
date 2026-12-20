#pragma once
#include <fstream>
#include <intrin.h>
// Opt-in, opaque JPEG previews only. Store BGR24 instead of constant alpha bytes.
namespace Disk {
inline bool enabled() {
    wchar_t flag[2]{};
    return GetEnvironmentVariableW(L"BZ_DISK_CACHE", flag, 2) == 1 && *flag == '1';
}
inline uint64_t hash(uint64_t h, const void *p, size_t n) {
    auto b = static_cast<const BYTE *>(p);
    while (n--)
        h = (h ^ *b++) * 1099511628211ull;
    return h;
}
inline fs::path name(const Key &k) {
    wchar_t dir[32768];
    auto n = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, 32768);
    if (!n || n >= 32768) return {};
    uint64_t data[] = {k.width, k.height, k.bytes, k.time, k.changeTime};
    auto id = hash(hash(14695981039346656037ull, data, sizeof(data)), k.path.c_str(),
                   k.path.native().size() * sizeof(wchar_t));
    return fs::path(dir) / L"BZViewer" / L"Preview-v2" / (std::to_wstring(id) + L".bzp");
}
struct Header {
    UINT magic, width, height, w, h, checksum;
};
inline uint32_t checksum(const Header &h, const std::vector<BYTE> &bytes) {
    static constexpr auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; i++) {
            auto v = i;
            for (int k = 0; k < 8; k++)
                v = (v >> 1) ^ (0xedb88320u & (0u - (v & 1)));
            t[i] = v;
        }
        return t;
    }();
    uint32_t c = uint32_t(hash(7, &h, offsetof(Header, checksum)));
    for (auto b : bytes)
        c = table[(c ^ b) & 255] ^ (c >> 8);
    return c;
}
inline bool shuffle() {
    int info[4];
    __cpuid(info, 1);
    return (info[2] & (1 << 9)) != 0;
}
inline bool load(const Key &key, Frame &f) {
    auto file = name(key);
    if (file.empty()) return false;
    std::ifstream in(file, std::ios::binary);
    Header h{};
    if (!in.read((char *)&h, sizeof(h)) || h.magic != 0x32505a42 || !h.w || !h.h || h.w > 8192 ||
        h.h > 8192 || h.width < h.w || h.height < h.h || h.width > 65535 || h.height > 65535 ||
        uint64_t(h.width) * h.height > 250000000)
        return false;
    size_t n = size_t(h.w) * h.h;
    if (n > 4000000) return false;
    std::vector<BYTE> b(n * 3);
    if (!in.read((char *)b.data(), b.size()) || checksum(h, b) != h.checksum) return false;
    f.width = h.width;
    f.height = h.height;
    f.fullW = f.w = h.w;
    f.fullH = f.h = h.h;
    f.turbo = true;
    f.bgra.resize(n * 4);
    size_t i = 0;
    if (shuffle())
        for (; i + 6 <= n; i += 4) {
            auto v = _mm_loadu_si128((const __m128i *)(b.data() + 3 * i));
            v = _mm_shuffle_epi8(v, _mm_setr_epi8(0, 1, 2, -1, 3, 4, 5, -1, 6, 7, 8, -1, 9, 10, 11, -1));
            _mm_storeu_si128((__m128i *)(f.bgra.data() + 4 * i), _mm_or_si128(v, _mm_set1_epi32(-16777216)));
        }
    for (; i < n; i++) {
        memcpy(f.bgra.data() + 4 * i, b.data() + 3 * i, 3);
        f.bgra[4 * i + 3] = 255;
    }
    std::error_code ec;
    fs::last_write_time(file, fs::file_time_type::clock::now(), ec);
    return true;
}
inline void trim(const fs::path &dir) {
    std::vector<std::pair<fs::file_time_type, fs::path>> list;
    uintmax_t used = 0;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        if (it->path().extension() != L".bzp" || !it->is_regular_file(ec)) continue;
        used += it->file_size(ec);
        list.emplace_back(it->last_write_time(ec), it->path());
    }
    if (ec || used <= 64u << 20) return;
    std::sort(list.begin(), list.end());
    for (auto &item : list) {
        auto size = fs::file_size(item.second, ec);
        if (!ec && fs::remove(item.second, ec)) used -= size;
        if (used <= 64u << 20) break;
    }
}
inline void save(const Key &k, const Frame &f) {
    if (!f.turbo || f.hasGainMap || !f.icc.empty() || size_t(f.w) * f.h > 4000000 || k.bytes < 512 * 1024)
        return;
    auto file = name(k);
    if (file.empty()) return;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    if (ec) return;
    size_t n = size_t(f.w) * f.h;
    std::vector<BYTE> b(3 * n);
    size_t i = 0;
    if (shuffle())
        for (; i + 6 <= n; i += 4) {
            auto v = _mm_loadu_si128((const __m128i *)(f.bgra.data() + 4 * i));
            _mm_storeu_si128(
                (__m128i *)(b.data() + 3 * i),
                _mm_shuffle_epi8(v, _mm_setr_epi8(0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, -1, -1, -1, -1)));
        }
    for (; i < n; i++)
        memcpy(b.data() + i * 3, f.bgra.data() + i * 4, 3);
    Header h{0x32505a42, f.width, f.height, f.w, f.h, 0};
    h.checksum = checksum(h, b);
    auto tmp = file;
    tmp += std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetCurrentThreadId()) + L".tmp";
    std::ofstream out(tmp, std::ios::binary);
    out.write((char *)&h, sizeof(h)).write((char *)b.data(), b.size());
    out.close();
    if (!out || !MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) fs::remove(tmp, ec);
    trim(file.parent_path());
}
} // namespace Disk
