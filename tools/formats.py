from pathlib import Path
from PIL import Image
import subprocess as sp, time, ctypes as c, os, shutil, struct, sys
from ctypes import wintypes as wt

root = Path(__file__).resolve().parents[1]
folder = root / "build/formats"
folder.mkdir(exist_ok=True)
os.chdir(folder)
bin = root / "build/Release"
exe = bin / "BZViewer.exe"
im = bin / "codecs/magick.exe"
g = c.windll.gdi32
g.CreateEnhMetaFileW.restype = g.CloseEnhMetaFile.restype = (
    g.CreateMetaFileW.restype
) = g.CloseMetaFile.restype = c.c_void_p
for emf in [True, False]:
    path = str(Path("vector." + ("emf" if emf else "wmf")).resolve())
    dc = c.c_void_p(
        g.CreateEnhMetaFileW(None, path, None, None) if emf else g.CreateMetaFileW(path)
    )
    assert dc.value
    g.SetWindowExtEx(dc, 160, 120, None)
    g.Rectangle(dc, 0, 0, 160, 120)
    if emf:
        g.DeleteEnhMetaFile(c.c_void_p(g.CloseEnhMetaFile(dc)))
    else:
        g.DeleteMetaFile(c.c_void_p(g.CloseMetaFile(dc)))
        f = Path(path)
        buf = struct.pack("<IHhhhhHI", 0x9AC6CDD7, 0, 0, 0, 160, 120, 96, 0)
        crc = 0
        for n in struct.unpack("<10H", buf):
            crc ^= n
        f.write_bytes(buf + struct.pack("<H", crc) + f.read_bytes())
a = Image.new("RGB", (160, 120), "red")
b = Image.new("RGB", a.size, "lime")
for ext in ["png", "gif", "webp", "avif"]:
    a.save("anim." + ext, save_all=True, append_images=[b], duration=[150, 200], loop=0)
shutil.copyfile("anim.avif", "anim.avifs")
shutil.copyfile("anim.png", "anim.apng")
for ext in [
    "jpg",
    "jpeg",
    "jpe",
    "jfif",
    "png",
    "bmp",
    "tga",
    "tif",
    "tiff",
    "webp",
    "avif",
]:
    a.save("普通 图." + ext)
Image.new("RGBA", (128, 128), "red").save("icon.ico")
for ext in ["psd", "psb", "hdr", "exr"]:
    sp.run(
        [
            im,
            "-size",
            "160x120",
            "xc:red",
            "-colorspace",
            "RGB",
            "-evaluate",
            "multiply",
            "3",
            "flat." + ext,
        ],
        check=True,
    )
Path("square.svg").write_text(
    '<svg xmlns="http://www.w3.org/2000/svg" width="160" height="120"><rect width="160" height="120" fill="red"/></svg>'
)
Path("square.eps").write_text(
    "%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 160 120\n1 0 0 setrgbcolor 0 0 160 120 rectfill showpage\n"
)
a.save("compat.ai", format="PDF")
a.save("pair.jpg")
sp.run(
    [
        "ffmpeg",
        "-loglevel",
        "error",
        "-y",
        "-f",
        "lavfi",
        "-i",
        "color=c=lime:s=320x240:d=2",
        "-c:v",
        "libx264",
        "-pix_fmt",
        "yuv420p",
        "pair.mov",
    ],
    check=True,
)
a.save("android.jpg")
sp.run(
    [
        "ffmpeg",
        "-loglevel",
        "error",
        "-y",
        "-i",
        "pair.mov",
        "-c",
        "copy",
        "android.mp4",
    ],
    check=True,
)
live = ["pair.jpg", "android.jpg", "embedded.jpg"]
heic = root / "build/real/image.heic"
if heic.is_file():
    shutil.copyfile(heic, "apple.heic")
    shutil.copyfile(heic, "single.heif")
    shutil.copyfile("pair.mov", "apple.mov")
    live.append("apple.heic")
for p in (root / "build/deps/uhdr/tests/data").glob("apple*.jpg"):
    shutil.copyfile(p, p.name)
