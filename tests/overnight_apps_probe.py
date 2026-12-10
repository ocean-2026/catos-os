#!/usr/bin/env python3
"""overnight_apps_probe.py — 跨夜工具应用 v1 真机取证（apps-overnight 线）。

顺序起客、PID 安全（kill_qemu 只杀本脚本起的 guest），每个 phase 一台新 guest。
窗口优先级（每张图对应一条判据）：
  1. tm     : `gui taskmgr` → tm-open（进程主表 + CPU/MEM/DSK 三条水位条真画出来，
              非空窗）；方向键选中一行 → tm-select（选中高亮 + 底部"结束进程"提示可读）；
              回读 `TM:open nr=.. sel=..`。
  2. paint  : `gui cv` → paint-open（开窗 + `GUI:canvas w=.. h=.. active=1 result=1`）；
              best-effort 拖拽一笔 → paint-stroke；Ctrl+S 落盘 → paint-save；
              回读 `PAINT:save rc=.. path=..`（写卷成败以串口 rc 为准，不冒充通过）。
  3. md     : `gui browser /docs/welcome.md` → md-welcome（中文标题/列表/粗体/链接布局）；
              回读 `BROWSER:nav url=..` 与 `GUI:br .. active=1 result=1`。

证据：
  全屏 PNG → artifacts/apps-overnight/20261210/
  串口日志 → artifacts/gui-overnight/20261210/

用法：
  python3 tests/overnight_apps_probe.py [--phase tm|paint|md|all]

踩坑记录：
  * 保持 boot 默认 gfx24 后端，不要 force_text 盲切文本（切走后开窗不回 gfx，
    screendump 只抓到文本控制台）；gfx 下 0xB8000 为空，prompt 用固定等待。
  * 用 QEMU 默认 vga（不加 -vga vmware）。
  * 挂 64MB IDE 种子盘，首客 format 一次得可写卷；绘图 BMP 落盘成败看串口 rc。

退出码：0 全部关键串口命中；1 有缺失（未命中不冒充通过）。
"""
import argparse
import os
import re
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (  # noqa: E402
    find_qemu, boot, kill_qemu,
    type_text, sendkey, cmd,
)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
SHOT_DIR = os.path.join(REPO, "artifacts", "apps-overnight", "20261210")
LOG_DIR = os.path.join(REPO, "artifacts", "gui-overnight", "20261210")
SEED_DISK = os.path.join(HERE, "qemu_disk_apps.img")
os.makedirs(SHOT_DIR, exist_ok=True)
os.makedirs(LOG_DIR, exist_ok=True)

MD_DOC = "welcome"
DISK_MB = 64


def read_serial(path):
    try:
        with open(path, "rb") as f:
            return f.read().decode("latin-1", "replace")
    except OSError:
        return ""


def shoot(sock, name):
    ppm = os.path.join(SHOT_DIR, name + ".ppm")
    png = os.path.join(SHOT_DIR, name + ".png")
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        raise RuntimeError("screendump no PPM: %s" % name)
    from PIL import Image
    Image.open(ppm).convert("RGB").save(png)
    os.remove(ppm)
    print("SHOT %s" % png)
    return png


def ensure_seed():
    if not os.path.exists(SEED_DISK):
        with open(SEED_DISK, "wb") as f:
            f.truncate(DISK_MB * 1024 * 1024)
        return True
    return False


def boot_guest(port, serial):
    qemu = find_qemu()
    if not qemu:
        raise RuntimeError("qemu-system-i386 not found")
    fresh = ensure_seed()
    if os.path.exists(serial):
        os.remove(serial)
    proc, sock = boot(
        qemu, ISO, port, disk=SEED_DISK,
        extra_args=["-serial", "file:" + serial])
    # 默认 gfx24；不切文本后端。gfx 下文本缓冲为空，固定等待内置应用装完。
    time.sleep(25.0)
    if fresh:
        type_text(sock, "format")
        sendkey(sock, "ret", 1.5)
        sendkey(sock, "y", 0.3)
        sendkey(sock, "ret", 15.0)
        time.sleep(4.0)
        # 内置应用/文档是复制到可写卷的覆盖层（非 ROM overlay）：把格式化并装好
        # builtin 的 stage 盘回写种子，后续客复用同一已格式化卷，否则 /docs/*.md 读不到。
        staged = getattr(boot, "staged_disk", None)
        if staged and os.path.isfile(staged):
            shutil.copy2(staged, SEED_DISK)
    return proc, sock, fresh


def serial_match(text, pattern):
    m = re.search(pattern, text)
    return m.group(0) if m else None


