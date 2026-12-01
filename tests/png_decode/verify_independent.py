#!/usr/bin/env python3
"""verify_independent.py -- 独立随机复验（不复用 gen_corpus.py 的既有用例）。

流程:
  1) 固定种子在 /tmp/verify_independent/cases 下随机生成 >=12 张 PNG
     （尺寸/色彩类型/内容随机；含 >=2 张 800x600、>=2 张调色板、>=3 张 RGBA 半透明）；
  2) 编译宿主 harness dump_png.c + png.c + inflate.c（-DPZ_HOST）；
  3) 每张图走解码器出 .raw，与 PIL `Image.open(p).convert("RGB")` 逐字节比对；
  4) 打印每张的 PNG SHA256 / raw 字节数 / 结论，末尾汇总。

退出码: 0 = 全部 PASS；1 = 有 FAIL。
"""
import hashlib
import os
import random
import subprocess
import sys
import tempfile

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
INC = os.path.join(ROOT, "kernel_v25", "include")
SRC = os.path.join(ROOT, "kernel_v25", "src")

RNG = random.Random(987654321)  # 与 gen_corpus.py 的 20261130 无关，独立种子


def rand_bytes(n):
    return bytes(RNG.getrandbits(8) for _ in range(n))


def make_gray(w, h):
    return Image.frombytes("L", (w, h), rand_bytes(w * h))


def make_rgb(w, h):
    return Image.frombytes("RGB", (w, h), rand_bytes(w * h * 3))


def make_pal(w, h, n):
    im = Image.frombytes("P", (w, h), bytes(b % n for b in rand_bytes(w * h)))
    pal = []
    for i in range(256):
        pal += [i & 255, (i * 7) & 255, (i * 13) & 255]
    im.putpalette(pal)
    return im


def make_rgba(w, h, semi=True):
    px = bytearray()
    for _ in range(w * h):
        r, g, b = rand_bytes(3)
        if semi:
            a = RNG.choice([0, 128, 255])
        else:
            a = 255
        px += bytes([r, g, b, a])
    return Image.frombytes("RGBA", (w, h), bytes(px))


# (标签, 宽, 高, 构造器)
def grad_rgb(w, h):
    return Image.frombytes(
        "RGB", (w, h),
        bytes(b for y in range(h) for x in range(w)
              for b in (x & 255, y & 255, (x + y) & 255)))


def grad_rgb2(w, h):
    return Image.frombytes(
        "RGB", (w, h),
        bytes(b for y in range(h) for x in range(w)
              for b in ((x * 37) & 255, (y * 53) & 255, ((x * y) & 255))))


def checker_rgba(w, h):
    return Image.frombytes(
        "RGBA", (w, h),
        bytes(b for y in range(h) for x in range(w)
              for b in ((x * 41) & 255, (y * 67) & 255, (x * y) & 255,
                        255 if (x // 8 + y // 8) % 2 else RNG.choice([0, 128]))))


CASES = [
    ("rgb_800x600_noise",  800, 600, make_rgb),
    ("rgba_800x600_semi",  800, 600, lambda w, h: make_rgba(w, h, True)),
    ("rgb_800x600_grad",    800, 600, grad_rgb),
    ("pal_256_64x48",       64,  48, lambda w, h: make_pal(w, h, 256)),
    ("pal_16_40x30",        40,  30, lambda w, h: make_pal(w, h, 16)),
    ("rgba_32x32_semi",     32,  32, lambda w, h: make_rgba(w, h, True)),
    ("rgba_48x40_semi",     48,  40, lambda w, h: make_rgba(w, h, True)),
    ("rgba_64x64_semi",     64,  64, lambda w, h: make_rgba(w, h, True)),
    ("gray_5x7_noise",       5,   7, make_gray),
    ("rgb_7x5_noise",        7,   5, make_rgb),
    ("pal_2_3x3",            3,   3, lambda w, h: make_pal(w, h, 2)),
    ("rgb_200x150_grad",   200, 150, grad_rgb2),
    ("rgba_100x80_checker", 100, 80, checker_rgba),
    ("gray_100x100_noise", 100, 100, make_gray),
]


def main():
    work = tempfile.mkdtemp(prefix="verify_independent_")
    bin_path = os.path.join(work, "dump_png")

    print("== 编译 harness ==")
    cc = [
        "gcc", "-std=c99", "-DPZ_HOST", "-Wall", "-O2",
        "-I", INC, "-I", SRC,
        os.path.join(HERE, "dump_png.c"),
        os.path.join(SRC, "png.c"),
        os.path.join(SRC, "inflate.c"),
        "-o", bin_path,
    ]
    r = subprocess.run(cc, capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout)
        print(r.stderr)
        print("HARNESS COMPILE FAIL")
        return 1
    print("  harness ok ->", bin_path)

    n_pass = n_fail = 0
    print("\n== 逐张比对（PIL convert('RGB') 为基准） ==")
    for label, w, h, fn in CASES:
        im = fn(w, h)
        png_path = os.path.join(work, label + ".png")
        raw_path = os.path.join(work, label + ".raw")
        im.save(png_path, "PNG")

        with open(png_path, "rb") as f:
            png_sha = hashlib.sha256(f.read()).hexdigest()[:16]

        r = subprocess.run([bin_path, png_path, raw_path],
                           capture_output=True, text=True)
        if r.returncode != 0:
            print(f"  {label:24s} DECODE_FAIL rc={r.returncode} "
                  f"stderr={r.stderr.strip()}")
            n_fail += 1
            continue

        got = open(raw_path, "rb").read()
        exp = Image.open(png_path).convert("RGB").tobytes()
        ok = len(got) == len(exp) and got == exp
        got_sha = hashlib.sha256(got).hexdigest()[:16]
        exp_sha = hashlib.sha256(exp).hexdigest()[:16]
        tag = "PASS" if ok else "FAIL"
        if ok:
            n_pass += 1
        else:
            n_fail += 1
        print(f"  {label:24s} {tag} png_sha={png_sha} "
              f"raw_bytes={len(got)} exp={len(exp)} "
              f"raw_sha={got_sha} exp_sha={exp_sha}")
        if not ok:
            for i in range(min(len(got), len(exp))):
                if got[i] != exp[i]:
                    print(f"      first diff @{i}: got={got[i]:02x} exp={exp[i]:02x}")
                    break

    print(f"\n==== total={len(CASES)} pass={n_pass} fail={n_fail} ====")
    return 0 if n_fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
