#!/usr/bin/env python3
"""gui_sweep_driver.py -- CatOS 块化 GUI「每窗一图」取样驱动（只读取证，不改源码）。

复用 tests/qemu_driver.py 的 boot/kill_qemu/reach_text_shell/force_text/type_text/sendkey/cmd，
QEMU 以 -vga vmware 起（只有 vmware 把 VBE24 LFB 暴露给 monitor screendump），
挂 tests/fixture_disk/installed.img（已带 /etc/install.ok，installed-shell 分支，不重放向导）。

用法：
    python3 gui_sweep_driver.py term files browser ...
    不传参数则跑全部窗口。

产物（落在脚本所在目录）：
    <name>.png            全屏帧
    <name>.md             一行式机读证据
    serial/<name>.log     本次 boot 串口全文
    results.json         汇总机读结果（供 INDEX.md 合并）
"""
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = "/home/user/work/wt-shell-1212b"
sys.path.insert(0, os.path.join(REPO, "tests"))

from qemu_driver import (  # noqa: E402
    find_qemu, boot, kill_qemu, force_text, reach_text_shell,
    type_text, sendkey, cmd,
)
from PIL import Image, ImageStat  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
DISK = os.path.join(REPO, "tests", "fixture_disk", "installed.img")
PORT = 4491
SERIAL_DIR = os.path.join(HERE, "serial")
os.makedirs(SERIAL_DIR, exist_ok=True)

# 窗口清单（枚举依据见 INDEX.md「枚举追溯」）：
#   name        : 窗口英文名（= PNG 文件名）
#   kind        : 分类与源码行
#   cmd         : 可原样复制到串口复现的入口命令
#   evidence    : 开窗成功的串口原文正则（最后一条命中）
#   post_keys   : 开窗后补充按键（calc 求值出 CALC:result=）
#   settle      : 开窗后静置秒数
WINDOWS = [
    {
        "name": "term", "kind": "注册类 INST_KIND_TERM (registry.c:175)",
        "cmd": "gui shot-term",
        "evidence": r"TERM:open idx=\d+.*",
        "evidence_fallback": [],
        "evidence_note": "开窗打点 TERM:open（term.c:503）",
        "post_keys": None, "settle": 6.0,
    },
    {
        "name": "files", "kind": "注册类 INST_KIND_FM (registry.c:176)",
        "cmd": "gui files",
        "evidence": r"FM:view .*items=\d+ sel=\d+",
        "evidence_fallback": [],
        "evidence_note": "开窗打点 FM:view（filemgr.c:473）",
        "post_keys": None, "settle": 6.0,
    },
    {
        "name": "browser", "kind": "注册类 INST_KIND_BR (registry.c:177)",
        "cmd": "gui browser",
        "evidence": r"BROWSER:open idx=\d+",
        "evidence_fallback": [r"GUI:br bytes=\d+ nodes=\d+ blocks=\d+ ms=\d+ status=\d+ active=1 result=1"],
        "evidence_note": "开窗打点 BROWSER:open idx（browser.c:1865 一带）",
        "post_keys": None, "settle": 6.0,
    },
    {
        "name": "notepad", "kind": "注册类 INST_KIND_NP (registry.c:178)",
        "cmd": "gui notepad",
        "evidence": r"NP:full len=\d+",
        # FOCUS:kind=notepad 仅在点击窗口时触发（notepad.c:390-393），开窗路径不打；
        # 退而取标题条构建打点 TBAR:dots（chrome.c 任务栏/标题条），帧内状态栏复核。
        "evidence_fallback": [r"TBAR:dots root=\d+ bar=\d+ close=\d+ min=\d+ full=\d+"],
        "evidence_note": "开窗路径无专用 FOCUS 打点（点击才触发）；证据为标题条 TBAR:dots，帧内状态栏 /notes.txt 复核",
        "post_keys": None, "settle": 5.0,
    },
    {
        "name": "image", "kind": "注册类 INST_KIND_IM (registry.c:179, 注册名 image, CLI 词 images)",
        "cmd": "gui images /samples/desktop.bmp",
        "evidence": r"GUI:img file=\S+.*",
        "evidence_fallback": [r"TBAR:dots bar=\d+ close=\d+ min=\d+ full=\d+"],
        "evidence_note": "开窗路径无专用 FOCUS 打点（点击才触发，images.c:370-373）；证据为标题条 TBAR:dots，帧内状态栏 desktop.bmp 64x48 复核",
        "post_keys": None, "settle": 6.0,
    },
    {
        "name": "settings", "kind": "注册类 INST_KIND_SET (registry.c:180)",
        "cmd": "gui shot-settings",
        "evidence": r"GUI:settings-rows root \d+,\d+,\d+,\d+.*",
        "evidence_fallback": [],
        "evidence_note": "开窗打点 GUI:settings-rows（chrome.c:7607）",
        "post_keys": None, "settle": 5.0,
    },
    {
        "name": "taskmgr", "kind": "注册类 INST_KIND_TM (registry.c:181)",
        "cmd": "gui taskmgr",
        "evidence": r"TM:open nr=\d+ sel=\d+",
        "evidence_fallback": [],
        "evidence_note": "开窗打点 TM:open（taskmgr.c:373）",
        "post_keys": None, "settle": 5.0,
    },
    {
        "name": "canvas", "kind": "非注册内置页 APP_CANVAS (chrome.c:7311, 7402, 7515)",
        "cmd": "gui canvas",
        "evidence": r"FOCUS:kind=canvas idx=0",
        "evidence_fallback": [r"TBAR:dots.*"],
        "evidence_note": "FOCUS:kind=canvas 仅点击触发（canvas.c:633-638）；无命中时退标题条 TBAR:dots 复核",
        "post_keys": None, "settle": 5.0,
    },
    {
        "name": "calc", "kind": "非注册内置页 APP_CALC (chrome.c:7311, 7409, 7599)",
        "cmd": "gui calc",
        "evidence": r"CALC:result=.*",
        # 23 + 4 = 27；Enter 求值出 CALC:result=
        "post_keys": ["2", "3", "shift-equal", "4", "ret"],
        "settle": 4.0,
        "evidence_fallback": [],
        "evidence_note": "开窗后按键 23+4= 求值，打点 CALC:result=（calc.c:193）",
    },
    {
        "name": "preview", "kind": "非注册内置页 APP_PREVIEW (chrome.c:7311, 7408, 7600)",
        "cmd": "gui preview /docs/welcome.md",
        "evidence": r"PREVIEW:open kind=\w+ path=\S+",
        "evidence_fallback": [],
        "evidence_note": "开窗打点 PREVIEW:open（preview.c:47）",
        "post_keys": None, "settle": 6.0,
    },
    {
        "name": "instwiz", "kind": "非注册内置页 APP_INSTWIZ (chrome.c:7311, 7407, 7597)",
        "cmd": "gui installwiz",
        "evidence": r"IB:ui-open",
        "evidence_fallback": [],
        "evidence_note": "开窗打点 IB:ui-open（instwiz.c:423）",
        "post_keys": None, "settle": 6.0,
    },
    {
        "name": "blkgen", "kind": "非注册内置页 APP_BLKGEN=99 (chrome.c:7312, 7410, 7601)",
        "cmd": "gui shot-blkgen",
        "evidence": r"BLKGEN id=\d+ x=\d+ y=\d+ w=\d+ h=\d+",
        "evidence_fallback": [],
        "evidence_note": "开窗打点 BLKGEN id=（blkgen.c:243）",
        "post_keys": None, "settle": 6.0,
    },
]

