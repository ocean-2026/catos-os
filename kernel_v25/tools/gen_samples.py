#!/usr/bin/env python3
"""gen_samples.py - build-time sample image generator (pure Python, no image lib).

Produces three real, decodable sample images under extapp/samples/:
  * desktop.bmp  - 24bpp BGR, bottom-up, stride 4-aligned (images.c main path)
  * photo32.bmp  - 32bpp BGRA, alpha dropped to opaque
  * demo.png     - 8-bit indexed PNG (color type 3, PLTE + IDAT)

Run on the host during build.sh; outputs are embedded by build/gen_builtin.py
and copied onto the volume by ce_install_builtins() after FS ready.
"""
import os
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "extapp", "samples")

W, H = 64, 48

# ---- simple palette shared by BMP32 / PNG indexed ---------------------------
PAL = [
    ( 40,  60, 220),   # 0 blue
    ( 40, 200, 220),   # 1 cyan
    (220,  60,  60),   # 2 red
    ( 60, 190,  90),   # 3 green
    (230, 230, 236),   # 4 light
    ( 24,  24,  30),   # 5 dark
]


def px(x, y):
    """Return palette index for a tiny gradient + two blocks."""
    if 12 <= x < 28 and 12 <= y < 28:
        return 2
    if 36 <= x < 52 and 20 <= y < 36:
        return 3
    if y < H // 2:
        return 0
    return 1


def bmp_row_stride(w, bpp):
    return ((w * (bpp // 8) + 3) & ~3)


def write_bmp(path, bpp):
    stride = bmp_row_stride(W, bpp)
    rowbytes = W * (bpp // 8)
    img = bytearray()
    # bottom-up: rows are stored last row first.
    for y in range(H - 1, -1, -1):
        row = bytearray(stride)
        for x in range(W):
            r, g, b = PAL[px(x, y)]
            o = x * (bpp // 8)
            if bpp == 24:
                row[o] = b
                row[o + 1] = g
                row[o + 2] = r
            else:
                row[o] = b
                row[o + 1] = g
                row[o + 2] = r
                row[o + 3] = 255
        img += row
    data_off = 14 + 40
    file_size = data_off + len(img)
    hdr = bytearray()
    hdr += b"BM"
    hdr += struct.pack("<IHHI", file_size, 0, 0, data_off)
    dib = struct.pack("<IiiHHIIiiII", 40, W, H, 1, bpp, 0,
                      len(img), 2835, 2835, len(PAL), 0)
    with open(path, "wb") as fh:
        fh.write(hdr + dib + img)


def png_chunk(typ, data):
    c = struct.pack(">I", len(data)) + typ + data
    crc = zlib.crc32(typ + data) & 0xFFFFFFFF
    return c + struct.pack(">I", crc)


def write_png(path):
    raw = bytearray()
    for y in range(H):
        raw.append(0)  # filter: none
        for x in range(W):
            raw.append(px(x, y))
    plte = b"".join(struct.pack(">BBB", *c) for c in PAL)
    ihdr = struct.pack(">IIBBBBB", W, H, 8, 3, 0, 0, 0)
    idat = zlib.compress(bytes(raw), 9)
    png = (b"\x89PNG\r\n\x1a\n" +
           png_chunk(b"IHDR", ihdr) +
           png_chunk(b"PLTE", plte) +
           png_chunk(b"IDAT", idat) +
           png_chunk(b"IEND", b""))
    with open(path, "wb") as fh:
        fh.write(png)


def main():
    os.makedirs(OUT, exist_ok=True)
    write_bmp(os.path.join(OUT, "desktop.bmp"), 24)
    write_bmp(os.path.join(OUT, "photo32.bmp"), 32)
    write_png(os.path.join(OUT, "demo.png"))
    print("OK -> extapp/samples (desktop.bmp 24bpp, photo32.bmp 32bpp, "
          "demo.png 8-bit indexed)")


if __name__ == "__main__":
    main()
