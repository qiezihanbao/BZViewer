#pragma once
#include <windows.h>

namespace Theme {

struct Palette {
    bool dark;
    UINT canvas;
    UINT surface;
    UINT surfaceAlt;
    UINT hover;
    UINT border;
    UINT borderStrong;
    UINT separator;
    UINT text;
    UINT textSecondary;
    UINT textMuted;
    UINT primaryBg;
    UINT primaryFg;
    UINT primaryHover;
    UINT softSelected;
    UINT switchOff;
    UINT switchKnobOn;
    UINT switchKnobOff;
    UINT segTrack;
    UINT segActive;
    UINT scrim;
    float scrimAlpha;
    UINT shadow;
    float shadowAlpha;
    UINT rim;
    float rimAlpha;
    UINT badgeBg;
    UINT badgeBorder;
    UINT danger;
    UINT dangerBg;
    UINT focusRing;
};

// macOS-inspired neutral monochrome palettes: the photo is the only color on screen.
inline constexpr Palette Light{
    false,
    0xF5F5F7, // canvas (Apple System Gray 6 Light)
    0xFFFFFF, // surface (floating capsules, dialogs, drop card)
    0xF0F0F3, // surfaceAlt (recessed inputs, keycaps, secondary fills)
    0xE4E4E8, // hover
    0xE2E2E7, // border (delicate hairline)
    0xC7C7CC, // borderStrong (focused/emphasized hairline)
    0xE6E6EB, // separator
    0x1D1D1F, // text (Apple near-black ink)
    0x636366, // textSecondary
    0xAEAEB2, // textMuted
    0x1D1D1F, // primaryBg (monochrome black pill)
    0xFFFFFF, // primaryFg (crisp white ink)
    0x333336, // primaryHover
    0xE5E5EA, // softSelected (subtle active toolbar chip / row)
    0xD1D1D6, // switchOff
    0xFFFFFF, // switchKnobOn
    0xFFFFFF, // switchKnobOff
    0xECECF0, // segTrack (macOS segmented control recessed track)
    0xFFFFFF, // segActive (elevated white segment)
    0x000000, // scrim
    0.20f,    // scrimAlpha
    0x000000, // shadow
    0.065f,   // shadowAlpha (ultra-soft macOS ambient elevation)
    0xFFFFFF, // rim
    0.75f,    // rimAlpha
    0xEFEFF4, // badgeBg
    0xD8D8DF, // badgeBorder
    0xFF3B30, // danger (macOS System Red)
    0xFFF2F1, // dangerBg
    0x1D1D1F, // focusRing
};

inline constexpr Palette Dark{
    true,
    0x141416, // canvas (deep neutral obsidian)
    0x1F1F23, // surface (elevated dark chrome)
    0x2A2A2F, // surfaceAlt (recessed inputs, keycaps, secondary fills)
    0x36363C, // hover
    0x323238, // border (hairline)
    0x48484F, // borderStrong
    0x2C2C32, // separator
    0xF5F5F7, // text (Apple crisp off-white)
    0x98989D, // textSecondary (Apple dark system gray)
    0x5A5A62, // textMuted
    0xF5F5F7, // primaryBg (monochrome white pill)
    0x141416, // primaryFg (obsidian ink)
    0xE2E2E7, // primaryHover
    0x323238, // softSelected
    0x3A3A40, // switchOff
    0x141416, // switchKnobOn
    0xF5F5F7, // switchKnobOff
    0x27272C, // segTrack
    0x3D3D44, // segActive
    0x000000, // scrim
    0.55f,    // scrimAlpha
    0x000000, // shadow
    0.26f,    // shadowAlpha
    0xFFFFFF, // rim (whisper-subtle specular top highlight)
    0.045f,   // rimAlpha
    0x26262B, // badgeBg
    0x3A3A42, // badgeBorder
    0xFF453A, // danger (macOS Dark System Red)
    0x2E1C1C, // dangerBg
    0xF5F5F7, // focusRing
};

inline bool systemDark() {
    wchar_t overrideVal[16]{};
    DWORD len = GetEnvironmentVariableW(L"BZ_THEME", overrideVal, 16);
    if (len > 0 && len < 16) {
        if (!_wcsicmp(overrideVal, L"dark")) return true;
        if (!_wcsicmp(overrideVal, L"light")) return false;
    }
    DWORD value = 1, size = sizeof(value);
    LSTATUS status = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
    if (status == ERROR_SUCCESS) return value == 0;
    return true;
}

inline const Palette &palette(bool dark) { return dark ? Dark : Light; }

} // namespace Theme
