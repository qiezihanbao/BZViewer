"""Visible Windows regression: temporary fixtures only; does not change the user's settings."""

from pathlib import Path
import ctypes as c
from ctypes import wintypes as wt
import os, sys, tempfile, time, subprocess
from PIL import Image, ImageCms, ImageGrab

root = Path(__file__).resolve().parents[1]
exe = (
    Path(sys.argv[1]).resolve()
    if len(sys.argv) > 1
    else root / "build/Release/BZViewer.exe"
)
u = c.windll.user32
u.SetProcessDpiAwarenessContext(c.c_void_p(-4))
u.SetWindowPos.argtypes = [
    wt.HWND,
    wt.HWND,
    c.c_int,
    c.c_int,
    c.c_int,
    c.c_int,
    wt.UINT,
]


@c.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
def find(h, _):
    global hwnd
    pid = wt.DWORD()
    u.GetWindowThreadProcessId(h, c.byref(pid))
    if pid.value == p.pid and u.IsWindowVisible(h) and u.GetWindowTextLengthW(h):
        hwnd = h
    return True


def key(code, delay=0.23):
    assert u.PostMessageW(hwnd, 256, ord(code) if isinstance(code, str) else code, 0)
    time.sleep(delay)


def expect(name):
    t = c.create_unicode_buffer(500)
    for _ in range(80):
        u.GetWindowTextW(hwnd, t, 499)
        if t.value.startswith(name):
            return
        time.sleep(0.04)
    raise AssertionError((name, t.value, p.poll()))


def capture():
    rect = wt.RECT()
    origin = wt.POINT()
    u.GetClientRect(hwnd, c.byref(rect))
    u.ClientToScreen(hwnd, c.byref(origin))
    x = origin.x
    y = origin.y
    return ImageGrab.grab(
        (x, y, x + rect.right, y + rect.bottom - round(76 * dpi)), all_screens=True
    ).convert("RGB")


colors = [(230, 24, 20), (27, 227, 22), (17, 25, 219), (240, 220, 10)]


def corners(order):
    im = capture()
    x = im.width // 2
    y = im.height // 2
    pixels = [im.getpixel((x + i * 54, y + j * 54)) for j in (-1, 1) for i in (-1, 1)]
    for actual, k in zip(pixels, order):
        assert max(abs(a - b) for a, b in zip(actual, colors[k])) < 12, (order, pixels)


with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp) / "images"
    folder.mkdir()
    img = Image.new("RGB", (2400, 1600))
    for i, rgb in enumerate(colors):
        x = i % 2 * 1200
        y = i // 2 * 800
        img.paste(rgb, (x, y, x + 1200, y + 800))
    icc = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()
    start = folder / "1.jpg"
    img.save(start, quality=96, icc_profile=icc)
    initial = start.read_bytes()
    alpha = folder / "10.png"
    Image.new("RGBA", (510, 410), (0, 0, 0, 0)).save(alpha)
    settings = Path(tmp) / "BZViewer/settings-v1.ini"
    settings.parent.mkdir()
    settings.write_text("turnLeft 74\nturnAround 75\n")
    with subprocess.Popen([exe, start], env=dict(os.environ, LOCALAPPDATA=tmp)) as p:
        hwnd = None
        try:
            for _ in range(100):
                u.EnumWindows(find, 0)
                if hwnd:
                    break
                time.sleep(0.05)
            assert hwnd
            dpi = u.GetDpiForWindow(hwnd) / 96
            assert u.SetWindowPos(hwnd, -1, 30, 30, int(990 * dpi), int(660 * dpi), 0)
            time.sleep(0.8)
            corners([0, 1, 2, 3])
            key("R")
            corners([2, 0, 3, 1])
            key("H")
            corners([0, 2, 1, 3])
            key("V")
            corners([1, 3, 0, 2])
            key("U")
            corners([0, 1, 2, 3])
            key("1", 0.7)
            key("R", 0.5)
            corners([2, 0, 3, 1])
            # Jump to the top of the rotated portrait via the overview (80 x 120 DIP).
            snap = capture()
            pos = (snap.height - round(118 * dpi)) << 16 | (
                snap.width - round(52 * dpi)
            )
            assert u.PostMessageW(hwnd, 513, 1, pos) and u.PostMessageW(
                hwnd, 514, 0, pos
            )
            time.sleep(0.55)
            corners([2, 0, 2, 0])
            key("H", 0.35)
            corners([0, 2, 0, 2])
            key("U")
            assert start.read_bytes() == initial
            key("J")
            corners([1, 3, 0, 2])
            key("K")
            corners([2, 0, 3, 1])
            key(116, 0.55)
            corners([2, 0, 3, 1])
            key("U")
            print(
                "ICC, rotate, mirror, reset, zoom, source preservation OK", flush=True
            )
            item = folder / "2.png"
            img.resize((400, 300)).save(item)
            time.sleep(0.65)
            key(39)
            expect("2.png")
            corners([0, 1, 2, 3])
            key("R")
            corners([2, 0, 3, 1])
            new = folder / "3.png"
            item.rename(new)
            expect("3.png")
            corners([2, 0, 3, 1])
            img.transpose(Image.Transpose.FLIP_LEFT_RIGHT).resize((402, 302)).save(new)
            time.sleep(0.8)
            corners([3, 1, 2, 0])
            key("U")
            corners([1, 0, 3, 2])
            new.unlink()
            expect("10.png")
            time.sleep(0.45)
            print(
                "natural order + live create / rename / modify / delete OK", flush=True
            )
            for level in ("grid", "white", "black"):
                key("G")
                snap = capture()
                cx = snap.width // 2
                cy = snap.height // 2
                channel = set(snap.getpixel((cx + k, cy))[0] for k in range(65))
                if level == "grid":
                    assert (
                        len(channel) >= 2
                        and min(channel) > 130
                        and max(channel) - min(channel) > 22
                    ), channel
                elif level == "white":
                    assert min(channel) >= 250, channel
                else:
                    assert max(channel) <= 5, channel
            assert "opt16 3" in (Path(tmp) / "BZViewer/settings-v1.ini").read_text()
            print("checkerboard / white / black and persisted selection OK", flush=True)
            for n in range(30):
                key(37, 0.005)
                key(39, 0.005)
            time.sleep(0.6)
            expect("10.png")
            key(37)
            expect("1.jpg")
            time.sleep(0.4)
            corners([0, 1, 2, 3])
            print("rapid navigation OK")
            alpha.unlink()
            start.unlink()
            expect("等待新图片")
            revived = folder / "100.bmp"
            img.resize((400, 300)).save(revived)
            expect(revived.name)
            time.sleep(0.45)
            corners([0, 1, 2, 3])
            stamp = revived.stat()
            img.transpose(Image.Transpose.FLIP_LEFT_RIGHT).resize((400, 300)).save(
                revived
            )
            os.utime(revived, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
            time.sleep(0.8)
            assert (
                revived.stat().st_size == stamp.st_size
                and revived.stat().st_mtime_ns == stamp.st_mtime_ns
            )
            corners([1, 0, 3, 2])
            print("empty folder recovery + same size/timestamp replacement OK")
            for i in range(20):
                target = folder / f"{101 + i}.bmp"
                revived.rename(target)
                revived = target
            expect(revived.name)
            corners([1, 0, 3, 2])
            print("burst renames OK")
            u.PostMessageW(hwnd, 16, 0, 0)
            assert p.wait(timeout=6) == 0
        finally:
            if p.poll() is None:
                p.kill()
