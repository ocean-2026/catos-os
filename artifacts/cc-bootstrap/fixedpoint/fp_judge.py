#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""fp_judge.py -- B1 固定点判读（cc2 vs cc3 / cc2 vs cc2），零 QEMU，可离线跑。

判据（每条都独立、可判红绿，不用"字节不一致"这种含糊话）：

  F1 存在性      : 两个文件都在、都能读、size > 20            -> 否则 NOT RUN(2)
  F2 头合法性    : 'CE01' 魔数、entry==0、image_size+20==size  -> 否则 FAIL(bad-header)
  F3 同为完整镜像: 两侧 F2 都过                                -> 否则 FAIL(truncated-image)
  F4 字节级一致  : size 相等 且 sha256 相等                    -> 否则 FAIL(diverge)
  F5 差异定位    : F4 失败时给首个差异偏移 + 落在 code/data 哪个区段 + 头字段差
                   （偏移 < code_end 记为 code，否则 data）

退出码：0 PASS / 1 FAIL / 2 NOT RUN
  NOT RUN 只表示"证据不足"，永远不能写成 PASS 或 FAIL。
"""
import argparse
import hashlib
import os
import struct
import sys

MAGIC = b"CE01"


def read_ce(path):
    d = open(path, "rb").read()
    if len(d) < 20 or d[:4] != MAGIC:
        return None, d
    entry, bss, api_off, image_size = struct.unpack("<IIII", d[4:20])
    return dict(entry=entry, bss=bss, api_off=api_off,
                image_size=image_size, size=len(d)), d


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--a", required=True, help="左：cc2.ce")
    ap.add_argument("--b", required=True, help="右：cc3.ce（或第二次的 cc2.ce）")
    ap.add_argument("--label", default="cc2 vs cc3")
    a = ap.parse_args()

    missing = [p for p in (a.a, a.b) if not os.path.exists(p)]
    if missing:
        print("NOT RUN: 缺产物 %s（阶段没跑或产物未回读）" % ", ".join(missing))
        return 2

    ha, da = read_ce(a.a)
    hb, db = read_ce(a.b)
    if ha is None or hb is None:
        print("NOT RUN: 产物不是合法 CE01 镜像（头 <20 B 或魔数不符）")
        return 2

    print("== %s ==" % a.label)
    for name, h in (("A", ha), ("B", hb)):
        print("%s: size=%d entry=%d bss=%d api_off=%d image_size=%d"
              % (name, h["size"], h["entry"], h["bss"], h["api_off"], h["image_size"]))

    fails = []
    for name, h in (("A", ha), ("B", hb)):
        if h["entry"] != 0:
            fails.append("%s entry=%d (expect 0)" % (name, h["entry"]))
        if h["image_size"] + 20 != h["size"]:
            fails.append("%s image_size+20=%d != size=%d (truncated)"
                         % (name, h["image_size"] + 20, h["size"]))
    if fails:
        for f in fails:
            print("FAIL bad-header/truncated-image: " + f)
        return 1

    sa = hashlib.sha256(da).hexdigest()
    sb = hashlib.sha256(db).hexdigest()
    print("A sha256=%s" % sa)
    print("B sha256=%s" % sb)
    if len(da) == len(db) and sa == sb:
        print("PASS: 字节级一致（size=%d, sha256 相等）" % len(da))
        return 0

    # F5 定位
    n = min(len(da), len(db))
    first = next((i for i in range(n) if da[i] != db[i]), None)
    body_end = 20 + ha["api_off"]   # 头里没有 code/data 分界，只能切到「体」与「api 槽」
    print("FAIL diverge: size A=%d B=%d" % (len(da), len(db)))
    if first is None:
        print("  首个差异: 无（前缀相同，长度不同）")
    else:
        zone = "body" if first < body_end else "api-slot"
        print("  首个差异: offset=%d (0x%x) zone=%s" % (first, first, zone))
        lo, hi = max(0, first - 8), min(n, first + 8)
        print("  A: %s" % da[lo:hi].hex())
        print("  B: %s" % db[lo:hi].hex())
    for k in ("entry", "bss", "api_off", "image_size"):
        if ha[k] != hb[k]:
            print("  头字段差 %s: %d vs %d" % (k, ha[k], hb[k]))
    return 1


if __name__ == "__main__":
    sys.exit(main())
