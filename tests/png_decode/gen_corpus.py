#!/usr/bin/env python3
"""gen_corpus.py -- 生成 PNG 解码测试语料 + 期望 RGB .raw。

A 类（stored）：自组装 chunk，zlib level 0（仅 stored 块），当前 inflate
    种子即可直解；IDAT 拆两段，验证虚拟流拼接。
B 类（PIL）：PIL 保存，dynamic Huffman；inflate 补齐前在单测里标 SKIP，
    用例与期望 .raw 一并保留，脚本里有开关可强制全跑。

负例：手工拼字节，单测按 manifest 里的期望错误码判定。

用法：python3 gen_corpus.py [--clean]
输出目录：tests/png_decode/corpus/{A,B,neg}，manifest：corpus/manifest.txt
"""
import os
import struct
import sys
import zlib

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.join(HERE, "corpus")
SIG = b"\x89PNG\r\n\x1a\n"

# ---------------------------------------------------------------- 底层拼装

def chunk(tag: bytes, data: bytes) -> bytes:
    c = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", c)

def ihdr(w: int, h: int, ct: int, depth: int = 8,
         comp: int = 0, filt: int = 0, interlace: int = 0) -> bytes:
    return struct.pack(">IIBBBBB", w, h, depth, ct, comp, filt, interlace)

def paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c

