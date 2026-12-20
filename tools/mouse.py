"""Visible desktop regression for BZViewer. Use SendInput for mouse gestures except Ctrl/Shift wheel, tested via WM_MOUSEWHEEL.
Keep the mouse idle while running this test. Uses a disposable album and settings.
"""

import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from PIL import Image

root = Path(__file__).resolve().parents[1]
exe = (
    Path(sys.argv[1]).resolve()
    if len(sys.argv) > 1
    else root / "build/Release/BZViewer.exe"
)
u = c.WinDLL("user32", use_last_error=True)
u.SetProcessDpiAwarenessContext(c.c_void_p(-4))
u.WindowFromPoint.argtypes = [w.POINT]
u.WindowFromPoint.restype = w.HWND
u.FindWindowW.restype = w.HWND
u.SetWindowPos.argtypes = [w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT]


class Mouse(c.Structure):
    _fields_ = [
        ("dx", w.LONG),
        ("dy", w.LONG),
        ("data", w.DWORD),
        ("flags", w.DWORD),
        ("time", w.DWORD),
        ("extra", c.c_size_t),
    ]


class Input(c.Structure):
    _fields_ = [("type", w.DWORD), ("mouse", Mouse)]


def wait(condition, what):
    end = time.monotonic() + 3
    while not condition():
        if time.monotonic() > end:
            raise AssertionError(what)
        time.sleep(0.025)


