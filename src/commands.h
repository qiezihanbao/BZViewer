#pragma once
#include <fstream>
#include <iomanip>
namespace UI {
enum Cmd {
    Open,
    Prev,
    Next,
    Smaller,
    Actual,
    Larger,
    Fit,
    Full,
    Play,
    Zoom,
    Sort,
    Info,
    Settings,
    More,
    Retry,
    First,
    Last,
    Read,
    Up,
    Down,
    FrameBack,
    FrameNext,
    CopyPath,
    CopyName,
    Locate,
    Top,
    Toolbar,
    Focus,
    Help,
    Exit,
    TurnRight,
    TurnLeft,
    TurnAround,
    MirrorX,
    MirrorY,
    RestoreView,
    CycleBackdrop,
    Count,
    None = -1
};
constexpr int Ctrl = 256, Shift = 512;
struct Command {
    const char *id;
    const wchar_t *label;
    int key;
    const wchar_t *glyph = L"";
    bool repeat = false;
};
inline constexpr Command commands[] = {{"open", L"打开图片", Ctrl + 'O', L"\uE8E5"},
                                       {"prev", L"上一张", VK_LEFT, L"\uE76B", true},
                                       {"next", L"下一张", VK_RIGHT, L"\uE76C", true},
                                       {"out", L"缩小", VK_OEM_MINUS, L"\uE738", true},
                                       {"actual", L"原始尺寸", '1'},
                                       {"in", L"放大", VK_OEM_PLUS, L"\uE710", true},
                                       {"fit", L"适应窗口", '0', L"\uE9A6"},
                                       {"full", L"全屏", VK_F11, L"\uE740"},
                                       {"play", L"播放 / 暂停", 'L'},
                                       {"zoom", L"精确缩放", 'Z', L"\uE70D"},
                                       {"sort", L"目录排序", 'S'},
                                       {"info", L"图片信息", 'I', L"\uE946"},
                                       {"settings", L"设置", Ctrl + VK_OEM_COMMA, L"\uE713"},
                                       {"more", L"更多操作", VK_APPS, L"\uE712"},
                                       {"retry", L"重新加载", VK_F5},
                                       {"first", L"第一张", VK_HOME},
                                       {"last", L"最后一张", VK_END},
                                       {"read", L"适宽阅读", 'W'},
                                       {"up", L"向上翻屏", VK_PRIOR, L"", true},
                                       {"down", L"向下翻屏", VK_NEXT, L"", true},
                                       {"framePrev", L"上一帧", VK_OEM_4, L"\uE892", true},
                                       {"frameNext", L"下一帧", VK_OEM_6, L"\uE893", true},
                                       {"copyPath", L"复制完整路径", Ctrl + Shift + 'C'},
                                       {"copyName", L"复制文件名", Ctrl + 'C'},
                                       {"locate", L"打开文件位置", Ctrl + 'E'},
                                       {"top", L"窗口置顶", 'T'},
                                       {"bar", L"显隐工具栏", VK_TAB},
                                       {"focus", L"工具栏焦点", VK_F6},
                                       {"help", L"快捷键", VK_F1},
                                       {"exit", L"退出看图", Ctrl + 'Q'},
                                       {"turnRight", L"顺时针旋转 90°", 'R', L"\uE7AD"},
                                       {"turnLeft", L"逆时针旋转 90°", Shift | 'R'},
                                       {"turnAround", L"旋转 180°", Ctrl | 'R'},
                                       {"mirrorX", L"水平镜像", 'H'},
                                       {"mirrorY", L"垂直镜像", 'V'},
                                       {"restoreView", L"还原方向并适屏", 'U'},
                                       {"cycleBackdrop", L"切换透明背景", 'G'}};
static_assert(std::size(commands) == Count);
inline int normalize(int k) {
    if (k == VK_ADD || k == (Shift | VK_OEM_PLUS)) return VK_OEM_PLUS;
    if (k == VK_SUBTRACT) return VK_OEM_MINUS;
    if (k == VK_NUMPAD0 || k == VK_NUMPAD1) return k - VK_NUMPAD0 + '0';
    return k;
}
inline int chord(int vk) {
    return normalize(vk | (GetKeyState(VK_CONTROL) < 0 ? Ctrl : 0) | (GetKeyState(VK_SHIFT) < 0 ? Shift : 0));
}
inline bool valid(int k) {
    int v = k & 255;
    return k > 0 && k < 1024 && k == normalize(k) && k != VK_SPACE && k != VK_RETURN && k != VK_BACK &&
           k != VK_DELETE && k != (Ctrl | VK_OEM_COMMA) &&
           ((v >= '0' && v <= '9') || (v >= 'A' && v <= 'Z') || (v >= VK_F1 && v <= VK_F12) ||
            (v >= VK_PRIOR && v <= VK_DOWN) || (v >= VK_OEM_1 && v <= VK_OEM_3) ||
            (v >= VK_OEM_4 && v <= VK_OEM_7) || v == VK_TAB || v == VK_APPS || v == VK_SPACE);
}
inline wstring keyName(int key) {
    if (!key) return L"未绑定";
    wstring name = (key & Ctrl) ? L"Ctrl+" : L"";
    if (key & Shift) name += L"Shift+";
    int v = key & 255;
    switch (v) {
    case VK_OEM_PLUS:
        return name + L"+";
    case VK_OEM_MINUS:
        return name + L"−";
    case VK_LEFT:
        return name + L"←";
    case VK_RIGHT:
        return name + L"→";
    case VK_UP:
        return name + L"↑";
    case VK_DOWN:
        return name + L"↓";
    case VK_PRIOR:
        return name + L"PgUp";
    case VK_NEXT:
        return name + L"PgDn";
    case VK_APPS:
        return name + L"菜单键";
    case VK_OEM_COMMA:
        return name + L",";
    }
    wchar_t buf[48]{};
    GetKeyNameTextW(LONG(MapVirtualKeyW(v, MAPVK_VK_TO_VSC) << 16) |
                        ((v == VK_HOME || v == VK_END) ? 1 << 24 : 0),
                    buf, 48);
    return name + buf;
}
// Keep opt0..opt7 and the original Wheel/Double values compatible with V6.1.
enum Option {
    Loop,
    Mini,
    Hint,
    AutoPlay,
    Wheel,
    Double,
    Reverse,
    Step,
    Single,
    Middle,
    RightClick,
    SideBack,
    SideForward,
    CtrlWheel,
    ShiftWheel,
    AcrossFolders,
    Backdrop,
    Options
};
inline constexpr Option generalRows[] = {Loop, Mini, Hint, AutoPlay, Reverse, Step, AcrossFolders, Backdrop};
inline constexpr Option mouseRows[] = {Single,      Double, Middle,    RightClick, SideBack,
                                       SideForward, Wheel,  CtrlWheel, ShiftWheel};
inline constexpr const wchar_t *labels[] = {L"首尾循环浏览",
                                            L"放大时显示鸟瞰图",
                                            L"隐藏工具栏时提示倍率",
                                            L"自动播放动图",
                                            L"滚轮",
                                            L"左键双击",
                                            L"反转滚轮方向",
                                            L"缩放步长",
                                            L"左键单击",
                                            L"中键单击",
                                            L"右键单击",
                                            L"侧键 1 · 后退",
                                            L"侧键 2 · 前进",
                                            L"Ctrl + 滚轮",
                                            L"Shift + 滚轮",
                                            L"穿透文件夹看图",
                                            L"透明图片背景"};
inline constexpr const wchar_t *backdrops[] = {L"跟随主题", L"棋盘格", L"纯白", L"纯黑"};
static_assert(std::size(labels) == Options);
enum WheelMode {
    WheelZoom,
    WheelBrowse,
    WheelVertical,
    WheelHorizontal,
    WheelPage,
    WheelFrame,
    WheelOff,
    WheelModes
};
inline constexpr const wchar_t *wheelNames[] = {L"缩放图片", L"切换图片", L"上下滚动", L"左右滚动",
                                                L"上下翻屏", L"逐帧查看", L"无操作"};
static_assert(std::size(wheelNames) == WheelModes);
enum MouseMode {
    ToggleSize,
    ToggleFull,
    Disabled,
    BackImage,
    ForwardImage,
    Context,
    Maximize,
    CloseImage,
    MouseExit,
    MouseFit,
    MouseActual,
    MouseRead,
    MouseZoom,
    MousePlay,
    MouseBar,
    MouseInfo,
    MouseTop,
    MouseOpen,
    MouseSettings,
    MouseCopy,
    MouseLocate,
    MouseModes
};
struct MouseChoice {
    Cmd command;
    const wchar_t *name = nullptr;
};
inline constexpr MouseChoice mouseChoices[] = {{None, L"原大 / 适屏"},
                                               {Full, L"全屏 / 退出全屏"},
                                               {None, L"无操作"},
                                               {Prev},
                                               {Next},
                                               {More, L"右键菜单"},
                                               {None, L"最大化 / 还原"},
                                               {None, L"关闭当前图片"},
                                               {Exit},
                                               {Fit},
                                               {Actual},
                                               {Read},
                                               {Zoom},
                                               {Play},
                                               {Toolbar},
                                               {Info},
                                               {Top},
                                               {Open},
                                               {Settings},
                                               {CopyPath},
                                               {Locate}};
static_assert(std::size(mouseChoices) == MouseModes);
inline bool wheelOption(Option o) { return o == Wheel || o == CtrlWheel || o == ShiftWheel; }
inline int choices(Option o) {
    if (o == Backdrop) return int(std::size(backdrops));
    if (wheelOption(o)) return WheelModes;
    if (o == Double || (o >= Single && o <= SideForward)) return MouseModes;
    return o == Step ? 3 : 2;
}
inline const wchar_t *choiceName(Option o, int i) {
    if (o == Backdrop) return backdrops[i];
    if (wheelOption(o)) return wheelNames[i];
    auto entry = mouseChoices[i];
    return entry.name ? entry.name : commands[entry.command].label;
}
struct Preferences {
    std::array<int, Count> keys{};
    std::array<int, Options> opt{1,         1,        1,          1,       WheelZoom, ToggleSize,   0,
                                 1,         Disabled, ToggleSize, Context, BackImage, ForwardImage, WheelZoom,
                                 WheelZoom, 0};
    int order{};
    Preferences() {
        for (int i = 0; i < Count; ++i)
            keys[i] = commands[i].key;
    }
    Cmd lookup(int code) const {
        if (code == VK_SPACE) return Fit;
        if (code)
            for (int i = 0; i < Count; ++i)
                if (keys[i] == code) return Cmd(i);
        return None;
    }
    static fs::path file() {
        wchar_t dir[32768];
        auto n = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, 32768);
        return !n || n >= 32768 ? fs::path{} : fs::path(dir) / L"BZViewer/settings-v1.ini";
    }
    void load() {
        std::ifstream in(file());
        std::string field;
        int value;
        Preferences temp;
        std::array<bool, Count> configured{};
        while (in >> field >> value) {
            if (field == "order" && value >= 0 && value < 4) temp.order = value;
            for (int i = 0; i < Options; i++)
                if (field == "opt" + std::to_string(i) && value >= 0 && value < choices(Option(i)))
                    temp.opt[i] = value;
            for (int i = 0; i < Count; i++)
                if (i != Settings && field == commands[i].id && (!value || valid(value))) {
                    temp.keys[i] = value;
                    configured[i] = true;
                }
        }
        // Older profiles may already use one of the newly introduced keys.
        for (int i = TurnRight; i < Count; ++i) {
            if (configured[i]) continue;
            for (int j = 0; j < Count; ++j)
                if (i != j && temp.keys[i] == temp.keys[j]) temp.keys[i] = 0;
        }
        for (int i = 0; i < Count; i++)
            if (temp.keys[i] && temp.lookup(temp.keys[i]) != i) return;
        *this = temp;
    }
    bool save() const {
        auto target = file();
        if (target.empty()) return false;
        std::error_code ec;
        fs::create_directories(target.parent_path(), ec);
        if (ec) return false;
        auto tmp = target;
        tmp += std::to_wstring(GetCurrentProcessId()) + L".tmp";
        std::ofstream out(tmp);
        out << "order " << order << '\n';
        for (int i = 0; i < Options; ++i)
            out << "opt" << i << ' ' << opt[i] << '\n';
        for (int i = 0; i < Count; ++i)
            out << commands[i].id << ' ' << keys[i] << '\n';
        out.close();
        return out && MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
};
struct Box {
    float x, y, a, b;
    bool contains(float u, float v) const { return fabsf(u - x) <= a / 2 && fabsf(v - y) <= b / 2; }
};
struct Button : Box {
    Cmd id;
};
struct Layout {
    std::array<Button, 20> items{};
    int n = 0;
    float span = 0;
    void add(Cmd id, float x, float y, float a = 36, float b = 36) { items[n++] = {{x, y, a, b}, id}; }
    const Button *get(Cmd id) const {
        for (int i = 0; i < n; i++)
            if (items[i].id == id) return &items[i];
        return nullptr;
    }
};
} // namespace UI
