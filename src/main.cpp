#include "host.h"
#include "resource.h"
#include "theme.h"
#include "setup.h"
#include "decode.h"
#include "album.h"
#include "folder_watch.h"
#include "layer.h"
#include "orientation.h"
#include "hdr.h"
#include "player.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <d2d1_1.h>
#include <dwrite_3.h>
#include <dwmapi.h>
#include <psapi.h>
#include <cstdio>
#include <string>

using namespace D2D1;
using std::wstring;
constexpr UINT AfterPresent = WM_APP + 21;
constexpr UINT_PTR Measure = 1234, Refine = 1235, Playback = 1236;
constexpr float Bar = 76;
static long long tick() {
    LARGE_INTEGER v;
    QueryPerformanceCounter(&v);
    return v.QuadPart;
}

#include "startup.h"
#include <shlobj.h>
#include "commands.h"
using namespace UI;

struct Viewer {
    Startup startup;
    HWND hwnd{};
    Loader loader;
    fs::path path;
    unsigned generation{};
    bool pending = false, failed = false, drag = false, fit = true;
    float dpi = 1, w = 1040, h = 700, zoom = 1, dx = 0, dy = 0, lastX = 0, lastY = 0;
    int hover = -1;
    UINT width{}, height{}, texW{}, texH{};
    ID2D1DeviceContext *dc{};
    Layer base, detail;
    bool trace = false, asyncUpload = false;
    bool bitmap = false, turbo = false, hidden = false, full = false;
    RECT oldRect{};
    LONG_PTR oldStyle{};
    Album album;
    FolderWatch watch;
    static constexpr UINT_PTR RefreshFolder = 1243, StartAlbum = 1244;
    fs::path renamedFrom, renamedTo;
    bool currentWritten{}, waitingForWatch{}, waitingForImage{};
    void startAlbum() {
        KillTimer(hwnd, StartAlbum);
        waitingForWatch = false;
        album.begin(hwnd, path, prefs.order);
    }
    void cross(int dir) {
        // An interrupted refresh must run again if crossing finds no destination.
        if (album.updating()) SetTimer(hwnd, RefreshFolder, 200, nullptr);
        album.requestCross(hwnd, path, dir, prefs.order);
    }
    void dirtyFolder() {
        if (path.empty()) return;
        if (panel || drag || mapDrag || pending || !album.refresh(hwnd)) {
            SetTimer(hwnd, RefreshFolder, 200, nullptr);
            return;
        }
        renamedFrom = renamedTo = path;
        currentWritten = watch.follow(renamedTo);
    }
    LiveClip clip;
    Live::Player player;
    std::shared_ptr<Frame> animation;
    size_t index{};
    bool paused{}, playError{}, hdr{}, floating{}, previewOnly{}, gainActive{}, gainTried{}, gainCandidate{};
    bool darkMode = Theme::systemDark();
    HMONITOR lastMonitor{};
    const Theme::Palette &th() const { return Theme::palette(darkMode); }
    void syncTheme() {
        bool next = Theme::systemDark();
        if (next == darkMode) return;
        darkMode = next;
        bz_set_dark(darkMode);
        bz_request();
    }
    void stopMedia() {
        KillTimer(hwnd, Playback);
        player.stop();
        clip = {};
        animation.reset();
        index = 0;
        paused = playError = false;
    }
    void toggleMedia() {
        if (animation) {
            paused = !paused;
            if (paused)
                KillTimer(hwnd, Playback);
            else
                SetTimer(hwnd, Playback, animation->delays[index], nullptr);
        } else if (clip) {
            if (player.playing()) {
                player.stop();
                KillTimer(hwnd, Playback);
            } else {
                playError = !player.start(clip, w * dpi, area() * dpi);
                if (!playError) SetTimer(hwnd, Playback, 80, nullptr);
            }
        }
        bz_request();
    }
    void mediaTick() {
        if (player.playing()) {
            int state = player.status->load();
            if (state < 0 || state == 2) {
                playError = state < 0;
                player.stop();
                KillTimer(hwnd, Playback);
                bz_request();
            } else if (trace)
                bz_request();
        } else if (animation && !paused && !IsIconic(hwnd)) {
            auto &f = *animation;
            setFrame((index + 1) % f.delays.size());
        }
    }
    void setFrame(size_t frame) {
        auto &f = *animation;
        index = frame;
        auto pixels = index ? f.animation.data() + (index - 1) * size_t(f.w) * f.h * 4 : f.bgra.data();
        base.levels.clear();
        if (FAILED(base.image->CopyFromMemory(nullptr, pixels, 4 * f.w))) {
            KillTimer(hwnd, Playback);
            paused = true;
        } else if (!paused)
            SetTimer(hwnd, Playback, f.delays[index], nullptr);
        bz_request();
    }
    ColorF uiColor(UINT rgb, float alpha = 1.f) const {
        ColorF c(rgb);
        c.a = alpha;
        if (hdr) {
            auto lin = [](float x) {
                return x < .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f);
            };
            c.r = lin(c.r);
            c.g = lin(c.g);
            c.b = lin(c.b);
        }
        return c;
    }

    void bind() {
        if (auto ctx = static_cast<ID2D1DeviceContext *>(bz_context())) {
            auto device = graphicsDevice(ctx);
            loader.bind(device.Get());
            loaderBound = true;
        }
    }
    ComPtr<ID2D1SolidColorBrush> ink;
    ComPtr<IDWriteTextFormat> caption, captionMedium, body, bodyMedium, title, titleSmall, icons, iconsSmall;
    bool bench = false, notified = false, loaderBound = false;
    long long initTicks = 0, submitted = 0, shown = 0, flushed = 0;
    unsigned frames = 0;

    float area() const { return std::max(1.f, h - (hidden ? 0 : Bar)); }