def filter_row(raw: bytes, prev, bpp: int, f: int) -> bytes:
    out = bytearray(len(raw))
    for i, x in enumerate(raw):
        a = raw[i - bpp] if i >= bpp else 0
        b = prev[i] if prev else 0
        c = prev[i - bpp] if (prev and i >= bpp) else 0
        if f == 0:
            out[i] = x
        elif f == 1:
            out[i] = (x - a) & 255
        elif f == 2:
            out[i] = (x - b) & 255
        elif f == 3:
            out[i] = (x - ((a + b) // 2)) & 255
        else:
            out[i] = (x - paeth(a, b, c)) & 255
    return bytes(out)

def row_bytes(ct: int, row) -> bytes:
    if ct in (0, 3):
        return bytes(row)
    return bytes(b for px in row for b in px)

def encode_scanlines(w: int, h: int, ct: int, pixels, filts) -> bytes:
    bpp = {0: 1, 2: 3, 3: 1, 6: 4}[ct]
    prev = None
    rows = []
    for y in range(h):
        raw = row_bytes(ct, pixels[y])
        f = filts[y % len(filts)]
        rows.append(bytes([f]) + filter_row(raw, prev, bpp, f))
        prev = raw
    return b"".join(rows)

def assemble_png(w, h, ct, scan: bytes, palette: bytes = None,
                 idat_split: int = 2, aux: list = None) -> bytes:
    out = SIG + chunk(b"IHDR", ihdr(w, h, ct))
    if palette is not None:
        out += chunk(b"PLTE", palette)
    for tag, data in (aux or []):
        out += chunk(tag, data)
    comp = zlib.compress(scan, 0)  # level 0 → stored 块
    if idat_split <= 1:
        out += chunk(b"IDAT", comp)
    else:
        mid = len(comp) // idat_split
        for k in range(idat_split):
            lo = mid * k
            hi = len(comp) if k == idat_split - 1 else mid * (k + 1)
            out += chunk(b"IDAT", comp[lo:hi])
    out += chunk(b"IEND", b"")
    return out

# ---------------------------------------------------------------- 像素生成

def px_gray(v):
    return [[v] * 1 for _ in range(0)]  # 占位，不用

def gen_gray(w, h, base=0, step=1):
    rows = []
    for y in range(h):
        rows.append([(base + (x + y) * step) & 255 for x in range(w)])
    return rows

def gen_rgb(w, h):
    rows = []
    for y in range(h):
        row = []
        for x in range(w):
            row.append(((x * 37) & 255, (y * 53) & 255, ((x + y) * 29) & 255))
        rows.append(row)
    return rows

def gen_rgba(w, h):
    rows = []
    for y in range(h):
        row = []
        for x in range(w):
            alpha = 255 if (x + y) % 3 == 0 else (128 if (x + y) % 3 == 1 else 0)
            row.append(((x * 41) & 255, (y * 67) & 255, ((x * y) & 255), alpha))
        rows.append(row)
    return rows

def gen_palette(w, h, n):
    pal = bytes(b for i in range(n)
                for b in (i & 255, (i * 7) & 255, (i * 13) & 255))
    rows = [[(x + y * w) % n for x in range(w)] for y in range(h)]
    return rows, pal

# ---------------------------------------------------------------- 期望 raw

def save_expected(img: Image.Image, raw_path: str):
    rgb = img.convert("RGB")
    with open(raw_path, "wb") as f:
        f.write(rgb.tobytes())

def img_from_pixels(ct, pixels, palette=None) -> Image.Image:
    if ct == 0:
        return Image.frombytes("L", (len(pixels[0]), len(pixels)),
                               bytes(v for row in pixels for v in row))
    if ct == 2:
        return Image.frombytes("RGB", (len(pixels[0]), len(pixels)),
                               bytes(b for row in pixels for px in row for b in px))
    if ct == 6:
        return Image.frombytes("RGBA", (len(pixels[0]), len(pixels)),
                               bytes(b for row in pixels for px in row for b in px))
    # ct 3
    im = Image.frombytes("P", (len(pixels[0]), len(pixels)),
                         bytes(v for row in pixels for v in row))
    im.putpalette(list(palette))
    return im

# ---------------------------------------------------------------- 语料登记

MANIFEST = []  # (kind, rel_path, expect_code)

def add(kind, png_path, expect_code, img=None):
    MANIFEST.append((kind, os.path.relpath(png_path, CORPUS), expect_code))
    if img is not None:
        save_expected(img, os.path.splitext(png_path)[0] + ".raw")

def write_png(sub: str, name: str, data: bytes) -> str:
    d = os.path.join(CORPUS, sub)
    os.makedirs(d, exist_ok=True)
    p = os.path.join(d, name + ".png")
    with open(p, "wb") as f:
        f.write(data)
    return p

def case_a(name, w, h, ct, pixels, filts, palette=None, idat_split=2, aux=None):
    scan = encode_scanlines(w, h, ct, pixels, filts)
    png = assemble_png(w, h, ct, scan, palette, idat_split, aux)
    img = img_from_pixels(ct, pixels, palette)
    p = write_png("A", name, png)
    add("A", p, 0, img)

def case_b(name, img: Image.Image):
    d = os.path.join(CORPUS, "B")
    os.makedirs(d, exist_ok=True)
    p = os.path.join(d, name + ".png")
    img.save(p, "PNG")
    add("B", p, 0, img)

# ---------------------------------------------------------------- A 类

def build_a():
    # 尺寸 / 灰度
    case_a("gray_1x1_0", 1, 1, 0, [[0]], [0])
    case_a("gray_1x1_255", 1, 1, 0, [[255]], [0])
    case_a("gray_3x2", 3, 2, 0, gen_gray(3, 2, 10, 20), [0, 2])
    case_a("gray_800x600", 800, 600, 0, gen_gray(800, 600, 0, 1), [0])

    # RGB
    case_a("rgb_3x2", 3, 2, 2, gen_rgb(3, 2), [0, 1])
    case_a("rgb_800x600", 800, 600, 2, gen_rgb(800, 600), [0])

    # 调色板 2 / 16 / 256
    p2, pal2 = gen_palette(3, 2, 2)
    case_a("pal_2", 3, 2, 3, p2, [0], pal2)
    p16, pal16 = gen_palette(4, 4, 16)
    case_a("pal_16", 4, 4, 3, p16, [1, 2, 3, 4], pal16)
    p256, pal256 = gen_palette(16, 16, 256)
    case_a("pal_256", 16, 16, 3, p256, [0], pal256)

    # RGBA：alpha 分段变化，RGB 原样保留
    case_a("rgba_3x3", 3, 3, 6, gen_rgba(3, 3), [0, 2, 4])

    # 过滤器全扫：5 行分别 0..4
    case_a("filters_sweep", 5, 5, 2, gen_rgb(5, 5), [0, 1, 2, 3, 4])

    # 单 IDAT（不拆分），走另一条段表路径
    case_a("rgb_single_idat", 3, 2, 2, gen_rgb(3, 2), [3], idat_split=1)

    # 辅助 chunk（tRNS/gAMA）：v1 一律跳过，不影响解码
    case_a("aux_chunks", 3, 2, 2, gen_rgb(3, 2), [0],
           aux=[(b"gAMA", struct.pack(">I", 45455)),
                (b"tRNS", bytes([255, 128, 0, 255, 128, 0]))])

# ---------------------------------------------------------------- B 类（PIL）

def build_b():
    case_b("b_gray_1x1", Image.new("L", (1, 1), 128))
    case_b("b_gray_3x2", Image.frombytes("L", (3, 2), bytes(range(6))))
    case_b("b_rgb_3x2", Image.frombytes("RGB", (3, 2),
            bytes(b for y in range(2) for x in range(3)
                  for b in (x * 40, y * 60, (x + y) * 30))))
    pal_img = Image.frombytes("P", (16, 16),
            bytes((x + y * 16) % 256 for y in range(16) for x in range(16)))
    pal_img.putpalette([b for i in range(256)
                        for b in (i & 255, (i * 7) & 255, (i * 13) & 255)])
    case_b("b_pal_256", pal_img)
    case_b("b_rgba_3x3", Image.frombytes("RGBA", (3, 3),
            bytes(b for y in range(3) for x in range(3)
                  for b in (x * 41, y * 67, 0, 255 if (x + y) % 2 else 0))))
    case_b("b_rgb_800x600", Image.frombytes("RGB", (800, 600),
            bytes(b for y in range(600) for x in range(800)
                  for b in ((x * 37) & 255, (y * 53) & 255, ((x + y) * 29) & 255))))

# ---------------------------------------------------------------- 负例

def case_neg(name, data: bytes, code: int):
    p = write_png("neg", name, data)
    add("N", p, code, None)

def build_neg():
    # 1. 非 PNG 签名
    case_neg("bad_sig", b"NOTAPNG!" + b"\x00" * 32, -2)

    # 2. 坏 CRC：IHDR 数据改一个字节，CRC 仍按原数据算 → CRC 不符
    good = assemble_png(1, 1, 0, encode_scanlines(1, 1, 0, [[0]], [0]))
    bad = bytearray(good)
    bad[16] ^= 0xFF  # IHDR 数据首字节（width 高位）
    case_neg("bad_crc", bytes(bad), -4)

    # 3. 缺 IEND：裁掉末尾 12 字节（IEND chunk）
    case_neg("trunc_iend", good[:-12], -7)

    # 4. IDAT 中途断：裁掉后半段 IDAT + IEND
    case_neg("trunc_idat", good[:-20], -7)

    # 5. IHDR 后缺 IDAT（仅 IHDR + IEND）
    no_idat = SIG + chunk(b"IHDR", ihdr(2, 2, 0)) + chunk(b"IEND", b"")
    case_neg("no_idat", no_idat, -8)

    # 6. PLTE 长度非 3 倍数（ct3）
    plte_bad = (SIG + chunk(b"IHDR", ihdr(2, 2, 3)) +
                chunk(b"PLTE", b"\x01\x02\x03\x04") +
                chunk(b"IEND", b""))
    case_neg("plte_bad_len", plte_bad, -2)

    # 7. 调色板索引越界：2 色调色板，像素索引 3
    scan = encode_scanlines(2, 1, 3, [[3, 0]], [0])
    pal = bytes([10, 20, 30, 40, 50, 60])
    oob = assemble_png(2, 1, 3, scan, pal)
    case_neg("palette_oob", oob, -8)

    # 8. bit depth 16
    d16 = SIG + chunk(b"IHDR", ihdr(2, 2, 0, depth=16)) + chunk(b"IEND", b"")
    case_neg("depth16", d16, -3)

    # 9. interlace = 1
    it = SIG + chunk(b"IHDR", ihdr(2, 2, 0, interlace=1)) + chunk(b"IEND", b"")
    case_neg("interlace1", it, -3)

    # 10. color type 4 (灰度+alpha)
    ct4 = SIG + chunk(b"IHDR", ihdr(2, 2, 4)) + chunk(b"IEND", b"")
    case_neg("ct4_alpha", ct4, -3)

    # 11. compression method 非 0
    cmpm = SIG + chunk(b"IHDR", ihdr(2, 2, 0, comp=1)) + chunk(b"IEND", b"")
    case_neg("bad_compression", cmpm, -3)

    # 12. filter method 非 0
    fltm = SIG + chunk(b"IHDR", ihdr(2, 2, 0, filt=1)) + chunk(b"IEND", b"")
    case_neg("bad_filter_method", fltm, -3)

    # 13. 零长度 IDAT
    zero_idat = (SIG + chunk(b"IHDR", ihdr(2, 2, 0)) +
                 chunk(b"IDAT", b"") + chunk(b"IEND", b""))
    case_neg("zero_idat", zero_idat, -2)

    # 14. 零尺寸
    zero_dim = SIG + chunk(b"IHDR", ihdr(0, 2, 0)) + chunk(b"IEND", b"")
    case_neg("zero_dim", zero_dim, -5)

    # 15. 超宽 801
    big = SIG + chunk(b"IHDR", ihdr(801, 1, 0)) + chunk(b"IEND", b"")
    case_neg("oversize_w", big, -5)

# ---------------------------------------------------------------- main

def main():
    if "--clean" in sys.argv and os.path.isdir(CORPUS):
        import shutil
        shutil.rmtree(CORPUS)
    os.makedirs(CORPUS, exist_ok=True)
    build_a()
    build_b()
    build_neg()
    with open(os.path.join(CORPUS, "manifest.txt"), "w") as f:
        for kind, rel, code in MANIFEST:
            f.write(f"{kind} {rel} {code}\n")
    n_a = sum(1 for k, _, _ in MANIFEST if k == "A")
    n_b = sum(1 for k, _, _ in MANIFEST if k == "B")
    n_n = sum(1 for k, _, _ in MANIFEST if k == "N")
    print(f"corpus: A={n_a} B={n_b} N={n_n} -> {CORPUS}")

if __name__ == "__main__":
    main()
