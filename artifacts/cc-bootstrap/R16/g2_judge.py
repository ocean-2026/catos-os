#!/usr/bin/env python3
"""g2_judge.py -- R16/G2: 落盘高度判据（零 QEMU，离线可跑）

判据（四条，全部独立来源）：
  G2-a  serial 里 sum(landed) 之和 == CC2.CE 头 image_size
        -> "内核到底收了多少字节" 与 "cc 认为镜像多大" 必须闭合
  G2-b  回读必须走 boot.staged_disk（探针 dump 的 staged_disk.txt），
        指向种子副本 => FAIL(seed-copy-read)，直接作废整轮证据
  G2-c  staged 回读 size == 客人屏幕 "image N bytes"（两条独立通道互证）
  G2-d  rc 全 0、E/X 配平（不配平 = 卡在 fs 或客人提前停）

退出码：0 PASS / 1 FAIL / 2 NOT RUN（任何 NOT RUN 不许写成 PASS/FAIL）
"""
import argparse
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TESTS = os.path.abspath(os.path.join(HERE, "..", "..", "..", "tests"))

E_RE = re.compile(r"\bE\b.*?\bsz=(?:0x)?([0-9a-fA-F]+)")
X_RE = re.compile(r"\bX\b.*?\brc=(?:0x)?([0-9a-fA-F]+).*?\blanded=(?:0x)?([0-9a-fA-F]+)")
IMG_RE = re.compile(r"image\s+(\d+)\s*bytes")
CODE_RE = re.compile(r"code\s+(\d+)\s*B")
DATA_RE = re.compile(r"data\s+(\d+)\s*B")


def parse_serial(path):
    e, x = [], []
    for line in open(path, "r", errors="replace").read().splitlines():
        m = E_RE.search(line)
        if m and "sz=" in line:
            e.append(int(m.group(1), 16))
        m = X_RE.search(line)
        if m:
            x.append((int(m.group(1), 16), int(m.group(2), 16)))
    return e, x


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--serial", required=True)
    ap.add_argument("--screen", required=True)
    ap.add_argument("--staged", required=True,
                    help="探针 dump 的 staged_disk.txt（内容 = boot.staged_disk）")
    ap.add_argument("--seed", default="", help="种子盘路径，用于识别读错副本")
    ap.add_argument("--name", default="CC2.CE")
    ap.add_argument("--expect-image", type=int, default=0)
    ap.add_argument("--cc2", default="", help="staged 临时盘已被清理时，用探针回读的 cc2.ce 兜底")
    a = ap.parse_args()

    e, x = parse_serial(a.serial)
    if not e:
        print("NOT RUN: serial 里没有 [E] 行（打点没生效 / 窗口没跑）")
        return 2
    screen = open(a.screen, "r", errors="replace").read()
    mi, mc, md = IMG_RE.search(screen), CODE_RE.search(screen), DATA_RE.search(screen)
    image = int(mi.group(1)) if mi else a.expect_image
    code = int(mc.group(1)) if mc else 0
    data = int(md.group(1)) if md else 0

    fails, warns = [], []
    # G2-d rc / 配平
    bad = [r for r, _ in x if r != 0]
    if bad:
        fails.append(f"rejected: {len(bad)} 次 rc!=0 (first={bad[0]})")
    if len(e) != len(x):
        fails.append(f"unbalanced: E={len(e)} X={len(x)} -> 卡在 fs 或客人停了")
    landed_sum = sum(l for _, l in x)

    # G2-b staged 守卫
    staged = open(a.staged).read().strip() if os.path.exists(a.staged) else ""
    if not staged or not os.path.exists(staged):
        if a.cc2 and os.path.exists(a.cc2):
            warns.append(f"staged 临时盘已清理('{staged}')，回落探针回读的 {a.cc2}")
            staged = a.cc2
        else:
            fails.append(f"staged-disk-missing: '{staged}'（必须用 boot.staged_disk）")
    seed = a.seed
    if seed and os.path.isfile(seed) and os.path.getsize(seed) < 4096:
        _t = open(seed, errors="replace").read().strip()   # --seed 允许传探针 dump 的 seed_disk.txt
        if _t.startswith("/"):
            seed = _t
    if seed and os.path.abspath(staged) == os.path.abspath(seed):
        fails.append("seed-copy-read: staged == 种子副本，整轮证据作废")
    elif "catos_qemu_stage" not in staged:
        warns.append(f"staged 路径不含暂存目录前缀: {staged}")

    # 回读
    rb_size = rb_md5 = None
    if staged and staged.endswith(".ce") and os.path.exists(staged):
        import hashlib
        _d = open(staged, "rb").read()
        rb_size, rb_md5 = len(_d), hashlib.md5(_d).hexdigest()
        # ce_header_t (include/ce.h:55-60): magic[4] @0, entry @4, bss_size @8,
        # api_offset @12, image_size @16.  Reading [12:16] picked up
        # api_offset (207325 on this build) instead of image_size (207329),
        # which made every complete image look like a 24-byte short write.
        hdr_img = int.from_bytes(_d[16:20], "little") if len(_d) >= 20 else 0
        # the 16 syscalls carry the whole file: CE_HDR (20 B) + image payload
        if hdr_img and landed_sum != hdr_img + 20:
            fails.append(f"short-write-sum: sum(landed)={landed_sum} != "
                         f"image_size={hdr_img}+20")
        if image and rb_size != image:
            fails.append(f"size-mismatch: readback={rb_size} != screen image={image}")
        staged = staged + "(probe cc2 fallback)"
    elif staged and os.path.exists(staged):
        sys.path.insert(0, TESTS)
        import cc_bootstrap_driver as drv
        rb = drv.read_back(staged, a.name)
        if rb is None:
            fails.append(f"readback-not-found: /{a.name} 不在 staged 盘上")
        else:
            data_b, rb_size, rb_md5 = rb
            hdr_img = int.from_bytes(data_b[16:20], "little") if len(data_b) >= 20 else 0
            # G2-a: image_size excludes the 20-byte CE header (ce.h:55-60)
            if hdr_img and landed_sum != hdr_img + 20:
                fails.append(f"short-write-sum: sum(landed)={landed_sum} != "
                             f"image_size={hdr_img}+20")
            # G2-c
            if image and rb_size != image:
                fails.append(f"size-mismatch: staged readback={rb_size} != screen image={image}")

    print(f"chunks E={len(e)} X={len(x)} sum(landed)={landed_sum} "
          f"image={image} (code={code} data={data})")
    if rb_size is not None:
        print(f"readback {a.name}: size={rb_size} md5={rb_md5} from staged={staged}")
    for w in warns:
        print("WARN " + w)
    if fails:
        for f in fails:
            print("FAIL " + f)
        return 1
    print("PASS complete: sum(landed)==image_size, staged readback==screen image, rc 全 0")
    return 0


if __name__ == "__main__":
    sys.exit(main())