#include "view.inc"
    float fitted() const { return std::min({w * dpi / viewWidth(), area() * dpi / viewHeight(), 1.f}); }
    void reset() {
        fit = true;
        readMode = false;
        dx = dy = 0;
        if (bitmap) {
            zoom = fitted();
            if (pending) {
                ++generation;
                pending = false;
            }
        }
        bz_request();
    }
    void request(UINT x, UINT y, View view = {}) {
        pending = true;
        loader.submit({path, x, y, ++generation, view, false, true, gainActive});
    }
    void open(fs::path file, bool restartWatch = false) {
        if (restartWatch || file.empty() || file.parent_path() != path.parent_path()) {
            KillTimer(hwnd, RefreshFolder);
            KillTimer(hwnd, StartAlbum);
            waitingForWatch = false;
            watch.set(nullptr, {});
        }
        dismiss();
        hover = None;
        notice.clear();
        loading = false;
        cancelClick();
        drag = mapDrag = false;
        if (GetCapture() == hwnd) ReleaseCapture();
        SetTimer(hwnd, Loading, 150, nullptr);
        stopMedia();
        if (hdr) HDR::configure(bz_active(), false);
        hdr = floating = gainActive = gainTried = gainCandidate = false;
        KillTimer(hwnd, Refine);
        if (path != file) {
            orientation = {};
            waitingForImage = false;
        }
        path = std::move(file);
        if (!path.empty()) {
            std::error_code ec;
            auto absolute = fs::absolute(path, ec);
            if (!ec) path = std::move(absolute);
        }
        fileBytes = modified = 0;
        base = {};
        detail = {};
        bitmap = false;
        turbo = false;
        failed = false;
        width = height = texW = texH = 0;
        reset();
        if (path.empty()) {
            ++generation; // Discard any in-flight image or detail result.
            pending = false;
            KillTimer(hwnd, Loading);
            SetWindowTextW(hwnd, L"BZViewer");
            return;
        }
        SetWindowTextW(hwnd, (path.filename().wstring() + L"   —   BZViewer").c_str());
        request(std::max(1u, UINT((orientation.swap ? area() : w) * dpi)),
                std::max(1u, UINT((orientation.swap ? w : area()) * dpi)));
    }
    void accept() {
        auto result = loader.take();
        if (!result || result->id != generation) return;
        pending = false;
        KillTimer(hwnd, Loading);
        loading = false;
        if (!bitmap) {
            if (result->frame) waitingForImage = false;
            fileBytes = result->bytes;
            if (result->time || !result->error) modified = result->time;
            album.anchor(path, modified);
        }
        if (!result->frame && bitmap && !gainCandidate) hint(L"细节加载失败，仍显示预览");
        switch (result->error) {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            problem = L"文件已移动或不存在";
            break;
        case ERROR_ACCESS_DENIED:
            problem = L"没有读取权限";
            break;
        case ERROR_SHARING_VIOLATION:
            problem = L"文件正在被其他程序占用";
            break;
        default:
            problem = L"无法读取图片数据，请检查格式或解码组件";
        }
        Layer next;
        const bool gainUpgrade = result->frame && gainCandidate && !result->frame->linear.empty();
        if (gainUpgrade && (!HDR::enabled(hwnd) || !HDR::configure(bz_active(), true))) return;
        if (result->frame && !result->frame->linear.empty()) {
            floating = true;
            bool useHDR = gainUpgrade || (HDR::enabled(hwnd) && HDR::configure(bz_active(), true));
            if (hdr && !useHDR) HDR::configure(bz_active(), false);
            hdr = useHDR;
            if (!hdr) HDR::toneMap(*result->frame);
        }
        if (bz_context() && result->frame &&
            next.build(static_cast<ID2D1DeviceContext *>(bz_context()), *result->frame)) {
            const auto &f = *result->frame;
            // No second pixel buffer while idle. Keep only the profile for a possible handoff.
            if (startup.hybrid && next.color) next.profile = f.icc;
            asyncUpload = bool(f.texture);
            if (f.fullW != f.w || f.fullH != f.h) {
                detail = std::move(next);
            } else {
                stopMedia();
                clip = std::move(result->clip);
                if (f.delays.size() > 1) {
                    animation = result->frame;
                    paused = !prefs.opt[AutoPlay];
                    if (!paused) SetTimer(hwnd, Playback, f.delays[0], nullptr);
                }
                base = std::move(next);
                detail = {};
                bitmap = true;
                turbo = f.turbo;
                previewOnly = f.previewOnly;
                width = f.width;
                height = f.height;
                texW = f.w;
                texH = f.h;
                if (fit) zoom = fitted();
                gainCandidate = f.hasGainMap || gainUpgrade;
                gainActive = gainUpgrade;
                if (floating || gainCandidate)
                    lastMonitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                if (f.hasGainMap && !gainTried && HDR::enabled(hwnd)) {
                    // Keep the fast base JPEG visible until the gain-map decoder succeeds.
                    gainTried = true;
                    pending = true;
                    loader.submit({path, texW, texH, ++generation, {}, false, true, true});
                }
            }
        } else if (gainUpgrade && !gainActive) {
            HDR::configure(bz_active(), false);
            hdr = floating = false;
        }
        if (!loaderBound) bind();
        failed = !bitmap;
        bz_request();
    }
    void refine() {
        KillTimer(hwnd, Refine);
        if (!bitmap || animation || player.playing()) return;
        if (fit) {
            detail = {};
            zoom = fitted();
            if (width * zoom > texW + 1 || height * zoom > texH + 1 || width * zoom < texW * .55f)
                request(std::max(1u, UINT((orientation.swap ? area() : w) * dpi)),
                        std::max(1u, UINT((orientation.swap ? w : area()) * dpi)));
            bz_request();
            return;
        }
        const float scale = std::min(zoom, 1.f);
        if (width * scale <= texW + 1 && height * scale <= texH + 1) {
            detail = {};
            bz_request();
            return;
        }
        View v{};
        if (turbo) {
            float a = viewWidth() * zoom / dpi, b = viewHeight() * zoom / dpi;
            v = {.5f - (w / 2 + dx) / a, .5f - (area() / 2 + dy) / b, .5f + (w / 2 - dx) / a,
                 .5f + (area() / 2 - dy) / b, true};
            v = orientation.source(v);
            if (v.x1 <= 0 || v.y1 <= 0 || v.x0 >= 1 || v.y0 >= 1) return;
            if (detail.image && detail.totalW + 1 >= width * scale &&
                std::max(0.f, v.x0) * detail.totalW >= detail.x &&
                std::max(0.f, v.y0) * detail.totalH >= detail.y &&
                std::min(1.f, v.x1) * detail.totalW <= detail.x + detail.w &&
                std::min(1.f, v.y1) * detail.totalH <= detail.y + detail.h)
                return;
        }
        request(UINT(std::ceil(width * scale)), UINT(std::ceil(height * scale)), v);
    }
    void scaleAt(float z, float x, float y) {
        if (!bitmap) return;
        z = std::clamp(z, std::min(.01f, fitted()), 32.f);
        if (z == zoom) return;
        if (player.playing()) toggleMedia();
        startup.launch(hwnd, bench || trace);
        fit = readMode = false;
        if (pending) {
            ++generation;
            pending = false;
        }
        dx = (dx - x + w / 2) * z / zoom + x - w / 2;
        dy = (dy - y + area() / 2) * z / zoom + y - area() / 2;
        zoom = z;
        clampPan();
        if (hidden && prefs.opt[Hint]) hint(percent() + L"%");
        SetTimer(hwnd, Refine, 120, nullptr);
        bz_request();
    }
    void choose() {
        wchar_t name[32768]{};
        OPENFILENAMEW ofn{sizeof(ofn)};
        ofn.hwndOwner = hwnd;
        ofn.lpstrFile = name;
        ofn.nMaxFile = 32768;
        const auto filter = Formats::filter();
        ofn.lpstrFilter = filter.c_str();
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (GetOpenFileNameW(&ofn)) {
            album.invalidate();
            open(name);
        }
    }
    void beginNavigation() {
        if (album.state == Album::State::Idle && !waitingForWatch && !path.empty())
            watch.set(hwnd, path.parent_path());
        startAlbum();
    }
    void step(int dir) {
        if (dir) {
            beginNavigation();
        } else {
            bool refresh = album.updating(), existed = album.containsCurrent();
            if (!album.accept(path, modified)) return;
            if (waitingForImage && album.state == Album::State::Ready) {
                waitingForImage = false;
                open(album.containsCurrent() ? path : album.neighbor());
                return;
            }
            if (refresh) {
                if (path == renamedFrom && path != renamedTo &&
                    (!album.containsCurrent() || !_wcsicmp(path.c_str(), renamedTo.c_str()))) {
                    album.anchor(renamedTo, modified);
                    if (album.containsCurrent()) {
                        path = renamedTo;
                        SetWindowTextW(hwnd, (path.filename().wstring() + L"   —   BZViewer").c_str());
                        if (pending || failed) {
                            open(path);
                            return;
                        }
                    } else
                        album.anchor(path, modified);
                }
                if (existed && album.state == Album::State::Empty) {
                    waitingForImage = true;
                    stopMedia();
                    KillTimer(hwnd, Refine);
                    KillTimer(hwnd, Loading);
                    ++generation;
                    base = {};
                    detail = {};
                    bitmap = pending = loading = false;
                    failed = true;
                    fileBytes = modified = 0;
                    orientation = {};
                    SetWindowTextW(hwnd, L"等待新图片   —   BZViewer");
                    bz_request();
                    return;
                }
                if (existed) {
                    auto next = album.neighbor();
                    if (!next.empty()) {
                        album.anchor(next, 0);
                        open(next);
                        hint(L"原文件已移走，已切换到相邻图片");
                        return;
                    }
                }
                if (album.containsCurrent() &&
                    (((path == renamedFrom || path == renamedTo) && currentWritten) ||
                     (!pending && (album.changed(modified, fileBytes) || (!existed && failed))))) {
                    open(path);
                    return;
                }
                bz_request();
                return;
            }
        }
        bz_request();
        bool across = bool(prefs.opt[AcrossFolders]);
        if (across && abs(dir) == 1 && album.atBoundary(dir)) {
            cross(dir);
            return;
        }
        int overflow = 0;
        auto [target, ahead] = album.move(dir, across ? false : bool(prefs.opt[Loop]), &overflow);
        if (across && overflow) {
            cross(overflow);
            return;
        }
        if (target.empty()) return;
        open(target);
        if (!ahead.empty()) loader.submit({ahead, UINT(w * dpi), UINT(area() * dpi), generation, {}, true});
    }
    void toggleFull() {
        full = !full;
        if (full) priorHidden = hidden;
        hidden = full || priorHidden;
        focus = None;
        if (full) {
            oldStyle = GetWindowLongPtrW(hwnd, GWL_STYLE);
            GetWindowRect(hwnd, &oldRect);
            MONITORINFO mi{sizeof(mi)};
            GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
            auto r = mi.rcMonitor;
            SetWindowLongPtrW(hwnd, GWL_STYLE, oldStyle & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED);
        } else {
            SetWindowLongPtrW(hwnd, GWL_STYLE, oldStyle);
            SetWindowPos(hwnd, nullptr, oldRect.left, oldRect.top, oldRect.right - oldRect.left,
                         oldRect.bottom - oldRect.top, SWP_FRAMECHANGED | SWP_NOZORDER);
        }
        SetTimer(hwnd, Refine, 120, nullptr);
        bz_request();
    }
