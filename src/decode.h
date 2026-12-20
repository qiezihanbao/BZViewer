#pragma once
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>
#include <list>
#include <atomic>
#include <d3d11.h>
#include <immintrin.h>
#include <utility>

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
constexpr UINT ImageReady = WM_APP + 20;
constexpr UINT AlbumReady = WM_APP + 22;
struct View {
    float x0 = 0, y0 = 0, x1 = 1, y1 = 1;
    bool active = false;
    bool operator==(const View &) const = default;
};
struct Job {
    fs::path path;
    UINT width, height;
    unsigned id;
    View view{};
    bool background = false, parallel = true, gainMap = false;
    const std::atomic<unsigned> *current{};
    bool cancelled() const { return current && current->load(std::memory_order_relaxed) != id; }
};
struct Frame {
    UINT width{}, height{}, w{}, h{};
    std::vector<BYTE> bgra, icc;
    std::vector<float> linear;
    std::vector<UINT> delays;
    std::vector<BYTE> animation;
    UINT x{}, y{}, fullW{}, fullH{};
    bool turbo = false, previewOnly = false, hasGainMap = false;
    int parts = 1;
    ComPtr<IDXGISurface> texture;
    size_t cost() const { return size_t(w) * h * 4 + icc.size(); }
};

#include "jpeg.h"
#include "formats.h"
inline WICBitmapTransformOptions orientation(IWICBitmapFrameDecode *frame) {
    ComPtr<IWICMetadataQueryReader> reader;
    if (SUCCEEDED(frame->GetMetadataQueryReader(&reader))) {
        for (auto key : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"}) {
            PROPVARIANT prop{};
            reader->GetMetadataByName(key, &prop);
            auto tag = prop.vt == VT_UI2 ? prop.uiVal : 0;
            PropVariantClear(&prop);
            // WIC rotates before flipping.
            constexpr int transforms[]{0, 0, 8, 2, 16, 9, 1, 17, 3};
            if (tag >= 1 && tag <= 8) return WICBitmapTransformOptions(transforms[tag]);
        }
    }
    return WICBitmapTransformRotate0;
}

inline bool wic(IWICImagingFactory *factory, const Job &job, Frame &out,
                IWICBitmapDecoder *memory = nullptr) {
    ComPtr<IWICBitmapDecoder> codec = memory;
    ComPtr<IWICBitmapFrameDecode> frame;
    if ((!memory && FAILED(factory->CreateDecoderFromFilename(job.path.c_str(), nullptr, GENERIC_READ,
                                                              WICDecodeMetadataCacheOnDemand, &codec))) ||
        FAILED(codec->GetFrame(0, &frame)))
        return false;
    GUID type{};
    UINT frames = 0;
    if (SUCCEEDED(codec->GetContainerFormat(&type)) && type == GUID_ContainerFormatIco &&
        SUCCEEDED(codec->GetFrameCount(&frames))) {
        UINT best = 0;
        for (UINT i = 0; i < std::min(frames, 256u); ++i) {
            ComPtr<IWICBitmapFrameDecode> icon;
            UINT a, b;
            if (SUCCEEDED(codec->GetFrame(i, &icon)) && SUCCEEDED(icon->GetSize(&a, &b)) && a * b > best) {
                frame = icon;
                best = a * b;
            }
        }
    }
    UINT w, h;
    if (FAILED(frame->GetSize(&w, &h)) || !w || !h || uint64_t(w) * h > 250000000) return false;
    UINT count = 0;
    if (SUCCEEDED(frame->GetColorContexts(0, nullptr, &count)) && count == 1) {
        ComPtr<IWICColorContext> ctx;
        if (SUCCEEDED(factory->CreateColorContext(&ctx))) {
            auto raw = ctx.Get();
            UINT len = 0;
            if (SUCCEEDED(frame->GetColorContexts(1, &raw, &count)) &&
                SUCCEEDED(ctx->GetProfileBytes(0, nullptr, &len)) && len && len <= 4194304) {
                out.icc.resize(len);
                if (FAILED(ctx->GetProfileBytes(len, out.icc.data(), &len))) out.icc.clear();
            }
        }
    }
    const auto rotate = orientation(frame.Get());
    const bool swap = (rotate & 1) != 0;
    out.width = swap ? h : w;
    out.height = swap ? w : h;
    // Bound the upload, even if the user asks for a very large zoom.
    const double scale = std::min({1., double(job.width) / out.width, double(job.height) / out.height,
                                   8192. / std::max(w, h), std::sqrt(24000000. / w / h)});
    ComPtr<IWICBitmapSource> source = frame;
    if (scale < 1) {
        ComPtr<IWICBitmapScaler> scaler;
        if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(source.Get(), std::max(1u, UINT(std::round(w * scale))),
                                      std::max(1u, UINT(std::round(h * scale))),
                                      WICBitmapInterpolationModeFant)))
            return false;
        source = scaler;
    }
    // Flipping a lazy JPEG scaler can re-decode the entire source for each column.
    // Materialize only the scaled image, in a single sequential pass, before rotation.
    if (rotate) {
        ComPtr<IWICBitmap> raster;
        if (FAILED(factory->CreateBitmapFromSource(source.Get(), WICBitmapCacheOnLoad, &raster)))
            return false;
        source = raster;
        ComPtr<IWICBitmapFlipRotator> flip;
        if (FAILED(factory->CreateBitmapFlipRotator(&flip)) || FAILED(flip->Initialize(source.Get(), rotate)))
            return false;
        source = flip;
    }
    ComPtr<IWICFormatConverter> pixels;
    if (FAILED(factory->CreateFormatConverter(&pixels)) ||
        FAILED(pixels->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                  nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(pixels->GetSize(&out.w, &out.h)) || !out.w || !out.h || out.w > 8192 || out.h > 8192)
        return false;
    out.bgra.resize(size_t(out.w) * out.h * 4);
    out.fullW = out.w;
    out.fullH = out.h;
    if (out.bgra.size() <= 8388608)
        return SUCCEEDED(pixels->CopyPixels(nullptr, 4 * out.w, UINT(out.bgra.size()), out.bgra.data()));
    for (UINT y = 0; y < out.h; y += 128) {
        if (job.cancelled()) return false;
        UINT rows = std::min(128u, out.h - y);
        WICRect band{0, int(y), int(out.w), int(rows)};
        if (FAILED(pixels->CopyPixels(&band, out.w * 4, rows * out.w * 4,
                                      out.bgra.data() + size_t(y) * out.w * 4)))
            return false;
    }
    return true;
}

