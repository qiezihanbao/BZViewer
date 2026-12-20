"""Reproducible BZ/photo monogram, application and file association ICOs."""
from pathlib import Path
import io
import struct
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / 'assets'
SIZES = [256, 128, 64, 48, 32, 24, 20, 16]
S = 1024
INK = '#2B2B2B'
WHITE = '#F1F0EC'


def photo_stack():
    """Approved C2 artwork; level front print over a nine-degree back print."""
    im = Image.new('RGBA', (S, S))
    back = Image.new('RGBA', (S, S))
    ImageDraw.Draw(back).rounded_rectangle((266, 222, 801, 744), radius=33, fill='#666662')
    im.alpha_composite(back.rotate(-9, resample=Image.Resampling.BICUBIC, center=(534, 483)))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((198, 288, 750, 810), radius=33, fill=WHITE)
    font = ImageFont.truetype('C:/Windows/Fonts/arialbd.ttf', 302)
    box = d.textbbox((0, 0), 'BZ', font=font)
    x = (219 + 729 - box[2] + box[0]) / 2 - box[0]
    y = (358 + 704 - box[3] + box[1]) / 2 - box[1]
    d.text((x, y), 'BZ', font=font, fill=INK)
    d.line((256, 750, 692, 750), fill='#B6B5B0', width=8)
    return im


def make_app_icon():
    im = Image.new('RGBA', (S, S))
    ImageDraw.Draw(im).rounded_rectangle((48, 48, 976, 976), radius=210, fill=INK)
    im.alpha_composite(photo_stack())
    return im


def make_file_icon():
    """A neutral folded document with a large C2 photo stack, without a second app tile."""
    im = Image.new('RGBA', (S, S))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((150, 62, 874, 962), radius=48, fill='#E5E4E0', outline='#AAA9A5', width=9)
    d.polygon([(702, 61), (875, 234), (875, 61)], fill=(0, 0, 0, 0))
    d.polygon([(702, 62), (702, 234), (874, 234)], fill='#B9B8B3')
    d.line((702, 62, 874, 234), fill='#AAA9A5', width=7)
    # Crop empty margins so the letters remain generous at 16/24 pixels.
    stack = photo_stack().crop((175, 175, 850, 825))
    stack = stack.resize((700, 674), Image.Resampling.LANCZOS)
    im.alpha_composite(stack, (158, 257))
    return im



def save_ico(master, path):
    blobs = []
    for sz in SIZES:
        buf = io.BytesIO()
        master.resize((sz, sz), Image.Resampling.LANCZOS).save(buf, format='PNG')
        blobs.append((sz, buf.getvalue()))
    offset = 6 + 16 * len(blobs)
    entries = []
    for sz, data in blobs:
        entries.append(struct.pack('<BBBBHHII', sz % 256, sz % 256, 0, 0, 1, 32, len(data), offset))
        offset += len(data)
    path.write_bytes(struct.pack('<HHH', 0, 1, len(blobs)) + b''.join(entries) + b''.join(data for _, data in blobs))
    with Image.open(path) as check:
        assert check.ico.sizes() == {(s, s) for s in SIZES}
    print(f'{path}: verified {len(blobs)} sizes')


def main():
    ASSETS.mkdir(exist_ok=True)
    app, doc = make_app_icon(), make_file_icon()
    for name, master in [('bzviewer', app), ('bzviewer-file', doc)]:
        save_ico(master, ASSETS / f'{name}.ico')
        master.save(ASSETS / f'{name}.png')
    preview = Image.new('RGBA', (1100, 480), '#F5F4F1')
    ImageDraw.Draw(preview).rectangle((0, 240, 1100, 480), fill='#202020')
    for y in (0, 240):
        for start, master in [(20, app), (570, doc)]:
            x = start
            for sz in (200, 96, 48, 32, 24, 20, 16):
                preview.alpha_composite(master.resize((sz, sz), Image.Resampling.LANCZOS), (x, y + (240-sz)//2))
                x += sz + 12
    out = ROOT / 'build' / 'icon_preview.png'
    out.parent.mkdir(exist_ok=True)
    preview.convert('RGB').save(out)
    print(out)


if __name__ == '__main__':
    main()
