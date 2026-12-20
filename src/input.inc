// FluXent enables mouse-in-pointer and consumes WM_POINTER* in its window proc.
// Let Windows promote mouse pointers to the WM_MOUSE* path used below instead.
case WM_POINTERENTER:
case WM_POINTERLEAVE:
case WM_POINTERDOWN:
case WM_POINTERUPDATE:
case WM_POINTERUP:
case WM_POINTERCAPTURECHANGED:
case WM_POINTERWHEEL:
case WM_POINTERHWHEEL: {
    POINTER_INPUT_TYPE type{};
    if (GetPointerType(GET_POINTERID_WPARAM(wp), &type) && type == PT_MOUSE)
        return DefWindowProcW(hwnd, msg, wp, lp);
    break;
}
case WM_CONTEXTMENU:
if (!panel && !drag && !mapDrag) {
    POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    ScreenToClient(hwnd, &pt);
    if (lp != -1 && pt.y >= 0 && pt.y / dpi < area() && !path.empty() && hit(pt.x / dpi, pt.y / dpi) == None)
        mouseAction(RightClick);
    else {
        cancelClick();
        if (player.playing()) toggleMedia();
        menu(false, lp != -1);
    }
}
return 0;
case WM_XBUTTONDOWN:
case WM_MBUTTONDOWN:
if (!panel && !path.empty() && y >= 0 && y < area() && hit(x, y) == None)
    mouseAction(msg == WM_MBUTTONDOWN ? Middle : GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? SideBack : SideForward);
return msg == WM_XBUTTONDOWN ? TRUE : 0;
case WM_XBUTTONUP:
return TRUE;
case WM_MOUSEWHEEL: {
    int delta = GET_WHEEL_DELTA_WPARAM(wp);
    if (panel) {
        if (settingsPage() && !capturing) {
            panelWheel += delta;
            int lines = panelWheel / WHEEL_DELTA * 3;
            panelWheel %= WHEEL_DELTA;
            if (lines) {
                int next = std::clamp(scroll - lines, 0, std::max(0, count() - rows()));
                int offset = row - scroll;
                scroll = next;
                scrollTo(scroll + offset);
            }
        }
        return 0;
    }
    if (!drag && !mapDrag) wheelInput(delta, GET_KEYSTATE_WPARAM(wp), {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
    return 0;
}
case WM_LBUTTONDOWN: {
    if (panel) {
        dialog(false, x, y);
        bz_request();
        return 0;
    }
    focus = None;
    if (player.playing() && y < area()) {
        toggleMedia();
        return 0;
    }
    Cmd i = hit(x, y);
    auto [m, v] = overview();
    if (i != None) {
        action(i);
    } else if (m.a && m.contains(x, y)) {
        cancelClick();
        grabX = grabY = 0;
        if (v.contains(x, y)) {
            grabX = x - v.x;
            grabY = y - v.y;
        }
        mapDrag = true;
        SetCapture(hwnd);
        panMap(x, y);
    } else if (bitmap && y < area()) {
        auto now = GetTickCount64();
        bool twice = clickTime && now - clickTime <= GetDoubleClickTime() &&
                     fabsf(x - clickX) * dpi <= GetSystemMetrics(SM_CXDOUBLECLK) * .5f &&
                     fabsf(y - clickY) * dpi <= GetSystemMetrics(SM_CYDOUBLECLK) * .5f;
        if (twice && prefs.opt[Double] != Disabled) {
            mouseAction(Double);
            return 0;
        }
        cancelClick();
        panned = false;
        clickX = lastX = x;
        clickY = lastY = y;
        drag = true;
        SetCapture(hwnd);
    }
    bz_request();
    return 0;
}
case WM_LBUTTONUP:
if (drag || mapDrag) {
    bool click = drag && !panned && x >= 0 && x < w && y >= 0 && y < area();
    drag = mapDrag = false;
    ReleaseCapture();
    if (click) {
        clickTime = GetTickCount64();
        if (prefs.opt[Single] != Disabled) {
            if (prefs.opt[Double] == Disabled)
                mouseAction(Single);
            else
                SetTimer(hwnd, ClickDelay, GetDoubleClickTime(), nullptr);
        }
    } else
        SetTimer(hwnd, Refine, 60, nullptr);
}
return 0;
case WM_CAPTURECHANGED:
if (drag || mapDrag) cancelClick();
drag = mapDrag = false;
break;
case WM_MOUSEMOVE: {
    if (panel) return 0;
    if (mapDrag) {
        panMap(x, y);
        return 0;
    }
    if (drag && (x != lastX || y != lastY)) {
        if (!panned && fabsf(x - clickX) * dpi < GetSystemMetrics(SM_CXDRAG) &&
            fabsf(y - clickY) * dpi < GetSystemMetrics(SM_CYDRAG))
            return 0;
        panned = true;
        startup.launch(hwnd, bench || trace);
        dx += x - lastX;
        dy += y - lastY;
        lastX = x;
        lastY = y;
        fit = readMode = false;
        const float limitX = viewWidth() * zoom / dpi * .5f + w * .4f;
        const float limitY = viewHeight() * zoom / dpi * .5f + area() * .4f;
        dx = std::clamp(dx, -limitX, limitX);
        dy = std::clamp(dy, -limitY, limitY);
        bz_request();
    }
    const auto i = hit(x, y);
    if (i != hover) {
        hover = i;
        bz_request();
        TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&t);
    }
    auto m = overview().box;
    SetCursor(LoadCursorW(nullptr, drag                                  ? IDC_SIZEALL
                                   : can(i) || (m.a && m.contains(x, y)) ? IDC_HAND
                                                                         : IDC_ARROW));
    return 0;
}
case WM_MOUSELEAVE:
hover = None;
bz_request();
break;
case WM_KEYDOWN: {
    int v = int(wp);
    bool repeat = (lp & (1ll << 30)) != 0;
    if (panel) {
        if (!repeat || v == VK_DOWN || v == VK_UP || panel == Percent) panelKey(v);
        return 0;
    }
    if (v == VK_ESCAPE) {
        if (!repeat) {
            if (focus != None) {
                focus = None;
                bz_request();
            } else if (player.playing())
                toggleMedia();
            else if (full)
                toggleFull();
            else
                action(Exit);
        }
        return 0;
    }
    if (focus != None) {
        if (v == VK_LEFT || v == VK_RIGHT) {
            walk(v == VK_LEFT ? -1 : 1);
            return 0;
        }
        if (v == VK_RETURN || v == VK_SPACE) {
            if (!repeat) action(focus);
            return 0;
        }
    }
    auto id = prefs.lookup(chord(v));
    if (id != None) {
        if (!repeat || commands[id].repeat) action(id);
        return 0;
    }
    break;
}