#include "controls.inc"
#include "panels.inc"
    static const wchar_t *pickFont(IDWriteFactory3 *factory, const wchar_t *preferred, const wchar_t *fallback) {
        ComPtr<IDWriteFontCollection> col;
        if (SUCCEEDED(factory->GetSystemFontCollection(col.GetAddressOf())) && col) {
            UINT32 idx = 0;
            BOOL exists = FALSE;
            if (SUCCEEDED(col->FindFamilyName(preferred, &idx, &exists)) && exists) return preferred;
        }
        return fallback;
    }
    void font(ComPtr<IDWriteTextFormat> &format, const wchar_t *family, float size,
              DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL) {
        auto factory = static_cast<IDWriteFactory3 *>(bz_text());
        if (SUCCEEDED(factory->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN",
                                                format.ReleaseAndGetAddressOf()))) {
            format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    void text(const wstring &str, IDWriteTextFormat *style, float x, float y, float span, UINT color,
              float alpha = 1.f) {
        if (!style) return;
        ink->SetColor(uiColor(color, alpha));
        dc->DrawText(str.c_str(), UINT(str.size()), style, RectF(x - span / 2, y - 22, x + span / 2, y + 22),
                     ink.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    void textRect(const wstring &str, IDWriteTextFormat *style, float left, float top, float right,
                  float bottom, UINT color, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
                  float alpha = 1.f) {
        if (!style) return;
        auto prev = style->GetTextAlignment();
        style->SetTextAlignment(align);
        ink->SetColor(uiColor(color, alpha));
        dc->DrawText(str.c_str(), UINT(str.size()), style, RectF(left, top, right, bottom), ink.Get(),
                     D2D1_DRAW_TEXT_OPTIONS_CLIP);
        style->SetTextAlignment(prev);
    }
    void pill(float x, float y, float span, float heightPx, float radius, UINT color, float alpha = 1.f) {
        ink->SetColor(uiColor(color, alpha));
        dc->FillRoundedRectangle(
            RoundedRect(RectF(x - span / 2, y - heightPx / 2, x + span / 2, y + heightPx / 2), radius,
                        radius),
            ink.Get());
    }
    void shadowPill(float x, float y, float span, float heightPx, float radius, float strength = 1.f) {
        auto &t = th();
        float alpha = t.shadowAlpha * strength;
        if (t.dark) {
            pill(x, y + 6.5f, span + 12, heightPx + 12, radius + 6, t.shadow, alpha * 0.22f);
            pill(x, y + 3.8f, span + 6, heightPx + 6, radius + 3, t.shadow, alpha * 0.34f);
            pill(x, y + 1.8f, span + 2.5f, heightPx + 2.5f, radius + 1.2f, t.shadow, alpha * 0.44f);
            pill(x, y + 0.8f, span + 0.8f, heightPx + 0.8f, radius + 0.4f, t.shadow, alpha * 0.48f);
        } else {
            pill(x, y + 5.5f, span + 10, heightPx + 10, radius + 5, t.shadow, alpha * 0.20f);
            pill(x, y + 3.0f, span + 5, heightPx + 5, radius + 2.5f, t.shadow, alpha * 0.32f);
            pill(x, y + 1.4f, span + 2, heightPx + 2, radius + 1, t.shadow, alpha * 0.42f);
            pill(x, y + 0.6f, span + 0.6f, heightPx + 0.6f, radius + 0.3f, t.shadow, alpha * 0.45f);
        }
    }
    void surfaceCard(float x, float y, float span, float heightPx, float radius, float shadowStrength = 1.f,
                     bool rim = true) {
        auto &t = th();
        shadowPill(x, y, span, heightPx, radius, shadowStrength);
        pill(x, y, span, heightPx, radius, t.surface);
        outline(x, y, span, heightPx, radius, t.border, 1.f);
        if (rim && t.dark) {
            float top = y - heightPx / 2 + 1.0f;
            float inset = std::max(radius + 2.f, 10.f);
            if (span > inset * 2.f)
                line(x - span / 2 + inset, top, x + span / 2 - inset, top, t.rim, 1.f, t.rimAlpha);
        }
    }
    void line(float x, float y, float x1, float y1, UINT rgb, float weight = 1, float alpha = 1.f) {
        ink->SetColor(uiColor(rgb, alpha));
        dc->DrawLine(Point2F(x, y), Point2F(x1, y1), ink.Get(), weight);
    }
    void outline(float x, float y, float a, float b, float r, UINT rgb, float stroke = 1, float alpha = 1.f) {
        ink->SetColor(uiColor(rgb, alpha));
        dc->DrawRoundedRectangle(RoundedRect(RectF(x - a / 2, y - b / 2, x + a / 2, y + b / 2), r, r),
                                 ink.Get(), stroke);
    }
    void empty() {
        auto &t = th();
        const float x = w / 2, y = h / 2;
        auto aw = std::min(w - 80, 560.f), ah = std::min(h - 44, 348.f);
        if (pending) {
            if (loading) text(L"正在加载…", body.Get(), x, y, w, t.textSecondary);
            return;
        }
        surfaceCard(x, y, aw, ah, 24, 1.0f);
        // Subtle architectural viewfinder crop marks in neutral monochrome
        float mark = 12.f, inset = 26.f;
        for (float s : {-1.f, 1.f})
            for (float v : {-1.f, 1.f}) {
                float a = x + s * (aw / 2 - inset), b = y + v * (ah / 2 - inset);
                line(a, b, a - s * mark, b, t.textMuted, 1.25f, t.dark ? 0.55f : 0.65f);
                line(a, b, a, b - v * mark, t.textMuted, 1.25f, t.dark ? 0.55f : 0.65f);
            }
        // Monochrome stacked gallery-print emblem (macOS minimalist style)
        float iy = y - 78.f;
        auto rotate = [&](float angle) { dc->SetTransform(Matrix3x2F::Rotation(angle, Point2F(x, iy))); };
        rotate(-11.f);
        pill(x - 10, iy - 1, 66, 50, 9, t.dark ? 0x2F2F35 : 0xD8D8DE);
        outline(x - 10, iy - 1, 66, 50, 9, t.dark ? 0x45454D : 0xC6C6CE, 1.f);
        rotate(7.f);
        pill(x + 6, iy + 2, 68, 52, 10, t.shadow, t.dark ? 0.36f : 0.14f);
        pill(x + 5, iy, 68, 52, 9, t.dark ? 0xEAEAEE : 0x1D1D1F);
        pill(x + 5, iy, 60, 44, 6, t.dark ? 0x1F1F24 : 0x3A3A3F);
        // Crisp monochrome horizon mountains & sun disc
        ink->SetColor(uiColor(t.dark ? 0xF5F5F7 : 0xFFFFFF, 0.92f));
        dc->FillEllipse(Ellipse(Point2F(x + 21, iy - 10), 4.5f, 4.5f), ink.Get());
        D2D1_POINT_2F backHill[] = {{x - 24, iy + 21}, {x + 12, iy - 2}, {x + 34, iy + 21}};
        D2D1_POINT_2F frontHill[] = {{x - 24, iy + 21}, {x - 5, iy - 5}, {x + 20, iy + 21}};
        ComPtr<ID2D1Factory> fac;
        dc->GetFactory(fac.GetAddressOf());
        auto drawPoly = [&](const D2D1_POINT_2F *pts, UINT count, UINT rgb, float alpha) {
            ComPtr<ID2D1PathGeometry> geo;
            ComPtr<ID2D1GeometrySink> sink;
            if (fac && SUCCEEDED(fac->CreatePathGeometry(geo.GetAddressOf())) &&
                SUCCEEDED(geo->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLines(pts + 1, count - 1);
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                ink->SetColor(uiColor(rgb, alpha));
                dc->FillGeometry(geo.Get(), ink.Get());
            }
        };
        drawPoly(backHill, 3, t.dark ? 0x8E8E93 : 0xAEAEB2, 0.85f);
        drawPoly(frontHill, 3, t.dark ? 0xE5E5EA : 0xF5F5F7, 0.96f);
        dc->SetTransform(Matrix3x2F::Identity());

        text(L"BZViewer", title.Get(), x, y - 13, w, t.text);
        text(L"将图片拖到这里，或从电脑中选择", body.Get(), x, y + 22, w, t.textSecondary);
        // Primary monochrome pill CTA (matches hit-box {w/2, h/2 + 71, 172, 42})
        bool hot = hover == Open;
        if (!t.dark) shadowPill(x, y + 71, 172, 42, 11, 0.55f);
        pill(x, y + 71, 172, 42, 11, hot ? t.primaryHover : t.primaryBg);
        text(L"\uE8E5", iconsSmall.Get(), x - 48, y + 71, 28, t.primaryFg);
        text(L"打开图片", bodyMedium.Get(), x + 3, y + 71, 82, t.primaryFg);
        text(L"\uE76C", iconsSmall.Get(), x + 58, y + 71, 24, t.primaryFg, 0.72f);
        if (ah >= 280) {
            auto sc = shortcut(Open);
            if (!sc.empty()) {
                float kw = std::max(72.f, sc.size() * 8.2f + 22.f);
                pill(x, y + 116, kw, 24, 6, t.surfaceAlt);
                outline(x, y + 116, kw, 24, 6, t.border, 1.f);
                text(sc, caption.Get(), x, y + 116, kw - 6, t.textSecondary);
            }
        }
    }
    void paint() {
        auto context = static_cast<ID2D1DeviceContext *>(bz_context());
        if (!context) return;
        if (dc != context) {
            if (dc) {
                bind();
                if (!path.empty()) open(path);
            }
            grid.Reset();
            dc = context;
            dc->CreateSolidColorBrush(ColorF(0xffffff), ink.ReleaseAndGetAddressOf());
        }
        auto factory = static_cast<IDWriteFactory3 *>(bz_text());
        const wchar_t *displayFace = pickFont(factory, L"Segoe UI Variable Display", L"Segoe UI");
        const wchar_t *uiFace = pickFont(factory, L"Segoe UI Variable Text", L"Segoe UI");
        const wchar_t *iconFace = pickFont(factory, L"Segoe Fluent Icons", L"Segoe MDL2 Assets");
        if (!caption) font(caption, uiFace, 12.5f);
        if (!captionMedium) font(captionMedium, uiFace, 12.5f, DWRITE_FONT_WEIGHT_MEDIUM);
        if (!title) font(title, displayFace, 27.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (!titleSmall) font(titleSmall, displayFace, 19.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (!body) font(body, uiFace, 13.5f);
        if (!bodyMedium) font(bodyMedium, uiFace, 13.5f, DWRITE_FONT_WEIGHT_MEDIUM);
        if (!icons) font(icons, iconFace, 16.f);
        if (!iconsSmall) font(iconsSmall, iconFace, 14.5f);
        if (!ink) return;
        auto size = dc->GetSize();
        dpi = GetDpiForWindow(hwnd) / 96.f;
        if ((w != size.width || h != size.height) && bitmap) SetTimer(hwnd, Refine, 180, nullptr);
        bool resized = w != size.width || h != size.height;
        w = size.width;
        h = size.height;
        if (resized && settingsPage())
            scroll = std::clamp(scroll, std::max(0, row - rows() + 1),
                                std::min(row, std::max(0, count() - rows())));
        if (resized && bitmap && !fit) {
            if (readMode) zoom = std::clamp(w * dpi / viewWidth(), std::min(.01f, fitted()), 32.f);
            clampPan();
        }
        if (focus != None && !layout().get(focus)) focus = None;
        if (startup.ready && !pending && !IsIconic(hwnd)) {
            startup.transfer = tick();
            if (SUCCEEDED(startup.result)) startup.result = migrate();
            startup.retire();
            std::vector<BYTE>().swap(base.profile);
            std::vector<BYTE>().swap(detail.profile);
            bind();
            startup.retired = tick();
            if (startup.switched) {
                record();
                return;
            }
        }
        draw();
        auto hr = bz_present();
        if (hr == S_OK || (trace && hr == DXGI_STATUS_OCCLUDED)) record(hr);
    }
    // Render the current view into an unpublished swap chain. No path reopen,
    // no new decode generation, and no stale geometry captured by the worker.
    HRESULT migrate() {
        void *ctx{};
        HRESULT hr = bz_gpu_context(startup.candidate, bz_active(), &ctx);
        if (FAILED(hr)) return hr;
        if (hdr && !HDR::configure(startup.candidate, true)) return E_FAIL;
        auto next = static_cast<ID2D1DeviceContext *>(ctx);
        ComPtr<ID2D1SolidColorBrush> brush;
        Layer newBase, newDetail;
        if (FAILED(next->CreateSolidColorBrush(ColorF(0xffffff), &brush)) ||
            !newBase.migrate(dc, next, base) || !newDetail.migrate(dc, next, detail))
            return E_FAIL;
        auto swapView = [&] {
            grid.Reset();
            std::swap(dc, next);
            ink.Swap(brush);
            std::swap(base, newBase);
            std::swap(detail, newDetail);
        };
        swapView();
        draw();
        hr = bz_finish(startup.candidate);
        if (hr == S_OK) {
            startup.presented = tick();
            hr = (bench || trace) && Startup::flag(L"BZ_TEST_NO_ATTACH")
                     ? E_FAIL
                     : bz_publish(startup.candidate, bz_active());
        }
        if (hr == S_OK)
            startup.switched = tick();
        else
            swapView();
        return hr;
    }
    void draw() {
        dc->BeginDraw();
        dc->Clear(uiColor(th().canvas));
        if (bitmap && !player.playing()) {
            if (fit) zoom = fitted();
            float a = viewWidth() * zoom / dpi, b = viewHeight() * zoom / dpi;
            float x = std::round(((w - a) / 2 + dx) * dpi) / dpi,
                  y = std::round(((area() - b) / 2 + dy) * dpi) / dpi;
            base.sample(dc, width * zoom / base.totalW);
            if (detail.image && !fit) detail.sample(dc, width * zoom / detail.totalW);
            dc->PushAxisAlignedClip(RectF(0, 0, w, area()), D2D1_ANTIALIAS_MODE_ALIASED);
            drawPhoto(x,y,a,b,!fit);
            dc->PopAxisAlignedClip();
            drawOverview();
        } else if (failed)
            failedPage();
        else if (!bitmap)
            empty();
        bar();
        if (player.playing()) player.layout(w * dpi, area() * dpi);
        if (panel) dialog(true);
    }
    void record(HRESULT present = S_OK) {
        ++frames;
        if (!path.empty() && (bitmap || failed) && !waitingForWatch && album.state == Album::State::Idle) {
            // A slow or unsupported directory watcher must never block navigation.
            waitingForWatch = watch.set(hwnd, path.parent_path());
            if (!waitingForWatch || !SetTimer(hwnd, StartAlbum, 150, nullptr)) startAlbum();
        }
        if (trace) {
            char data[256];
            int n = sprintf_s(data, "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d,%d,%u\n", width, height,
                              base.w, base.h, detail.w, detail.h, UINT(base.levels.size()), UINT(asyncUpload),
                              UINT(bool(base.color)), UINT(turbo), UINT(bz_software()),
                              UINT(startup.requested && startup.hybrid), int(zoom * 10000), int(dx * 100),
                              int(dy * 100), generation);
            DWORD written;
            WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), data, n, &written, nullptr);
            long long position = 0;
            if (player.playing()) try {
                    position = player.player.PlaybackSession().Position().count() / 10000;
                } catch (...) {
                }
            n = sprintf_s(data, "%zu,%zu,%u,%d,%u,%u,%ld,%lld\n", animation ? animation->delays.size() : 0,
                          index, UINT(bool(clip)),
                          player.playing() ? player.status->load()
                          : playError      ? -1
                                           : 0,
                          UINT(floating), UINT(hdr), present, position);
            WriteFile(GetStdHandle(STD_ERROR_HANDLE), data, n, &written, nullptr);
        }
        if (bench && !notified && !pending) {
            submitted = tick();
            startup.firstSoftware = bz_software();
            notified = true;
            PostMessageW(hwnd, AfterPresent, 0, 0);
        }
    }
    void report() {
        PROCESS_MEMORY_COUNTERS_EX2 mem{};
        if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&mem),
                                  sizeof(mem))) {
            PostQuitMessage(4);
            return;
        }
        char line[512];
        int length =
            sprintf_s(line, "%lld,%lld,%lld,%zu,%zu,%zu,%zu,%u,%u,%u,%u,%u,%u,%lld\n", shown, submitted,
                      flushed, mem.WorkingSetSize, mem.PrivateWorkingSetSize, mem.PrivateUsage,
                      mem.PeakWorkingSetSize, width, height, texW, texH, frames, UINT(dpi * 96), initTicks);
        DWORD bytes;
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line, DWORD(length), &bytes, nullptr);
        // Preserve the original stdout CSV. Extra QPC diagnostics go to stderr.
        length =
            sprintf_s(line, "%u,%u,%u,%ld,%lld,%lld,%lld,%lld,%lld,%lld\n", UINT(startup.firstSoftware),
                      UINT(bz_software()), startup.vendor, startup.result, startup.started, startup.prepared,
                      startup.transfer, startup.presented, startup.switched, startup.retired);
        WriteFile(GetStdHandle(STD_ERROR_HANDLE), line, DWORD(length), &bytes, nullptr);
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) {
        float x = GET_X_LPARAM(lp) / dpi, y = GET_Y_LPARAM(lp) / dpi;
        switch (msg) {
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
        case WM_SYSCOLORCHANGE:
            syncTheme();
            break;
        case WM_DISPLAYCHANGE:
        case WM_MOVE:
            if ((floating || gainCandidate) &&
                (msg == WM_DISPLAYCHANGE ||
                 MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) != lastMonitor)) {
                lastMonitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                if (HDR::enabled(hwnd) != hdr) open(path);
            }
            break;
        case WM_SHOWWINDOW:
            if (wp && !shown) shown = tick();
            break;
        case WM_DESTROY:
            watch.set(nullptr,{});
            stopMedia();
            startup.close();
            break;
        case AfterPresent:
            if (!bench || !notified || flushed) return 0;
            if (failed || !IsWindowVisible(hwnd) || FAILED(DwmFlush())) {
                PostQuitMessage(3);
                return 0;
            }
            flushed = tick();
            SetTimer(hwnd, Measure, 1000, nullptr);
            if (Startup::flag(L"BZ_TEST_ZOOM")) scaleAt(zoom * 1.25f, w / 2, area() / 2);
            return 0;
        case GpuReady:
            if (startup.completed && startup.worker.joinable()) {
                startup.worker.join();
                startup.ready = true;
                bz_request();
            }
            return 0;
        case WM_KILLFOCUS:
            cancelClick();
            break;
        case FolderArmed:
            if (watch.active(wp)) {
                if (album.state == Album::State::Idle)
                    startAlbum();
                else
                    SetTimer(hwnd, RefreshFolder, 200, nullptr); // early navigation or fallback scan
            }
            return 0;
        case FolderDirty:
            if (watch.active(wp)) SetTimer(hwnd, RefreshFolder, 200, nullptr);
            return 0;
        case WM_TIMER:
            if (wp == StartAlbum) {
                KillTimer(hwnd, StartAlbum);
                if (waitingForWatch) startAlbum();
                return 0;
            }
            if (wp == RefreshFolder) {
                KillTimer(hwnd, RefreshFolder);
                dirtyFolder();
                return 0;
            }
            if (wp == ClickDelay) {
                KillTimer(hwnd, wp);
                if (clickTime && !panel && !drag) mouseAction(Single);
                return 0;
            }
            if (wp == Dismiss) {
                KillTimer(hwnd, wp);
                notice.clear();
                bz_request();
                return 0;
            }
            if (wp == Loading) {
                KillTimer(hwnd, wp);
                loading = pending && !bitmap;
                bz_request();
                return 0;
            }
            if (wp == Playback) {
                mediaTick();
                return 0;
            }
            if (wp == Measure && bench) {
                if (startup.requested && startup.hybrid) return 0;
                report();
                return 0;
            }
            if (wp == Refine) {
                refine();
                return 0;
            }
            break;
        case WM_GETMINMAXINFO: {
            auto ret = DefSubclassProc(hwnd, msg, wp, lp);
            reinterpret_cast<MINMAXINFO *>(lp)->ptMinTrackSize = {LONG(510 * dpi), LONG(360 * dpi)};
            return ret;
        }
        case AlbumReady:
            if (wp == 1) {
                if (auto res = album.takeCross()) {
                    if (!res->first.empty()) {
                        auto folderName = res->first.parent_path().filename().wstring();
                        if (folderName.empty()) folderName = res->first.parent_path().wstring();
                        album.invalidate();
                        open(res->first);
                        hint((res->second > 0 ? L"→ " : L"← ") + folderName);
                    } else if (prefs.opt[Loop] && album.can(res->second, true, false)) {
                        auto [target, ahead] = album.move(res->second, true);
                        if (!target.empty()) {
                            open(target);
                            if (!ahead.empty())
                                loader.submit(
                                    {ahead, UINT(w * dpi), UINT(area() * dpi), generation, {}, true});
                        }
                    } else {
                        hint(L"相邻文件夹中无更多图片");
                    }
                }
            } else {
                step(0);
            }
            return 0;
        case ImageReady:
            accept();
            return 0;
        case WM_DROPFILES: {
            auto drop = reinterpret_cast<HDROP>(wp);
            wchar_t name[32768];
            if (DragQueryFileW(drop, 0, name, 32768)) {
                album.invalidate();
                open(name);
            }
            DragFinish(drop);
            return 0;
        }
#include "input.inc"
        }
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
};

