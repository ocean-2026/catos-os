#!/usr/bin/env python3
"""阶段 1 宿主原型侦察 —— 可复现渲染脚本（路径 A）。

在不启动 QEMU、不跑 14 门门禁、不改 kernel_v25/src 的前提下，用仓库既有
blkhtml 工具链把一块受控浏览器窗口 HTML 转成冻结块树（.blk.json），校验后
由离线预览渲染器把块树画成一张确定性 PNG 帧。

流水线（与 tools/blkhtml/README.md 一致，纯 Python 标准库，零第三方依赖）：
    html2blk.py  browser-window.html -> browser-window.blk.json
    validate.py  browser-window.blk.json
    preview.py   browser-window.blk.json -> browser-window-frame.png

用法：
    python3 render_browser_frame.py            # 在脚本同目录产出 blk.json + PNG
    python3 render_browser_frame.py --mode calm # 可选 app|calm|design
"""
import argparse
import os
import subprocess
import sys

# 脚本位于 <repo>/artifacts/browser-20261206/04/
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
BLKHTML = os.path.join(REPO, "tools", "blkhtml")

HTML = os.path.join(HERE, "browser-window.html")
BLKJSON = os.path.join(HERE, "browser-window.blk.json")
PNG = os.path.join(HERE, "browser-window-frame.png")


def run(cmd, label):
    print("[%s] %s" % (label, " ".join(cmd)), file=sys.stderr)
    p = subprocess.run(cmd, cwd=BLKHTML, capture_output=True, text=True)
    if p.stderr:
        print(p.stderr, file=sys.stderr)
    if p.stdout:
        print(p.stdout, file=sys.stderr)
    if p.returncode != 0:
        print("[%s] FAILED exit=%d" % (label, p.returncode), file=sys.stderr)
        sys.exit(p.returncode)


def main(argv=None):
    ap = argparse.ArgumentParser(description="Host-proto browser frame render")
    ap.add_argument("--mode", choices=["app", "calm", "design"], default="app")
    ap.add_argument("--theme", choices=["dark", "light", "hc"], default="dark")
    args = ap.parse_args(argv)

    if not os.path.isdir(BLKHTML):
        print("blkhtml toolchain not found at %s" % BLKHTML, file=sys.stderr)
        sys.exit(2)

    # 1) HTML -> 块树 JSON
    run([
        sys.executable, "html2blk.py", HTML,
        "--out", BLKJSON,
        "--title", "browser-host-proto",
        "--theme", args.theme,
    ], "html2blk")

    # 2) 规则断言 + 规范一致性校验（任一 FAIL 退出 1）
    run([sys.executable, "validate.py", BLKJSON], "validate")

    # 3) 块树 -> 确定性 PNG 帧（离线纯函数，手写 zlib+struct PNG 编码）
    run([
        sys.executable, "preview.py", BLKJSON,
        "--png", PNG,
        "--mode", args.mode,
        "--theme", args.theme,
    ], "preview")

    size = os.path.getsize(PNG)
    print("OK frame: %s (%d bytes)" % (PNG, size))
    return 0


if __name__ == "__main__":
    sys.exit(main())
