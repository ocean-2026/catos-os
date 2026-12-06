#!/usr/bin/env python3
"""ppm2png.py -- stdlib-only PPM(P6) -> PNG converter.

QEMU's HMP `screendump` writes binary PPM, which no viewer in this
workspace understands; the frames are read by eye to decide §18.3, so
they are converted to PNG (zlib is in the stdlib, no PIL needed).

usage: python tests/ppm2png.py in.ppm [out.png]
       python tests/ppm2png.py DIR      # every *.ppm in DIR
"""
import glob
import os
import struct
import sys
import zlib


def _read_ppm(path):
    with open(path, "rb") as fh:
        data = fh.read()
    # header: P6 <ws> width <ws> height <ws> maxval <one whitespace>
    if not data.startswith(b"P6"):
        raise ValueError("not a binary PPM: %s" % path)
    i, fields = 2, []
    while len(fields) < 3:
        while i < len(data) and data[i:i + 1].isspace():
            i += 1
        if data[i:i + 1] == b"#":
            while data[i:i + 1] not in (b"\n", b""):
                i += 1
            continue
        j = i
        while j < len(data) and not data[j:j + 1].isspace():
            j += 1
        fields.append(int(data[i:j]))
        i = j
    i += 1
    w, h, maxv = fields
    if maxv != 255:
        raise ValueError("only 8-bit PPM supported (maxval=%d)" % maxv)
    return w, h, data[i:i + w * h * 3]


def _chunk(tag, payload):
    return (struct.pack(">I", len(payload)) + tag + payload
            + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF))


def convert(src, dst=None):
    w, h, rgb = _read_ppm(src)
    dst = dst or os.path.splitext(src)[0] + ".png"
    raw = bytearray()
    stride = w * 3
    for y in range(h):
        raw.append(0)                       # filter type 0 (none)
        raw += rgb[y * stride:(y + 1) * stride]
    png = (b"\x89PNG\r\n\x1a\n"
           + _chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
           + _chunk(b"IDAT", zlib.compress(bytes(raw), 9))
           + _chunk(b"IEND", b""))
    with open(dst, "wb") as fh:
        fh.write(png)
    return dst


def ink_ratio(path, bg=(0, 0, 0)):
    """Fraction of pixels that differ from the background colour.

    Blank dumps are the failure mode that made the first §18.3 attempt
    useless: an all-black frame proves nothing, a frame with text on it
    can be read.  This is the cheap gate before looking at the image.
    """
    w, h, rgb = _read_ppm(path)
    diff = 0
    for off in range(0, w * h * 3, 3):
        if (rgb[off], rgb[off + 1], rgb[off + 2]) != bg:
            diff += 1
    return diff / float(w * h)


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 2
    targets = []
    for a in args:
        if os.path.isdir(a):
            targets += sorted(glob.glob(os.path.join(a, "*.ppm")))
        else:
            targets.append(a)
    for t in targets:
        out = convert(t)
        print("%s  ink=%.4f" % (out, ink_ratio(t)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
