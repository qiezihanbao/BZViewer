#pragma once
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <propkey.h>
#include <propvarutil.h>
#include <wrl/client.h>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include "formats.h"

namespace Setup {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

inline constexpr wchar_t AppId[] = L"BZViewer.ImageViewer";
inline constexpr wchar_t AppName[] = L"BZViewer";
inline constexpr wchar_t AppVersion[] = L"6.3.0";
inline constexpr wchar_t AppDescription[] =
    L"轻量、快速的黑白昼夜图像查看器，支持常见格式、动图、实况照片、HDR 与相机 RAW";
inline constexpr wchar_t CapKey[] = L"Software\\BZViewer\\Capabilities";
inline constexpr wchar_t AppRegKey[] = L"Software\\BZViewer";
inline constexpr wchar_t RegAppsKey[] = L"Software\\RegisteredApplications";
inline constexpr wchar_t UninstallKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\BZViewer";
inline constexpr wchar_t AppPathsKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\BZViewer.exe";
inline constexpr wchar_t AppsKey[] = L"Software\\Classes\\Applications\\BZViewer.exe";

inline std::vector<std::wstring> extensions() {
    std::vector<std::wstring> out;
    auto push = [&](std::wstring_view list) {
        size_t i = 0;
        while (i < list.size()) {
            while (i < list.size() && list[i] == L' ') ++i;
            size_t j = i;
            while (j < list.size() && list[j] != L' ') ++j;
            if (j > i) out.emplace_back(list.substr(i, j - i));
            i = j;
        }
    };
    push(Formats::common);
    push(Formats::raw);
    push(Formats::pro);
    return out;
}

inline std::wstring progIdFor(const std::wstring &ext) {
    return L"BZViewer." + (ext.size() && ext[0] == L'.' ? ext.substr(1) : ext);
}

inline std::wstring typeLabel(const std::wstring &ext) {
    if (Formats::has(Formats::raw, ext)) {
        auto upper = ext.substr(1);
        CharUpperBuffW(upper.data(), DWORD(upper.size()));
        return upper + L" 相机 RAW 图像";
    }
    if (ext == L".svg" || ext == L".emf" || ext == L".wmf") {
        auto upper = ext.substr(1);
        CharUpperBuffW(upper.data(), DWORD(upper.size()));
        return upper + L" 矢量图像";
    }
    if (ext == L".hdr" || ext == L".exr") {
        auto upper = ext.substr(1);
        CharUpperBuffW(upper.data(), DWORD(upper.size()));
        return upper + L" HDR 高动态图像";
    }
    if (ext == L".psd" || ext == L".psb") {
        auto upper = ext.substr(1);
        CharUpperBuffW(upper.data(), DWORD(upper.size()));
        return upper + L" Photoshop 文档";
    }
    if (ext == L".eps" || ext == L".ai") {
        auto upper = ext.substr(1);
        CharUpperBuffW(upper.data(), DWORD(upper.size()));
        return upper + L" PostScript / AI 文档";
    }
    auto upper = ext.size() > 1 ? ext.substr(1) : ext;
    CharUpperBuffW(upper.data(), DWORD(upper.size()));
    return upper + L" 图片";
}

inline fs::path currentExe() {
    wchar_t buf[32768]{};
    DWORD n = GetModuleFileNameW(nullptr, buf, 32768);
    return n ? fs::path(std::wstring(buf, n)) : fs::path{};
}

inline fs::path defaultInstallDir() {
    PWSTR local = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) && local) {
        fs::path p = fs::path(local) / L"Programs" / L"BZViewer";
        CoTaskMemFree(local);
        return p;
    }
    wchar_t buf[32768]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, 32768);
    return n ? fs::path(buf) / L"Programs" / L"BZViewer" : fs::path{};
}

