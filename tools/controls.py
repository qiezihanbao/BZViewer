from pathlib import Path
from PIL import Image, ImageGrab
from ctypes import wintypes as wt
import ctypes as c, subprocess as sp, os, time, tempfile, sys

root = Path(__file__).resolve().parents[1]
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
dest = root / "build/v62shots"
dest.mkdir(exist_ok=True)
exe = (
    Path(sys.argv[1]).resolve()
    if len(sys.argv) > 1
    else root / "build/Release/BZViewer.exe"
)


def run(first, second=False):
    global hwnd
    hwnd = None
    p = sp.Popen(
        [exe, "--trace", first],
        stdout=sp.PIPE,
        stderr=sp.PIPE,
        env=dict(os.environ, LOCALAPPDATA=str(tmp)),
    )

    @c.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def find(h, _):
        global hwnd
        pid = wt.DWORD()
        u.GetWindowThreadProcessId(h, c.byref(pid))
        if p.pid == pid.value and u.IsWindowVisible(h) and u.GetWindowTextLengthW(h):
            hwnd = h
        return True

    def title():
        s = c.create_unicode_buffer(512)
        u.GetWindowTextW(hwnd, s, 512)
        return s.value

    def client():
        r = wt.RECT()
        u.GetClientRect(hwnd, c.byref(r))
        return r.right, r.bottom

    def post(m, a=0, b=0):
        assert u.PostMessageW(hwnd, m, a, b)

    def key(*vs):
        for v in vs:
            post(256, ord(v) if isinstance(v, str) else v)
            time.sleep(0.045)
        time.sleep(0.14)

    def click(x, y):
        pt = int(x * dpi) + (int(y * dpi) << 16)
        post(513, 1, pt)
        post(514, 0, pt)
        time.sleep(0.22)

    def shot(name):
        time.sleep(0.16)
        pt = wt.POINT()
        u.ClientToScreen(hwnd, c.byref(pt))
        w, h = client()
        im = ImageGrab.grab((pt.x, pt.y, pt.x + w, pt.y + h), all_screens=True)
        im.thumbnail((900, 630))
        im.save(dest / (name + ".png"))

    try:
        for _ in range(120):
            u.EnumWindows(find, 0)
            if hwnd:
                break
            time.sleep(0.02)
        assert hwnd
        dpi = u.GetDpiForWindow(hwnd) / 96

        def resize(w, h):
            assert u.SetWindowPos(
                hwnd,
                -1,
                u.GetSystemMetrics(76) + 90,
                u.GetSystemMetrics(77) + 90,
                int(w * dpi),
                int(h * dpi),
                0x10,
            )
            time.sleep(0.25)
            assert abs(client()[0] / dpi - w) < 40, client()

        resize(1060, 730)
        w, h = [a / dpi for a in client()]
        print(title(), w, h, dpi, flush=True)
        if second:
            key("N")
            assert "04-" in title(), title()
            key(39)
            assert "04-" in title()
            print("saved binding passed")
            key(112)
            click(w / 2 - 188, h / 2 + 232)
            click(w / 2 + 198, h / 2 + 232)
            key(39)
            assert "05-" in title()
            print("defaults passed")
            key(112, 37)
            click(w / 2 + 110, h / 2 + 67)
            click(w / 2 + 110, h / 2 - 143)  # wheel: zoom -> browse
            click(w / 2 + 198, h / 2 + 232)
            post(522, 120 << 16)
            time.sleep(0.35)
            assert "04-" in title(), title()
            print("mouse wheel setting passed")
        else:
            shot("broken")
            key(116)
            assert "03-" in title()
            click(w / 2 + 125, (h - 76) / 2 + 61)
            assert "04-" in title(), title()
            key(49, 48, 36)
            assert "01-" in title()
            shot("fit")
            key("Z", "9", "9", "9", "9", 13)
            shot("invalid")
            key("1", "2", "5", 13)
            shot("zoom")
            click(w - 161, h - 76 - 109)
            shot("map")

            def point(dx, dy):
                return int((w - dx) * dpi) | (int((h - 76 - dy) * dpi) << 16)

            post(513, 1, point(140, 95))
            post(512, 1, point(22, 22))
            post(514, 0, point(22, 22))
            time.sleep(0.25)
            key("I")
            shot("info")
            key(27, 117, 39, 27, 9, 122, 27, 9)
            key(39, "W", 34)
            shot("tall")
            key(39)
            assert "03-" in title()
            key(112)
            shot("keys")
            post(522, (-120 & 65535) << 16)
            key(13, "B")  # first visible row after one scroll: zoom out
            key(36)
            key(40, 40, 13, 37)
            shot("conflict")
            key("N")
            click(w / 2 + 198, h / 2 + 232)
            settings = (tmp / "BZViewer/settings-v1.ini").read_text().splitlines()
            assert "out 66" in settings and "next 78" in settings, settings
            key("N")
            assert "04-" in title(), title()
            key("N", 219)
            shot("gif")
            key(112, 9)
            shot("general")
            key(9)
            shot("mouse")
            key(40, 13)
            shot("button-choices")
            key(27, 35, 13)
            shot("wheel-choices")
            key(27)
            key(27)
            resize(540, 420)
            shot("compact")
            key(112)
            shot("smallkeys")
            key(27)
        post(16)
        out, err = p.communicate(timeout=5)
        assert not p.returncode
        rows = [list(map(int, s.split(b","))) for s in out.splitlines()]
        assert rows and (second or any(r[12] == 12500 for r in rows))
        assert not any(r[12] == 320000 for r in rows)
        assert second or any(
            r[12] == 12500 and r[13] > 20000 and r[14] > 10000 for r in rows
        )
        assert second or any(
            r[12] == 12500 and r[13] < -20000 and r[14] < -10000 for r in rows
        )
        print(len(rows), "frames")
    finally:
        if p.poll() is None:
            p.kill()


with tempfile.TemporaryDirectory() as td:
    tmp = Path(td)
    folder = root / "build/view-study/samples"
    if not folder.exists():
        folder = tmp / "samples"
        folder.mkdir()
        Image.new("RGB", (2400, 1600), "teal").save(folder / "01-Dusk.jpg")
        Image.new("RGB", (400, 1600), "blue").save(folder / "02-Tall.png")
        (folder / "03-Broken.jpg").write_bytes(b"bad")
        Image.new("RGB", (460, 307), "orange").save(folder / "04-Small.png")
        Image.new("RGB", (200, 200), "red").save(
            folder / "05-Frames.gif",
            save_all=True,
            append_images=[Image.new("RGB", (200, 200), "green")],
            duration=240,
            loop=0,
        )
    run(folder / "03-Broken.jpg")
    run(folder / "03-Broken.jpg", True)
