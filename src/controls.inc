// Viewer UI: one command table for menu text, keyboard dispatch, hit testing and focus.
Preferences prefs, draft;
Cmd focus = None;
int panel = 0, row = 0, scroll = 0, panelWheel = 0;
bool capturing = false, priorHidden = false, mapDrag = false, selectAll = true, loading = false,
     readMode = false;
float grabX{}, grabY{};
wstring notice, message, number, problem;
uint64_t fileBytes{}, modified{}, clickTime{};
float clickX{}, clickY{};
bool panned = false;
int picking = -1, mouseScroll = 0;
int wheelRemainder[3]{};
static constexpr int General = 1, MousePage = 2, Keys = 3, Details = 4, Percent = 5;
static constexpr UINT_PTR Dismiss = 1240, Loading = 1241, ClickDelay = 1242;
void hint(wstring s) {
    notice = std::move(s);
    SetTimer(hwnd, Dismiss, 1200, nullptr);
    bz_request();
}
wstring shortcut(Cmd c) const { return prefs.keys[c] ? keyName(prefs.keys[c]) : L""; }
wstring label(Cmd c) const {
    if (c == Play)
        return playError          ? L"播放失败 · 重试"
               : animation        ? (paused ? L"继续动图" : L"暂停动图")
               : player.playing() ? L"停止实况"
                                  : L"播放实况";
    if (c == Full && full) return L"退出全屏";
    return commands[c].label;
}
wstring percent() const {
    wchar_t tmp[32];
    swprintf_s(tmp, zoom < .01f ? L"%.3f" : L"%.1f", zoom * 100);
    return tmp;
}
wstring bytesLabel() const {
    wchar_t tmp[40];
    if (fileBytes < 1024) return std::to_wstring(fileBytes) + L" B";
    if (fileBytes >= 1048576)
        swprintf_s(tmp, L"%.1f MB", double(fileBytes) / 1048576);
    else
        swprintf_s(tmp, L"%.1f KB", double(fileBytes) / 1024);
    return tmp;
}
wstring colorLabel() const {
    return !bitmap       ? L"—"
           : previewOnly ? L"RAW 预览"
           : hdr         ? L"HDR · scRGB"
           : floating    ? L"HDR → SDR"
           : base.color  ? L"ICC → sRGB"
                         : L"SDR";
}
wstring dimensions() const {
    return bitmap ? std::to_wstring(width) + L" × " + std::to_wstring(height) : L"—";
}
static wstring shortened(wstring s, size_t n) {
    if (s.size() <= n) return s;
    auto tail = std::min<size_t>(12, n / 2);
    return s.substr(0, n - tail - 1) + L"…" + s.substr(s.size() - tail);
}
bool can(Cmd id) const {
    switch (id) {
    case None:
        return false;
    case First:
    case Last:
    case Prev:
    case Next:
        return !path.empty() && album.can(id == First  ? -2
                                          : id == Last ? 2
                                          : id == Prev ? -1
                                                       : 1,
                                          prefs.opt[Loop], bool(prefs.opt[AcrossFolders]));
    case Sort:
    case Info:
    case Retry:
    case CopyPath:
    case CopyName:
    case Locate:
        return !path.empty();
    case Play:
        return animation || clip;
    case FrameBack:
    case FrameNext:
        return bool(animation);
    case Up:
    case Down:
        return bitmap && viewHeight() * zoom / dpi > area();
    case TurnRight:
    case TurnLeft:
    case TurnAround:
    case MirrorX:
    case MirrorY:
    case RestoreView:
    case Zoom:
    case Actual:
    case Fit:
    case Read:
    case Smaller:
    case Larger:
        return bitmap;
    default:
        return true;
    }
}
bool checked(Cmd id) const {
    return (id == Top && (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST)) || (id == Full && full) ||
           (id == Fit && bitmap && fit) || (id == Read && readMode) ||
           (id == Actual && bitmap && !fit && !readMode && zoom == 1);
}
Layout layout() const {
    Layout l;
    if (path.empty()) {
        l.add(Open, w / 2, h / 2 + 71, 172, 42);
        l.add(Settings, w - 34, 32);
        return l;
    }
    if (!hidden) {
        float y = h - Bar / 2;
        bool compact = w < 860, narrow = w < 560;
        auto add = [&](Cmd c, float a = 36) {
            l.add(c, l.span + a / 2, y, a);
            l.span += a + 4;
        };
        if (!compact) add(Open);
        add(Prev);
        add(Next);
        if (compact) add(Sort, 106);
        if (!narrow) add(Smaller);
        add(Actual, 72);
        add(Zoom);
        if (!narrow) add(Larger);
        add(Fit);
        if (w >= 960) add(TurnRight);
        if (!compact) add(Full);
        add(More);
        l.span += 12;
        for (int i = 0; i < l.n; i++)
            l.items[i].x += (w - l.span) / 2 + 8;
        if (!compact) {
            l.add(Sort, w - 123, y, 104);
            l.add(Info, w - 48, y);
        }
    }
    if (failed) {
        float y = area() / 2 + 61;
        bool next = can(Next);
        l.add(Retry, w / 2 - (next ? 119 : 63), y, 100, 40);
        l.add(Open, w / 2 + (next ? 3 : 55), y, 128, 40);
        if (next) l.add(Next, w / 2 + 125, y, 100, 40);
    }
    if ((clip || animation) && !player.playing()) {
        l.add(Play, 82, 32, 140);
        if (animation) {
            l.add(FrameBack, 176, 32);
            l.add(FrameNext, 302, 32);
        }
    }
    return l;
}
Cmd hit(float x, float y) const {
    auto l = layout();
    for (int i = 0; i < l.n; i++)
        if (l.items[i].contains(x, y)) return l.items[i].id;
    return None;
}
void walk(int dir) {
    auto l = layout();
    int at = dir > 0 ? -1 : 0;
    for (int i = 0; i < l.n; i++)
        if (l.items[i].id == focus) {
            at = i;
            break;
        }
    for (int i = 0; i < l.n; i++) {
        at = (at + dir + l.n) % l.n;
        auto id = l.items[at].id;
        if (l.get(id) != &l.items[at]) continue;
        if (can(id)) {
            focus = id;
            break;
        }
    }
    bz_request();
}
void copyString(const wstring &s) {
    bool ok = false;
    if (OpenClipboard(hwnd)) {
        auto size = (s.size() + 1) * sizeof(wchar_t);
        auto data = GlobalAlloc(GMEM_MOVEABLE, size);
        if (data) {
            if (auto dst = GlobalLock(data)) {
                memcpy(dst, s.c_str(), size);
                GlobalUnlock(data);
                ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data);
            }
            if (!ok) GlobalFree(data);
        }
        CloseClipboard();
    }
    if (panel == Details) dismiss();
    hint(ok ? L"已复制到剪贴板" : L"剪贴板不可用");
}
void setBackdrop(int mode) {
    prefs.opt[Backdrop] = mode;
    hint(wstring(L"透明背景 · ") + backdrops[mode] + (prefs.save() ? L"" : L"（未保存）"));
}
void menu(bool sorting, bool mouse = false) {
    auto m = CreatePopupMenu();
    if (!m) return;
    if (sorting) {
        int k = 0;
        for (auto s :
             {L"名称（自然升序）", L"名称（自然降序）", L"修改时间     最早优先", L"修改时间     最新优先"}) {
            AppendMenuW(m, MF_STRING | (prefs.order == k ? MF_CHECKED : 0), 100 + k, s);
            ++k;
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (prefs.opt[AcrossFolders] ? MF_CHECKED : 0), 205, L"穿透文件夹看图");
    } else {
        auto item = [&](HMENU list, Cmd c) {
            auto s = label(c) + L"\t" + shortcut(c);
            AppendMenuW(list, MF_STRING | (can(c) ? 0 : MF_GRAYED) | (checked(c) ? MF_CHECKED : 0), 1 + c,
                        s.c_str());
        };
        auto group = [&](const wchar_t *name, std::initializer_list<Cmd> ids) {
            auto sub = CreatePopupMenu();
            for (auto c : ids)
                item(sub, c);
            AppendMenuW(m, MF_POPUP, UINT_PTR(sub), name);
        };
        item(m, Open);
        if (!path.empty()) {
            item(m, Retry);
            item(m, Info);
            item(m, Sort);
            {
                auto sub = CreatePopupMenu();
                for (auto c : {First, Prev, Next, Last})
                    item(sub, c);
                AppendMenuW(sub, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(sub, MF_STRING | (prefs.opt[AcrossFolders] ? MF_CHECKED : 0), 205,
                            L"穿透文件夹看图");
                AppendMenuW(m, MF_POPUP, UINT_PTR(sub), L"浏览");
            }
            group(L"文件", {CopyPath, CopyName, Locate});
        }
        if (bitmap) {
            group(L"旋转与镜像（仅查看）", {TurnRight, TurnLeft, TurnAround, MirrorX, MirrorY, RestoreView});
            auto bg = CreatePopupMenu();
            for (int k = 0; k < choices(Backdrop); ++k)
                AppendMenuW(bg, MF_STRING | (prefs.opt[Backdrop] == k ? MF_CHECKED : 0), 210 + k,
                            backdrops[k]);
            AppendMenuW(bg, MF_SEPARATOR, 0, nullptr);
            item(bg, CycleBackdrop);
            AppendMenuW(m, MF_POPUP, UINT_PTR(bg), L"透明图片背景");
            group(L"缩放与阅读", {Smaller, Larger, Fit, Actual, Zoom, Read, Up, Down});
            if (animation || clip) item(m, Play);
            if (animation) group(L"逐帧查看", {FrameBack, FrameNext});
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        item(m, Top);
        item(m, Full);
        item(m, Toolbar);
        item(m, Focus);
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        item(m, Settings);
        {
            auto sys = CreatePopupMenu();
            AppendMenuW(sys, MF_STRING, 200, L"设为默认看图（打开系统设置）");
            AppendMenuW(sys, MF_STRING, 201, L"注册图像格式关联");
            AppendMenuW(sys, MF_STRING | (Setup::isRegistered() ? 0 : MF_GRAYED), 202,
                        L"取消图像格式关联");
            AppendMenuW(m, MF_POPUP, UINT_PTR(sys), L"系统集成");
        }
        item(m, Help);
        item(m, Exit);
    }
    POINT pt{};
    if (mouse)
        GetCursorPos(&pt);
    else {
        auto l = layout();
        auto b = l.get(sorting ? Sort : More);
        pt = {LONG((b ? b->x : w / 2) * dpi), LONG((b ? b->y - 22 : h / 2) * dpi)};
        ClientToScreen(hwnd, &pt);
    }
    auto id = TrackPopupMenuEx(
        m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | (mouse ? 0 : TPM_BOTTOMALIGN | TPM_RIGHTALIGN),
        pt.x, pt.y, hwnd, nullptr);
    DestroyMenu(m);
    hover = None;
    if (id == 200) {
        auto exe = Setup::currentExe();
        bool inInstallDir = Setup::samePath(exe.parent_path(), Setup::defaultInstallDir());
        if (!Setup::isRegistered()) Setup::registerApp(exe, inInstallDir, inInstallDir, false);
        Setup::openDefaultApps();
        hint(L"已打开系统默认应用设置");
    } else if (id == 201) {
        auto exe = Setup::currentExe();
        bool inInstallDir = Setup::samePath(exe.parent_path(), Setup::defaultInstallDir());
        auto n = Setup::registerApp(exe, inInstallDir, inInstallDir, false);
        hint(L"已注册 " + std::to_wstring(n) + L" 种图像格式");
    } else if (id == 202) {
        Setup::unregisterApp(false, false);
        hint(L"已取消图像格式关联");
    } else if (id == 205) {
        prefs.opt[AcrossFolders] = !prefs.opt[AcrossFolders];
        if (!prefs.save())
            hint(L"未能保存穿透设置");
        else
            hint(prefs.opt[AcrossFolders] ? L"已开启穿透文件夹看图" : L"已关闭穿透文件夹看图");
    } else if (id >= 210 && id < 210 + choices(Backdrop)) {
        setBackdrop(id - 210);
    } else if (id >= 100 && id <= 103) {
        prefs.order = id - 100;
        if (!prefs.save()) hint(L"未能保存排序偏好");
        album.invalidate();
        beginNavigation();
    } else if (id > 0)
        action(Cmd(id - 1));
    bz_request();
}
void clampPan() {
    auto limit = [](float v, float diff) {
        float m = std::max(0.f, diff / 2);
        return std::clamp(v, -m, m);
    };
    dx = limit(dx, viewWidth() * zoom / dpi - w);
    dy = limit(dy, viewHeight() * zoom / dpi - area());
}
float factor() const { return prefs.opt[Step] == 0 ? 1.1f : prefs.opt[Step] == 1 ? 1.25f : 1.5f; }
void cancelClick() {
    KillTimer(hwnd, ClickDelay);
    clickTime = 0;
}
void action(Cmd id) {
    cancelClick();
    if (!can(id)) return;
    if (player.playing() && id != Play && id != Top) toggleMedia();
    switch (id) {
    case TurnRight:
    case TurnLeft:
    case TurnAround:
    case MirrorX:
    case MirrorY:
    case RestoreView:
        transformPhoto(id);
        break;
    case CycleBackdrop:
        setBackdrop((prefs.opt[Backdrop] + 1) % choices(Backdrop));
        break;
    case Open:
        choose();
        break;
    case Prev:
    case Next:
    case First:
    case Last:
        step(id == Prev ? -1 : id == Next ? 1 : id == First ? -2 : 2);
        break;
    case Actual:
    case Smaller:
    case Larger:
    case Read: {
        float z = id == Actual    ? 1.f
                  : id == Smaller ? zoom / factor()
                  : id == Larger  ? zoom * factor()
                                  : w * dpi / viewWidth();
        scaleAt(z, w / 2, area() / 2);
        fit = false;
        readMode = id == Read;
        if (readMode) {
            dx = 0;
            dy = std::max(0.f, (viewHeight() * zoom / dpi - area()) / 2);
            SetTimer(hwnd, Refine, 120, nullptr);
        }
        break;
    }
    case Up:
    case Down:
        dy += (id == Up ? 1 : -1) * area() * .9f;
        clampPan();
        SetTimer(hwnd, Refine, 60, nullptr);
        break;
    case Fit:
        reset();
        refine();
        break;
    case Full:
        toggleFull();
        break;
    case Top: {
        bool active = checked(Top);
        SetWindowPos(hwnd, active ? HWND_NOTOPMOST : HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        hint(active ? L"已取消置顶" : L"窗口已置顶");
        break;
    }
    case Toolbar:
        hidden = !hidden;
        focus = None;
        SetTimer(hwnd, Refine, 120, nullptr);
        break;
    case Focus:
        if (focus != None)
            focus = None;
        else {
            hidden = false;
            walk(1);
        }
        break;
    case Retry:
        album.invalidate();
        open(path, true);
        break;
    case More:
    case Sort:
        menu(id == Sort);
        break;
    case CopyPath:
    case CopyName:
        copyString(id == CopyPath ? path.wstring() : path.filename().wstring());
        break;
    case Locate: {
        auto pidl = ILCreateFromPathW(path.c_str());
        if (!pidl || FAILED(SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0))) hint(L"无法定位文件");
        if (pidl) ILFree(pidl);
        break;
    }
    case Info:
    case Settings:
    case Help:
    case Zoom:
        draft = prefs;
        picking = -1;
        panel = id == Info ? Details : id == Zoom ? Percent : id == Settings ? General : Keys;
        row = scroll = panelWheel = 0;
        capturing = false;
        message.clear();
        number = percent();
        selectAll = true;
        hover = None;
        break;
    case Play:
        toggleMedia();
        break;
    case FrameBack:
    case FrameNext:
        if (!paused) toggleMedia();
        setFrame((index + (id == FrameNext ? 1 : animation->delays.size() - 1)) % animation->delays.size());
        break;
    case Exit:
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        break;
    default:
        break;
    }
    bz_request();
}
void mouseAction(Option gesture) {
    cancelClick();
    if (panel || mapDrag || drag) return;
    focus = None;
    int mode = prefs.opt[gesture];
    switch (mode) {
    case Disabled:
        return;
    case ToggleSize:
        action(fit ? Actual : Fit);
        return;
    case Context:
        if (player.playing()) toggleMedia();
        menu(false, true);
        return;
    case Maximize:
        if (full) toggleFull();
        ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
        return;
    case CloseImage:
        if (path.empty()) return;
        album.invalidate();
        open({});
        return;
    default:
        action(mouseChoices[mode].command);
    }
}
void wheelInput(int delta, UINT modifiers, POINT pt) {
    cancelClick();
    Option binding = (modifiers & MK_CONTROL) ? CtrlWheel : (modifiers & MK_SHIFT) ? ShiftWheel : Wheel;
    int mode = prefs.opt[binding];
    if (mode == WheelOff || !delta) return;
    if (failed && binding == Wheel && mode == WheelZoom) mode = WheelBrowse;
    if (prefs.opt[Reverse]) delta = -delta;
    float notches = delta / float(WHEEL_DELTA);
    if (mode == WheelZoom) {
        ScreenToClient(hwnd, &pt);
        scaleAt(zoom * std::pow(factor(), notches), pt.x / dpi, pt.y / dpi);
        return;
    }
    if (mode == WheelVertical || mode == WheelHorizontal) {
        if (!bitmap || fit || player.playing()) return;
        float oldX = dx, oldY = dy;
        if (mode == WheelVertical)
            dy += notches * area() * .15f;
        else
            dx += notches * w * .15f;
        clampPan();
        if (dx != oldX || dy != oldY) {
            startup.launch(hwnd, bench || trace);
            SetTimer(hwnd, Refine, 60, nullptr);
            bz_request();
        }
        return;
    }
    // Precision wheels may emit partial notches. Don't mix different modifiers.
    auto &rest = wheelRemainder[binding == Wheel ? 0 : binding == CtrlWheel ? 1 : 2];
    rest += delta;
    while (abs(rest) >= WHEEL_DELTA) {
        bool back = rest > 0;
        rest += back ? -WHEEL_DELTA : WHEEL_DELTA;
        action(mode == WheelBrowse ? (back ? Prev : Next)
               : mode == WheelPage ? (back ? Up : Down)
                                   : (back ? FrameBack : FrameNext));
    }
}
struct MapData {
    Box box{}, view{};
};
MapData overview() const {
    if (!bitmap || !prefs.opt[Mini] || player.playing() || fit) return {};
    float a = viewWidth() * zoom / dpi, b = viewHeight() * zoom / dpi;
    if (a <= w && b <= area()) return {};
    float s = std::min({160.f / a, w * .25f / a, 120.f / b, area() * .4f / b});
    float mw = a * s, mh = b * s;
    float x = w - 12 - mw / 2, y = area() - 12 - mh / 2;
    float left = std::round(((w - a) / 2 + dx) * dpi) / dpi,
          top = std::round(((area() - b) / 2 + dy) * dpi) / dpi;
    auto frame = [](float side, float start, float extent, float viewport, float center, float scale) {
        float lo = std::clamp(-start, 0.f, extent), hi = std::clamp(viewport - start, 0.f, extent);
        return std::pair{center + ((lo + hi) / 2 - extent / 2) * scale, std::min(side, (hi - lo) * scale)};
    };
    auto [cx, fw] = frame(mw, left, a, w, x, s);
    auto [cy, fh] = frame(mh, top, b, area(), y, s);
    return {{x, y, mw, mh}, {cx, cy, fw, fh}};
}
void panMap(float x, float y) {
    auto m = overview().box;
    if (m.a <= 0) return;
    dx = (m.x - x + grabX) / m.a * viewWidth() * zoom / dpi;
    dy = (m.y - y + grabY) / m.b * viewHeight() * zoom / dpi;
    clampPan();
    bz_request();
}
void drawOverview() {
    auto [m, v] = overview();
    if (!m.a) return;
    surfaceCard(m.x, m.y, m.a + 10, m.b + 10, 8, 0.95f);
    drawPhoto(m.x - m.a / 2, m.y - m.b / 2, m.a, m.b, false);
    // Double-stroke monochrome viewport frame stays crisp on both bright and dark images.
    outline(v.x, v.y, v.a + 2, v.b + 2, 2, 0x000000, 1.5f, 0.55f);
    outline(v.x, v.y, v.a, v.b, 1.5f, 0xFFFFFF, 1.75f, 0.95f);
}
void failedPage() {
    auto &t = th();
    auto y = area() / 2;
    if (waitingForImage) {
        text(L"当前文件夹暂无图片", titleSmall.Get(), w / 2, y - 32, w - 32, t.text);
        text(L"等待新图片，或打开其他文件夹中的图片", body.Get(), w / 2, y + 6, w - 32, t.textSecondary);
        return;
    }
    // Minimal circular status emblem with macOS system red strictly for error semantics.
    pill(w / 2, y - 82, 48, 48, 24, t.dangerBg);
    outline(w / 2, y - 82, 48, 48, 24, t.danger, 1.25f, 0.35f);
    text(L"\uE783", icons.Get(), w / 2, y - 82, 48, t.danger);
    text(L"无法打开  " + shortened(path.filename().wstring(), size_t(std::max(12.f, (w - 150) / 18))),
         titleSmall.Get(), w / 2, y - 32, w - 32, t.text);
    text(problem, body.Get(), w / 2, y + 6, w - 32, t.textSecondary);
}
void bar() {
    auto &t = th();
    auto l = layout();
    float cy = h - Bar / 2;
    if (l.span) {
        surfaceCard(w / 2, cy, l.span, 52, 16, 1.0f);
        // Hairline vertical group dividers inside the floating toolbar pill (without shifting hit-boxes).
        auto isGroupBreak = [](Cmd a, Cmd b) {
            return (a == Open && b == Prev) || (a == Next && (b == Smaller || b == Actual)) ||
                   (a == Sort && (b == Smaller || b == Actual)) ||
                   ((a == Larger || a == Zoom) && b == Fit) || ((a == Full || a == Fit) && b == More);
        };
        for (int i = 0; i + 1 < l.n; ++i) {
            auto &a = l.items[i], &b = l.items[i + 1];
            if (fabsf(a.y - cy) < 1 && fabsf(b.y - cy) < 1 && b.x > a.x && isGroupBreak(a.id, b.id)) {
                float gx = (a.x + a.a / 2 + b.x - b.a / 2) / 2;
                line(gx, cy - 11, gx, cy + 11, t.separator, 1.f);
            }
        }
        if (w >= 860) {
            auto ext = Formats::ext(path);
            if (!ext.empty()) ext.erase(0, 1);
            CharUpperBuffW(ext.data(), DWORD(ext.size()));
            if (!ext.empty()) {
                pill(45, cy, 56, 24, 6, t.badgeBg);
                outline(45, cy, 56, 24, 6, t.badgeBorder, 1.f);
                text(ext, captionMedium.Get(), 45, cy, 52, t.text);
            }
            textRect(dimensions(), caption.Get(), 82, cy - 16, 192, cy + 16, t.textSecondary,
                     DWRITE_TEXT_ALIGNMENT_LEADING);
            if (w >= 1010)
                textRect(bytesLabel(), caption.Get(), 190, cy - 16, 268, cy + 16, t.textSecondary,
                         DWRITE_TEXT_ALIGNMENT_LEADING);
            if (w >= 1100) {
                auto cl = colorLabel();
                if (cl != L"—") {
                    textRect(cl, caption.Get(), w - 294, cy - 16, w - 188, cy + 16, t.textSecondary,
                             DWRITE_TEXT_ALIGNMENT_TRAILING);
                }
            }
        }
    }
    if (animation) {
        surfaceCard(239, 32, 80, 34, 10, 0.75f);
        text(std::to_wstring(index + 1) + L" / " + std::to_wstring(animation->delays.size()),
             captionMedium.Get(), 239, 32, 76, t.text);
    }
    const Button *tip = nullptr;
    for (int i = 0; i < l.n; i++) {
        auto &b = l.items[i];
        auto c = b.id;
        bool active = can(c), over = hover == c && active, selected = checked(c);
        bool err = failed && b.y != cy;
        bool floatingBtn = b.y != cy && !err;
        if (path.empty() && c == Open) continue;
        UINT color = active ? (selected ? t.text : t.text) : t.textMuted;
        wstring s = commands[c].glyph;
        bool glyph = true;
        if (c == Actual || c == Sort || c == Play || err) {
            glyph = false;
            s = c == Actual ? (bitmap ? percent() + L"%" : L"—")
                : c == Sort ? album.position()
                : c == Play ? label(c) + (shortcut(c).empty() ? L"" : L" · " + shortcut(c))
                : c == Open ? L"打开其他图片"
                            : label(c);
        }
        if (c == Full && full) s = L"\uE73F";
        bool rightCapsule = !path.empty() && (c == Sort || c == Info) && fabsf(b.y - cy) < 1 && w >= 860;
        if (err) {
            bool accent = c == Next;
            if (!t.dark || !accent) shadowPill(b.x, b.y, b.a, b.b, 10, 0.65f);
            pill(b.x, b.y, b.a, b.b, 10,
                 accent ? (over ? t.primaryHover : t.primaryBg) : (over ? t.hover : t.surface));
            if (!accent) outline(b.x, b.y, b.a, b.b, 10, t.border, 1.f);
            color = accent ? t.primaryFg : t.text;
        } else if (c == Play || floatingBtn) {
            if (path.empty() && c == Settings) {
                if (over) {
                    pill(b.x, b.y, b.a, b.b, 10, t.hover);
                    outline(b.x, b.y, b.a, b.b, 10, t.border, 1.f);
                } else {
                    pill(b.x, b.y, b.a, b.b, 10, t.surface, t.dark ? 0.65f : 0.75f);
                    outline(b.x, b.y, b.a, b.b, 10, t.border, 1.f, 0.8f);
                }
                color = over ? t.text : t.textSecondary;
            } else {
                surfaceCard(b.x, b.y, b.a, b.b, 10, 0.75f);
                if (over) pill(b.x, b.y, b.a - 2, b.b - 2, 9, t.hover);
                color = active ? t.text : t.textMuted;
            }
        } else if (rightCapsule) {
            if (c == Sort) {
                surfaceCard(b.x, b.y, b.a, b.b, 12, 0.75f);
                if (over) pill(b.x, b.y, b.a - 2, b.b - 2, 11, t.hover);
            } else {
                surfaceCard(b.x, b.y, b.a, b.b, 12, 0.75f);
                if (over) pill(b.x, b.y, b.a - 2, b.b - 2, 11, t.hover);
            }
            color = active ? t.text : t.textMuted;
        } else if (over || selected || c == Sort) {
            pill(b.x, b.y, b.a, b.b, 9,
                 selected ? (over ? t.hover : t.softSelected)
                 : over   ? t.hover
                          : t.surfaceAlt);
            if (selected) outline(b.x, b.y, b.a, b.b, 9, t.borderStrong, 1.f);
        }
        auto fmt = glyph ? icons.Get() : (selected || (err && c == Next) || c == Sort ? captionMedium.Get() : caption.Get());
        text(s, fmt, b.x, b.y, b.a - 2, color);
        if (c == Sort && prefs.opt[AcrossFolders]) {
            pill(b.x - b.a / 2 + 11.f, b.y, 4.5f, 4.5f, 2.25f, t.text, 0.85f);
        }
        if ((over || focus == c) && !err) tip = &b;
    }
    if (auto b = l.get(focus)) outline(b->x, b->y, b->a + 3, b->b + 3, 11, t.focusRing, 1.75f, 0.85f);
    if (tip && !panel) {
        auto c = tip->id;
        auto lbl = c == Sort && prefs.opt[AcrossFolders] ? wstring(L"目录排序 · 已开启穿透") : label(c);
        auto sc = shortcut(c);
        float scW = sc.empty() ? 0.f : std::max(34.f, sc.size() * 7.2f + 14.f);
        float tw = std::clamp(lbl.size() * 13.f + scW + (sc.empty() ? 26.f : 38.f), 88.f, 236.f);
        float x = std::clamp(tip->x, tw / 2 + 8, w - tw / 2 - 8);
        float y = tip->y + (tip->y < 70 ? 46 : -50);
        surfaceCard(x, y, tw, 32, 9, 0.85f);
        if (sc.empty()) {
            text(lbl, caption.Get(), x, y, tw - 12, t.text);
        } else {
            float left = x - tw / 2 + 12;
            textRect(lbl, caption.Get(), left, y - 15, x + tw / 2 - scW - 12, y + 15, t.text,
                     DWRITE_TEXT_ALIGNMENT_LEADING);
            float kx = x + tw / 2 - 10 - scW / 2;
            pill(kx, y, scW, 20, 5, t.surfaceAlt);
            outline(kx, y, scW, 20, 5, t.border, 1.f);
            text(sc, caption.Get(), kx, y, scW - 4, t.textSecondary);
        }
    }
    if (!notice.empty() && !panel) {
        float nw = std::clamp(notice.size() * 12.f + 40.f, 108.f, 320.f);
        float ny = area() - 40;
        shadowPill(w / 2, ny, nw, 34, 17, 0.8f);
        pill(w / 2, ny, nw, 34, 17, t.primaryBg, 0.96f);
        text(notice, captionMedium.Get(), w / 2, ny, nw - 16, t.primaryFg);
    }
}