inline fs::path shortcutPath(bool desktop) {
    PWSTR dir = nullptr;
    REFKNOWNFOLDERID fid = desktop ? FOLDERID_Desktop : FOLDERID_Programs;
    if (SUCCEEDED(SHGetKnownFolderPath(fid, 0, nullptr, &dir)) && dir) {
        fs::path p = fs::path(dir) / L"BZViewer.lnk";
        CoTaskMemFree(dir);
        return p;
    }
    return {};
}

inline bool setRegStr(HKEY root, const std::wstring &subkey, const wchar_t *name,
                      const std::wstring &value) {
    HKEY h = nullptr;
    if (RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &h, nullptr) !=
        ERROR_SUCCESS)
        return false;
    LONG rc = RegSetValueExW(h, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                             DWORD((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(h);
    return rc == ERROR_SUCCESS;
}

inline bool setRegDword(HKEY root, const std::wstring &subkey, const wchar_t *name, DWORD value) {
    HKEY h = nullptr;
    if (RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &h, nullptr) !=
        ERROR_SUCCESS)
        return false;
    LONG rc =
        RegSetValueExW(h, name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
    RegCloseKey(h);
    return rc == ERROR_SUCCESS;
}

inline bool setRegNone(HKEY root, const std::wstring &subkey, const wchar_t *name) {
    HKEY h = nullptr;
    if (RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &h, nullptr) !=
        ERROR_SUCCESS)
        return false;
    LONG rc = RegSetValueExW(h, name, 0, REG_NONE, nullptr, 0);
    RegCloseKey(h);
    return rc == ERROR_SUCCESS;
}

inline std::wstring getRegStr(HKEY root, const std::wstring &subkey, const wchar_t *name) {
    DWORD size = 0, type = 0;
    if (RegGetValueW(root, subkey.c_str(), name, RRF_RT_REG_SZ, &type, nullptr, &size) != ERROR_SUCCESS ||
        size < sizeof(wchar_t))
        return {};
    std::wstring buf(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, subkey.c_str(), name, RRF_RT_REG_SZ, &type, buf.data(), &size) != ERROR_SUCCESS)
        return {};
    if (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    return buf;
}

inline void delRegValue(HKEY root, const std::wstring &subkey, const wchar_t *name) {
    HKEY h = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_SET_VALUE, &h) == ERROR_SUCCESS) {
        RegDeleteValueW(h, name);
        RegCloseKey(h);
    }
}

inline bool createShortcut(const fs::path &lnk, const fs::path &exe, const std::wstring &desc) {
    if (lnk.empty() || exe.empty()) return false;
    std::error_code ec;
    fs::create_directories(lnk.parent_path(), ec);
    ComPtr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))))
        return false;
    link->SetPath(exe.c_str());
    link->SetWorkingDirectory(exe.parent_path().c_str());
    link->SetDescription(desc.c_str());
    link->SetIconLocation(exe.c_str(), 0);
    ComPtr<IPropertyStore> store;
    if (SUCCEEDED(link.As(&store))) {
        PROPVARIANT pv;
        if (SUCCEEDED(InitPropVariantFromString(AppId, &pv))) {
            store->SetValue(PKEY_AppUserModel_ID, pv);
            store->Commit();
            PropVariantClear(&pv);
        }
    }
    ComPtr<IPersistFile> pf;
    return SUCCEEDED(link.As(&pf)) && SUCCEEDED(pf->Save(lnk.c_str(), TRUE));
}

inline void removeShortcut(bool desktop) {
    auto p = shortcutPath(desktop);
    if (!p.empty()) {
        std::error_code ec;
        fs::remove(p, ec);
    }
}

inline uint64_t folderSizeKB(const fs::path &dir) {
    uint64_t bytes = 0;
    std::error_code ec;
    if (fs::exists(dir, ec)) {
        for (auto &e : fs::recursive_directory_iterator(
                 dir, fs::directory_options::skip_permission_denied, ec)) {
            if (e.is_regular_file(ec)) bytes += e.file_size(ec);
        }
    }
    return (bytes + 1023) / 1024;
}

inline bool isRegistered() {
    return !getRegStr(HKEY_CURRENT_USER, RegAppsKey, AppName).empty();
}

