#pragma once
// A paired clip, or the byte range of an ISO BMFF movie appended to the photo.
struct LiveClip {
    fs::path path;
    uint64_t offset = 0, length = 0;
    explicit operator bool() const { return !path.empty(); }
};
inline LiveClip findLive(const fs::path &p) {
    auto e = Formats::ext(p);
    if (!Formats::has(L".jpg .jpeg .jpe .jfif .heic .heif .avif .webp .png", e)) return {};
    std::error_code ec;
    for (auto suffix : {L".mov", L".mp4", L".m4v"}) {
        auto q = p;
        q.replace_extension(suffix);
        if (fs::is_regular_file(q, ec)) {
            auto size = fs::file_size(q, ec);
            if (!ec && size >= 24 && size <= (128u << 20)) return {q};
        }
    }
    // Avoid scanning ordinary photos. Check a small header for XMP or a trailer for vendor tags.
    std::ifstream file(p, std::ios::binary);
    if (!file) return {};
    file.seekg(0, std::ios::end);
    auto end = file.tellg();
    if (end < 64 || end > 512ll * 1024 * 1024) return {};
    size_t len = size_t(end);
    std::string head(std::min<size_t>(len, 65536), 0);
    file.seekg(0);
    file.read(head.data(), head.size());
    char tail[64]{};
    file.seekg(-64, std::ios::end);
    if (!file.read(tail, 64)) return {};
    bool tagged = head.find("MotionPhoto") != head.npos || head.find("MicroVideo") != head.npos ||
                  head.find("LivePhoto") != head.npos || head.find("MovingPhoto") != head.npos ||
                  std::string_view(tail, 64).find("SEFT") != head.npos ||
                  std::string_view(tail, 64).find("LIVE_") != head.npos;
    if (!tagged) return {};
    Mapped m(p);
    if (!m.bytes || m.size != len) return {};
    auto b = m.bytes;
    std::string_view data((const char *)b, len);
    for (size_t i = data.find("ftyp", 12); i != data.npos; i = data.find("ftyp", i + 4)) {
        size_t start = i - 4, pos = start;
        if (len - start > 128u << 20 || len - start < 24) continue;
        bool media = false, index = false;
        for (int n = 0; n < 256 && pos + 8 <= len; ++n) {
            uint64_t size = Extra::be(b + pos);
            auto type = data.substr(pos + 4, 4);
            if (size == 1 && len - pos >= 16)
                size = (uint64_t(Extra::be(b + pos + 8)) << 32) | Extra::be(b + pos + 12);
            if (!size && type == "mdat") size = len - pos;
            if (size < 8 || size > len - pos) break;
            media |= type == "mdat";
            index |= type == "moov";
            pos += size;
            if (media && index && type != "moof") return {p, start, pos - start};
        }
    }
    return {};
}
