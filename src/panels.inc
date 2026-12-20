// The panel is painted and picked with the same geometry, including at the minimum window size.
void dismiss() {
    picking = -1;
    panel = 0;
    message.clear();
    capturing = false;
    bz_request();
}
bool settingsPage() const { return panel == General || panel == Keys || panel == MousePage; }
void selectTab(int tab) {
    panel = tab;
    picking = -1;
    capturing = false;
    scroll = row = panelWheel = 0;
    message.clear();
    bz_request();
}
void backToMouse() {
    int old = picking;
    selectTab(MousePage);
    scroll = mouseScroll;
    scrollTo(old);
}
void editRow() {
    message.clear();
    if (panel == MousePage) {
        if (picking >= 0) {
            draft.opt[mouseRows[picking]] = row;
            backToMouse();
        } else {
            picking = row;
            mouseScroll = scroll;
            scroll = panelWheel = 0;
            scrollTo(draft.opt[mouseRows[picking]]);
        }
    } else if (panel == General) {
        auto o = generalRows[row];
        draft.opt[o] = (draft.opt[o] + 1) % choices(o);
    } else if (row == Settings)
        message = L"设置入口固定为 Ctrl+,";
    else
        capturing = true;
    bz_request();
}
void saveSettings() {
    if (!draft.save()) {
        message = L"无法写入设置，请检查目录权限";
        bz_request();
        return;
    }
    bool change = prefs.opt[AutoPlay] != draft.opt[AutoPlay];
    prefs = draft;
    for (auto &rest : wheelRemainder)
        rest = 0;
    if (change && animation && paused == bool(prefs.opt[AutoPlay])) toggleMedia();
    dismiss();
    hint(L"设置已保存");
}
int rows() const { return std::clamp(int((h - 180) / 42), 3, 9); }
int count() const {
    if (panel == MousePage) return picking >= 0 ? choices(mouseRows[picking]) : int(std::size(mouseRows));
    return panel == Keys ? int(Count) : int(std::size(generalRows));
}
void scrollTo(int n) {
    row = std::clamp(n, 0, count() - 1);
    scroll = std::clamp(scroll, std::max(0, row - rows() + 1), std::min(row, std::max(0, count() - rows())));
    message.clear();
    bz_request();
}
void applyZoom() {
    float value = 0;
    std::string s;
    for (auto c : number)
        s += char(c);
    auto r = std::from_chars(s.data(), s.data() + s.size(), value);
    if (s.empty() || r.ec != std::errc{} || r.ptr != s.data() + s.size() || !std::isfinite(value) ||
        value < 100 * std::min(.01f, fitted()) || value > 3200) {
        message = L"范围：" + wstring(fitted() < .01f ? L"适屏倍率" : L"1%") + L" – 3200%";
        selectAll = true;
        bz_request();
        return;
    }
    dismiss();
    scaleAt(value / 100, w / 2, area() / 2);
    fit = readMode = false;
    bz_request();
}
void panelKey(int v) {
    if (v == VK_CONTROL || v == VK_SHIFT || v == VK_MENU) return;
    int k = chord(v);
    if (v == VK_ESCAPE) {
        if (picking >= 0)
            backToMouse();
        else if (capturing) {
            message.clear();
            capturing = false;
        } else
            dismiss();
        bz_request();
        return;
    }
    if (panel == Details) {
        if (v == VK_RETURN || k == prefs.keys[Info]) dismiss();
        if (k == prefs.keys[CopyPath]) action(CopyPath);
        return;
    }
    if (panel == Percent) {
        if (v == VK_RETURN) {
            applyZoom();
            return;
        }
        if (k == (Ctrl | 'A'))
            selectAll = true;
        else if (v == VK_BACK || v == VK_DELETE) {
            if (selectAll || v == VK_DELETE)
                number.clear();
            else if (!number.empty())
                number.pop_back();
            selectAll = false;
        } else {
            if (v >= VK_NUMPAD0 && v <= VK_NUMPAD9) v = v - VK_NUMPAD0 + '0';
            if (v == VK_DECIMAL || v == VK_OEM_PERIOD)
                v = '.';
            else if (v < '0' || v > '9')
                return;
            if (selectAll) number.clear();
            selectAll = false;
            if (number.size() < 9) number += wchar_t(v);
        }
        message.clear();
        bz_request();
        return;
    }
    if (capturing) {
        auto existing = draft.lookup(k);
        if (v == VK_DELETE || v == VK_BACK) {
            draft.keys[row] = 0;
            capturing = false;
            message.clear();
        } else if (existing != None && existing != row)
            message = L"已用于「" + wstring(commands[existing].label) + L"」，请换一个键";
        else if (!valid(k))
            message = L"保留键或无效组合，请换一个键";
        else {
            draft.keys[row] = k;
            capturing = false;
            message.clear();
        }
    } else if (k == (Ctrl | 'S')) {
        if (picking >= 0) editRow();
        saveSettings();
    } else if (v == VK_TAB || v == VK_LEFT || v == VK_RIGHT) {
        if (picking >= 0)
            backToMouse();
        else {
            bool back = v == VK_LEFT || (v == VK_TAB && (k & Shift));
            selectTab(General + (panel - General + (back ? 2 : 1)) % 3);
        }
    } else if (v == VK_UP || v == VK_DOWN)
        scrollTo(row + (v == VK_UP ? -1 : 1));
    else if (v == VK_PRIOR || v == VK_NEXT)
        scrollTo(row + (v == VK_PRIOR ? -rows() : rows()));
    else if (v == VK_HOME || v == VK_END)
        scrollTo(v == VK_HOME ? 0 : count() - 1);
    else if (v == VK_RETURN || v == VK_SPACE)
        editRow();
    bz_request();
}
void dialog(bool draw, float x = 0, float y = 0) {
    auto &t = th();
    float cx = w / 2, cy = h / 2, a = std::min(w - 32, 528.f),
          b = panel == Percent   ? 220.f
              : panel == Details ? std::min(348.f, h - 26)
                                 : float(150 + rows() * 42);
    if (panel == Percent) {
        a = 258;
        cy = hidden ? h / 2 : h - Bar - b / 2 + 2;
        if (auto btn = layout(); btn.get(Actual)) cx = btn.get(Actual)->x;
        cx = std::clamp(cx, a / 2 + 8, w - a / 2 - 8);
    }
    float left = cx - a / 2, right = cx + a / 2, top = cy - b / 2, bottom = cy + b / 2;
    if (draw) {
        if (panel != Percent) {
            ink->SetColor(uiColor(t.scrim, t.scrimAlpha));
            dc->FillRectangle(RectF(0, 0, w, h), ink.Get());
        }
        surfaceCard(cx, cy, a, b, 18, panel == Percent ? 0.85f : 1.25f);
    } else if (!Box{cx, cy, a, b}.contains(x, y)) {
        if (panel == Percent || panel == Details) dismiss();
        return;
    }
    auto button = [&](float u, float v, float span, const wstring &s, bool primary = false,
                      bool quiet = false) {
        if (!draw) return Box{u, v, span, 34}.contains(x, y);
        if (primary) {
            if (!t.dark) shadowPill(u, v, span, 34, 9, 0.45f);
            pill(u, v, span, 34, 9, t.primaryBg);
            text(s, captionMedium.Get(), u, v, span - 4, t.primaryFg);
        } else if (quiet) {
            pill(u, v, span, 34, 9, t.surfaceAlt);
            text(s, caption.Get(), u, v, span - 4, t.textSecondary);
        } else {
            pill(u, v, span, 34, 9, t.surfaceAlt);
            outline(u, v, span, 34, 9, t.border, 1.f);
            text(s, caption.Get(), u, v, span - 4, t.text);
        }
        return false;
    };
    auto closeBtn = [&]() {
        float ux = right - 27, vy = top + 26;
        if (!draw) return Box{ux, vy, 34, 34}.contains(x, y);
        pill(ux, vy, 26, 26, 13, t.surfaceAlt);
        outline(ux, vy, 26, 26, 13, t.border, 1.f, 0.7f);
        text(L"\uE8BB", iconsSmall.Get(), ux, vy, 24, t.textSecondary);
        return false;
    };
    if (closeBtn()) {
        dismiss();
        return;
    }
    if (panel == Percent) {
        if (draw) {
            text(L"缩放比例", bodyMedium.Get(), cx, top + 26, 140, t.text);
            pill(cx - 40, top + 72, 142, 36, 9, selectAll ? t.softSelected : t.surfaceAlt);
            outline(cx - 40, top + 72, 142, 36, 9, message.empty() ? t.borderStrong : t.danger,
                    message.empty() ? 1.25f : 1.5f);
            text(number + (selectAll ? L" %" : L"│ %"), bodyMedium.Get(), cx - 40, top + 72, 134, t.text);
            text(message.empty() ? L"键入数值，按 Enter 应用" : message, caption.Get(), cx, top + 108, 244,
                 message.empty() ? t.textSecondary : t.danger);
        }
        if (button(cx + 77, top + 72, 70, L"应用", true)) {
            applyZoom();
            return;
        }
        if (!draw && Box{cx - 40, top + 72, 142, 36}.contains(x, y)) selectAll = true;
        int i = 0;
        for (int n : {25, 50, 100, 200, 400}) {
            bool activePreset = bitmap && fabsf(zoom * 100.f - n) < 0.05f;
            if (button(cx - 94 + 47.f * i++, top + 144, 44, std::to_wstring(n) + L"%", activePreset)) {
                number = std::to_wstring(n);
                applyZoom();
                return;
            }
        }
        if (button(cx, top + 187, 229, L"适应窗口")) {
            dismiss();
            action(Fit);
        }
        return;
    }
    if (panel == Details) {
        if (draw) {
            textRect(L"图片信息", bodyMedium.Get(), left + 26, top + 10, right - 52, top + 42,
                     t.textSecondary);
            textRect(shortened(path.filename().wstring(), 34), titleSmall.Get(), left + 26, top + 42,
                     right - 26, top + 76, t.text);
            line(left + 26, top + 84, right - 26, top + 84, t.separator, 1.f);
            std::pair<const wchar_t *, wstring> meta[] = {
                {L"图像尺寸", dimensions()},
                {L"文件大小", bytesLabel()},
                {L"色彩状态", colorLabel()},
                {L"目录位置", album.position()},
                {L"预览分辨率", std::to_wstring(texW) + L" × " + std::to_wstring(texH)}};
            float rowH = (b - 168) / 5.f;
            for (int i = 0; i < 5; ++i) {
                float ry = top + 90 + rowH * (i + 0.5f);
                textRect(meta[i].first, body.Get(), left + 26, ry - 18, cx - 20, ry + 18, t.textSecondary,
                         DWRITE_TEXT_ALIGNMENT_LEADING);
                textRect(meta[i].second, bodyMedium.Get(), cx - 30, ry - 18, right - 26, ry + 18, t.text,
                         DWRITE_TEXT_ALIGNMENT_TRAILING);
                if (i < 4)
                    line(left + 26, ry + rowH / 2, right - 26, ry + rowH / 2, t.separator, 1.f, 0.75f);
            }
            line(left + 26, bottom - 68, right - 26, bottom - 68, t.separator, 1.f);
        }
        if (button(cx - 71, bottom - 37, 132, L"复制完整路径", true)) action(CopyPath);
        if (button(cx + 71, bottom - 37, 132, L"打开文件位置")) {
            dismiss();
            action(Locate);
        }
        return;
    }
    if (picking >= 0) {
        if (button(left + 64, top + 30, 88, L"‹  返回")) {
            backToMouse();
            return;
        }
        if (draw) text(labels[mouseRows[picking]], bodyMedium.Get(), cx - 10, top + 30, 174, t.text);
    } else {
        // macOS Segmented Control track preserving the exact tab centers (left + 63 + 92*i, width 86)
        if (draw) {
            float segCenterX = left + 63 + 92.f;
            float segW = 278.f;
            pill(segCenterX, top + 30, segW, 34, 10, t.segTrack);
            outline(segCenterX, top + 30, segW, 34, 10, t.border, 1.f, 0.85f);
        }
        constexpr const wchar_t *tabs[] = {L"浏览", L"鼠标", L"快捷键"};
        for (int tab = General; tab <= Keys; ++tab) {
            float tx = left + 63 + 92.f * (tab - General);
            if (!draw) {
                if (Box{tx, top + 30, 86, 34}.contains(x, y)) {
                    if (tab != panel) selectTab(tab);
                    return;
                }
                continue;
            }
            bool active = tab == panel;
            if (active) {
                if (!t.dark) pill(tx, top + 31.2f, 86, 28, 8, t.shadow, 0.08f);
                pill(tx, top + 30, 86, 28, 8, t.segActive);
                if (t.dark) outline(tx, top + 30, 86, 28, 8, t.borderStrong, 1.f, 0.7f);
            }
            text(tabs[tab - General], active ? captionMedium.Get() : caption.Get(), tx, top + 30, 82,
                 active ? t.text : t.textSecondary);
        }
    }
    if (draw) {
        text(std::to_wstring(row + 1) + L" / " + std::to_wstring(count()), caption.Get(), right - 88,
             top + 30, 74, t.textSecondary);
        line(left + 20, top + 56, right - 20, top + 56, t.separator, 1.f);
    }
    int visible = std::min(rows(), count());
    for (int i = 0; i < visible && i + scroll < count(); i++) {
        int k = i + scroll;
        float v = top + 79 + i * 42.f;
        if (!draw) {
            if (Box{cx, v, a - 36, 40}.contains(x, y)) {
                row = k;
                capturing = false;
                editRow();
                return;
            }
            continue;
        }
        if (row == k) {
            pill(cx, v, a - 36, 38, 10, t.softSelected);
            outline(cx, v, a - 36, 38, 10, t.borderStrong, 1.f, 0.85f);
        } else if (i < visible - 1 && k < count() - 1)
            line(left + 30, v + 21, right - 30, v + 21, t.separator, 1.f, 0.7f);
        auto textLeft = [&](const wchar_t *s) {
            textRect(s, row == k ? bodyMedium.Get() : body.Get(), left + 36, v - 18, left + 270, v + 18,
                     t.text, DWRITE_TEXT_ALIGNMENT_LEADING);
        };
        if (picking >= 0) {
            auto o = mouseRows[picking];
            textLeft(choiceName(o, k));
            if (draft.opt[o] == k) {
                pill(right - 68, v, 68, 22, 11, t.primaryBg);
                text(L"当前绑定", caption.Get(), right - 68, v, 64, t.primaryFg);
            }
            continue;
        }
        if (panel == Keys) {
            textLeft(commands[k].label);
            bool rec = capturing && k == row;
            pill(right - 107, v, 150, 26, 7, rec ? t.primaryBg : t.surfaceAlt);
            outline(right - 107, v, 150, 26, 7, rec ? t.primaryBg : t.border, 1.f);
            text(rec ? L"按下新键…" : keyName(draft.keys[k]), captionMedium.Get(), right - 107, v, 144,
                 rec ? t.primaryFg : (draft.keys[k] ? t.text : t.textMuted));
            continue;
        }
        auto o = panel == MousePage ? mouseRows[k] : generalRows[k];
        textLeft(labels[o]);
        if (panel == General && choices(o) == 2) {
            bool on = draft.opt[o] != 0;
            float sx = right - 61, kx = sx + (on ? 10.f : -10.f);
            pill(sx, v, 42, 22, 11, on ? t.primaryBg : t.switchOff);
            if (!on) outline(sx, v, 42, 22, 11, t.borderStrong, 1.f, 0.5f);
            pill(kx, v + 0.8f, 16, 16, 8, t.shadow, t.dark ? 0.25f : 0.14f);
            pill(kx, v, 16, 16, 8, on ? t.switchKnobOn : t.switchKnobOff);
        } else {
            int n = draft.opt[o];
            const wchar_t *value = o == Step ? (n == 0   ? L"10%"
                                                : n == 1 ? L"25%"
                                                         : L"50%")
                                             : choiceName(o, n);
            pill(right - 117, v, 170, 28, 8, t.surfaceAlt);
            outline(right - 117, v, 170, 28, 8, t.border, 1.f);
            textRect(value, caption.Get(), right - 192, v - 14, right - 64, v + 14, t.text,
                     DWRITE_TEXT_ALIGNMENT_CENTER);
            text(L"\uE76C", iconsSmall.Get(), right - 48, v, 24, t.textSecondary);
        }
    }
    if (draw && count() > visible) {
        float rail = visible * 42.f;
        float thumb = std::max(24.f, rail * visible / count());
        float maxScroll = float(count() - visible);
        float ty = top + 58 + thumb / 2 + (maxScroll > 0 ? (scroll / maxScroll) * (rail - thumb) : 0);
        pill(right - 9, ty, 3.5f, thumb, 1.75f, t.textMuted, 0.75f);
    }
    if (draw) line(left + 20, bottom - 56, right - 20, bottom - 56, t.separator, 1.f);
    if (picking >= 0) {
        if (draw)
            text(L"点击或按 Enter 选择   ·   Esc 返回", caption.Get(), cx, bottom - 71, a - 24,
                 t.textSecondary);
        if (button(right - 160, bottom - 32, 84, L"返回"))
            backToMouse();
        else if (button(right - 66, bottom - 32, 90, L"选择", true))
            editRow();
        return;
    }
    if (draw)
        text(!message.empty()     ? message
             : capturing          ? L"Delete 清除绑定   ·   Esc 取消录入"
             : panel == MousePage ? L"点击设置画布动作   ·   左键拖动始终平移   ·   Ctrl+S 保存"
             : panel == Keys      ? L"点击命令改键   ·   滚轮翻页   ·   Ctrl+S 保存"
                                  : L"点击切换选项   ·   Tab 切换分组   ·   Ctrl+S 保存",
             caption.Get(), cx, bottom - 71, a - 24, message.empty() ? t.textSecondary : t.danger);
    if (button(left + 76, bottom - 32, 110, L"恢复本页默认", false, true)) {
        if (panel == Keys)
            draft.keys = Preferences{}.keys;
        else {
            Preferences defaults;
            if (panel == MousePage) {
                for (auto o : mouseRows)
                    draft.opt[o] = defaults.opt[o];
            } else {
                for (auto o : generalRows)
                    draft.opt[o] = defaults.opt[o];
            }
        }
        capturing = false;
        message.clear();
    }
    if (button(right - 160, bottom - 32, 84, L"取消")) dismiss();
    if (button(right - 66, bottom - 32, 90, L"保存", true)) saveSettings();
}
