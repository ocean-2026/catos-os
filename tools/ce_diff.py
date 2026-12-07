#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""ce_diff.py -- compare two CE01 images and localize where they diverge.

用法:
    python3 tools/ce_diff.py A.ce B.ce [--code-a N] [--code-b M] [--max-runs 12]

口径（与 tools/verify_bootstrap.sh、§18.3 第 5 条一致）:
  * 固定点成立 <=> 两个文件字节级一致（size + md5 + sha256 全等）。
  * 不一致时必须回答"差在哪"，而不是只报一句 FAIL：
      - 头部字段是否相同（entry / bss / api_off / image_size）
      - 首个差异偏移（文件绝对偏移 + image 相对偏移）
      - 差异区段（连续差异会被合并成 run，最多打印 --max-runs 个）
      - 是否其中一个是另一个的前缀（= 截断，而不是内容错）
      - 差异落在哪个区段：header / api-slot / code / data
        （code/data 边界只有编译日志给出 code 长度时才能判定；
         不给 --code-* 时按 body 偏移报，不猜）

CE01 头 20 字节（见 kernel_v25/extapp/cc.c save_image / g_hdr）:
    0..3   'CE01'
    4..7   entry      (LE32)
    8..11  bss        (LE32)
    12..15 api_off    (LE32，相对 image 体，kernel 加载时填 4 字节槽)
    16..19 image_size (LE32)

退出码: 0 = 完全一致; 1 = 不一致; 2 = 参数/文件错误。
"""

import argparse
import hashlib
import struct
import sys

HDR = 20


def load(path):
    with open(path, "rb") as fh:
        data = fh.read()
    if len(data) < HDR:
        return {"path": path, "data": data, "ok": False, "why": "file shorter than 20-byte header"}
    magic = data[0:4]
    entry, bss, api_off, image_size = struct.unpack("<IIII", data[4:HDR])
    return {
        "path": path,
        "data": data,
        "ok": magic == b"CE01",
        "why": "" if magic == b"CE01" else "bad magic %r" % (magic,),
        "magic": magic,
        "entry": entry,
        "bss": bss,
        "api_off": api_off,
        "image_size": image_size,
        "size": len(data),
    }


def digest(data):
    return hashlib.md5(data).hexdigest(), hashlib.sha256(data).hexdigest()


def runs_of(a, b, limit):
    """Return (runs, total_diff_bytes). runs = [(offset, length), ...]."""
    n = min(len(a), len(b))
    runs = []
    total = 0
    i = 0
    while i < n:
        if a[i] == b[i]:
            i += 1
            continue
        start = i
        while i < n and a[i] != b[i]:
            i += 1
        total += i - start
        if len(runs) < limit:
            runs.append((start, i - start))
    # 尾部长度差（截断）单独记，不算进 run
    return runs, total, abs(len(a) - len(b))


def where(off, code_a, code_b):
    """Classify a file offset into header / api-slot / code / data."""
    if off < HDR:
        return "header[%d]" % off
    body = off - HDR
    if code_a is not None and code_b is not None:
        if body < code_a and body < code_b:
            return "code+%d" % body
        if body >= code_a and body >= code_b:
            return "data+%d" % (body - code_a)
        return "code/data-boundary (a=%d b=%d diff)" % (code_a, code_b)
    return "body+%d" % body


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--code-a", type=int, default=None,
                    help="A 的 code 段长度（取自编译日志 `code N data M`）")
    ap.add_argument("--code-b", type=int, default=None)
    ap.add_argument("--max-runs", type=int, default=12)
    args = ap.parse_args()

    try:
        A = load(args.a)
        B = load(args.b)
    except OSError as e:
        print("ERROR: %s" % e)
        return 2

    for name, f in (("A", A), ("B", B)):
        if not f["ok"]:
            print("ERROR: %s (%s) 不是合法 CE01 镜像: %s" % (name, f["path"], f["why"]))
            return 2

    ma, sa = digest(A["data"])
    mb, sb = digest(B["data"])

    print("== CE01 image comparison ==")
    print("A: %s" % A["path"])
    print("   size=%d md5=%s sha256=%s" % (A["size"], ma, sa))
    print("   entry=0x%08x bss=0x%x api_off=0x%x image_size=0x%x (file-size-20=%d)"
          % (A["entry"], A["bss"], A["api_off"], A["image_size"], A["size"] - HDR))
    print("B: %s" % B["path"])
    print("   size=%d md5=%s sha256=%s" % (B["size"], mb, sb))
    print("   entry=0x%08x bss=0x%x api_off=0x%x image_size=0x%x (file-size-20=%d)"
          % (B["entry"], B["bss"], B["api_off"], B["image_size"], B["size"] - HDR))

    hdr_same = (A["entry"] == B["entry"] and A["bss"] == B["bss"]
                and A["api_off"] == B["api_off"] and A["image_size"] == B["image_size"])
    print("header: %s" % ("identical" if hdr_same else "DIFFERS"))

    if ma == mb and A["size"] == B["size"]:
        print("RESULT: IDENTICAL (fixed point holds)")
        return 0

    # 截断判定：短的是否是长的前缀
    if A["data"] == B["data"][:A["size"]] and A["size"] < B["size"]:
        print("RELATION: A is a PREFIX of B (A truncated at %d, B has %d more bytes)"
              % (A["size"], B["size"] - A["size"]))
    elif B["data"] == A["data"][:B["size"]] and B["size"] < A["size"]:
        print("RELATION: B is a PREFIX of A (B truncated at %d, A has %d more bytes)"
              % (B["size"], A["size"] - B["size"]))

    offs, total, tail = runs_of(A["data"], B["data"], args.max_runs)
    if offs:
        first = offs[0][0]
        print("first divergence: file offset %d (0x%x) -> %s"
              % (first, first, where(first, args.code_a, args.code_b)))
    print("differing bytes in common range: %d; size delta: %d" % (total, tail))
    for off, ln in offs:
        print("  run @%-8d len=%-6d %s" % (off, ln, where(off, args.code_a, args.code_b)))

    print("RESULT: DIFFERENT (fixed point does NOT hold)")
    return 1


if __name__ == "__main__":
    sys.exit(main())
