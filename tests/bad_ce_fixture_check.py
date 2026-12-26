#!/usr/bin/env python3
"""bad_ce_fixture_check.py -- 坏件夹具漂移自检。

tests/bad_ce/*.CE 是 `craft_bad_ce.py` 的产物，但历史上被手工提交过
旧版边界值。CE_MAX_IMAGE / CE_MAX_BSS 改大之后，旧夹具仍然"能跑通"
（加载器照样拒绝，只是拒绝的理由变了），边界用例其实已经失效——
BAD2.CE 曾长期写着 image_size=0x40001，在上限 0x50000 下属于**合法值**。

本脚本把生成器输出到临时目录，与仓库内夹具逐字节比对：
不一致 = 夹具过期或被人手改过，直接失败，避免"门禁绿但没测到边界"。

用法: python3 tests/bad_ce_fixture_check.py
退出码: 0 一致；1 有漂移
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_DIR = os.path.join(HERE, "bad_ce")


def main():
    if not os.path.isdir(REPO_DIR):
        print("FAIL: 缺少夹具目录 %s" % REPO_DIR)
        return 1
    tmp = tempfile.mkdtemp(prefix="badce_")
    subprocess.run(
        [sys.executable, os.path.join(HERE, "craft_bad_ce.py"), tmp],
        check=True,
        stdout=subprocess.DEVNULL,
    )

    names = sorted(n for n in os.listdir(tmp) if n.endswith(".CE"))
    drift = []
    for n in names:
        gen = os.path.join(tmp, n)
        repo = os.path.join(REPO_DIR, n)
        if not os.path.exists(repo):
            drift.append((n, "仓库内缺失"))
            continue
        with open(gen, "rb") as fa, open(repo, "rb") as fb:
            a, b = fa.read(), fb.read()
        if a != b:
            why = "长度 %d vs %d" % (len(b), len(a))
            if len(a) == len(b):
                diff = [i for i in range(len(a)) if a[i] != b[i]]
                why = "内容不同，首个差异偏移 0x%X" % diff[0] if diff else "内容不同"
            drift.append((n, why))

    extra = sorted(
        n for n in os.listdir(REPO_DIR) if n.endswith(".CE") and n not in names
    )
    for n in extra:
        drift.append((n, "生成器不再产出（多余夹具）"))

    print("生成 %d 个夹具，仓库 %d 个" % (len(names), len(names) + len(extra)))
    if drift:
        print("FAIL: 夹具漂移 %d 处" % len(drift))
        for n, why in drift:
            print("  %-10s %s" % (n, why))
        print("\n修复: python3 tests/craft_bad_ce.py tests/bad_ce 后重新过 ce 门")
        return 1
    print("PASS: 全部夹具与生成器一致")
    return 0


if __name__ == "__main__":
    sys.exit(main())