def exercise(proc):
    hwnd = None

    def title(h):
        text = c.create_unicode_buffer(512)
        u.GetWindowTextW(h, text, 512)
        return text.value

    @c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    def find(h, _):
        nonlocal hwnd
        pid = w.DWORD()
        u.GetWindowThreadProcessId(h, c.byref(pid))
        if (
            pid.value == proc.pid
            and u.IsWindowVisible(h)
            and title(h).startswith("01.png")
        ):
            hwnd = h
        return True

    wait(lambda: u.EnumWindows(find, 0) and hwnd, "viewer not ready")
    scale = u.GetDpiForWindow(hwnd) / 96
    assert u.SetWindowPos(hwnd, -1, 36, 36, int(960 * scale), int(620 * scale), 0)
    u.SetForegroundWindow(hwnd)
    time.sleep(0.4)
    rect = w.RECT()
    assert u.GetClientRect(hwnd, c.byref(rect))
    cx, cy = rect.right / scale / 2, (rect.bottom / scale - 76) / 2
    bottom = rect.bottom / scale - 38

    target = w.POINT()

    def point(x, y):
        pt = w.POINT(round(x * scale), round(y * scale))
        assert u.ClientToScreen(hwnd, c.byref(pt)) and u.WindowFromPoint(pt) == hwnd, (
            "viewer obscured"
        )
        target.x, target.y = pt.x, pt.y
        assert u.SetCursorPos(pt.x, pt.y)
        time.sleep(0.05)

    def send(*events):
        pt = w.POINT()
        assert u.GetCursorPos(c.byref(pt)) and u.WindowFromPoint(pt) == hwnd, (
            "pointer left viewer"
        )
        assert u.WindowFromPoint(target) == hwnd, "target obscured"
        # Send absolute motion and the button together to avoid a race with desktop input.
        dx = round(
            (target.x - u.GetSystemMetrics(76) + 0.5) * 65536 / u.GetSystemMetrics(78)
        )
        dy = round(
            (target.y - u.GetSystemMetrics(77) + 0.5) * 65536 / u.GetSystemMetrics(79)
        )
        batch = (Input * (len(events) + 1))(
            Input(0, Mouse(dx, dy, 0, 0xC001, 0, 0)),
            *(Input(0, Mouse(0, 0, data, flags, 0, 0)) for flags, data in events),
        )
        assert u.SendInput(len(batch), batch, c.sizeof(Input)) == len(batch)
        time.sleep(0.15)

    left = ((2, 0), (4, 0))
    # Wide toolbar: center of Next is 118 DIP before center.
    point(cx - 118, bottom)
    send(*left)
    print("toolbar", target.x, target.y, title(hwnd))
    wait(
        lambda: title(hwnd).startswith("02.png"),
        "toolbar click did not navigate from 01.png to 02.png",
    )
    print("toolbar click OK")
    point(cx, cy)
    for button, name in [(1, "01.png"), (2, "02.png")]:
        send((128, button), (256, button))
        wait(lambda: title(hwnd).startswith(name), "side button " + name)
    print("both side buttons OK")
    time.sleep(0.25)
    send((2048, 120))
    send((32, 0), (64, 0))
    send(*left, *left)
    time.sleep(u.GetDoubleClickTime() / 1000 + 0.05)
    send((2, 0))
    try:
        point(cx + 42, cy + 26)
    finally:
        release = Input(0, Mouse(0, 0, 0, 4, 0, 0))
        u.SendInput(1, c.byref(release), c.sizeof(Input))
    time.sleep(0.25)
    send((8, 0), (16, 0))

    def menu():
        h = u.FindWindowW("#32768", None)
        pid = w.DWORD()
        if h:
            u.GetWindowThreadProcessId(h, c.byref(pid))
        return pid.value == proc.pid

    wait(menu, "right-click menu missing")
    print("right-click menu OK")
    u.PostMessageW(hwnd, 0x1F, 0, 0)  # WM_CANCELMODE ends native menu
    wait(lambda: not menu(), "menu not dismissed")
    # Enter settings through F1; change and save the wheel action with the mouse.
    u.PostMessageW(hwnd, 256, 112, 0)
    time.sleep(0.2)
    point(cx - 109, cy + 38 - 234)  # mouse tab
    send(*left)

    def assign(gesture, choice):
        for index in (gesture, choice):
            point(cx + 110, cy + 38 - 185 + 42 * index)
            send(*left)

    assign(6, 1)  # wheel: navigate
    assign(0, 4)  # left click: next
    assign(2, 3)  # middle: previous
    assign(3, 4)  # right: next
    assign(4, 4)  # back side button: next
    assign(5, 3)  # forward side button: previous
    assign(7, 2)  # Ctrl: vertical scroll
    assign(8, 3)  # Shift: horizontal scroll
    point(cx + 198, cy + 38 + 232)
    send(*left)
    prefs = Path(temp) / "BZViewer/settings-v1.ini"
    wait(
        lambda: prefs.exists() and "opt4 1" in prefs.read_text().splitlines(),
        "wheel preference not saved",
    )
    point(cx, cy)
    send((2048, 120))
    wait(
        lambda: title(hwnd).startswith("01.png"),
        "wheel did not navigate after saving settings",
    )
    print("settings, save and wheel navigation OK")

    def expect(name):
        wait(
            lambda: title(hwnd).startswith(name), f"expected {name}, got {title(hwnd)}"
        )
        time.sleep(0.12)

    time.sleep(0.2)
    send(*left)
    expect("02.png")
    send((32, 0), (64, 0))
    expect("01.png")
    send((8, 0), (16, 0))
    expect("02.png")
    send((128, 1), (256, 1))
    expect("03.png")
    send((128, 2), (256, 2))
    expect("02.png")
    send(*left, *left)
    time.sleep(u.GetDoubleClickTime() / 1000 + 0.1)
    expect("02.png")
    send((2, 0))
    try:
        point(cx + 42, cy + 26)
    finally:
        u.SendInput(1, c.byref(release), c.sizeof(Input))
    time.sleep(u.GetDoubleClickTime() / 1000 + 0.1)
    expect("02.png")
    pt = w.POINT()
    u.GetCursorPos(c.byref(pt))
    for mod in (8, 4):
        u.PostMessageW(
            hwnd, 522, (120 << 16) | mod, (pt.x & 65535) | ((pt.y & 65535) << 16)
        )
        time.sleep(0.18)
    print(
        "remapped single, middle, right and both side buttons OK; double click did not trigger single"
    )
    u.PostMessageW(hwnd, 16, 0, 0)
    out, err = proc.communicate(timeout=5)
    assert proc.returncode == 0, err
    rows = [list(map(int, r.split(b","))) for r in out.splitlines()]
    levels = []
    assert any(r[13] > 5000 and r[14] > 3500 and r[12] == 10000 for r in rows), rows[
        -5:
    ]
    print("Ctrl/Shift wheel pan OK")
    for r in rows:
        if len(levels) > 1 and r[0] and r[0] != 3000:
            break
        # Ignore initial window sizing and the final wheel navigation back to 01.png.
        if r[0] == 3000 and (not levels or levels[-1] != r[12]):
            levels.append(r[12])
    assert (
        len(levels) == 4
        and abs(levels[1] - levels[0] * 1.25) < 2
        and levels[2] == levels[0]
        and levels[3] == 10000
    ), levels
    assert any(abs(r[13] - 4200) < 105 and abs(r[14] - 2600) < 105 for r in rows), rows[
        -3:
    ]
    print("wheel, middle click, double click, drag OK; zoom x100:", levels)


with tempfile.TemporaryDirectory() as temp:
    for i in (1, 2, 3):
        Image.new("RGB", (2998 + i, 2000), ("red", "blue", "green")[i - 1]).save(
            Path(temp) / f"0{i}.png"
        )
    old = w.POINT()
    u.GetCursorPos(c.byref(old))
    with subprocess.Popen(
        [exe, "--trace", Path(temp) / "01.png"],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        env=dict(os.environ, LOCALAPPDATA=temp),
    ) as proc:
        try:
            exercise(proc)
        finally:
            if proc.poll() is None:
                proc.kill()
            u.SetCursorPos(old.x, old.y)
