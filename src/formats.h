#pragma once
#include <filesystem>
#include <string>
#include <string_view>
namespace Formats {
using namespace std::literals;
inline constexpr auto raw =
    L".raw .cr2 .cr3 .crw .nef .nrw .arw .sr2 .srf .srw .dng .raf .rw2 .orf .pef .ptx .rwl .3fr .dcr .kdc .erf .mef .mfw .mos .mrw .x3f .iiq .fff"sv;
inline constexpr auto common =
    L".jpg .jpeg .jpe .jfif .png .apng .bmp .gif .ico .tif .tiff .tga .heic .heif .avif .avifs .webp"sv;
inline constexpr auto pro = L".svg .psd .psb .eps .ai .emf .wmf .hdr .exr"sv;
inline std::wstring ext(const std::filesystem::path &p) {
    auto s = p.extension().wstring();
    for (auto &c : s)
        if (c >= L'A' && c <= L'Z') c += 32;
    return s;
}
inline bool has(std::wstring_view list, std::wstring_view s) {
    if (s.empty() || s.front() != L'.' || s.find(L' ') != s.npos) return false;
    for (auto i = list.find(s); i != list.npos; i = list.find(s, i + 1))
        if (i + s.size() == list.size() || list[i + s.size()] == L' ') return true;
    return false;
}
inline bool supported(const std::filesystem::path &p) {
    auto e = ext(p);
    return has(common, e) || has(raw, e) || has(pro, e);
}
inline std::wstring filter() {
    std::wstring f = L"图片";
    f += L'\0';
    for (auto list : {common, raw, pro}) {
        f += L'*';
        for (auto c : list)
            if (c == L' ')
                f += L";*";
            else
                f += c;
        f += L';';
    }
    f.back() = 0;
    f += L"所有文件\0*.*\0"sv;
    return f;
}
inline std::filesystem::path codecs() {
    wchar_t exe[32768]{};
    GetModuleFileNameW(nullptr, exe, 32768);
    return std::filesystem::path(exe).parent_path() / L"codecs";
}
} // namespace Formats