#include "extra.h"
#include "motion.h"
#include "clip.h"
// A bounded pool reuses pixel buffers for the next decode, not for initial empty windows.
struct Pool {
    std::mutex guard;
    std::vector<BYTE> spare;
    void get(Frame &f) {
        std::lock_guard g(guard);
        spare.swap(f.bgra);
    }
    void put(Frame &f) {
        if (f.bgra.capacity() > (8u << 20)) return;
        std::lock_guard g(guard);
        f.bgra.clear();
        if (spare.capacity() < f.bgra.capacity()) spare.swap(f.bgra);
    }
};
struct Key {
    fs::path path;
    UINT width, height;
    View region;
    uint64_t bytes = 0, time = 0, changeTime = 0;
    bool operator==(const Key &) const = default;
    explicit Key(const Job &j) : path(j.path), width(j.width), height(j.height), region(j.view) {
        WIN32_FILE_ATTRIBUTE_DATA data;
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
            time = (uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
            bytes = (uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
            // NTFS change time also changes when an editor restores the original last-write timestamp.
            Extra::Handle file(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                           OPEN_EXISTING, 0, nullptr));
            FILE_BASIC_INFO basic{};
            if (file.h != INVALID_HANDLE_VALUE &&
                GetFileInformationByHandleEx(file.h, FileBasicInfo, &basic, sizeof basic))
                changeTime = basic.ChangeTime.QuadPart;
        }
    }
};
#include "disk.h"
struct Level {
    using Entry = std::pair<Key, std::shared_ptr<Frame>>;
    size_t budget, used = 0;
    std::list<Entry> entries;
    explicit Level(size_t limit) : budget(limit) {}
    auto find(const Key &key) {
        return std::find_if(entries.begin(), entries.end(), [&](auto &e) { return e.first == key; });
    }
    std::shared_ptr<Frame> get(const Key &key) {
        auto it = find(key);
        if (it == entries.end()) return {};
        entries.splice(entries.begin(), entries, it);
        return entries.front().second;
    }
    void insert(const Key &key, const std::shared_ptr<Frame> &f) {
        if (!key.bytes || f->cost() > budget || find(key) != entries.end()) return;
        entries.emplace_front(key, f);
        used += f->cost();
        while (used > budget || entries.size() > 12) {
            used -= entries.back().second->cost();
            entries.pop_back();
        }
    }
    void purge() {
        entries.clear();
        used = 0;
    }
};

