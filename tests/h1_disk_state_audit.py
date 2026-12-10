#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""h1_disk_state_audit.py -- T-2026-12-10-23 硬盘安装态帧级复核。

被测对象：**从已安装硬盘冷启动（无 ISO）** 后 `/docs/welcome.md` 的 H1
（slot 3 = 24px、bold、accent）。对照基线是 ISO 预览态修复帧
`artifacts/gate/20261210-h1-slot3/md-welcome-fix.png`（fix 基线实测：
hole=0、mass=1365、aa=467、w=167、body diff=0）。

判据（都在 1280x1024 帧上算，口径见 AGENTS.md §11.2：ISO 预览态不算完整验收）：
  1) 帧尺寸 == 1280x1024，且与基线同尺寸；
  2) H1 accent 字带存在；
  3) H1 行洞 hole_rows == 0；
  4) 无横向重影：真实半覆盖像素 aa_px >= 200（旧实现只有 0/255 二值），
     相邻同列比 dup_ratio 不高于修复前旧实现水平 0.296；
  5) 墨量与 ISO 态同量级：以基线 1365 为参照 ±15%（1161..1570，不硬编码等值）；
  6) 单字形宽 150..180 px（一份字形，不重影加宽）；
  7) 16px/8px 正文区相对 ISO 修复基线零回退：body region diff == 0
     （状态行 y>=405 含动态数字，不参与比对）。

用法：
    python3 tests/h1_disk_state_audit.py --frame md-welcome-disk.png
    python3 tests/h1_disk_state_audit.py --frame f.png --baseline fix.png \
        --out artifacts/gate/<ts>-h1-disk
