#include <windows.h>
#include <windowsx.h>
#include <d2d1.h>
#include <dwrite_3.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include "../src/resource.h"
#include "../src/theme.h"
#include "../src/setup.h"

using namespace D2D1;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

constexpr float WinW = 520.f;
constexpr float WinH = 420.f;

struct Box {
    float x, y, w, h;
    bool contains(float px, float py) const {
        return fabsf(px - x) <= w / 2 && fabsf(py - y) <= h / 2;
    }
};

enum Page { Ready, Working, Done, Failed };
enum Hit {
    HitNone = -1,
    HitOptAssoc = 0,
    HitOptStart = 1,
    HitOptDesk = 2,
    HitOptDefault = 3,
    HitPrimary = 10,
    HitCancel = 11,
    HitUninstall = 12,
    HitLaunch = 13,
    HitOpenDefault = 14
};

constexpr WORD PayloadManifestId = 100;

bool readResource(WORD id, const BYTE *&outData, DWORD &outSize) {
    HMODULE mod = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(mod, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!res) return false;
    DWORD sz = SizeofResource(mod, res);
    HGLOBAL mem = LoadResource(mod, res);
    if (!mem) return false;
    const auto *ptr = static_cast<const BYTE *>(LockResource(mem));
    if (!ptr && sz > 0) return false;
    outData = ptr;
    outSize = sz;
    return true;
}

bool hasEmbeddedPayload() {
    const BYTE *data = nullptr;
    DWORD size = 0;
    return readResource(PayloadManifestId, data, size) && size > 0;
}

std::wstring utf8ToWide(std::string_view s) {
    if (s.empty()) return {};
    int need = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (need <= 0) return {};
    std::wstring out(static_cast<size_t>(need), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), need);
    return out;
}

bool isSafeRelPath(const fs::path &p) {
    if (p.empty() || p.is_absolute() || p.has_root_name() || p.has_root_directory()) return false;
    for (const auto &part : p) {
        if (part == L"..") return false;
    }
    return true;
}

bool writeAllBytes(const fs::path &path, const BYTE *data, DWORD size) {
    std::error_code ec;
    auto parent = path.parent_path();
    if (!parent.empty()) {
        fs::create_directories(parent, ec);
        if (ec) return false;
    }
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD offset = 0;
    bool ok = true;
    while (offset < size) {
        DWORD chunk = std::min<DWORD>(size - offset, 4 * 1024 * 1024);
        DWORD written = 0;
        if (!WriteFile(h, data + offset, chunk, &written, nullptr) || written == 0) {
            ok = false;
            break;
        }
        offset += written;
    }
    CloseHandle(h);
    return ok;
}

bool extractEmbeddedPayload(const fs::path &dstDir, std::wstring &outErr) {
    const BYTE *mData = nullptr;
    DWORD mSize = 0;
    if (!readResource(PayloadManifestId, mData, mSize) || !mData || mSize == 0) {
        outErr = L"无法读取安装包内置文件清单";
        return false;
    }
    std::string_view manifest(reinterpret_cast<const char *>(mData), mSize);
    bool wroteExe = false;
    size_t pos = 0;
    while (pos < manifest.size()) {
        size_t end = manifest.find('\n', pos);
        std::string_view line =
            end == std::string_view::npos ? manifest.substr(pos) : manifest.substr(pos, end - pos);
        pos = end == std::string_view::npos ? manifest.size() : end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;

        size_t sep = line.find('|');
        if (sep == std::string_view::npos || sep == 0 || sep + 1 >= line.size()) {
            outErr = L"安装包内置文件清单格式无效";
            return false;
        }
        unsigned long idVal = 0;
        for (size_t i = 0; i < sep; ++i) {
            char c = line[i];
            if (c < '0' || c > '9') {
                outErr = L"安装包内置文件清单资源编号无效";
                return false;
            }
            idVal = idVal * 10 + static_cast<unsigned long>(c - '0');
            if (idVal > 0xFFFF) {
                outErr = L"安装包内置文件清单资源编号越界";
                return false;
            }
        }
        std::wstring relWide = utf8ToWide(line.substr(sep + 1));
        fs::path relPath(relWide);
        if (idVal == 0 || !isSafeRelPath(relPath)) {
            outErr = L"安装包内置文件路径无效";
            return false;
        }

        const BYTE *fData = nullptr;
        DWORD fSize = 0;
        if (!readResource(static_cast<WORD>(idVal), fData, fSize)) {
            outErr = L"安装包缺少内置文件：" + relWide;
            return false;
        }
        bool isMainExe =
            !relPath.has_parent_path() && _wcsicmp(relPath.filename().c_str(), L"BZViewer.exe") == 0;
        if (!writeAllBytes(dstDir / relPath, fData, fSize)) {
            outErr = isMainExe ? L"无法写入 BZViewer.exe，请先关闭正在运行的 BZViewer"
                               : L"无法写入组件 " + relWide + L"，请检查文件权限或关闭占用进程";
            return false;
        }
        if (isMainExe) wroteExe = true;
    }
    if (!wroteExe) {
        outErr = L"安装包内置清单缺少 BZViewer.exe";
        return false;
    }
    return true;
}