static LRESULT CALLBACK route(HWND, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    return reinterpret_cast<Viewer *>(data)->handle(msg, wp, lp);
}

static int handleSetupCli(int n, wchar_t **args) {
    if (n < 2) return -1;
    std::wstring cmd = args[1];
    bool silent = false;
    for (int i = 2; i < n; ++i)
        if (!_wcsicmp(args[i], L"--silent") || !_wcsicmp(args[i], L"/S")) silent = true;
    auto exe = Setup::currentExe();
    if (!_wcsicmp(cmd.c_str(), L"--register")) {
        bool inInstallDir = Setup::samePath(exe.parent_path(), Setup::defaultInstallDir());
        auto count = Setup::registerApp(exe, inInstallDir, inInstallDir, false);
        if (!silent) {
            std::wstring msg =
                L"已为 BZViewer 注册 " + std::to_wstring(count) +
                L" 种图像格式。\n\n可在 Windows「设置 → 应用 → 默认应用」中选择 BZViewer 作为默认看图软件。";
            MessageBoxW(nullptr, msg.c_str(), L"BZViewer", MB_ICONINFORMATION | MB_OK);
        }
        return 0;
    }
    if (!_wcsicmp(cmd.c_str(), L"--unregister")) {
        Setup::unregisterApp(false, false);
        if (!silent)
            MessageBoxW(nullptr, L"已移除 BZViewer 的文件格式关联与注册信息。", L"BZViewer",
                        MB_ICONINFORMATION | MB_OK);
        return 0;
    }
    if (!_wcsicmp(cmd.c_str(), L"--default-apps")) {
        bool inInstallDir = Setup::samePath(exe.parent_path(), Setup::defaultInstallDir());
        if (!Setup::isRegistered()) Setup::registerApp(exe, inInstallDir, inInstallDir, false);
        Setup::openDefaultApps();
        return 0;
    }
    if (!_wcsicmp(cmd.c_str(), L"--uninstall")) {
        if (!silent &&
            MessageBoxW(nullptr, L"确定要卸载 BZViewer 并移除所有文件格式关联与快捷方式吗？",
                        L"卸载 BZViewer", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) != IDYES)
            return 0;
        auto installLoc = Setup::getRegStr(HKEY_CURRENT_USER, Setup::UninstallKey, L"InstallLocation");
        Setup::unregisterApp(true, true);
        bool deleteCfg = false;
        if (!silent) {
            deleteCfg =
                MessageBoxW(nullptr, L"是否同时删除个人配置与自定义快捷键？", L"卸载 BZViewer",
                            MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) == IDYES;
        }
        if (deleteCfg) {
            auto cfg = UI::Preferences::file();
            if (!cfg.empty()) {
                std::error_code ec;
                fs::remove_all(cfg.parent_path(), ec);
            }
        }
        fs::path target = !installLoc.empty() ? fs::path(installLoc) : Setup::defaultInstallDir();
        if (!target.empty() && Setup::samePath(exe.parent_path(), target)) {
            Setup::scheduleDeleteDir(target);
        } else if (!target.empty()) {
            std::error_code ec;
            fs::remove_all(target, ec);
        }
        if (!silent)
            MessageBoxW(nullptr, L"BZViewer 已卸载。", L"卸载完成", MB_ICONINFORMATION | MB_OK);
        return 0;
    }
    return -1;
}