"""
import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from PIL import Image  # noqa: E402
from h1_slot3_frame_audit import (  # noqa: E402
    h1_band, h1_metrics, titlebar, region_diff)

# ISO 修复基线实测值（20261210-h1-slot3 / FIX 帧）
BASE_MASS = 1365
BASE_AA = 467
BASE_W = 167
MASS_TOL = 0.15
MASS_LO = BASE_MASS * (1 - MASS_TOL)
MASS_HI = BASE_MASS * (1 + MASS_TOL)
PRE_DUP_RATIO = 0.296          # 修复前旧实现相邻同列比（重影水平上限）
STATUS_Y = 405


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--frame", required=True, help="硬盘态帧 PNG/PPM")
    ap.add_argument("--baseline",
                    default=os.path.join(
                        REPO, "artifacts/gate/20261210-h1-slot3",
                        "md-welcome-fix.png"),
                    help="ISO 修复基线帧")
    ap.add_argument("--out", default=None, help="审计结果落盘目录（可选）")
    args = ap.parse_args()

    frame = Image.open(args.frame).convert("RGB")
    base = Image.open(args.baseline).convert("RGB")
    w, h = frame.size
    print("FRAME %dx%d  BASELINE %dx%d" % (w, h, base.size[0], base.size[1]))

    checks = []
    def check(name, ok, detail=""):
        checks.append((name, bool(ok), detail))

    check("帧尺寸 == 1280x1024", w == 1280 and h == 1024,
          "actual=%dx%d" % (w, h))
    check("帧与基线同尺寸", frame.size == base.size,
          "base=%s" % (base.size,))

    pf = frame.load()
    pb = base.load()
    bf = h1_band(pf, w, h)
    bb = h1_band(pb, base.size[0], base.size[1])
    check("硬盘态 H1 字带存在", bf is not None, "band=%s" % (bf,))
    check("基线 H1 字带存在", bb is not None, "band=%s" % (bb,))

    mf = mb = None
    if bf:
        mf = h1_metrics(pf, w, bf)
        print("DISK H1 bbox=%s w=%d ink_rows=%d ink_cols=%d hole_rows=%d "
              "dup_cols=%d dup_ratio=%.3f mass=%d aa_px=%d"
              % (mf["bbox"], mf["w"], mf["ink_rows"], mf["ink_cols"],
                 mf["hole_rows"], mf["dup_cols"], mf["dup_ratio"],
                 mf["mass"], mf["aa"]))
    if bb:
        mb = h1_metrics(pb, base.size[0], bb)
        print("BASE H1 bbox=%s w=%d ink_rows=%d ink_cols=%d hole_rows=%d "
              "dup_cols=%d dup_ratio=%.3f mass=%d aa_px=%d"
              % (mb["bbox"], mb["w"], mb["ink_rows"], mb["ink_cols"],
                 mb["hole_rows"], mb["dup_cols"], mb["dup_ratio"],
                 mb["mass"], mb["aa"]))

    if mf:
        check("H1 行洞 == 0", mf["hole_rows"] == 0,
              "hole_rows=%d" % mf["hole_rows"])
        check("无横向重影：半覆盖像素 aa_px >= 200", mf["aa"] >= 200,
              "aa_px=%d" % mf["aa"])
        check("无横向重影：dup_ratio 不高于旧实现 0.296",
              mf["dup_ratio"] <= PRE_DUP_RATIO,
              "dup_ratio=%.3f" % mf["dup_ratio"])
        check("墨量与 ISO 态同量级（1365 ±15%%: %.0f..%.0f）"
              % (MASS_LO, MASS_HI),
              MASS_LO <= mf["mass"] <= MASS_HI,
              "mass=%d (基线 %d, 比 %.2f)"
              % (mf["mass"], BASE_MASS, mf["mass"] / BASE_MASS))
        check("单字形宽 150..180", 150 <= mf["w"] <= 180,
              "w=%d" % mf["w"])

    tb = titlebar(pf, w, h) or titlebar(pb, base.size[0], base.size[1])
    if tb and mf and mb:
        wx0, wx1 = tb
        y_from = max(mf["bbox"][3], mb["bbox"][3]) + 2
        diff, bb_diff = region_diff(frame, base, wx0 + 1, wx1 - 1, y_from,
                                    min(STATUS_Y - 1, h - 1))
        print("BODY_REGION x=%d..%d y=%d..%d diff_pixels=%d bbox=%s "
              "(状态行 y>=%d 不比对)"
              % (wx0 + 1, wx1 - 1, y_from, STATUS_Y - 1, diff, bb_diff,
                 STATUS_Y))
        check("16px/8px 正文区相对基线零回退 (diff == 0)", diff == 0,
              "diff_pixels=%d" % diff)
    else:
        check("16px/8px 正文区相对基线零回退 (diff == 0)", False,
              "titlebar/H1 未定位，无法比对")

    print()
    for name, ok, detail in checks:
        print("  %s :: %s %s" % ("PASS" if ok else "FAIL", name,
                                  ("(%s)" % detail) if detail else ""))
    ok = all(x for _, x, _ in checks)
    print("VERDICT %s" % ("PASS" if ok else "FAIL"))

    if args.out:
        os.makedirs(args.out, exist_ok=True)
        report = {
            "frame": os.path.abspath(args.frame),
            "baseline": os.path.abspath(args.baseline),
            "baseline_mass": BASE_MASS,
            "mass_bounds": [round(MASS_LO, 1), round(MASS_HI, 1)],
            "disk_metrics": mf,
            "base_metrics": mb,
            "checks": [{"name": n, "pass": o, "detail": d}
                       for n, o, d in checks],
            "verdict": "PASS" if ok else "FAIL",
        }
        with open(os.path.join(args.out, "audit-disk.json"), "w") as f:
            json.dump(report, f, ensure_ascii=False, indent=2, default=str)
        with open(os.path.join(args.out, "audit-disk.txt"), "w") as f:
            f.write("T-2026-12-10-23 硬盘安装态审计\n")
            f.write("FRAME %s\nBASELINE %s\n" % (args.frame, args.baseline))
            for n, o, d in checks:
                f.write("%s :: %s %s\n" % ("PASS" if o else "FAIL", n, d))
            f.write("VERDICT %s\n" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