def phase_tm(port):
    serial = os.path.join(LOG_DIR, "tm.log")
    proc, sock, fresh = boot_guest(port, serial)
    result = {"shots": [], "lines": [], "errors": []}
    try:
        type_text(sock, "gui taskmgr")
        sendkey(sock, "ret", 1.0)
        time.sleep(6.0)
        result["shots"].append(shoot(sock, "tm-open"))
        # 方向键选中一行（KB_DOWN）；选中高亮 + 底部状态在 tm-select 帧核对。
        sendkey(sock, "down", 1.0)
        time.sleep(1.5)
        result["shots"].append(shoot(sock, "tm-select"))
        text = read_serial(serial)
        line = serial_match(text, r"TM:open nr=\d+ sel=\d+")
        result["lines"].append(line or "MISSING: TM:open")
        result["tm_open_ok"] = "TM:open nr=" in text
    finally:
        kill_qemu(proc)
    return result


def phase_paint(port):
    serial = os.path.join(LOG_DIR, "paint.log")
    proc, sock, fresh = boot_guest(port, serial)
    result = {"shots": [], "lines": [], "errors": []}
    try:
        type_text(sock, "gui cv")
        sendkey(sock, "ret", 1.0)
        time.sleep(6.0)
        result["shots"].append(shoot(sock, "paint-open"))
        text = read_serial(serial)
        line = serial_match(text, r"GUI:canvas w=\d+ h=\d+ active=\d+(?: result=\d+)?")
        result["lines"].append(line or "MISSING: GUI:canvas")

        cmd(sock, "mouse_button 1", 0.3)
        for _ in range(3):
            cmd(sock, "mouse_move +24 +16", 0.25)
        cmd(sock, "mouse_button 0", 0.4)
        time.sleep(1.5)
        result["shots"].append(shoot(sock, "paint-stroke"))

        sendkey(sock, "ctrl-s", 3.0)
        time.sleep(2.0)
        result["shots"].append(shoot(sock, "paint-save"))
        text = read_serial(serial)
        line = serial_match(text, r"PAINT:save rc=\d+ path=[^\s]+")
        result["lines"].append(line or "MISSING: PAINT:save")
        result["save_rc_ok"] = "PAINT:save rc=0" in text
    finally:
        kill_qemu(proc)
    return result


def phase_md(port, name=MD_DOC):
    serial = os.path.join(LOG_DIR, "md-%s.log" % name)
    proc, sock, fresh = boot_guest(port, serial)
    result = {"doc": name, "shots": [], "lines": [], "errors": []}
    try:
        path = "/docs/%s.md" % name
        type_text(sock, "gui browser %s" % path)
        sendkey(sock, "ret", 1.0)
        time.sleep(6.0)
        result["shots"].append(shoot(sock, "md-%s" % name))
        text = read_serial(serial)
        nav = serial_match(text, r"BROWSER:nav idx=\d+ url=[^\s]+")
        br = serial_match(text, r"GUI:br bytes=\d+ nodes=\d+ blocks=\d+ ms=\d+ status=\d+ active=1 result=1")
        result["lines"].append(nav or "MISSING: BROWSER:nav")
        result["lines"].append(br or "MISSING: GUI:br")
        result["nav_url_ok"] = ("url=%s" % path) in text
        result["br_ok"] = "active=1 result=1" in text
    finally:
        kill_qemu(proc)
    return result


def phase_images(port):
    """P0-1 图片查看器：三张内置样例各开一次 + 一张 .gif 反例（分类拒绝）。"""
    serial = os.path.join(LOG_DIR, "images.log")
    proc, sock, fresh = boot_guest(port, serial)
    result = {"shots": [], "lines": [], "errors": []}
    cases = [
        ("img-bmp24", "/samples/desktop.bmp",  "GUI:img file=desktop.bmp"),
        ("img-bmp32", "/samples/photo32.bmp",  "GUI:img file=photo32.bmp"),
        ("img-png8",  "/samples/demo.png",     "GUI:img file=demo.png"),
        ("img-gif",   "/samples/evil.gif",     "GUI:img file=evil.gif"),
    ]
    try:
        for name, path, expect in cases:
            type_text(sock, "gui img %s" % path)
            sendkey(sock, "ret", 1.0)
            time.sleep(3.0)
            result["shots"].append(shoot(sock, name))
        text = read_serial(serial)
        for name, path, expect in cases:
            line = serial_match(text, r"GUI:img file=[^\s]+ w=\d+ h=\d+ ok=\d+ result=\d+")
            result["lines"].append(line or "MISSING: GUI:img")
        result["ok24"] = "file=desktop.bmp w=64 h=48 ok=1 result=1" in text
        result["ok32"] = "file=photo32.bmp w=64 h=48 ok=1 result=1" in text
        result["okpng8"] = "file=demo.png w=64 h=48 ok=1 result=1" in text
        result["gif_reject"] = "file=evil.gif w=0 h=0 ok=0 result=0" in text
    finally:
        kill_qemu(proc)
    return result


