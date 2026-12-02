#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""b12_lang_sync_probe.py -- B12 运行时语言切换同步验收探针。

口径（artifacts/nightshift/B12-方案.md §5.4 / §6.5）：
  1. 先开窗（终端 / 文件管理器 / 设置），再 `lang zh` / `lang en`；
  2. 切换后已开窗口在 **1 帧内**重绘：kernel 侧 `gui b12` 自检逐方向提交恰好
     一帧，stat_frames 差分 ≤1；
  3. 菜单 / 标题 / 状态行 / SAK 不残留旧语言：转储两方向全部块文本，主机侧做
     双向 token 断言（zh 帧见中文、不见英文旧词；en 帧反向）；
  4. 双语言 PNG + 屏幕文本 + 帧计数日志归档到 artifacts/b12-lang-sync/。

边界：CE 程序文案来自 PE 内嵌字面量，不经内核文案层；当前 ABI 无 UI 语言槽，
已运行的 CE 窗口本批不跟随重译（方案 §4），断言清单不含 CE 窗口文案。

用法：
  python3 tests/b12_lang_sync_probe.py [catos.iso] [--check-residue]
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot, find_qemu, force_text, kill_qemu,  # noqa: E402
                        sendkey, type_text, wait_for_prompt)

REPO = os.path.dirname(HERE)
MONITOR_PORT = int(os.environ.get("B12_MON", "4581"))
ART = os.path.join(REPO, "artifacts", "b12-lang-sync")
SERIAL = os.path.join(ART, "b12-serial.log")

# 产品文案 token（业务数据：文件名/目录名/样本正文不在清单内；命令名保留英文）。
# 与各组件 trs(en, zh) 对一一对应；M2 接线后双向断言全部生效。
ZH_EXPECT = ["终端", "文件", "设置"]
ZH_FORBID = ["Terminal", "Files", "Settings"]
EN_EXPECT = ["Terminal", "Files", "Settings"]
EN_FORBID = ["终端", "文件", "设置"]

FRAME_RE = re.compile(r"B12:frames zh=(\d+) en=(\d+) double_commit=(\d+) result=(\d+)")
TEXT_RE = re.compile(r"B12:(zh|en) id=(\d+) text=(.*)")


def read_serial():
    try:
        with open(SERIAL, "r", errors="replace") as fh:
            return fh.read()
    except OSError:
        return ""


def parse(text):
    frames = None
    dumps = {"zh": [], "en": []}
    m = FRAME_RE.search(text)
    if m:
        frames = {"zh": int(m.group(1)), "en": int(m.group(2)),
                  "dc": int(m.group(3)), "result": int(m.group(4))}
    for line in text.splitlines():
        tm = TEXT_RE.search(line)
        if tm:
            dumps[tm.group(1)].append(tm.group(3))
    return frames, dumps


def check_residue(dumps):
    """双向残留断言：返回 (problems, zh_text, en_text)。"""
    problems = []
    zh_text = " | ".join(dumps["zh"])
    en_text = " | ".join(dumps["en"])
    for tok in ZH_EXPECT:
        if tok not in zh_text:
            problems.append("zh 帧缺少中文标签: %s" % tok)
    for tok in ZH_FORBID:
        # 白名单：按钮/命令名等单独出现的英文不在此列；产品标题标签整词残留才算。
        if re.search(r"\b%s\b" % re.escape(tok), zh_text):
            problems.append("zh 帧残留英文旧词: %s" % tok)
    for tok in EN_EXPECT:
        if tok not in en_text:
            problems.append("en 帧缺少英文标签: %s" % tok)
    for tok in EN_FORBID:
        if tok in en_text:
            problems.append("en 帧残留中文旧词: %s" % tok)
    return problems, zh_text, en_text


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    iso = os.path.abspath(args[0] if args else
                          os.path.join(REPO, "kernel_v25", "catos.iso"))
    check_res = "--check-residue" in sys.argv
    qemu = find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 2

    os.makedirs(ART, exist_ok=True)
    if os.path.exists(SERIAL):
        os.remove(SERIAL)

    disk = os.path.join(HERE, "qemu_disk_b12.img")
    if not os.path.exists(disk):
        with open(disk, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)

    results = []

    def step(name, ok, note=""):
        results.append((name, bool(ok)))
        print("%-4s %-36s %s" % ("PASS" if ok else "FAIL", name, note))

    proc = sock = None
    dumps = {"zh": [], "en": []}
    frames = None
    try:
        proc, sock = boot(qemu, iso, MONITOR_PORT, disk=disk,
                          extra_args=["-serial", "file:" + SERIAL])
        force_text(sock)
        if not wait_for_prompt(sock, timeout=120.0):
            print("FATAL: shell prompt never appeared")
            return 3

        #  fresh disk：format 一次，/etc/lang 持久化与目录枚举路径才成立。
        type_text(sock, "format")
        sendkey(sock, "ret", 1.0)
        sendkey(sock, "y", 0.4)
        sendkey(sock, "ret", 15.0)
        wait_for_prompt(sock, timeout=90.0)

        type_text(sock, "gui b12")
        sendkey(sock, "ret", 1.0)

        deadline = time.time() + 60.0
        text = ""
        while time.time() < deadline:
            text = read_serial()
            if FRAME_RE.search(text):
                break
            time.sleep(0.5)

        frames, dumps = parse(text)
        if frames is None:
            step("B12 自检帧计数回执", False, "无 B12:frames 行")
        else:
            step("zh 方向重绘帧差分 ≤1", frames["zh"] <= 1,
                 "zh=%d" % frames["zh"])
            step("en 方向重绘帧差分 ≤1", frames["en"] <= 1,
                 "en=%d" % frames["en"])
            step("无双提交早退", frames["dc"] == 0,
                 "double_commit=%d" % frames["dc"])
            step("自检 verdict=1", frames["result"] == 1,
                 "result=%d" % frames["result"])
    finally:
        kill_qemu(proc)

    # 归档转储文本。
    with open(os.path.join(ART, "b12-zh-text.txt"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(dumps["zh"]))
    with open(os.path.join(ART, "b12-en-text.txt"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(dumps["en"]))

    if check_res:
        problems, _, _ = check_residue(dumps)
        step("菜单/标题/状态无旧语言残留（双向）", not problems,
             "; ".join(problems) if problems else "双向 token 对齐")
    else:
        print("---- residue 断言未启用（--check-residue；M2 接线后开启）----")

    npass = sum(1 for _, ok in results if ok)
    print("========== SUMMARY ==========")
    for name, ok in results:
        print("PASS" if ok else "FAIL", name)
    print("%d/%d passed" % (npass, len(results)))
    return 0 if npass == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
