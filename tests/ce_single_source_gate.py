#!/usr/bin/env python3
"""P5 静态门禁：CE 记录/绘图描述结构只在一处定义。

判据（无需起 QEMU）：
  1) `} ce_blk_rec2_t;` / `} ce_blk_rec_t;` / `} ce_blk_event2_t;` / `} gfx_rect_t;`
     在 kernel_v25/include/*.h 全集中各 **恰好 1 次**（唯一来源 = ce_rec_gen.h）；
  2) ce.h 与 ce_abi.h 都 `#include "ce_rec_gen.h"`，且自身不再出现这些 typedef 体；
  3) ce_rec_gen.h 段落带上 append-only 声明（防止有人就地改旧字段）。

用法: python3 tests/ce_single_source_gate.py
"""
import glob
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INC = os.path.join(REPO, "kernel_v25", "include")
NAMES = ["gfx_rect_t", "gfx_blit_t", "ce_canvas_t", "cv_present_t",
         "ce_blk_rec_t", "ce_blk_event_t", "ce_blk_rec2_t", "ce_blk_event2_t"]


def main():
    ok = True
    counts = {}
    for f in glob.glob(os.path.join(INC, "*.h")):
        s = open(f, encoding="utf-8").read()
        for n in NAMES:
            counts[n] = counts.get(n, 0) + len(
                re.findall(r"\}\s*" + n + r"\s*;", s))
    for n in NAMES:
        c = counts.get(n, 0)
        if c != 1:
            print("FAIL %s defined %d times (want 1)" % (n, c))
            ok = False
    gen = os.path.join(INC, "ce_rec_gen.h")
    if not os.path.exists(gen):
        print("FAIL ce_rec_gen.h missing"); ok = False
    else:
        g = open(gen, encoding="utf-8").read()
        if "append-only" not in g:
            print("FAIL ce_rec_gen.h lacks append-only notice"); ok = False
    for side in ("ce.h", "ce_abi.h"):
        s = open(os.path.join(INC, side), encoding="utf-8").read()
        if '#include "ce_rec_gen.h"' not in s:
            print("FAIL %s does not include ce_rec_gen.h" % side); ok = False
        for n in NAMES:
            if re.search(r"\}\s*" + n + r"\s*;", s):
                print("FAIL %s still defines %s" % (side, n)); ok = False
    print("counts: " + " ".join("%s=%d" % (n, counts.get(n, 0)) for n in NAMES))
    print("RESULT=" + ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