static int run(int n, wchar_t **args) {
    SetCurrentProcessExplicitAppUserModelID(Setup::AppId);
    Viewer v;
    v.prefs.load();
    v.bench = n > 1 && !wcscmp(args[1], L"--bench");
    v.trace = n > 1 && !wcscmp(args[1], L"--trace");
    auto file = v.bench || v.trace ? 2 : 1;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    v.dpi = GetDpiForSystem() / 96.f;
    // Overlap initial I/O and decode with FluXent's graphics initialization.
    if (n > file) {
        std::error_code error;
        v.path = fs::absolute(args[file], error);
        if (error) v.path = args[file];
        v.request(UINT(v.w * v.dpi), UINT(v.area() * v.dpi));
    }
    v.darkMode = Theme::systemDark();
    v.startup.hybrid = !Startup::flag(L"FLUXENT_FORCE_WARP") && !Startup::flag(L"BZ_DIRECT_GPU");
    auto start = tick();
    v.hwnd = bz_create(v.startup.hybrid, v.darkMode);
    v.initTicks = tick() - start;
    if (!v.hwnd || !SetWindowSubclass(v.hwnd, route, 1, reinterpret_cast<DWORD_PTR>(&v))) return 2;
    {
        POINT cursor{};
        HMONITOR mon = GetCursorPos(&cursor)
                           ? MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY)
                           : MonitorFromWindow(v.hwnd, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{sizeof(mi)};
        RECT rc{};
        if (GetMonitorInfoW(mon, &mi) && GetWindowRect(v.hwnd, &rc)) {
            int ww = rc.right - rc.left, wh = rc.bottom - rc.top;
            int workW = mi.rcWork.right - mi.rcWork.left;
            int workH = mi.rcWork.bottom - mi.rcWork.top;
            int x = mi.rcWork.left + std::max(0, (workW - ww) / 2);
            int y = mi.rcWork.top + std::max(0, (workH - wh) / 2);
            SetWindowPos(v.hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    UINT winDpi = GetDpiForWindow(v.hwnd);
    HICON bigIcon = static_cast<HICON>(LoadImageW(
        GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
        GetSystemMetricsForDpi(SM_CXICON, winDpi), GetSystemMetricsForDpi(SM_CYICON, winDpi), 0));
    HICON smallIcon = static_cast<HICON>(LoadImageW(
        GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
        GetSystemMetricsForDpi(SM_CXSMICON, winDpi), GetSystemMetricsForDpi(SM_CYSMICON, winDpi), 0));
    if (bigIcon) SendMessageW(v.hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(bigIcon));
    if (smallIcon) SendMessageW(v.hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon));
    if (!bz_software()) v.startup.hybrid = false;
    DragAcceptFiles(v.hwnd, TRUE);
    v.loader.attach(v.hwnd);
    if (v.pending) SetTimer(v.hwnd, Viewer::Loading, 150, nullptr);
    // Let the first decode use a transient buffer instead of filling the upload pool.
    if (!v.startup.hybrid) v.bind();
    if (!v.path.empty()) {
        SetWindowTextW(v.hwnd, (v.path.filename().wstring() + L"   —   BZViewer").c_str());
        v.accept();
    }
    int code = bz_run([](void *ctx) { static_cast<Viewer *>(ctx)->paint(); }, &v);
    if (bigIcon) DestroyIcon(bigIcon);
    if (smallIcon) DestroyIcon(smallIcon);
    return code;
}
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int n = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!args) return 1;
    int cli = handleSetupCli(n, args);
    if (cli >= 0) {
        LocalFree(args);
        return cli;
    }
    int code = run(n, args);
    bz_destroy();
    LocalFree(args);
    return code;
}
