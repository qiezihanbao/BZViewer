#pragma once
#include <charconv>
#include <fstream>
#include "metafile.h"
namespace Extra {
struct Handle {
    HANDLE h{};
    Handle(HANDLE v = nullptr) : h(v) {}
    Handle(const Handle &) = delete;
    void close() {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
        h = nullptr;
    }
    ~Handle() { close(); }
};
// Only a file handle crosses the boundary: no image pathname in CLI expressions.
// Restrict inherited handles, output, execution time, memory and child processes.
inline bool run(const fs::path &exe, std::wstring args, const Job &j, std::vector<BYTE> &bytes) {
    if (j.cancelled()) return false;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle input(CreateFileW(j.path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, &sa,
                             OPEN_EXISTING, 0, nullptr));
    Handle null(CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0,
                            nullptr));
    Handle job(CreateJobObjectW(nullptr, nullptr)), rd, wr;
    if (!job.h || input.h == INVALID_HANDLE_VALUE || null.h == INVALID_HANDLE_VALUE ||
        !CreatePipe(&rd.h, &wr.h, &sa, 65536))
        return false;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_ACTIVE_PROCESS |
                                             JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                             JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limit.BasicLimitInformation.ActiveProcessLimit = 1;
    limit.ProcessMemoryLimit = 1536ull << 20;
    if (!SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &limit, sizeof(limit)))
        return false;
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = input.h;
    si.StartupInfo.hStdOutput = wr.h;
    si.StartupInfo.hStdError = null.h;
    std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
    auto dir = exe.parent_path();
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<BYTE> buf(size);
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buf.data());
    if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) return false;
    HANDLE allow[]{input.h, wr.h, null.h};
    PROCESS_INFORMATION pi{};
    bool ok = UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, allow,
                                        sizeof(allow), nullptr, nullptr) &&
              CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                             dir.c_str(), &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!ok) return false;
    Handle proc(pi.hProcess), thread(pi.hThread);
    wr.close();
    if (!AssignProcessToJobObject(job.h, proc.h) || ResumeThread(thread.h) == DWORD(-1)) {
        TerminateProcess(proc.h, 1);
        return false;
    }
    auto until = GetTickCount64() + 20000;
    for (;;) {
        if (j.cancelled() || GetTickCount64() > until) return false;
        DWORD available = 0, n = 0;
        if (!PeekNamedPipe(rd.h, nullptr, 0, nullptr, &available, nullptr)) break;
        if (!available) {
            if (WaitForSingleObject(proc.h, 2) == WAIT_OBJECT_0 &&
                !PeekNamedPipe(rd.h, nullptr, 0, nullptr, &available, nullptr))
                break;
            continue;
        }
        size_t pos = bytes.size();
        if (pos + available > (192u << 20)) return false;
        bytes.resize(pos + available);
        if (!ReadFile(rd.h, bytes.data() + pos, available, &n, nullptr)) return false;
        bytes.resize(pos + n);
    }
    DWORD code = 1;
    return WaitForSingleObject(proc.h, 1000) == WAIT_OBJECT_0 && GetExitCodeProcess(proc.h, &code) && !code &&
           !bytes.empty();
}
inline bool decodeWicMemory(IWICImagingFactory *factory, const Job &j, Frame &f, std::vector<BYTE> &bytes) {
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> codec;
    return factory && SUCCEEDED(factory->CreateStream(&stream)) &&
           SUCCEEDED(stream->InitializeFromMemory(bytes.data(), UINT(bytes.size()))) &&
           SUCCEEDED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                                      &codec)) &&
           wic(factory, j, f, codec.Get());
}
inline bool unpack(std::vector<BYTE> &bytes, Frame &f, const std::wstring &e, bool hdr) {
    size_t pos = 0;
    auto triple = [&](UINT &a, UINT &b, UINT &c) {
        for (auto *v : {&a, &b, &c}) {
            if (pos >= bytes.size()) return false;
            auto begin = (const char *)bytes.data();
            auto r = std::from_chars(begin + pos, begin + bytes.size(), *v);
            if (r.ec != std::errc{}) return false;
            pos = size_t(r.ptr - begin);
            if (v != &c && (pos >= bytes.size() || bytes[pos++] != ' ')) return false;
        }
        if (pos < bytes.size() && bytes[pos] == '\r') ++pos;
        return pos < bytes.size() && bytes[pos++] == '\n';
    };
    UINT count = 0;
    if (!triple(f.width, f.height, count) || !count || count > 500 || !f.width || !f.height ||
        uint64_t(f.width) * f.height > 250000000)
        return false;
    if (hdr && count != 1) return false;
    for (UINT i = 0; i < count; ++i) {
        UINT w, h, delay;
        if (!triple(w, h, delay) || !w || !h || w > 4096 || h > 4096 || (i && (w != f.w || h != f.h)))
            return false;
        f.w = f.fullW = w;
        f.h = f.fullH = h;
        if (count > 1) f.delays.push_back(std::clamp(delay * (e == L".gif" ? 10u : 1u), 20u, 60000u));
    }
    auto size = size_t(f.w) * f.h;
    if (bytes.size() - pos != size * count * (hdr ? 16 : 4)) return false;
    if (hdr) {
        f.linear.resize(size * 4);
        memcpy(f.linear.data(), bytes.data() + pos, size * 16);
        for (size_t i = 0; i < size; ++i) {
            auto v = f.linear.data() + 4 * i;
            v[3] = std::isfinite(v[3]) ? std::clamp(v[3], 0.f, 1.f) : 1.f;
            for (int k = 0; k < 3; ++k)
                v[k] = std::isfinite(v[k]) ? std::clamp(v[k], -12.f, 125.f) * v[3] : 0.f;
        }
        return true;
    }
    for (size_t i = pos; i < bytes.size(); i += 4)
        for (int k = 0; k < 3; ++k)
            bytes[i + k] = BYTE((bytes[i + k] * bytes[i + 3] + 127) / 255);
    f.bgra.assign(bytes.begin() + pos, bytes.begin() + pos + size * 4);
    if (count > 1) f.animation.assign(bytes.begin() + pos + size * 4, bytes.end());
    return true;
}
inline bool gainMap(const Job &j, Frame &f) {
    std::vector<BYTE> bytes;
    auto args = std::to_wstring(j.width) + L" " + std::to_wstring(j.height);
    return run(Formats::codecs() / L"bzuhdr.exe", args, j, bytes) && unpack(bytes, f, L".jpg", true);
}
inline bool render(IWICImagingFactory *factory, const Job &j, Frame &f, const std::wstring &e,
                   bool sequence) {
    if (e == L".emf" || e == L".wmf") return metafile(j, f);
    auto dir = Formats::codecs();
    std::vector<BYTE> bytes;
    if (e == L".eps" || e == L".ai") {
        auto gs = dir / L"gswin64c.exe";
        if (!fs::exists(gs)) {
            wchar_t root[MAX_PATH]{};
            if (GetEnvironmentVariableW(L"ProgramW6432", root, MAX_PATH)) {
                std::error_code ec;
                for (auto &d : fs::directory_iterator(fs::path(root) / L"gs", ec)) {
                    auto candidate = d.path() / L"bin/gswin64c.exe";
                    if (fs::is_regular_file(candidate, ec) && (!fs::exists(gs) || candidate > gs))
                        gs = candidate;
                }
            }
        }
        return run(gs,
                   L"-q -dSAFER -dBATCH -dNOPAUSE -dEPSCrop -dUseCropBox -dFirstPage=1 -dLastPage=1 "
                   L"-sDEVICE=pngalpha -r144 -dTextAlphaBits=4 -dGraphicsAlphaBits=4 -sstdout=%stderr "
                   L"-sOutputFile=%stdout -",
                   j, bytes) &&
               decodeWicMemory(factory, j, f, bytes);
    }
    std::wstring coder;
    if (Formats::has(Formats::raw, e))
        coder = L"DNG";
    else if (e == L".svg")
        coder = L"RSVG";
    else if (e == L".avifs")
        coder = L"avif";
    else if (Formats::has(L".tga .webp .avif .heic .heif .gif .svg .psb .psd .hdr .exr", e))
        coder = e.substr(1);
    else
        return false;
    bool hdr = e == L".hdr" || e == L".exr";
    std::wstring cmd = L"-limit thread 3 -limit memory 512MiB -limit map 512MiB -limit disk 1GiB -limit "
                       L"list-length 500 -limit time 18 -background none ";
    cmd += coder + L":-" + (sequence ? L" -coalesce " : L"[0] ");
    // Leave room for headers within the 192 MiB output budget (16 bytes per HDR pixel).
    UINT edge = hdr ? 3500u : 4096u;
    cmd += L"-auto-orient -print \"%w %h %n\\n\" -resize " + std::to_wstring(std::clamp(j.width, 1u, edge)) +
           L"x" + std::to_wstring(std::clamp(j.height, 1u, edge)) +
           L"> -format \"%w %h %T\\n\" -write info:- -alpha on ";
    cmd += hdr ? L"-set colorspace RGB -define quantum:format=floating-point -endian LSB -depth 32 RGBA:-"
               : L"-colorspace sRGB -depth 8 BGRA:-";
    if (!run(dir / L"magick.exe", cmd, j, bytes)) return false;
    return unpack(bytes, f, e, hdr);
}
} // namespace Extra