// Upload only on the thread-safe D3D device. D2D and immediate-context access stay on the UI thread.
inline bool upload(ID3D11Device *device, Frame &f) {
    if (!device || f.bgra.empty()) return false;
    D3D11_TEXTURE2D_DESC spec{};
    spec.Width = f.w;
    spec.Height = f.h;
    spec.MipLevels = 1;
    spec.ArraySize = 1;
    spec.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    spec.SampleDesc.Count = 1;
    spec.Usage = D3D11_USAGE_DEFAULT;
    spec.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA pixels{f.bgra.data(), f.w * 4, 0};
    ComPtr<ID3D11Texture2D> texture;
    return SUCCEEDED(device->CreateTexture2D(&spec, &pixels, &texture)) && SUCCEEDED(texture.As(&f.texture));
}
struct Result {
    unsigned id;
    std::shared_ptr<Frame> frame;
    LiveClip clip;
    uint64_t bytes, time;
    DWORD error;
};
class Loader {
    std::mutex lock;
    std::condition_variable wake;
    HWND target{};
    bool stop{};
    std::optional<Job> pending, ahead;
    std::optional<Result> ready;
    std::thread worker, helper;
    ComPtr<ID3D11Device> device;
    Level preview{20 << 20}, detail{16 << 20};
    Pool pool;
    std::atomic<unsigned> latest{};
    unsigned deviceEpoch = 0;
    void run(bool background) {
        if (background) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const auto hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ComPtr<IWICImagingFactory> factory;
        if (SUCCEEDED(hr))
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
        auto &slot = background ? ahead : pending;
        std::unique_lock guard(lock);
        for (;;) {
            wake.wait(guard, [&] { return stop || slot; });
            if (stop) break;
            Job job = std::move(*slot);
            job.current = &latest;
            slot.reset();
            auto gpu = device;
            unsigned epoch = deviceEpoch;
            guard.unlock();
            Key key(job);
            auto &level = job.view.active ? detail : preview;
            guard.lock();
            auto f = job.gainMap ? nullptr : level.get(key);
            guard.unlock();
            bool hit = bool(f);
            try {
                if (!f) {
                    f = std::make_shared<Frame>();
                    if (gpu && !job.view.active && !job.gainMap) pool.get(*f);
                    const bool disk = !job.gainMap && Disk::enabled() && !job.view.active && key.bytes;
                    bool cached = disk && Disk::load(key, *f);
                    if (!cached) {
                        if (job.gainMap) {
                            if (!Extra::gainMap(job, *f)) f.reset();
                        } else if (!jpeg(job, *f)) {
                            auto scratch = std::move(f->bgra);
                            *f = Frame{};
                            if (scratch.capacity() <= 8388608)
                                f->bgra = std::move(scratch);
                            else
                                std::vector<BYTE>().swap(scratch);
                            if (job.cancelled() || !decodeOther(factory.Get(), job, *f)) f.reset();
                        }
                        if (f && disk && !job.cancelled()) Disk::save(key, *f);
                    }
                    if (f && !job.cancelled() && f->delays.empty() && upload(gpu.Get(), *f)) {
                        if (!job.view.active) pool.put(*f);
                        std::vector<BYTE>().swap(f->bgra);
                    }
                }
            } catch (...) {
                f.reset();
            }
            DWORD error = 0;
            if (!f && !background && !job.cancelled()) {
                WIN32_FILE_ATTRIBUTE_DATA attr{};
                if (!GetFileAttributesExW(job.path.c_str(), GetFileExInfoStandard, &attr))
                    error = GetLastError();
                else {
                    HANDLE check = CreateFileW(job.path.c_str(), GENERIC_READ,
                                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                               nullptr, OPEN_EXISTING, 0, nullptr);
                    if (check == INVALID_HANDLE_VALUE)
                        error = GetLastError();
                    else
                        CloseHandle(check);
                }
            }
            LiveClip clip;
            if (f && !job.cancelled() && !background && !job.view.active && f->delays.empty()) {
                try {
                    clip = findLive(job.path);
                } catch (...) {
                }
            }
            guard.lock();
            if (stop || epoch != deviceEpoch || job.cancelled()) continue;
            if (concurrency() == 1) {
                preview.purge();
                detail.purge();
            } else if (f && !hit && gpu && f->texture)
                level.insert(key, f);
            if (!background) {
                ready = Result{job.id, f, std::move(clip), key.bytes, key.time, error};
                if (target) PostMessageW(target, ImageReady, 0, 0);
            }
        }
        guard.unlock();
        factory.Reset();
        if (SUCCEEDED(hr)) CoUninitialize();
    }

  public:
    void attach(HWND hwnd) {
        std::lock_guard guard(lock);
        target = hwnd;
    }
    void bind(ID3D11Device *gpu) {
        std::lock_guard guard(lock);
        if (device && device.Get() != gpu) {
            ++deviceEpoch;
            preview.purge();
            detail.purge();
            ready.reset();
        }
        device = gpu;
    }
    void submit(Job job) {
        std::lock_guard guard(lock);
        if (job.background) {
            if (concurrency() == 1) return;
            if (!helper.joinable()) helper = std::thread(&Loader::run, this, true);
            ahead = std::move(job);
        } else {
            if (!worker.joinable()) worker = std::thread(&Loader::run, this, false);
            latest = job.id;
            ready.reset();
            ahead.reset();
            pending = std::move(job);
        }
        wake.notify_all();
    }
    std::optional<Result> take() {
        std::lock_guard guard(lock);
        return std::exchange(ready, std::nullopt);
    }
    ~Loader() {
        {
            std::lock_guard guard(lock);
            stop = true;
            ++latest;
            wake.notify_all();
        }
        if (worker.joinable()) worker.join();
        if (helper.joinable()) helper.join();
    }
};