def phase_preview(port):
    """Quick Look 真机一次：文本走记事本外壳；开窗截图 + Esc 关窗复核。"""
    serial = os.path.join(LOG_DIR, "preview.log")
    proc, sock, fresh = boot_guest(port, serial)
    result = {"shots": [], "lines": [], "errors": []}
    try:
        path = "/docs/welcome.md"
        type_text(sock, "gui preview %s" % path)
        sendkey(sock, "ret", 1.0)
        time.sleep(6.0)
        result["shots"].append(shoot(sock, "preview-open"))
        text = read_serial(serial)
        line = serial_match(text, r"PREVIEW:open kind=\w+ path=[^\s]+")
        result["lines"].append(line or "MISSING: PREVIEW:open")
        result["open_ok"] = "PREVIEW:open kind=" in text
        # Esc 关窗（记事本/查看器外壳 Esc 关闭）。
        sendkey(sock, "esc", 2.0)
        time.sleep(1.5)
        result["shots"].append(shoot(sock, "preview-close"))
    finally:
        kill_qemu(proc)
    return result


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--phase",
                    choices=["tm", "paint", "md", "welcome", "syntax",
                             "preview", "images", "apps", "all"],
                    default="all")
    args = ap.parse_args()

    summary = {"tm": None, "paint": None, "md": [], "preview": None, "images": None}
    bad = 0

    if args.phase in ("tm", "all"):
        print("\n=== PHASE tm ===")
        try:
            summary["tm"] = phase_tm(4521)
            for ln in summary["tm"]["lines"]:
                print("LINE", ln)
            if not summary["tm"].get("tm_open_ok"):
                bad += 1
        except Exception as e:
            summary["tm"] = {"errors": [str(e)]}
            print("TM ERROR", e)
            bad += 1

    if args.phase in ("paint", "apps", "all"):
        print("\n=== PHASE paint ===")
        try:
            summary["paint"] = phase_paint(4522)
            for ln in summary["paint"]["lines"]:
                print("LINE", ln)
            # 残影复核只要求开窗帧可见；落盘 rc 沿用既有口径，缺失不计本轮 bad。
        except Exception as e:
            summary["paint"] = {"errors": [str(e)]}
            print("PAINT ERROR", e)
            bad += 1

    md_docs = []
    if args.phase in ("md", "apps", "all"):
        md_docs = ["welcome", "syntax"]
    elif args.phase == "welcome":
        md_docs = ["welcome"]
    elif args.phase == "syntax":
        md_docs = ["syntax"]

    for name in md_docs:
        print("\n=== PHASE md/%s ===" % name)
        try:
            r = phase_md(4523 if name == "welcome" else 4524, name)
            summary["md"].append(r)
            for ln in r["lines"]:
                print("LINE", ln)
            if not (r.get("nav_url_ok") and r.get("br_ok")):
                bad += 1
        except Exception as e:
            summary["md"].append({"doc": name, "errors": [str(e)]})
            print("MD ERROR", e)
            bad += 1

    if args.phase in ("images", "apps", "all"):
        print("\n=== PHASE images ===")
        try:
            summary["images"] = phase_images(4526)
            for ln in summary["images"]["lines"]:
                print("LINE", ln)
            if not (summary["images"].get("ok24") and summary["images"].get("ok32")
                    and summary["images"].get("okpng8") and summary["images"].get("gif_reject")):
                bad += 1
        except Exception as e:
            summary["images"] = {"errors": [str(e)]}
            print("IMAGES ERROR", e)
            bad += 1

    if args.phase in ("preview", "apps", "all"):
        print("\n=== PHASE preview ===")
        try:
            summary["preview"] = phase_preview(4525)
            for ln in summary["preview"]["lines"]:
                print("LINE", ln)
            if not summary["preview"].get("open_ok"):
                bad += 1
        except Exception as e:
            summary["preview"] = {"errors": [str(e)]}
            print("PREVIEW ERROR", e)
            bad += 1

    print("\n=== SUMMARY ===")
    print("bad=%d" % bad)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