# 注意：串口里的 "PF:" 前缀是内核自带的 #PF 探针命名空间（PF:BE/PF:BTA/PF:MC2），
# 每次 boot 都有，不是崩溃；真正的致命标记只保留下面这些。
ERR_MARKERS = ["panic", "triple", "GPF", "general protection", "IB:desktop-fail"]


def read_serial(path):
    try:
        with open(path, "rb") as f:
            return f.read().decode("latin-1", "replace")
    except OSError:
        return ""


def last_match(text, pattern):
    rx = re.compile(pattern)
    hit = None
    for line in text.splitlines():
        if rx.search(line):
            hit = line.strip()
    return hit


def pixel_stats(png):
    im = Image.open(png).convert("RGB")
    w, h = im.size
    colors = im.getcolors(maxcolors=1 << 20)
    n_colors = len(colors) if colors else 1 << 20
    stat = ImageStat.Stat(im)
    mean = tuple(round(x, 1) for x in stat.mean)
    stddev = tuple(round(x, 2) for x in stat.stddev)
    max_std = max(stddev)
    # 全黑 / 全同色判据：唯一色数 < 4 或三通道标准差都 < 2
    flat = n_colors < 4 or max_std < 2.0
    return {"w": w, "h": h, "unique_colors": n_colors,
            "mean_rgb": list(mean), "stddev_rgb": list(stddev),
            "max_stddev": max_std, "flat": flat}