movie = Path("pair.mov").read_bytes()
jpg = Path("pair.jpg").read_bytes()
tag = (
    b'http://ns.adobe.com/xap/1.0/\x00GCamera:MotionPhoto="1" GCamera:MicroVideoOffset="%d"'
    % len(movie)
)
Path("embedded.jpg").write_bytes(
    jpg[:2] + b"\xff\xe1" + struct.pack(">H", len(tag) + 2) + tag + jpg[2:] + movie
)
for tag in ["SEFT", "LIVE_"]:
    name = tag + ".jpg"
    Path(name).write_bytes(jpg + movie + tag.encode())
    live.append(name)
files = [
    p for p in folder.iterdir() if p.suffix not in [".mov", ".mp4"] and p.is_file()
]
ret = sp.run([bin / "probe.exe", *files], capture_output=True, timeout=60)
bad = []
assert ret.returncode == 0, ret.stdout
invalid = root / "build/invalid.tga"
invalid.write_bytes(b"no")
assert (
    sp.run([bin / "probe.exe", invalid], capture_output=True, timeout=5).returncode == 1
)
for f, line in zip(files, ret.stdout.splitlines(), strict=True):
    print(f.name, line.decode())
    r = list(map(float, line.split()))
    if f.name.startswith("apple_gainmap") and r[8] < 3:
        bad.append(f.name)
    if f.suffix in (".emf", ".wmf") and (r[1:3] != [160, 120] or not r[11]):
        bad.append(f.name)
    if (
        not r[0]
        or ("anim" in f.name and (r[5:8] != [2, 150, 200] or min(r[9:11]) < 210))
        or (f.suffix in (".hdr", ".exr") and abs(r[8] - 3) > 0.01)
    ):
        bad.append(f.name)
u = c.windll.user32
u.SetProcessDpiAwarenessContext(c.c_void_p(-4))
from PIL import ImageGrab

for file in ["anim.png", *live, "flat.hdr"]:
    p = sp.Popen([exe, "--trace", file], stdout=sp.PIPE, stderr=sp.PIPE)
    hwnd = None
    try:

        @c.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
        def find(h, _):
            global hwnd
            pid = wt.DWORD()
            u.GetWindowThreadProcessId(h, c.byref(pid))
            if (
                pid.value == p.pid
                and u.IsWindowVisible(h)
                and u.GetWindowTextLengthW(h)
            ):
                hwnd = h
            return True

        for _ in range(80):
            u.EnumWindows(find, 0)
            time.sleep(0.02)
            if hwnd:
                break
        assert hwnd
        u.SetWindowPos(
            hwnd,
            -1,
            u.GetSystemMetrics(76) + 16,
            u.GetSystemMetrics(77) + 260,
            960,
            680,
            0x10,
        )
        time.sleep(0.52)
        u.PostMessageW(hwnd, 256, 76, 0)
        time.sleep(0.82)
        pt = wt.POINT()
        u.ClientToScreen(hwnd, c.byref(pt))
        x, y = pt.x + 450, pt.y + 280
        try:
            pixel = ImageGrab.grab((x, y, x + 20, y + 20), all_screens=True).getpixel(
                (10, 10)
            )
        except OSError:
            pixel = None
            print("desktop capture unavailable; checking playback state only")
        if file in live:
            time.sleep(2.1)
        u.PostMessageW(hwnd, 16, 0, 0)
        out, err = p.communicate(timeout=6)
        print(file, p.returncode, pixel, out.splitlines()[-1:], err.splitlines()[-2:])
        rows = [list(map(int, row.split(b","))) for row in err.splitlines()]
        if file in live and rows:
            print("playback max (ms)", max(row[7] for row in rows))
        if (
            p.returncode
            or not rows
            or (
                file in live
                and (
                    rows[-1][2:4] != [1, 0]
                    or not any(row[3] == 1 and row[7] > 100 for row in rows)
                    or (pixel and pixel[1] < 180)
                )
            )
            or (file.endswith(".png") and not any(r[1] for r in rows))
            or (file.endswith(".hdr") and not any(r[4] for r in rows))
        ):
            bad.append(file)
    finally:
        if p.poll() is None:
            p.kill()
print("failed", bad)
sys.exit(bool(bad))