fs::path findPayloadDir() {
    auto self = Setup::currentExe().parent_path();
    std::error_code ec;
    if (fs::exists(self / L"BZViewer.exe", ec)) return self;
    if (fs::exists(self / L"app" / L"BZViewer.exe", ec)) return self / L"app";
    return {};
}

bool installPayload(bool assoc, bool startMenu, bool desktop, fs::path &outExe, size_t &outExtCount,
                    std::wstring &outErr) {
    auto dstDir = Setup::defaultInstallDir();
    if (dstDir.empty()) {
        outErr = L"无法获取用户程序目录（LOCALAPPDATA）";
        return false;
    }
    std::error_code ec;
    fs::create_directories(dstDir, ec);
    if (ec) {
        outErr = L"无法创建安装目录，请检查磁盘权限";
        return false;
    }

    bool installed = false;
    if (hasEmbeddedPayload()) {
        if (!extractEmbeddedPayload(dstDir, outErr)) return false;
        installed = true;
    }

    auto srcDir = findPayloadDir();
    if (!srcDir.empty() && !Setup::samePath(srcDir, dstDir)) {
        if (!installed) {
            auto srcExe = srcDir / L"BZViewer.exe";
            auto dstExe = dstDir / L"BZViewer.exe";
            if (!fs::copy_file(srcExe, dstExe, fs::copy_options::overwrite_existing, ec)) {
                outErr = L"无法写入 BZViewer.exe，请先关闭正在运行的 BZViewer";
                return false;
            }
            for (auto name : {L"README.md", L"LICENSE.md", L"NOTICE.txt", L"README.ijg",
                              L"BZViewer-GPU.cmd", L"BZViewer-WARP.cmd", L"codecs.ps1"}) {
                if (fs::exists(srcDir / name, ec)) {
                    fs::copy_file(srcDir / name, dstDir / name, fs::copy_options::overwrite_existing,
                                  ec);
                }
            }
            installed = true;
        }
        auto srcCodecs = srcDir / L"codecs";
        if (fs::exists(srcCodecs, ec) && fs::is_directory(srcCodecs, ec)) {
            if (!Setup::copyRecursive(srcCodecs, dstDir / L"codecs")) {
                outErr = L"复制 codecs 解码组件失败，请检查文件权限或关闭占用进程";
                return false;
            }
        }
    }

    if (!installed) {
        outErr = L"未找到内置安装文件，且安装目录中不存在 BZViewer.exe";
        return false;
    }
    outExe = dstDir / L"BZViewer.exe";
    outExtCount = 0;
    if (assoc) {
        outExtCount = Setup::registerApp(outExe, true, startMenu, desktop);
    } else {
        // Still register Uninstall entry + shortcuts without file associations
        Setup::setRegStr(HKEY_CURRENT_USER, Setup::UninstallKey, L"DisplayName", Setup::AppName);
        Setup::setRegStr(HKEY_CURRENT_USER, Setup::UninstallKey, L"DisplayIcon",
                         outExe.wstring() + L",0");
        Setup::setRegStr(HKEY_CURRENT_USER, Setup::UninstallKey, L"DisplayVersion", Setup::AppVersion);
        Setup::setRegStr(HKEY_CURRENT_USER, Setup::UninstallKey, L"Publisher", Setup::AppName);
        Setup::setRegStr(HKEY_CURRENT_USER, Setup::UninstallKey, L"InstallLocation", dstDir.wstring());
        Setup::setRegStr(HKEY_CURRENT_USER, Setup::UninstallKey, L"UninstallString",
                         L"\"" + outExe.wstring() + L"\" --uninstall");
        Setup::setRegStr(HKEY_CURRENT_USER, Setup::UninstallKey, L"QuietUninstallString",
                         L"\"" + outExe.wstring() + L"\" --uninstall --silent");
        Setup::setRegDword(HKEY_CURRENT_USER, Setup::UninstallKey, L"NoModify", 1);
        Setup::setRegDword(HKEY_CURRENT_USER, Setup::UninstallKey, L"NoRepair", 1);
        Setup::setRegDword(HKEY_CURRENT_USER, Setup::UninstallKey, L"EstimatedSize",
                           DWORD(Setup::folderSizeKB(dstDir)));
        if (startMenu || desktop) {
            HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (startMenu) Setup::createShortcut(Setup::shortcutPath(false), outExe, L"BZViewer 图像查看器");
            if (desktop) Setup::createShortcut(Setup::shortcutPath(true), outExe, L"BZViewer 图像查看器");
            if (SUCCEEDED(hr)) CoUninitialize();
        }
    }
    return true;
}