def sample_one(cfg):
    name = cfg["name"]
    serial = os.path.join(SERIAL_DIR, name + ".log")
    if os.path.exists(serial):
        os.remove(serial)
    ppm = os.path.join("/tmp", "gui-sweep-%s.ppm" % name)
    png = os.path.join(HERE, name + ".png")
    if os.path.exists(ppm):
        os.remove(ppm)
    if os.path.exists(png):
        os.remove(png)

    res = {"name": name, "kind": cfg["kind"], "cmd": cfg["cmd"],
           "ok": False, "resolution": "", "evidence": "", "evidence_source": "none",
           "evidence_note": cfg.get("evidence_note", ""),
           "ppm": "", "png": os.path.basename(png), "pixel": None,
           "anomaly": "", "boot_error": ""}

    qemu = find_qemu()
    if not qemu:
        res["anomaly"] = "QEMU 二进制未找到"
        return res

    proc = None
    t0 = time.time()
    try:
        proc, sock = boot(
            qemu, ISO, PORT, disk=DISK,
            extra_args=["-smp", "1", "-cpu", "qemu32",
                        "-vga", "vmware", "-serial", "file:" + serial],
        )
        if not reach_text_shell(sock, serial_path=serial, timeout=90.0):
            res["boot_error"] = "文本 shell 提示符未出现（reach_text_shell 超时）"
            return res
        force_text(sock)
        type_text(sock, cfg["cmd"])
        sendkey(sock, "ret", 1.0)
        time.sleep(cfg["settle"])
        if cfg["post_keys"]:
            for k in cfg["post_keys"]:
                sendkey(sock, k, 0.3)
            time.sleep(2.0)

        if os.path.exists(ppm):
            os.remove(ppm)
        cmd(sock, "screendump %s" % ppm, 1.0)
        deadline = time.time() + 10.0
        while time.time() < deadline:
            if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
                break
            time.sleep(0.3)
        if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
            res["boot_error"] = "screendump 未产出 PPM"
            return res

        Image.open(ppm).convert("RGB").save(png)
        os.remove(ppm)
        res["ppm"] = os.path.basename(ppm)
        res["pixel"] = pixel_stats(png)

        text = read_serial(serial)
        ev = last_match(text, cfg["evidence"])
        ev_source = "primary"
        if not ev:
            for fb in cfg.get("evidence_fallback", []):
                ev = last_match(text, fb)
                if ev:
                    ev_source = "fallback"
                    break
        res["evidence"] = ev or ""
        res["evidence_source"] = ev_source if ev else "none"
        gfx = last_match(text, r"GFX:mode=\d+x\d+x\d+ src=\S+")
        res["resolution"] = gfx or ""
        if res["pixel"]:
            res["resolution"] = "%dx%d" % (res["pixel"]["w"], res["pixel"]["h"])
            if gfx:
                res["resolution"] += "（串口 " + gfx + "）"

        if not res["evidence"]:
            res["anomaly"] = "串口未命中开窗证据行（" + cfg["evidence"] + "）"
        elif res["pixel"] and res["pixel"]["flat"]:
            res["anomaly"] = "帧近乎全黑/全同色（unique_colors=%d max_stddev=%.2f）" % (
                res["pixel"]["unique_colors"], res["pixel"]["max_stddev"])
        errs = [m for m in ERR_MARKERS if m in text]
        if errs and not res["anomaly"]:
            res["anomaly"] = "串口出现异常标记: " + ",".join(sorted(set(errs)))
        res["ok"] = bool(res["evidence"]) and not res["anomaly"]
    except Exception as e:
        res["boot_error"] = "%s: %s" % (type(e).__name__, e)
    finally:
        try:
            sendkey(sock, "esc", 1.0)  # 退出 gui_idle_loop 回到文本 shell
            time.sleep(1.0)
        except Exception:
            pass
        if proc is not None:
            kill_qemu(proc)
        res["elapsed_s"] = round(time.time() - t0, 1)
    return res


def main():
    wanted = [a for a in sys.argv[1:] if not a.startswith("-")]
    cfgs = [c for c in WINDOWS if not wanted or c["name"] in wanted]
    results = []
    for cfg in cfgs:
        print("== sampling %s ==" % cfg["name"], flush=True)
        r = sample_one(cfg)
        print(json.dumps(r, ensure_ascii=False), flush=True)
        results.append(r)

    out = os.path.join(HERE, "results.json")
    existing = {}
    if os.path.exists(out):
        try:
            existing = {x["name"]: x for x in json.load(open(out))}
        except Exception:
            existing = {}
    for r in results:
        existing[r["name"]] = r
    json.dump(list(existing.values()), open(out, "w"),
              ensure_ascii=False, indent=2)


if __name__ == "__main__":
    main()
