#!/usr/bin/env python3
"""gate_logcheck 的自测：喂"中间 FAIL、末尾 PASS"的假日志，断言门禁必须判 RED。

这是 Bug A 的反向自测（判据自己也得能被判红，否则就是又一层假绿）：
  case1 中间 st-grow FAIL、末尾 br-grow PASS  -> 必须 RED 且点名 st-grow
  case2 全 PASS                               -> 必须 OK
  case3 pixel 全 PASS 但 drag.log 出现 RESULT=FAIL -> 必须 RED
  case4 没有 pixel.log                        -> 必须 RED（不许空判绿）
用法：python3 tests/gate_logcheck_selftest.py [--keep]
退出码 0 = 自测通过（四种情形都符合预期）。
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOL = os.path.join(ROOT, "tools", "gate_logcheck.py")
GROUPS = ["dark", "dots", "dots-hc", "dlg", "st-grow", "br-grow"]


def make_pixel(fail_groups):
    lines = ["gate_all pixel", "SHA256 deadbeef demo"]
    for g in GROUPS:
        lines.append("--- pixel group=%s" % g)
        lines.append("frame=1280x1024 group=%s" % g)
        if g in fail_groups:
            lines.append("  FAIL[0] 串口没有 GUI:stgeom")
            lines.append("RESULT=FAIL")
        else:
            lines.append("  ok  [0] demo")
            lines.append("RESULT=PASS")
    return "\n".join(lines) + "\n"


def run(dirpath):
    p = subprocess.run([sys.executable, TOOL, dirpath], capture_output=True, text=True)
    return p.returncode, p.stdout


def case(name, maker, want_rc, want_sub):
    d = tempfile.mkdtemp(prefix="logcheck-")
    try:
        maker(d)
        rc, out = run(d)
        ok = rc == want_rc and want_sub in out
        print("%-46s rc=%d %s" % (name, rc, "OK" if ok else "SELFTEST-FAIL"))
        if not ok:
            print(out)
        return ok
    finally:
        shutil.rmtree(d, ignore_errors=True)


def w(d, name, text):
    with open(os.path.join(d, name), "w") as f:
        f.write(text)


def main():
    results = [
        case("mid-FAIL(last PASS) 必须 RED 且点名 st-grow",
             lambda d: w(d, "pixel.log", make_pixel({"st-grow"})), 1, "pixel:st-grow"),
        case("all-PASS 必须 OK",
             lambda d: w(d, "pixel.log", make_pixel(set())), 0, "LOGCHECK=OK"),
        case("pixel 绿但 drag.log RESULT=FAIL 必须 RED",
             lambda d: (w(d, "pixel.log", make_pixel(set())),
                        w(d, "drag.log", "drag demo\nRESULT=FAIL\n")), 1, "drag.log"),
        case("缺 pixel.log 必须 RED（不许空判绿",
             lambda d: None, 1, "pixel:log-missing"),
        case("stack 组 SUMMARY=ERROR 必须 RED（2026-12-13 漏网样本）",
             lambda d: (w(d, "pixel.log", make_pixel(set())),
                        w(d, "stack-window.log",
                          "SHA256 deadbeef stack-window\n"
                          "== WINDOW_INK 产品路径终端窗口上墨守卫 ==\n"
                          "== SUMMARY: STACK_BUTTON=SKIP WINDOW_INK=ERROR MENU_SEL_ROW=SKIP ==\n"
                          "# SKIP 组视为未验证：rc=2（加 --allow-skip 才放行）\n")),
             1, "stack-window.log"),
    ]
    if all(results):
        print("SELFTEST=OK (5/5)")
        return 0
    print("SELFTEST=RED")
    return 1


if __name__ == "__main__":
    sys.exit(main())