struct Installer {
    HWND hwnd{};
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory3> dwrite;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1Bitmap> iconBmp;
    ComPtr<IDWriteTextFormat> titleFmt, bodyFmt, bodyMedFmt, capFmt, capMedFmt, iconFmt;
    bool dark = Theme::systemDark();
    float dpi = 1.f, w = WinW, h = WinH;
    Page page = Ready;
    bool opt[4]{true, true, true, true}; // assoc, start menu, desktop, open default apps
    bool alreadyInstalled = false;
    int hover = HitNone;
    size_t extTotal = 0, extDone = 0;
    fs::path installDir = Setup::defaultInstallDir(), installedExe;
    std::wstring errorMsg;

    const Theme::Palette &th() const { return Theme::palette(dark); }

    void applyChrome() {
        BOOL d = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &d, sizeof(d));
        COLORREF cap = dark ? RGB(0x14, 0x14, 0x16) : RGB(0xF5, 0xF5, 0xF7);
        COLORREF txt = dark ? RGB(0xF5, 0xF5, 0xF7) : RGB(0x1D, 0x1D, 0x1F);
        COLORREF brd = dark ? RGB(0x2E, 0x2E, 0x33) : RGB(0xD2, 0xD2, 0xD7);
        DwmSetWindowAttribute(hwnd, 35, &cap, sizeof(cap));
        DwmSetWindowAttribute(hwnd, 36, &txt, sizeof(txt));
        DwmSetWindowAttribute(hwnd, 34, &brd, sizeof(brd));
    }

    static const wchar_t *pickFont(IDWriteFactory3 *f, const wchar_t *pref, const wchar_t *fb) {
        ComPtr<IDWriteFontCollection> col;
        if (SUCCEEDED(f->GetSystemFontCollection(col.GetAddressOf())) && col) {
            UINT32 idx = 0;
            BOOL ok = FALSE;
            if (SUCCEEDED(col->FindFamilyName(pref, &idx, &ok)) && ok) return pref;
        }
        return fb;
    }

    void mkFont(ComPtr<IDWriteTextFormat> &dst, const wchar_t *family, float sz,
                DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        if (SUCCEEDED(dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                               DWRITE_FONT_STRETCH_NORMAL, sz, L"zh-CN",
                                               dst.ReleaseAndGetAddressOf()))) {
            dst->SetTextAlignment(align);
            dst->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            dst->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }

    void loadIconBitmap() {
        iconBmp.Reset();
        ComPtr<IWICImagingFactory> wic;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&wic))))
            return;
        HICON hIcon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),
                                                    MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, 128, 128, 0));
        if (!hIcon) return;
        ComPtr<IWICBitmap> wicBmp;
        ComPtr<IWICFormatConverter> conv;
        if (SUCCEEDED(wic->CreateBitmapFromHICON(hIcon, wicBmp.GetAddressOf())) &&
            SUCCEEDED(wic->CreateFormatConverter(conv.GetAddressOf())) &&
            SUCCEEDED(conv->Initialize(wicBmp.Get(), GUID_WICPixelFormat32bppPBGRA,
                                       WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
            rt->CreateBitmapFromWicBitmap(conv.Get(), iconBmp.GetAddressOf());
        }
        DestroyIcon(hIcon);
    }

    void ensureResources() {
        if (!d2d) D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf());
        if (!dwrite)
            DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3),
                                reinterpret_cast<IUnknown **>(dwrite.GetAddressOf()));
        if (!rt) {
            dpi = GetDpiForWindow(hwnd) / 96.f;
            auto props = RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                                            D2D1_ALPHA_MODE_PREMULTIPLIED),
                                                dpi * 96.f, dpi * 96.f);
            if (SUCCEEDED(d2d->CreateDCRenderTarget(&props, rt.ReleaseAndGetAddressOf()))) {
                rt->CreateSolidColorBrush(ColorF(0), brush.ReleaseAndGetAddressOf());
                loadIconBitmap();
            }
        }
        if (dwrite && !titleFmt) {
            auto disp = pickFont(dwrite.Get(), L"Segoe UI Variable Display", L"Segoe UI");
            auto ui = pickFont(dwrite.Get(), L"Segoe UI Variable Text", L"Segoe UI");
            auto ico = pickFont(dwrite.Get(), L"Segoe Fluent Icons", L"Segoe MDL2 Assets");
            mkFont(titleFmt, disp, 22.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            mkFont(bodyFmt, ui, 13.f);
            mkFont(bodyMedFmt, ui, 13.f, DWRITE_FONT_WEIGHT_MEDIUM);
            mkFont(capFmt, ui, 12.f);
            mkFont(capMedFmt, ui, 12.f, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_CENTER);
            mkFont(iconFmt, ico, 15.f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    ColorF col(UINT rgb, float a = 1.f) const {
        ColorF c(rgb);
        c.a = a;
        return c;
    }
    void fillRR(float x, float y, float a, float b, float r, UINT rgb, float alpha = 1.f) {
        brush->SetColor(col(rgb, alpha));
        rt->FillRoundedRectangle(RoundedRect(RectF(x - a / 2, y - b / 2, x + a / 2, y + b / 2), r, r),
                                 brush.Get());
    }
    void strokeRR(float x, float y, float a, float b, float r, UINT rgb, float sw = 1.f, float alpha = 1.f) {
        brush->SetColor(col(rgb, alpha));
        rt->DrawRoundedRectangle(RoundedRect(RectF(x - a / 2, y - b / 2, x + a / 2, y + b / 2), r, r),
                                 brush.Get(), sw);
    }
    void txt(const std::wstring &s, IDWriteTextFormat *fmt, float l, float t, float r, float b, UINT rgb,
             DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        auto prev = fmt->GetTextAlignment();
        fmt->SetTextAlignment(align);
        brush->SetColor(col(rgb));
        rt->DrawText(s.c_str(), UINT(s.size()), fmt, RectF(l, t, r, b), brush.Get(),
                     D2D1_DRAW_TEXT_OPTIONS_CLIP);
        fmt->SetTextAlignment(prev);
    }

    struct HitItem {
        int id;
        Box box;
    };
    std::vector<HitItem> items() const {
        std::vector<HitItem> out;
        if (page == Ready) {
            for (int i = 0; i < 4; ++i)
                out.push_back({HitOptAssoc + i, {w / 2, 198.f + i * 38.f, w - 56.f, 34.f}});
            if (alreadyInstalled) out.push_back({HitUninstall, {68.f, h - 38.f, 76.f, 34.f}});
            out.push_back({HitCancel, {w - 172.f, h - 38.f, 82.f, 34.f}});
            out.push_back({HitPrimary, {w - 76.f, h - 38.f, 96.f, 34.f}});
        } else if (page == Done) {
            out.push_back({HitOpenDefault, {w / 2 - 80.f, h - 66.f, 148.f, 36.f}});
            out.push_back({HitLaunch, {w / 2 + 80.f, h - 66.f, 148.f, 36.f}});
        } else if (page == Failed) {
            out.push_back({HitCancel, {w / 2, h - 66.f, 120.f, 36.f}});
        }
        return out;
    }

    void drawBtn(float x, float y, float a, float b, const std::wstring &label, bool primary, bool hot) {
        auto &t = th();
        if (primary) {
            fillRR(x, y, a, b, 9, hot ? t.primaryHover : t.primaryBg);
            txt(label, capMedFmt.Get(), x - a / 2, y - b / 2, x + a / 2, y + b / 2, t.primaryFg,
                DWRITE_TEXT_ALIGNMENT_CENTER);
        } else {
            fillRR(x, y, a, b, 9, hot ? t.hover : t.surfaceAlt);
            strokeRR(x, y, a, b, 9, t.border, 1.f);
            txt(label, capFmt.Get(), x - a / 2, y - b / 2, x + a / 2, y + b / 2, t.text,
                DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    void paint(HDC targetDc) {
        ensureResources();
        if (!rt || !brush) return;
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int cw = std::max<int>(1, rc.right - rc.left);
        int ch = std::max<int>(1, rc.bottom - rc.top);
        HDC memDc = CreateCompatibleDC(targetDc);
        HBITMAP memBmp = CreateCompatibleBitmap(targetDc, cw, ch);
        HGDIOBJ oldBmp = SelectObject(memDc, memBmp);
        dpi = GetDpiForWindow(hwnd) / 96.f;
        rt->SetDpi(dpi * 96.f, dpi * 96.f);
        if (FAILED(rt->BindDC(memDc, &rc))) {
            SelectObject(memDc, oldBmp);
            DeleteObject(memBmp);
            DeleteDC(memDc);
            return;
        }
        w = cw / dpi;
        h = ch / dpi;
        auto &t = th();
        rt->BeginDraw();
        rt->Clear(col(t.canvas));

        // Header
        if (iconBmp) {
            rt->DrawBitmap(iconBmp.Get(), RectF(28, 22, 84, 78));
        }
        std::wstring head = page == Done     ? L"安装完成"
                            : page == Failed ? L"安装未能完成"
                            : alreadyInstalled ? L"更新 BZViewer"
                                               : L"安装 BZViewer";
        txt(head, titleFmt.Get(), 98, 20, w - 28, 54, t.text);
        txt(L"版本 " + std::wstring(Setup::AppVersion) + L"  ·  黑白昼夜 · macOS 风格图像查看器",
            capFmt.Get(), 98, 52, w - 28, 76, t.textSecondary);

        if (page == Ready) {
            // Install path chip
            fillRR(w / 2, 128, w - 56, 56, 14, t.surface);
            strokeRR(w / 2, 128, w - 56, 56, 14, t.border, 1.f);
            txt(L"安装位置", capFmt.Get(), 44, 108, w - 44, 128, t.textSecondary);
            txt(installDir.wstring(), bodyMedFmt.Get(), 44, 128, w - 44, 152, t.text);

            // Options card
            fillRR(w / 2, 255, w - 56, 162, 14, t.surface);
            strokeRR(w / 2, 255, w - 56, 162, 14, t.border, 1.f);
            const std::wstring labels[4] = {
                L"注册 " + std::to_wstring(extTotal) + L" 种图像格式关联（JPG / PNG / HEIC / RAW / SVG）",
                L"创建开始菜单快捷方式",
                L"创建桌面快捷方式",
                L"完成后打开 Windows「默认应用」设置"};
            for (int i = 0; i < 4; ++i) {
                float ry = 198.f + i * 38.f;
                if (hover == i) fillRR(w / 2, ry, w - 68, 32, 8, t.softSelected);
                if (i < 3) {
                    brush->SetColor(col(t.separator, 0.8f));
                    rt->DrawLine(Point2F(44, ry + 19), Point2F(w - 44, ry + 19), brush.Get(), 1.f);
                }
                txt(labels[i], bodyFmt.Get(), 44, ry - 16, w - 92, ry + 16, t.text);
                // macOS monochrome toggle switch
                float sx = w - 66.f, kx = sx + (opt[i] ? 9.f : -9.f);
                fillRR(sx, ry, 38, 20, 10, opt[i] ? t.primaryBg : t.switchOff);
                fillRR(kx, ry, 14, 14, 7, opt[i] ? t.switchKnobOn : t.switchKnobOff);
            }

            if (alreadyInstalled)
                drawBtn(68.f, h - 38.f, 76.f, 34.f, L"卸载", false, hover == HitUninstall);
            drawBtn(w - 172.f, h - 38.f, 82.f, 34.f, L"取消", false, hover == HitCancel);
            drawBtn(w - 76.f, h - 38.f, 96.f, 34.f, alreadyInstalled ? L"更新安装" : L"立即安装", true,
                    hover == HitPrimary);
        } else if (page == Done) {
            fillRR(w / 2, 206, w - 56, 178, 16, t.surface);
            strokeRR(w / 2, 206, w - 56, 178, 16, t.border, 1.f);
            fillRR(w / 2, 156, 44, 44, 22, t.primaryBg);
            txt(L"\uE73E", iconFmt.Get(), w / 2 - 22, 134, w / 2 + 22, 178, t.primaryFg,
                DWRITE_TEXT_ALIGNMENT_CENTER);
            txt(L"BZViewer 已就绪", bodyMedFmt.Get(), 40, 192, w - 40, 220, t.text,
                DWRITE_TEXT_ALIGNMENT_CENTER);
            std::wstring desc = extDone ? L"已安装至用户目录，并注册 " + std::to_wstring(extDone) +
                                              L" 种图像格式。\n在「默认应用」中选择即可双击看图。"
                                        : L"已安装至用户目录，可在菜单中随时注册文件关联。";
            bodyFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            txt(desc, bodyFmt.Get(), 56, 222, w - 56, 276, t.textSecondary, DWRITE_TEXT_ALIGNMENT_CENTER);
            bodyFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            drawBtn(w / 2 - 80.f, h - 66.f, 148.f, 36.f, L"打开默认应用设置", false,
                    hover == HitOpenDefault);
            drawBtn(w / 2 + 80.f, h - 66.f, 148.f, 36.f, L"启动 BZViewer", true, hover == HitLaunch);
        } else if (page == Failed) {
            fillRR(w / 2, 206, w - 56, 160, 16, t.surface);
            strokeRR(w / 2, 206, w - 56, 160, 16, t.border, 1.f);
            fillRR(w / 2, 166, 44, 44, 22, t.dangerBg);
            strokeRR(w / 2, 166, 44, 44, 22, t.danger, 1.25f, 0.4f);
            txt(L"\uE783", iconFmt.Get(), w / 2 - 22, 144, w / 2 + 22, 188, t.danger,
                DWRITE_TEXT_ALIGNMENT_CENTER);
            bodyFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            txt(errorMsg, bodyFmt.Get(), 56, 202, w - 56, 260, t.text, DWRITE_TEXT_ALIGNMENT_CENTER);
            bodyFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            drawBtn(w / 2, h - 66.f, 120.f, 36.f, L"关闭", false, hover == HitCancel);
        }

        if (rt->EndDraw() == D2DERR_RECREATE_TARGET) {
            rt.Reset();
            brush.Reset();
            iconBmp.Reset();
        } else {
            BitBlt(targetDc, 0, 0, cw, ch, memDc, 0, 0, SRCCOPY);
        }
        SelectObject(memDc, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDc);
    }

    void runInstall() {
        page = Working;
        std::wstring err;
        if (installPayload(opt[0], opt[1], opt[2], installedExe, extDone, err)) {
            page = Done;
            if (opt[3] && opt[0]) Setup::openDefaultApps();
        } else {
            errorMsg = err;
            page = Failed;
        }
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void click(int id) {
        if (id >= HitOptAssoc && id <= HitOptDefault) {
            opt[id] = !opt[id];
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (id == HitPrimary) {
            runInstall();
        } else if (id == HitCancel) {
            DestroyWindow(hwnd);
        } else if (id == HitUninstall) {
            auto exe = Setup::installedExe();
            if (!exe.empty()) {
                ShellExecuteW(hwnd, L"open", exe.c_str(), L"--uninstall", nullptr, SW_SHOWNORMAL);
                DestroyWindow(hwnd);
            } else {
                Setup::unregisterApp(true, true);
                alreadyInstalled = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        } else if (id == HitOpenDefault) {
            if (!Setup::isRegistered()) Setup::registerApp(installedExe, true, opt[1], opt[2]);
            Setup::openDefaultApps();
        } else if (id == HitLaunch) {
            ShellExecuteW(hwnd, L"open", installedExe.c_str(), nullptr,
                          installedExe.parent_path().c_str(), SW_SHOWNORMAL);
            DestroyWindow(hwnd);
        }
    }
};

static Installer *g_inst = nullptr;

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto &in = *g_inst;
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        in.paint(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_PRINTCLIENT: {
        in.paint(reinterpret_cast<HDC>(wp));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE: {
        bool next = Theme::systemDark();
        if (next != in.dark) {
            in.dark = next;
            in.applyChrome();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_DPICHANGED: {
        auto r = reinterpret_cast<const RECT *>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        in.dpi = HIWORD(wp) / 96.f;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE: {
        float x = GET_X_LPARAM(lp) / in.dpi, y = GET_Y_LPARAM(lp) / in.dpi;
        int next = HitNone;
        for (auto &it : in.items())
            if (it.box.contains(x, y)) next = it.id;
        if (next != in.hover) {
            in.hover = next;
            InvalidateRect(hwnd, nullptr, FALSE);
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&t);
        }
        SetCursor(LoadCursorW(nullptr, next != HitNone ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE:
        in.hover = HitNone;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        float x = GET_X_LPARAM(lp) / in.dpi, y = GET_Y_LPARAM(lp) / in.dpi;
        for (auto &it : in.items()) {
            if (it.box.contains(x, y)) {
                in.click(it.id);
                return 0;
            }
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) DestroyWindow(hwnd);
        if (wp == VK_RETURN && in.page == Ready) in.runInstall();
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool silent = false;
    for (int i = 1; i < argc; ++i)
        if (!_wcsicmp(argv[i], L"--silent") || !_wcsicmp(argv[i], L"/S")) silent = true;
    if (argv) LocalFree(argv);

    if (silent) {
        fs::path outExe;
        size_t count = 0;
        std::wstring err;
        bool ok = installPayload(true, true, true, outExe, count, err);
        CoUninitialize();
        return ok ? 0 : 1;
    }

    Installer inst;
    g_inst = &inst;
    inst.extTotal = Setup::extensions().size();
    inst.alreadyInstalled = !Setup::installedExe().empty() || Setup::isRegistered();

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APPICON));
    wc.hIconSm = static_cast<HICON>(
        LoadImageW(hInst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, 16, 16, 0));
    wc.lpszClassName = L"BZViewerSetupWindow";
    RegisterClassExW(&wc);

    UINT dpi = GetDpiForSystem();
    float scale = dpi / 96.f;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc{0, 0, LONG(WinW * scale), LONG(WinH * scale)};
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi);
    int ww = rc.right - rc.left, wh = rc.bottom - rc.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - ww) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - wh) / 2;

    inst.hwnd = CreateWindowExW(0, wc.lpszClassName, L"BZViewer 安装程序", style, sx, sy, ww, wh,
                                nullptr, nullptr, hInst, nullptr);
    if (!inst.hwnd) {
        CoUninitialize();
        return 1;
    }
    inst.dpi = scale;
    inst.applyChrome();
    ShowWindow(inst.hwnd, SW_SHOW);
    UpdateWindow(inst.hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    return 0;
}
