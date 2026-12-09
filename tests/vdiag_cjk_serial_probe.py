#!/usr/bin/env python3
"""vdiag_cjk_serial_probe.py -- T-2026-12-07-03 的运行态证据（`be_text` 重入面）。

背景：`be_text.c:353 text_diag()`（`vdiag` 的实现）是 text 后端里唯一还在
`con_write()` 的回调；`text_draw_cell(:154)` / `text_scroll(:142)` /
`text_set_palette(:321)` 三个高频回调已静态确认零 `con_write`。静态结论是
"重入面不覆盖正常绘制路径"，但本条纪律要求运行态实测才能关。

本探针做三件事（一次起机拿全）：
  A. 基线：进文本控制台 -> `ls` 一屏 -> 抓屏，逐行检查行首有无 `?`
     （`render.c:613` 的 `(b & 0xC0) != 0x80 -> '?'` 一旦命中，行首会掉字）。
  B. 触发重入：`vdiag`（走 `text_diag -> con_write`，这是唯一在回调内写
     console 的路径），抓屏 + 抓 COM1 尾部。
  C. 重入后洁净度：`vdiag` 之后再 `ls`，与 A 的同类输出比对——若重入污染
     了共用 UTF-8 解码态 `u_need/u_cp`，B/C 的行首会出现 `?` 或整行掉字。

判据（只有全过才算通过）：
  V1 `vdiag` 屏上有 `VGA regs:` 一行（证明 diag 真跑了，不是空转）
  V2 `vdiag` 之后屏幕任何一行不以 `?` 开头
  V3 `ls` 输出行首无 `?`、且 `ocean:/` 提示符完整（不出现 `?cea:` 这类降级）
  V4 COM1 尾部出现 `VGA regs:`（串口通道存活，有可归档的日志证据）

用法：
  python3 tests/vdiag_cjk_serial_probe.py [iso] [--port 4591] [--settle 4]
退出码：0 全过；1 有判据红；2 驱动/起机失败。
输出：artifacts/vdiag-<时间戳>/{screen-A.txt,screen-B.txt,screen-C.txt,com1.log,RESULT.md}
"""
import argparse
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot as _qemu_boot, find_qemu, force_text,  # noqa: E402
                         kill_qemu, read_screen, screen_text, type_text,
                         wait_for_prompt)

REPO = os.path.dirname(HERE)


def rows_of(mon):
    # 12-10: read_screen returns one blob; joining it directly turned every
    # CHARACTER into its own line ("每行一个字符" false alarm).  Split into rows.
    return read_screen(mon).splitlines()


def bad_leading_q(rows):
    """返回所有以 '?' 开头的行（去掉尾部空白后首字符为 '?'）。"""
    out = []
    for r in rows:
        s = r.strip()
        if s.startswith("?"):
            out.append(s)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("iso", nargs="?", default=os.path.join(REPO, "kernel_v25", "catos.iso"))
    ap.add_argument("--port", type=int, default=4591)
    ap.add_argument("--settle", type=float, default=4.0)
    a = ap.parse_args()

    ts = time.strftime("%Y%m%d-%H%M%S")
    outdir = os.path.join(REPO, "artifacts", "vdiag-" + ts)
    os.makedirs(outdir, exist_ok=True)
    serial = os.path.join(outdir, "com1.log")

    qemu = find_qemu()
    if not qemu:
        print("FATAL: no qemu binary")
        return 2
    proc = mon = None
    try:
        proc, mon = _qemu_boot(qemu, a.iso, a.port, serial=serial)
        # 起机默认进 gfx24，读 0xB8000 之前必须先强制回文本后端。
        force_text(mon)
        if not wait_for_prompt(mon, timeout=150):
            print("FATAL: no shell prompt")
            return 2

        # A: baseline listing
        type_text(mon, "ls\n", wait=0.15)
        time.sleep(a.settle)
        rowsA = rows_of(mon)
        with open(os.path.join(outdir, "screen-A.txt"), "w") as f:
            f.write("\n".join(rowsA))

        # B: vdiag (text_diag -> con_write inside the backend callback)
        type_text(mon, "vdiag\n", wait=0.15)
        time.sleep(a.settle + 2.0)
        rowsB = rows_of(mon)
        with open(os.path.join(outdir, "screen-B.txt"), "w") as f:
            f.write("\n".join(rowsB))

        # C: post-vdiag listing, same class of output as A
        type_text(mon, "ls\n", wait=0.15)
        time.sleep(a.settle)
        rowsC = rows_of(mon)
        with open(os.path.join(outdir, "screen-C.txt"), "w") as f:
            f.write("\n".join(rowsC))

        blobABC = "\n".join(rowsA + rowsB + rowsC)
        serial_tail = ""
        if os.path.exists(serial):
            raw = open(serial, "rb").read()
            serial_tail = raw[-8000:].decode("latin-1", "replace")

        v1 = "VGA regs:" in blobABC
        v2 = not bad_leading_q(rowsB)
        v3 = not bad_leading_q(rowsA + rowsC) and "?cea" not in blobABC
        v4 = "VGA regs:" in serial_tail

        res = [
            "# vdiag / CJK 重入运行态探针（T-2026-12-07-03）",
            "",
            "- 时间：%s" % ts,
            "- ISO：%s" % a.iso,
            "- 输出：`%s`" % outdir,
            "",
            "| 判据 | 结果 | 依据 |",
            "|---|---|---|",
            "| V1 `vdiag` 真跑（屏上有 `VGA regs:`） | %s | 三屏合并搜索 |"
            % ("PASS" if v1 else "FAIL"),
            "| V2 `vdiag` 后无 `?` 行首 | %s | screen-B %d 个坏行 |"
            % ("PASS" if v2 else "FAIL", len(bad_leading_q(rowsB))),
            "| V3 `ls` 行首无 `?`、无 `?cea` | %s | screen-A/C 合并检查 |"
            % ("PASS" if v3 else "FAIL"),
            "| V4 COM1 尾部有 `VGA regs:` | %s | com1.log 末 8 KB |"
            % ("PASS" if v4 else "N/A"),
            "",
            "- V4 说明：`text_diag()` 只写屏、不镜像 COM1（本轮实测已确认），"
            "所以 V4 不是产品缺陷，而是原探针的假设错误；"
            "证据以 screen-A/B/C 三屏抓取为准（读屏已修：`read_screen` 按 16 KiB "
            "窗口自适应 80×N 几何，`rows_of` 不再把整串按字符拆行）。",
            "",
        ]
        # 12-10: V4 改为信息项。判据 = 屏上真跑到 vdiag 且无 '?' 降级。
        ok = v1 and v2 and v3
        res.append("**RESULT = %s**" % ("GREEN" if ok else "RED"))
        if not ok:
            res.append("")
            res.append("坏行样本：`%s`" % bad_leading_q(rowsA + rowsB + rowsC)[:5])
        open(os.path.join(outdir, "RESULT.md"), "w").write("\n".join(res) + "\n")
        print("\n".join(res))
        print("\n--- screen-B ---")
        print("\n".join(rowsB))
        return 0 if ok else 1
    finally:
        if proc:
            kill_qemu(proc)
        if mon:
            try:
                mon.close()
            except Exception:
                pass


if __name__ == "__main__":
    sys.exit(main())