inline fs::path installedExe() {
    auto loc = getRegStr(HKEY_CURRENT_USER, UninstallKey, L"InstallLocation");
    if (!loc.empty()) {
        fs::path p = fs::path(loc) / L"BZViewer.exe";
        std::error_code ec;
        if (fs::exists(p, ec)) return p;
    }
    return {};
}

// Register ProgIDs, OpenWithProgids, App Paths, Applications, Capabilities, RegisteredApplications,
// and optionally the Programs & Features Uninstall entry.
inline size_t registerApp(const fs::path &exe, bool writeUninstall = true, bool startMenu = false,
                          bool desktop = false) {
    if (exe.empty()) return 0;
    std::wstring exeStr = exe.wstring();
    std::wstring quoted = L"\"" + exeStr + L"\"";
    std::wstring openCmd = quoted + L" \"%1\"";
    std::wstring appIcon = exeStr + L",0";
    std::wstring fileIcon = exeStr + L",1";
    std::wstring dirStr = exe.parent_path().wstring();

    // App Paths (Win+R -> bzviewer)
    setRegStr(HKEY_CURRENT_USER, AppPathsKey, nullptr, exeStr);
    setRegStr(HKEY_CURRENT_USER, AppPathsKey, L"Path", dirStr);

    // Applications\BZViewer.exe
    setRegStr(HKEY_CURRENT_USER, AppsKey, L"FriendlyAppName", AppName);
    setRegStr(HKEY_CURRENT_USER, std::wstring(AppsKey) + L"\\DefaultIcon", nullptr, appIcon);
    setRegStr(HKEY_CURRENT_USER, std::wstring(AppsKey) + L"\\shell\\open\\command", nullptr, openCmd);

    // Capabilities for Windows Default Apps
    setRegStr(HKEY_CURRENT_USER, CapKey, L"ApplicationName", AppName);
    setRegStr(HKEY_CURRENT_USER, CapKey, L"ApplicationDescription", AppDescription);
    setRegStr(HKEY_CURRENT_USER, CapKey, L"ApplicationIcon", appIcon);

    auto exts = extensions();
    std::wstring supportedKey = std::wstring(AppsKey) + L"\\SupportedTypes";
    std::wstring fileAssocKey = std::wstring(CapKey) + L"\\FileAssociations";
    for (auto &ext : exts) {
        std::wstring pid = progIdFor(ext);
        std::wstring pidKey = L"Software\\Classes\\" + pid;
        setRegStr(HKEY_CURRENT_USER, pidKey, nullptr, typeLabel(ext));
        setRegStr(HKEY_CURRENT_USER, pidKey, L"FriendlyTypeName", typeLabel(ext));
        setRegStr(HKEY_CURRENT_USER, pidKey + L"\\DefaultIcon", nullptr, fileIcon);
        setRegStr(HKEY_CURRENT_USER, pidKey + L"\\shell\\open\\command", nullptr, openCmd);
        setRegStr(HKEY_CURRENT_USER, pidKey + L"\\Application", L"ApplicationName", AppName);
        setRegStr(HKEY_CURRENT_USER, pidKey + L"\\Application", L"ApplicationIcon", appIcon);
        setRegStr(HKEY_CURRENT_USER, supportedKey, ext.c_str(), L"");
        setRegStr(HKEY_CURRENT_USER, fileAssocKey, ext.c_str(), pid);
        setRegNone(HKEY_CURRENT_USER, L"Software\\Classes\\" + ext + L"\\OpenWithProgids", pid.c_str());
    }

    setRegStr(HKEY_CURRENT_USER, RegAppsKey, AppName, CapKey);

    if (writeUninstall) {
        setRegStr(HKEY_CURRENT_USER, UninstallKey, L"DisplayName", AppName);
        setRegStr(HKEY_CURRENT_USER, UninstallKey, L"DisplayIcon", appIcon);
        setRegStr(HKEY_CURRENT_USER, UninstallKey, L"DisplayVersion", AppVersion);
        setRegStr(HKEY_CURRENT_USER, UninstallKey, L"Publisher", AppName);
        setRegStr(HKEY_CURRENT_USER, UninstallKey, L"InstallLocation", dirStr);
        setRegStr(HKEY_CURRENT_USER, UninstallKey, L"UninstallString", quoted + L" --uninstall");
        setRegStr(HKEY_CURRENT_USER, UninstallKey, L"QuietUninstallString",
                  quoted + L" --uninstall --silent");
        setRegDword(HKEY_CURRENT_USER, UninstallKey, L"NoModify", 1);
        setRegDword(HKEY_CURRENT_USER, UninstallKey, L"NoRepair", 1);
        setRegDword(HKEY_CURRENT_USER, UninstallKey, L"EstimatedSize",
                    DWORD(folderSizeKB(exe.parent_path())));
    }

    if (startMenu || desktop) {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (startMenu) createShortcut(shortcutPath(false), exe, L"BZViewer 图像查看器");
        if (desktop) createShortcut(shortcutPath(true), exe, L"BZViewer 图像查看器");
        if (SUCCEEDED(hr)) CoUninitialize();
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return exts.size();
}

inline void unregisterApp(bool removeShortcuts = true, bool removeUninstall = true) {
    auto exts = extensions();
    for (auto &ext : exts) {
        std::wstring pid = progIdFor(ext);
        delRegValue(HKEY_CURRENT_USER, L"Software\\Classes\\" + ext + L"\\OpenWithProgids", pid.c_str());
        RegDeleteTreeW(HKEY_CURRENT_USER, (L"Software\\Classes\\" + pid).c_str());
    }
    delRegValue(HKEY_CURRENT_USER, RegAppsKey, AppName);
    RegDeleteTreeW(HKEY_CURRENT_USER, AppRegKey);
    RegDeleteTreeW(HKEY_CURRENT_USER, AppPathsKey);
    RegDeleteTreeW(HKEY_CURRENT_USER, AppsKey);
    if (removeUninstall) RegDeleteTreeW(HKEY_CURRENT_USER, UninstallKey);
    if (removeShortcuts) {
        removeShortcut(false);
        removeShortcut(true);
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

inline void openDefaultApps() {
    auto rc = reinterpret_cast<INT_PTR>(ShellExecuteW(
        nullptr, L"open", L"ms-settings:defaultapps?registeredAppUser=BZViewer", nullptr, nullptr,
        SW_SHOWNORMAL));
    if (rc <= 32) {
        ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL);
    }
}

inline bool copyRecursive(const fs::path &src, const fs::path &dst) {
    std::error_code ec;
    fs::create_directories(dst, ec);
    if (ec) return false;
    for (auto &e : fs::recursive_directory_iterator(src, ec)) {
        auto rel = fs::relative(e.path(), src, ec);
        if (ec) return false;
        auto target = dst / rel;
        if (e.is_directory(ec)) {
            fs::create_directories(target, ec);
        } else if (e.is_regular_file(ec)) {
            fs::create_directories(target.parent_path(), ec);
            fs::copy_file(e.path(), target, fs::copy_options::overwrite_existing, ec);
        }
        if (ec) return false;
    }
    return true;
}

inline bool samePath(const fs::path &a, const fs::path &b) {
    std::error_code ec;
    auto ca = fs::weakly_canonical(a, ec);
    auto cb = fs::weakly_canonical(b, ec);
    if (ec) return false;
    return _wcsicmp(ca.c_str(), cb.c_str()) == 0;
}

// Schedule removal of `dir` after the current executable exits (used during self-uninstall).
inline void scheduleDeleteDir(const fs::path &dir) {
    if (dir.empty()) return;
    std::wstring cmd =
        L"cmd.exe /c \"ping -n 3 127.0.0.1 >nul & rmdir /s /q \"" + dir.wstring() + L"\"\"";
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                       nullptr, &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}

} // namespace Setup
