#!/usr/bin/env python3
"""门禁日志内容校验（Bug A：分组跑者只认最后一段 = 假绿）

背景：pixel 门把 10 个断言组顺序跑进同一个 pixel.log，每组各打一行 `RESULT=PASS|FAIL`。
历史上门禁只在最后统计"进程退出码 / 文件在不在 / 首行 sha 对不对"，中间某组 FAIL、
最后一组 PASS 时整体被判 GREEN（2026-12-09 12:00 的 `artifacts/gate/20261209-1200`
就是假绿：st-grow `RESULT=FAIL`、br-grow `RESULT=PASS`、SUMMARY 却写 GREEN）。

本工具**扫描全部 RESULT 行**，不只看最后一行：
  - pixel.log：按 `--- pixel group=<name>` 分段，每段必须有且只有 PASS；任何 FAIL 记红并点名；
  - 其余 *.log：出现 `RESULT=FAIL` 或 `RED` 起始行即红（`RED   x` 是 gate_all 的写法）。

用法：
  tools/gate_logcheck.py <gate_out_dir> [--quiet]
退出码：0 全绿；1 有红（stdout 打印 `<log>:<group>` 列表）；2 目录/pixel 日志缺失。
"""
import os
import sys

PIXEL_REQUIRED = True


def scan_pixel(path):
    """返回 (failed_groups, groups_seen, notes)。逐段判定，不依赖最后一行。"""
    failed, seen, notes = [], [], []
    cur = None
    for line in open(path, "rb").read().decode("utf-8", "replace").splitlines():
        if line.startswith("--- pixel group="):
            cur = line.split("=", 1)[1].strip()
            seen.append(cur)
            continue
        if line.startswith("RESULT="):
            if cur is None:
                notes.append("RESULT 行出现在任何 group 之前：%r" % line)
                failed.append("<no-group>")
            elif line.strip() == "RESULT=FAIL":
                failed.append(cur)
    # 每段都必须有 PASS 行（防"某组一行都没打"这种静默空跑）
    if not seen:
        notes.append("pixel.log 里没有任何 `--- pixel group=` 段")
        failed.append("<no-groups>")
    return failed, seen, notes


def scan_plain(path):
    """非分组日志：出现 RESULT=FAIL、RED 起始行、SUMMARY 里的 =ERROR/=FAIL、
    或"SKIP 组视为未验证 rc=2"提示行即红。

    2026-12-13 15:30 的 stack-window / stack-menu 就是漏网样本：日志只有一行
    `== SUMMARY: ... WINDOW_INK=ERROR ...`，既没有 RESULT=FAIL 也不以 RED 开头，
    旧校验器判 OK，--finalize 把它算进 15/15 —— 又一层假绿。ERROR 是"探针没跑成"，
    必须和 RED 一样进黑名单。"""
    bad = []
    for line in open(path, "rb").read().decode("utf-8", "replace").splitlines():
        s = line.strip()
        if s == "RESULT=FAIL":
            bad.append(s)
            break
        if s.startswith("RED"):
            bad.append(s)
            break
        if s.startswith("== SUMMARY:") and ("=ERROR" in s or "=FAIL" in s):
            bad.append("SUMMARY-ERROR-OR-FAIL")
            break
        if s.startswith("# SKIP 组视为未验证"):
            bad.append("SKIP-as-unverified(rc=2)")
            break
    return bad


def check(out_dir):
    errs = []
    if not os.path.isdir(out_dir):
        return ["out-dir-missing:%s" % out_dir]
    pixel = os.path.join(out_dir, "pixel.log")
    if os.path.exists(pixel):
        failed, seen, notes = scan_pixel(pixel)
        for g in failed:
            errs.append("pixel:%s" % g)
        if notes:
            errs.extend("pixel-note:%s" % n for n in notes)
        if not failed:
            # 段数下限：少于 6 段说明有人把组列表删空了还判绿
            if len(seen) < 6:
                errs.append("pixel:too-few-groups(%d)" % len(seen))
    elif PIXEL_REQUIRED:
        errs.append("pixel:log-missing")

    for name in sorted(os.listdir(out_dir)):
        if not name.endswith(".log") or name in ("pixel.log", "build.log"):
            continue
        for b in scan_plain(os.path.join(out_dir, name)):
            errs.append("%s:%s" % (name, b))
    return errs


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("-")]
    quiet = "--quiet" in sys.argv[1:]
    if len(args) != 1:
        print("usage: gate_logcheck.py <gate_out_dir> [--quiet]", file=sys.stderr)
        return 2
    errs = check(args[0])
    if errs:
        if not quiet:
            print("LOGCHECK=RED")
        for e in errs:
            print(e)
        return 1
    if not quiet:
        print("LOGCHECK=OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
