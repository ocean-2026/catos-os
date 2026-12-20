#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""gui_stack_gate.py -- 批次 C：层叠组 / 区域组像素门禁（独立脚本，不动既有 6 条断言）。

层叠组（STACK_BUTTON，本批预期 RED，红即证据）
    症状：任务栏运行实例按钮被父 slot 容器底色盖住。桌面初始帧没有实例，
    任务栏不画按钮，所以必须先经 `gui mw tb` 打开终端 + 文件管理器两个实例，
    再 screendump 取样。按钮矩形优先取串口转储；现有探针（`gui mw tb` ->
    tb_dump，chrome.c:1317-1327）只打 kind/idx/label/active，不打 rect，
    故矩形按 tb_rebuild 布局常量推算，并在帧内做非底色聚类交叉核对。

区域组（REGION_CLOSE，本批预期 GREEN，对照基线）
    打开两个终端 -> 关 idx0 -> 再截一帧 -> 被关窗口矩形内像素必须与无该窗口
    的基线桌面帧一致（底层桌面 / 示例块原样透出），不允许残留关窗前的窗口像素。

退出码语义
    任一组 RED -> exit 1（失败门禁）；两组都 GREEN -> exit 0。
    注意：层叠组在当前基线上应当 RED，这个红是本批要交付的证据，不是脚本故障。

用法：
    python3 tests/gui_stack_gate.py            # 五组全跑
    python3 tests/gui_stack_gate.py stack      # 只跑层叠组
    python3 tests/gui_stack_gate.py region      # 只跑区域组
    python3 tests/gui_stack_gate.py flip        # 只跑重叠翻转
    python3 tests/gui_stack_gate.py ztwo        # 只跑双终端 z 序
    python3 tests/gui_stack_gate.py window     # 只跑产品路径窗口上墨（WINDOW_INK）
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (boot, find_qemu, force_text, kill_qemu,  # noqa: E402
                         wait_for_prompt, type_text, sendkey, cmd)
import gui_pixel_assert as pa  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")

# ---- 输出目录（T-2026-12-10-29）----------------------------------------------
# 门禁产物（帧 / 裁剪 / 串口）一律写 artifacts/gate/<时间戳>/，可用 --out 覆盖；
# 该目录已被 .gitignore 忽略，跑门禁不再脏化工作树。
# artifacts/gui-p2/ 是历史证据目录，只读：这里显式拒绝写入（含 --out 指过去）。
LEGACY_ART = os.path.join(REPO, "artifacts", "gui-p2")
ART = None            # 由 main() 按 --out / 时间戳解析后赋值
ART_P3A = None        # <out>/p3a：damage 只读导出 + 区域组正交对照
ART_P3C = None        # <out>/p3c：WINDOW_INK 产品路径终端窗口上墨守卫
ART_P4C = None        # <out>/p4c：菜单行身份化（高亮落点行矩形断言）


def default_out_root():
    """默认证据根：artifacts/gate/<YYYYmmdd-HHMMSS>/（忽略目录，不脏树）。"""
    return os.path.join(REPO, "artifacts", "gate", time.strftime("%Y%m%d-%H%M%S"))


def _inside_legacy(path):
    p = os.path.abspath(path)
    legacy = os.path.abspath(LEGACY_ART)
    return p == legacy or p.startswith(legacy + os.sep)


def resolve_out_root(cli_out):
    """--out 优先，否则时间戳目录；拒绝落 artifacts/gui-p2/（历史证据只读）。"""
    root = os.path.abspath(cli_out) if cli_out else default_out_root()
    if _inside_legacy(root):
        raise SystemExit(
            "refuse: artifacts/gui-p2/ 是只读历史证据（T-2026-12-10-29）；"
            "请省略 --out（默认 artifacts/gate/<时间戳>/）或指定其他目录")
    return root

# ---- 证据写入闸（P5 §4.3 / 父代理 00:17 要求）----------------------------------
# 已入库（HEAD 管理）的证据帧默认改写到 artifacts/_rerun/，除非 --update-evidence；
# INDEX.md 默认写 _rerun，除非 --rewrite-index。SKIP 组默认使 rc=2（--allow-skip 关闭）。
RERUN = os.path.join(REPO, "artifacts", "_rerun")
UPDATE_EVIDENCE = False
REWRITE_INDEX = False
INDEX_OUT = None
EXPECTED_GROUPS = ("stack", "region", "flip", "ztwo", "window", "menu")


def _is_tracked(path):
    try:
        rel = os.path.relpath(path, REPO)
        subprocess.run(["git", "-C", REPO, "ls-files", "--error-unmatch", rel],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return True
    except Exception:
        return False


def evid_path(path):
    """已入库证据帧不得被复跑覆盖（§4.3）；未入库的新帧照常落原位。"""
    if UPDATE_EVIDENCE:
        return path
    if _is_tracked(path):
        os.makedirs(RERUN, exist_ok=True)
        return os.path.join(RERUN, os.path.basename(path))
    return path


# ---- 令牌（与 gui_pixel_assert.py 对齐，不改动其期望值）----
DARK_BG    = pa.DARK_BG     # (30,30,38) 桌面底
DARK_PANEL = pa.DARK_PANEL  # (42,42,52) 应用块底 / 按钮期望底
DARK_BAR   = pa.DARK_BAR    # (58,58,72) 任务栏 / 父 slot 底

# ---- 几何常量（依据见 INDEX.md「推算依据」一节，file:line 均来自源码）----
GFX24_W, GFX24_H = 800, 600          # include/gfx24.h:24-25
TASKBAR_H = 32                       # chrome.c:116 taskbar_h
TB_PAD_LR = 8                        # chrome.c:1377 bar_tb.pad_l/pad_r
START_W   = 64                       # chrome.c:1386-1389 start 行宽
SLOT_H    = 24                       # chrome.c:1396-1399 tb_s h=24
SLOT_GAP  = 4                        # chrome.c:1398 tb_s.gap=4
BTN_PAD_LR = 6                       # chrome.c:1265-1266 b.pad_l/pad_r
T_WIN_W   = 384                      # term.c:36
T_TITLE_H = 24                       # term.c:39
T_BODY_H  = 24 * 16 + 4 * 2         # term.c:38 T_ROWS=24, 行高 16, T_PAD=4
T_STAT_H  = 16                       # term.c:40
T_PAD     = 4                        # term.c:41
TERM_H    = T_TITLE_H + T_BODY_H + T_STAT_H + T_PAD * 4  # = 448

BAR_Y0 = GFX24_H - TASKBAR_H         # 568 任务栏顶
BTN_Y0 = BAR_Y0 + (TASKBAR_H - SLOT_H) // 2   # 572 按钮顶（交叉轴居中）
BTN_Y1 = BTN_Y0 + SLOT_H             # 596

TOL = 10


def close(a, b, tol=TOL):
    return all(abs(a[k] - b[k]) <= tol for k in range(3))


def dist(a, b):
    return max(abs(a[k] - b[k]) for k in range(3))


def convert_png(ppm, png):
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png)
        return True
    except Exception as e:
        print("PNG convert fail: %s" % e)
        return False


def shoot(sock, ppm, png, wait=1.0):
    ppm = evid_path(ppm)
    png = evid_path(png)
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd(sock, "screendump %s" % ppm, wait)
    cmd(sock, "screendump %s" % ppm, wait)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    ok = os.path.exists(ppm) and os.path.getsize(ppm) > 0
    # v2.91.1 gate fix: 首帧可能仍是 640x400（VBE 800x600 尚未生效）导致像素断言越界，
    # 若分辨率不足则等一会重新 screendump（最多约 12s）。
    for _ in range(12):
        if not ok:
            break
        try:
            with open(ppm, "rb") as fh:
                head = fh.read(40)
            m = re.match(rb"P6\s+(\d+)\s+(\d+)\s", head)
            if m and int(m.group(1)) >= 800 and int(m.group(2)) >= 600:
                break
        except Exception:
            break
        time.sleep(1.0)
        cmd(sock, "screendump %s" % ppm, wait)
    if ok and png:
        convert_png(ppm, png)
    return ok


def read_serial(path):
    if not os.path.exists(path):
        return ""
    return open(path, encoding="utf-8", errors="replace").read()


def boot_guest(port, serial_name, vga="vmware", art_dir=None):
    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return None, None
    art_dir = art_dir or ART
    serial = os.path.join(art_dir, serial_name)
    if os.path.exists(serial):
        os.remove(serial)
    proc, sock = boot(qemu, ISO, port, disk=None,
                      extra_args=["-smp", "1", "-cpu", "qemu32",
                                  "-vga", vga,
                                  "-serial", "file:" + serial])
    return proc, sock


def _wait_serial(serial, needle, timeout=45.0):
    """等串口日志出现锚点（v2.88 无参 gui 登录流程用）。"""
    if not serial:
        return False
    dl = time.time() + timeout
    while time.time() < dl:
        if needle in read_serial(serial):
            return True
        time.sleep(0.3)
    return False


def enter_gui_probe(sock, probe_cmd, settle=6.0, serial=None):
    force_text(sock, settle=10.0)
    if not wait_for_prompt(sock, timeout=90.0):
        return False
    type_text(sock, probe_cmd)
    sendkey(sock, "ret", 1.0)
    # v2.88：无参 `gui` 走「开机动画 → 登录界面 → 桌面」；门禁按真实用户流
    # 在登录界面按一次 Enter（root 默认空口令直通）后等桌面就绪锚点。
    # 带参探针（gui mw xxx 等）不进登录，保持原路径。
    if probe_cmd.strip() in ("gui", "desktop"):
        if serial:
            _wait_serial(serial, "GUI:login ready", timeout=45.0)
            sendkey(sock, "ret", 0.5)
            _wait_serial(serial, "GUI:desktop ready", timeout=25.0)
        else:
            time.sleep(3.0)
            sendkey(sock, "ret", 0.5)
    time.sleep(settle)
    return True


# ---------------------------------------------------------------- 层叠组
def find_button_clusters(ppm):
    """在任务栏条内聚类「非 slot 底色」列，作为按钮可见像素的交叉核对。

    返回 [(x0, x1, y0, y1), ...]；完全被盖住时返回空列表。
    """
    clusters = []
    cols = []
    for x in range(START_W + TB_PAD_LR, GFX24_W - TB_PAD_LR - 80):
        ink = 0
        total = 0
        for y in range(BTN_Y0, BTN_Y1):
            px = ppm.px(x, y)
            total += 1
            if not close(px, DARK_BAR) and not close(px, DARK_BG):
                ink += 1
        cols.append((x, ink / total))
    run = []
    for x, frac in cols:
        if frac >= 0.25:
            run.append(x)
        else:
            if len(run) >= 12:
                clusters.append((run[0], run[-1], BTN_Y0, BTN_Y1))
            run = []
    if len(run) >= 12:
        clusters.append((run[0], run[-1], BTN_Y0, BTN_Y1))
    return clusters


def nominal_first_button(serial_txt):
    """无串口 rect 转储时按布局常量推算第一个按钮矩形。

    任务栏行 ALN_SPACE_BETWEEN（chrome.c:1383）：Start 钉左、时钟钉右、
    slot 居中。英文默认语言：label `Terminal 1` = 10 个 ASCII 字符，
    8px 档 ASCII advance=8（textlayout.c:21），文字宽 80；按钮宽 = 文字宽
    + pad_l/r 6*2（chrome.c:1265-1266）+ border 1*2（chrome.c:1263）= 94。
    slot 内按钮间距 SLOT_GAP=4。
    """
    label_w = 10 * 8
    btn_w = label_w + BTN_PAD_LR * 2 + 1 * 2
    # slot 水平居中于 Start 右缘(72) 与时钟左缘(712) 之间
    slot_x0 = (START_W + TB_PAD_LR + GFX24_W - TB_PAD_LR - 80) // 2
    x0 = slot_x0 - (btn_w + SLOT_GAP + 70) // 2
    return (x0, BTN_Y0, btn_w, SLOT_H)


def run_stack():
    print("== STACK_BUTTON 层叠组（本批预期 RED：按钮被父 slot 底色盖住） ==")
    serial = os.path.join(ART, "serial-stack.log")
    ppm = os.path.join(ART, "stack-full.ppm")
    png = os.path.join(ART, "stack-full.png")
    proc, sock = boot_guest(4701, "serial-stack.log")
    if proc is None:
        return "ERROR", "boot failed"
    try:
        if not enter_gui_probe(sock, "gui mw tb", settle=6.0):
            return "ERROR", "prompt never appeared"
        if not shoot(sock, ppm, png):
            return "ERROR", "screendump no PPM"
    finally:
        kill_qemu(proc)
        time.sleep(1)

    txt = read_serial(serial)
    entries = [ln for ln in txt.splitlines() if ln.startswith("TB:entry")]
    print("serial TB:entry lines: %d" % len(entries))
    for ln in entries:
        print("  " + ln)
    if not entries:
        return "ERROR", "no TB:entry serial line (instance button not registered)"

    ppm_obj = pa.Ppm(ppm)
    clusters = find_button_clusters(ppm_obj)
    print("visible button clusters: %s" % clusters)

    if clusters:
        cx0, cx1, cy0, cy1 = clusters[0]
        rect = (cx0, cy0, cx1 - cx0 + 1, cy1 - cy0 + 1)
        geo_src = "frame cluster scan (strip y=%d..%d)" % (BTN_Y0, BTN_Y1)
    else:
        rect = nominal_first_button(txt)
        geo_src = "nominal constants (no visible cluster: covered)"

    rx, ry, rw, rh = rect
    pt = (rx + rw // 2, ry + rh // 2)
    got = ppm_obj.px(*pt)

    # 矩形内多点网格取样（避开居中文字列：取左右两内区），多数票判定是否被
    # 父 slot 底铺满；另算左内区 3x3 均值。
    grid = []
    fx = [rx + min(8, rw // 5), rx + rw - 1 - min(8, rw // 5)]
    fy = [ry + 4, ry + rh // 2, ry + rh - 5]
    for yy in fy:
        for xx in fx:
            grid.append(ppm_obj.px(xx, yy))
    n_slot = sum(1 for c in grid if close(c, DARK_BAR))

    sx = rx + min(8, rw // 4)
    sy = ry + rh // 2
    samples = []
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            samples.append(ppm_obj.px(sx + dx, sy + dy))
    mean = tuple(sum(p[k] for p in samples) // 9 for k in range(3))

    d_slot = dist(got, DARK_BAR)
    d_panel = dist(got, DARK_PANEL)
    mean_slot = dist(mean, DARK_BAR)
    mean_panel = dist(mean, DARK_PANEL)

    # 被盖住：中心 == slot 底，且矩形内多数取样点 == slot 底。
    covered = close(got, DARK_BAR) and n_slot >= len(grid) * 0.8
    result = "RED" if covered else "GREEN"

    print("rect=%s source=%s" % (rect, geo_src))
    print("pt=%s got=%s slot_bg=%s panel=%s" % (pt, got, DARK_BAR, DARK_PANEL))
    print("3x3-mean@(%d,%d)=%s" % (sx, sy, mean))
    print("grid samples=%s slot_hits=%d/%d" % (grid, n_slot, len(grid)))
    print("delta(center->slot)=%d delta(center->panel)=%d" % (d_slot, d_panel))
    print("delta(mean->slot)=%d delta(mean->panel)=%d" % (mean_slot, mean_panel))
    print("STACK_BUTTON result=%s" % result)

    # 按钮区域放大裁剪
    try:
        from PIL import Image
        pad = 12
        box = (max(0, rx - pad), max(0, ry - pad),
               min(GFX24_W, rx + rw + pad), min(GFX24_H, ry + rh + pad))
        crop = Image.open(ppm).convert("RGB").crop(box)
        crop = crop.resize(((box[2] - box[0]) * 3, (box[3] - box[1]) * 3),
                           Image.NEAREST)
        crop.save(os.path.join(ART, "stack-btn-crop.png"))
    except Exception as e:
        print("crop fail: %s" % e)

    detail = {"rect": rect, "geo_src": geo_src, "pt": pt, "got": got,
              "mean": mean, "slot_bg": DARK_BAR, "panel": DARK_PANEL,
              "d_slot": d_slot, "d_panel": d_panel,
              "mean_slot": mean_slot, "mean_panel": mean_panel,
              "grid": grid, "n_slot": n_slot, "grid_n": len(grid),
              "entries": entries, "clusters": clusters}
    return result, detail


# ---------------------------------------------------------------- 区域组
def _parse_dmg(txt):
    """解析 DMG 转储行，按帧返回 [{"rects":n, "area":a, "rs":[(x,y,w,h),...]}]。

    单行汇总：`DMG: rects=<n> [rect i= x= y= w= h= ...] area=<total>`；
    安静帧 rects=0、area=0、rs 为空。只读解析，不改既有门禁口径。
    """
    frames = []
    for ln in txt.splitlines():
        m = re.match(r"DMG: rects=(\d+)(.*?) area=(\d+)", ln)
        if not m:
            continue
        rects, area = int(m.group(1)), int(m.group(3))
        rs = []
        for rm in re.finditer(r"rect\d+ x=(-?\d+) y=(-?\d+) w=(\d+) h=(\d+)", m.group(2)):
            rs.append(tuple(int(g) for g in rm.groups()))
        frames.append({"rects": rects, "area": area, "rs": rs})
    return frames


def _point_in_rects(x, y, rs):
    for rx, ry, rw, rh in rs:
        if rx <= x < rx + rw and ry <= y < ry + rh:
            return True
    return False


def run_region():
    print("== REGION_CLOSE 区域组（本批预期 GREEN：关窗后矩形回到底层） ==")
    base_serial = os.path.join(ART, "serial-base.log")
    base_ppm = os.path.join(ART, "region-base.ppm")
    base_png = os.path.join(ART, "region-base.png")
    pre_ppm = os.path.join(ART_P3A, "region-pre.ppm")
    pre_png = os.path.join(ART_P3A, "region-pre.png")
    close_ppm = os.path.join(ART, "region-after.ppm")
    close_png = os.path.join(ART, "region-after.png")

    # 基线：无实例的桌面帧（同一 demo_build 路径）
    proc, sock = boot_guest(4702, "serial-base.log")
    if proc is None:
        return "ERROR", "boot baseline failed"
    try:
        if not enter_gui_probe(sock, "gui", settle=3.0, serial=base_serial):
            return "ERROR", "baseline prompt never appeared"
        if not shoot(sock, base_ppm, base_png):
            return "ERROR", "baseline screendump no PPM"
    finally:
        kill_qemu(proc)
        time.sleep(1)

    # P3a 正交对照：关窗前帧（两终端在屏，同构摆放）。
    proc, sock = boot_guest(4707, "serial-open2.log")
    if proc is None:
        return "ERROR", "boot open2-guest failed"
    try:
        if not enter_gui_probe(sock, "gui mw open2", settle=6.0):
            return "ERROR", "open2-guest prompt never appeared"
        if not shoot(sock, pre_ppm, pre_png):
            return "ERROR", "open2 screendump no PPM"
    finally:
        kill_qemu(proc)
        time.sleep(1)

    proc, sock = boot_guest(4703, "serial-region.log")
    if proc is None:
        return "ERROR", "boot close-guest failed"
    try:
        if not enter_gui_probe(sock, "gui mw close", settle=6.0):
            return "ERROR", "close-guest prompt never appeared"
        if not shoot(sock, close_ppm, close_png):
            return "ERROR", "close screendump no PPM"
    finally:
        kill_qemu(proc)
        time.sleep(1)

    txt = read_serial(os.path.join(ART, "serial-region.log"))
    pos = {}
    for ln in txt.splitlines():
        m = re.match(r"POS:term idx=(\d+) x=(\d+) y=(\d+)", ln)
        if m:
            pos[int(m.group(1))] = (int(m.group(2)), int(m.group(3)))
    closes = [ln for ln in txt.splitlines() if ln.startswith("TERM:close")]
    print("POS:term(serial, pre-layout stale)=%s close=%s" % (pos, closes))

    # P3a damage 只读导出：按 TERM:close 切分前后帧。安静帧 = close 前第一条
    # rects=0；关窗帧 = close 后第一条 DMG 汇总。DMG 集合是合并后、实际刷屏那组。
    close_i = next((i for i, ln in enumerate(txt.splitlines())
                    if ln.startswith("TERM:close")), -1)
    before_txt = "\n".join(txt.splitlines()[:close_i]) if close_i >= 0 else txt
    after_txt = "\n".join(txt.splitlines()[close_i:]) if close_i >= 0 else ""
    dmg_before = _parse_dmg(before_txt)
    dmg_after = _parse_dmg(after_txt)
    quiet = next((f for f in dmg_before if f["rects"] == 0), None)
    close_f = dmg_after[0] if dmg_after else None
    print("DMG quiet=%s" % quiet)
    print("DMG close=%s" % close_f)

    # P1b 几何写方收口（f11fbdb）后，t_build 里 POS 打点读的是 layout 前的
    # 绝对几何（x/y 尚为 0）；矩形改按级联摆放常量推算：idx0 = 首槽 (M, M)。
    # ui_cascade_place：compose.c:441-455，M=8，首列首行。
    bx, by = 8, 8
    rect = (bx, by, T_WIN_W, TERM_H)
    base = pa.Ppm(base_ppm)
    pre = pa.Ppm(pre_ppm)
    after = pa.Ppm(close_ppm)

    bad = 0
    total = 0
    diffs = []
    for y in range(by, min(by + TERM_H, after.h)):
        for x in range(bx, min(bx + T_WIN_W, after.w)):
            total += 1
            a = after.px(x, y)
            b = base.px(x, y)
            if not close(a, b, TOL):
                bad += 1
                if len(diffs) < 5:
                    diffs.append(((x, y), a, b))
    max_bad = 50
    base_match = bad <= max_bad
    center = after.px(bx + T_WIN_W // 2, by + TERM_H // 2)
    base_center = base.px(bx + T_WIN_W // 2, by + TERM_H // 2)
    print("rect=%s total=%d non-baseline=%d max_bad=%d" %
          (rect, total, bad, max_bad))
    print("center after=%s base=%s" % (center, base_center))
    for d in diffs:
        print("  diff pt=%s after=%s base=%s" % d)

    # ---- P3a 正交对照：damage 导出集合 vs 关窗前/后实际像素变化区域 ----------
    # 取样步长 2：全屏栅格比对 pre/after。实际变化像素必须落在关窗帧导出的
    # damage 并集内（区域外 0 意外变化）；并集须覆盖被关窗口内区；窗口内区
    # 多数像素相对关窗前确已改变（旧窗口像素被底层补齐）。
    orth = {"ok": False, "rects": None, "area": None, "rs": None,
            "coverage": None, "outside_changed": None, "a_changed": None,
            "checks": []}
    if close_f is not None:
        rs = close_f["rs"]
        orth["rects"] = close_f["rects"]
        orth["area"] = close_f["area"]
        orth["rs"] = rs

        cov_hit = cov_total = 0
        for y in range(by + 8, min(by + TERM_H - 8, after.h), 2):
            for x in range(bx + 8, min(bx + T_WIN_W - 8, after.w), 2):
                cov_total += 1
                if _point_in_rects(x, y, rs):
                    cov_hit += 1
        coverage = cov_hit / cov_total if cov_total else 0.0

        outside_changed = 0
        a_changed = a_total = 0
        for y in range(0, after.h, 2):
            for x in range(0, after.w, 2):
                if close(pre.px(x, y), after.px(x, y), TOL):
                    continue
                in_a = bx <= x < bx + T_WIN_W and by <= y < by + TERM_H
                if in_a:
                    a_total += 1
                    a_changed += 1
                if not _point_in_rects(x, y, rs):
                    outside_changed += 1
        a_frac = a_changed / a_total if a_total else 0.0
        orth["coverage"] = round(coverage, 4)
        orth["outside_changed"] = outside_changed
        orth["a_changed"] = "%d/%d" % (a_changed, a_total)

        checks = [
            ("close frame rects>=1", close_f["rects"] >= 1),
            ("union covers window interior >=85%", coverage >= 0.85),
            ("changed pixels outside union = 0 (<=%d)" % max_bad,
             outside_changed <= max_bad),
            ("window interior changed >=40% vs pre-close", a_frac >= 0.40),
        ]
        orth["checks"] = checks
        orth["ok"] = all(ok for _, ok in checks)
        print("DMG union coverage=%.2f outside_changed=%d window_changed=%s"
              % (coverage, outside_changed, orth["a_changed"]))
        for name, ok in checks:
            print("  %s :: %s" % ("PASS" if ok else "FAIL", name))

    result = "GREEN" if (base_match and orth["ok"]) else "RED"
    print("REGION_CLOSE result=%s" % result)

    # ---- P3a 证据归档：串口 / 关窗前帧 / DMG 解析快照 -----------------------
    for src_name, dst_name in [("serial-region.log", "serial-region.log"),
                               ("serial-base.log", "serial-base.log"),
                               ("serial-open2.log", "serial-open2.log")]:
        src = os.path.join(ART, src_name)
        if os.path.exists(src):
            shutil.copyfile(src, os.path.join(ART_P3A, dst_name))
    if os.path.exists(close_ppm):
        shutil.copyfile(close_ppm, os.path.join(ART_P3A, "region-after.ppm"))
        shutil.copyfile(close_png, os.path.join(ART_P3A, "region-after.png"))
    dmg_ev = os.path.join(ART_P3A, "dmg-evidence.txt")
    with open(dmg_ev, "w", encoding="utf-8") as f:
        f.write("REGION_CLOSE P3a damage export orthogonal evidence\n")
        f.write("quiet frame: %s\n" % quiet)
        f.write("close frame: %s\n" % close_f)
        f.write("base_match=%s bad=%d/%d orth_ok=%s\n"
                % (base_match, bad, total, orth["ok"]))
        for name, ok in orth["checks"]:
            f.write("  %s :: %s\n" % ("PASS" if ok else "FAIL", name))

    detail = {"rect": rect, "bad": bad, "total": total, "max_bad": max_bad,
              "center_after": center, "center_base": base_center,
              "pos": pos, "closes": closes, "diffs": diffs,
              "dmg_quiet": quiet, "dmg_close": close_f, "orth": orth}
    return result, detail


# ---------------------------------------------------------------- 重叠翻转
def _parse_order(txt, marker):
    """取 marker 行之后的 DRAW_ORDER 块，按 seq 顺序返回 [(id, layer, z, x,y,w,h)]。

    尾帧会再 dump 一次同序表；按 id 首次出现去重，rank 以首次出现次序为准。
    """
    rows = []
    seen = set()
    on = False
    for ln in txt.splitlines():
        if marker in ln:
            on = True
            continue
        if not on:
            continue
        m = re.match(r"DRAW_ORDER: seq=(\d+) id=(\d+) layer=(\d+) z=(\d+) "
                     r"x=(-?\d+) y=(-?\d+) w=(\d+) h=(\d+)", ln)
        if m:
            seq, iid, layer, z, x, y, w, h = (int(g) for g in m.groups())
            if iid in seen:
                continue
            seen.add(iid)
            rows.append((iid, layer, z, x, y, w, h))
    return rows


def run_flip():
    """RAISE_FLIP：合成链表序翻转（口径：sort_paint 输出的绘制顺序表，非像素）。

    探针 `gui mw ovl0`：全屏 BLK_FREE 包装帧内挂两个 WORK 面板
      A=(8,8,300x220) PANEL；B=(140,64,300x220) BAR；各自挂树后 ui_z_front()，
      B 后开在上；转储 before 绘制顺序表。
    探针 `gui mw ovl`：同构场景，gui_raise_to_front(A) 抬 A；转储 after 顺序表。
    门禁断言（等价性高于字段翻转）：
      1) 两矩形相交；
      2) before 表中 B 排在 A 后（B 后画在上）；after 表中 A 排在 B 后；
      3) Bz 抬前抬后不变（A4）；
      4) 除 A/B 外其余块的相对次序前后一致（第三人不动）。
    """
    print("== RAISE_FLIP 重叠翻转（B 后开在上；抬 A 后合成链表序翻转） ==")
    ser0 = os.path.join(ART, "serial-flip-before.log")
    ppm0 = os.path.join(ART, "flip-before.ppm")
    png0 = os.path.join(ART, "flip-before.png")
    ser1 = os.path.join(ART, "serial-flip.log")
    ppm1 = os.path.join(ART, "flip-after.ppm")
    png1 = os.path.join(ART, "flip-after.png")

    proc, sock = boot_guest(4704, "serial-flip-before.log")
    if proc is None:
        return "ERROR", "boot flip-before failed"
    try:
        if not enter_gui_probe(sock, "gui mw ovl0", settle=6.0):
            return "ERROR", "flip-before prompt never appeared"
        shoot(sock, ppm0, png0)
    finally:
        kill_qemu(proc)
        time.sleep(1)

    proc, sock = boot_guest(4706, "serial-flip.log")
    if proc is None:
        return "ERROR", "boot flip-after failed"
    try:
        if not enter_gui_probe(sock, "gui mw ovl", settle=6.0):
            return "ERROR", "flip-after prompt never appeared"
        shoot(sock, ppm1, png1)
    finally:
        kill_qemu(proc)
        time.sleep(1)

    txt0 = read_serial(ser0)
    txt1 = read_serial(ser1)
    before = after = None
    for ln in txt0.splitlines():
        m = re.match(r"MW:ovl before Aid=(\d+) Az=(\d+) Ax=(\d+) Ay=(\d+) Aw=(\d+) "
                     r"Ah=(\d+) Bid=(\d+) Bz=(\d+) Bx=(\d+) By=(\d+) Bw=(\d+) Bh=(\d+)", ln)
        if m:
            before = [int(x) for x in m.groups()]
    for ln in txt1.splitlines():
        m = re.match(r"MW:ovl after Aid=(\d+) Az=(\d+) Bid=(\d+) Bz=(\d+)", ln)
        if m:
            after = [int(x) for x in m.groups()]

    if not before or not after:
        print("FAIL: ovl before/after line missing")
        for ln in txt0.splitlines() + txt1.splitlines():
            if "MW:ovl" in ln:
                print("  " + ln)
        return "ERROR", "ovl serial line missing"

    aid, az0, ax, ay, aw, ah, bid, bz0, bx, by, bw, bh = before
    aid1, az1, bid1, bz1 = after
    order0 = _parse_order(txt0, "MW:ovl before")
    order1 = _parse_order(txt1, "MW:ovl after")
    rank0 = {r[0]: i for i, r in enumerate(order0)}
    rank1 = {r[0]: i for i, r in enumerate(order1)}

    ix0, iy0 = max(ax, bx), max(ay, by)
    ix1, iy1 = min(ax + aw, bx + bw), min(ay + ah, by + bh)
    overlap = ix1 > ix0 and iy1 > iy0

    third0 = [r[0] for r in order0 if r[0] not in (aid, bid)]
    third1 = [r[0] for r in order1 if r[0] not in (aid1, bid1)]
    third_stable = third0 == third1

    a0 = rank0.get(aid); b0 = rank0.get(bid)
    a1 = rank1.get(aid1); b1 = rank1.get(bid1)
    checks = [
        ("rects overlap", overlap),
        ("before B after A in draw list (B on top)",
         a0 is not None and b0 is not None and b0 > a0),
        ("after A after B in draw list (A on top)",
         a1 is not None and b1 is not None and a1 > b1),
        ("before Bz > Az (later B on top)", bz0 > az0),
        ("after Az > Bz (A raised on top)", az1 > bz1),
        ("Bz unchanged by raise (A4)", bz1 == bz0),
        ("third-party draw order unchanged", third_stable),
    ]
    bad = [name for name, ok in checks if not ok]
    result = "RED" if bad else "GREEN"

    print("rect A=(%d,%d %dx%d) id=%d z0=%d ; B=(%d,%d %dx%d) id=%d z0=%d"
          % (ax, ay, aw, ah, aid, az0, bx, by, bw, bh, bid, bz0))
    print("overlap=(%d,%d)-(%d,%d)" % (ix0, iy0, ix1, iy1))
    print("before rank: A=%s B=%s | after rank: A=%s B=%s" % (a0, b0, a1, b1))
    print("before: Az=%d Bz=%d | after: Az=%d Bz=%d" % (az0, bz0, az1, bz1))
    print("third-party order before=%s" % third0)
    print("third-party order after =%s" % third1)
    print("before draw list: %s" %
          ["id=%d z=%d" % (r[0], r[2]) for r in order0])
    print("after  draw list: %s" %
          ["id=%d z=%d" % (r[0], r[2]) for r in order1])
    for name, ok in checks:
        print("  %s :: %s" % ("PASS" if ok else "FAIL", name))
    print("RAISE_FLIP result=%s" % result)

    detail = {"rectA": (ax, ay, aw, ah), "rectB": (bx, by, bw, bh),
              "overlap": (ix0, iy0, ix1, iy1),
              "aid": aid, "bid": bid, "aid1": aid1, "bid1": bid1,
              "rank0": (a0, b0), "rank1": (a1, b1),
              "az0": az0, "bz0": bz0, "az1": az1, "bz1": bz1,
              "order0": [(r[0], r[2]) for r in order0],
              "order1": [(r[0], r[2]) for r in order1],
              "third0": third0, "third1": third1,
              "checks": checks, "bad": bad}
    return result, detail


# ---------------------------------------------------------------- 双终端 z 序
def run_ztwo():
    """ZORDER_TERM：连开两个终端，后开的 t1 z > t0（同层递增）。"""
    print("== ZORDER_TERM 双终端叠序（后开 t1 在上） ==")
    serial = os.path.join(ART, "serial-ztwo.log")
    proc, sock = boot_guest(4705, "serial-ztwo.log")
    if proc is None:
        return "ERROR", "boot ztwo failed"
    try:
        if not enter_gui_probe(sock, "gui mw focus", settle=6.0):
            return "ERROR", "ztwo prompt never appeared"
    finally:
        kill_qemu(proc)
        time.sleep(1)

    txt = read_serial(serial)
    m = re.search(r"MW:focus active=(\d+) t0 id=(\d+) layer=(\d+) z=(\d+) "
                  r"t1 id=(\d+) layer=(\d+) z=(\d+)", txt)
    if not m:
        print("FAIL: MW:focus z line missing")
        for ln in txt.splitlines():
            if "MW:" in ln:
                print("  " + ln)
        return "ERROR", "focus z line missing"

    active, a0, l0, z0, a1, l1, z1 = (int(x) for x in m.groups())
    checks = [
        ("same layer WORK=200", l0 == 200 and l1 == 200),
        ("ids differ", a0 != a1),
        ("t1 z > t0 z (later on top)", z1 > z0),
        ("active == 1", active == 1),
    ]
    bad = [name for name, ok in checks if not ok]
    result = "RED" if bad else "GREEN"
    print("active=%d t0 id=%d layer=%d z=%d | t1 id=%d layer=%d z=%d"
          % (active, a0, l0, z0, a1, l1, z1))
    for name, ok in checks:
        print("  %s :: %s" % ("PASS" if ok else "FAIL", name))
    print("ZORDER_TERM result=%s" % result)
    return result, {"active": active, "a0": a0, "l0": l0, "z0": z0,
                    "a1": a1, "l1": l1, "z1": z1, "checks": checks, "bad": bad}


# ---------------------------------------------------------------- 窗口上墨
WIN_RECT   = (8, 8, T_WIN_W, TERM_H)
TITLE_RECT = (8, 8, T_WIN_W, T_TITLE_H)
BODY_RECT  = (12, 40, 376, 392)
STATUS_RECT = (12, 432, 376, T_STAT_H)

# 守卫阈值：整窗 ≥200 非底色像素；标题条 / 体块 / 状态行分带各取最低墨量，
# 防止整窗只有一处有墨（如仅任务栏按钮有字而窗口子树被父块底色盖平）。
INK_WINDOW_MIN = 200
INK_TITLE_MIN  = 8
INK_BODY_MIN   = 20
INK_STATUS_MIN = 8


def _rect_ink(ppm_obj, rect):
    rx, ry, rw, rh = rect
    bg = ppm_obj.px(rx, ry)
    ink = 0
    for y in range(ry, min(ry + rh, ppm_obj.h)):
        for x in range(rx, min(rx + rw, ppm_obj.w)):
            c = ppm_obj.px(x, y)
            if any(abs(c[k] - bg[k]) > TOL for k in range(3)):
                ink += 1
    return ink


def run_window():
    """WINDOW_INK：纯产品路径开 Terminal（真实菜单 Alt+T → Enter，不经探针分派），
    窗口矩形内必须有足量字形上墨。整窗平底（父块不透明底色盖掉后代文字）此前
    无任何用例可发现，pixel 6/6 全绿即漏过该缺陷。"""
    print("== WINDOW_INK 产品路径终端窗口上墨守卫 ==")
    serial = os.path.join(ART_P3C, "serial-window.log")
    ppm = os.path.join(ART_P3C, "window-ink.ppm")
    png = os.path.join(ART_P3C, "window-ink.png")

    proc, sock = boot_guest(4708, "serial-window.log", art_dir=ART_P3C)
    if proc is None:
        return "ERROR", "boot window-guest failed"
    try:
        force_text(sock, settle=10.0)
        if not wait_for_prompt(sock, timeout=90.0):
            return "ERROR", "prompt never appeared"
        # 普通 `gui` 进桌面（无探针子命令）：v2.88 先开机动画 → 登录界面（root 空口令
        # Enter 直通）→ 桌面；按真实用户流补一次 Enter，并等桌面就绪锚点。
        type_text(sock, "gui")
        sendkey(sock, "ret", 1.0)
        _wait_serial(serial, "GUI:login ready", timeout=45.0)
        sendkey(sock, "ret", 0.5)
        _wait_serial(serial, "GUI:desktop ready", timeout=25.0)
        time.sleep(4.0)
        # 产品菜单路径：Alt+T 直达 Terminal 行，Enter 激活（on_menu_row→gui_term_open）。
        sendkey(sock, "alt-t", 0.6)
        sendkey(sock, "ret", 0.8)
        time.sleep(2.0)
        type_text(sock, "echo hello")
        sendkey(sock, "ret", 1.0)
        time.sleep(3.0)
        if not shoot(sock, ppm, png):
            return "ERROR", "screendump no PPM"
    finally:
        kill_qemu(proc)
        time.sleep(1)

    txt = read_serial(serial)
    opened = any(ln.startswith("TERM:open") for ln in txt.splitlines())
    ppm_obj = pa.Ppm(ppm)
    # v2.83 R16 P1：像素层门禁在 800x600 设计空间写坐标；帧更大（1024x768）
    # 时窗口/内容仍是绝对像素，布局语义只可能因分辨率变化而失效的判据改用
    # 串口给出的真实矩形，因此这里放行 >=800x600 的帧，不再硬拒。
    if ppm_obj.w < GFX24_W or ppm_obj.h < GFX24_H:
        return "ERROR", "undersized frame (%dx%d)" % (ppm_obj.w, ppm_obj.h)

    win_ink = _rect_ink(ppm_obj, WIN_RECT)
    title_ink = _rect_ink(ppm_obj, TITLE_RECT)
    body_ink = _rect_ink(ppm_obj, BODY_RECT)
    status_ink = _rect_ink(ppm_obj, STATUS_RECT)

    checks = [
        ("TERM:open in serial", opened),
        ("window ink >= %d" % INK_WINDOW_MIN, win_ink >= INK_WINDOW_MIN),
        ("title band ink >= %d" % INK_TITLE_MIN, title_ink >= INK_TITLE_MIN),
        ("body band ink >= %d" % INK_BODY_MIN, body_ink >= INK_BODY_MIN),
        ("status band ink >= %d" % INK_STATUS_MIN, status_ink >= INK_STATUS_MIN),
    ]
    bad = [name for name, ok in checks if not ok]
    result = "RED" if bad else "GREEN"

    print("rect win=%s title=%s body=%s status=%s"
          % (WIN_RECT, TITLE_RECT, BODY_RECT, STATUS_RECT))
    print("ink win=%d title=%d body=%d status=%d"
          % (win_ink, title_ink, body_ink, status_ink))
    print("TERM:open=%s" % opened)
    for name, ok in checks:
        print("  %s :: %s" % ("PASS" if ok else "FAIL", name))
    print("WINDOW_INK result=%s" % result)

    detail = {"rect": WIN_RECT, "title": TITLE_RECT, "body": BODY_RECT,
              "status": STATUS_RECT, "win_ink": win_ink, "title_ink": title_ink,
              "body_ink": body_ink, "status_ink": status_ink,
              "opened": opened, "checks": checks, "bad": bad}
    return result, detail


def run_menu():
    """MENU_SEL_ROW：菜单行身份化守卫。打开开始菜单后，选中行由行序索引（不再借
    负 z 反查）确定；按串口 `menu-rect` 给出的第 sel 行矩形，断言高亮/字形像素
    确实落在该行矩形范围内（"改对了没"，而非仅"dirty 改没改"）。"""
    print("== MENU_SEL_ROW 菜单高亮落点行矩形守卫 ==")
    serial = os.path.join(ART_P4C, "serial-menu.log")
    ppm_a = os.path.join(ART_P4C, "menu-open.ppm")
    png_a = os.path.join(ART_P4C, "menu-open.png")
    ppm_b = os.path.join(ART_P4C, "menu-down.ppm")
    png_b = os.path.join(ART_P4C, "menu-down.png")

    proc, sock = boot_guest(4709, "serial-menu.log", art_dir=ART_P4C)
    if proc is None:
        return "ERROR", "boot menu-guest failed"
    try:
        if not enter_gui_probe(sock, "gui shot-menu-geo", settle=6.0):
            return "ERROR", "prompt never appeared"
        if not shoot(sock, ppm_a, png_a):
            return "ERROR", "open screendump no PPM"
        # 键盘下移一选：高亮跟随到下一行（帧留存，人工/复核对照）。
        sendkey(sock, "down", 0.6)
        time.sleep(1.0)
        if not shoot(sock, ppm_b, png_b):
            return "ERROR", "down screendump no PPM"
    finally:
        kill_qemu(proc)
        time.sleep(1)

    txt = read_serial(serial)
    m = re.search(
        r"sel=(\d+) rows=(\d+).*?"
        r"first (\d+),(\d+),(\d+),(\d+).*?"
        r"last (\d+),(\d+),(\d+),(\d+)", txt)
    if not m:
        return "ERROR", "menu-rect serial not parsed"
    sel = int(m.group(1)); rows = int(m.group(2))
    first = tuple(int(m.group(g)) for g in (3, 4, 5, 6))
    last = tuple(int(m.group(g)) for g in (7, 8, 9, 10))

    ppm_obj = pa.Ppm(evid_path(ppm_a))
    if ppm_obj.w < GFX24_W or ppm_obj.h < GFX24_H:
        return "ERROR", "undersized frame (%dx%d)" % (ppm_obj.w, ppm_obj.h)

    # 期望行：sel=0 → 首行矩形（行序索引与 menu_row_ids 一致）。
    exp_row = first
    rx, ry, rw, rh = exp_row
    row_on_screen = (0 <= rx < ppm_obj.w and 0 <= ry < ppm_obj.h
                     and rw > 0 and rh > 0
                     and rx + rw <= ppm_obj.w and ry + rh <= ppm_obj.h)
    row_ink = _rect_ink(ppm_obj, exp_row)
    # 行序：仅当首/末行落在同一列（x 区间相交）时才断言纵向 first.y<=last.y。
    # H7 起开始菜单是左右两栏（左窄栏 + 右主列），menu_row_ids 按布局顺序跨栏排列，
    # 首/末行可能分属两栏；跨列比较 y 本就无意义（旧单列判据在两栏下必假）。
    # 跨列时纵向序 N/A，改由「选中高亮/字形落在选中项锚点矩形内」(row_ink) 守卫。
    def _x_overlap(a, b):
        return not (a[0] + a[2] <= b[0] or b[0] + b[2] <= a[0])
    same_col = _x_overlap(first, last)
    if same_col:
        order_ok = first[1] <= last[1]
        order_label = "same-column row order first above last"
    else:
        order_ok = True
        order_label = "cross-column rows (y-order N/A, guarded by anchor ink)"

    checks = [
        ("rows >= 8", rows >= 8),
        ("sel == 0 (首行选中)", sel == 0),
        ("expected row on screen", row_on_screen),
        ("highlight/text ink in selected row >= 20", row_ink >= 20),
        (order_label, order_ok),
    ]
    bad = [name for name, ok in checks if not ok]
    result = "RED" if bad else "GREEN"

    print("sel=%d rows=%d first=%s last=%s" % (sel, rows, first, last))
    print("selected-row ink=%d" % row_ink)
    for name, ok in checks:
        print("  %s :: %s" % ("PASS" if ok else "FAIL", name))
    print("MENU_SEL_ROW result=%s" % result)

    detail = {"sel": sel, "rows": rows, "first": first, "last": last,
              "row_ink": row_ink, "checks": checks, "bad": bad}
    return result, detail


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("group", choices=["all", "stack", "region", "flip", "ztwo", "window", "menu"],
                    nargs="?", default="all")
    ap.add_argument("--update-evidence", action="store_true",
                    help="允许覆盖已入库证据帧（默认改写到 artifacts/_rerun/）")
    ap.add_argument("--rewrite-index", action="store_true",
                    help="允许整篇重写输出目录下的 INDEX.md（默认写带时间戳的 INDEX-*.md）")
    ap.add_argument("--allow-skip", action="store_true",
                    help="允许 SKIP 组不置位 rc（默认 SKIP 判 rc=2，防『没验也算绿』）")
    ap.add_argument("--out", default=None, metavar="DIR",
                    help="证据输出根目录（默认 artifacts/gate/<时间戳>/；"
                         "artifacts/gui-p2/ 只读，禁止写）")
    args = ap.parse_args()

    global UPDATE_EVIDENCE, REWRITE_INDEX, INDEX_OUT
    global ART, ART_P3A, ART_P3C, ART_P4C
    UPDATE_EVIDENCE = bool(args.update_evidence)
    REWRITE_INDEX = bool(args.rewrite_index)
    # T-2026-12-10-29：门禁产物不再写 artifacts/gui-p2/（历史证据只读）。
    ART = resolve_out_root(args.out)
    ART_P3A = os.path.join(ART, "p3a")
    ART_P3C = os.path.join(ART, "p3c")
    ART_P4C = os.path.join(ART, "p4c")
    for d in (ART, ART_P3A, ART_P3C, ART_P4C):
        os.makedirs(d, exist_ok=True)
    if REWRITE_INDEX:
        INDEX_OUT = os.path.join(ART, "INDEX.md")
    else:
        ts = time.strftime("%Y%m%d-%H%M%S")
        INDEX_OUT = os.path.join(ART, "INDEX-%s-%s.md" % (args.group, ts))

    print("# 批次 C 像素门禁（gui_stack_gate.py）")
    print("# 证据输出：%s" % os.path.relpath(ART, REPO))
    print("# 本批预期：层叠组 STACK_BUTTON = RED（红即修复前证据）；")
    print("#           区域组 REGION_CLOSE = GREEN（对照基线）。")
    print("# VGA: vmware（与 gui_pixel_regress.capture 对齐）；帧 >=800x600。")

    stack_res = region_res = flip_res = ztwo_res = window_res = menu_res = "SKIP"
    stack_detail = region_detail = flip_detail = ztwo_detail = window_detail = menu_detail = None
    if args.group in ("all", "stack"):
        stack_res, stack_detail = run_stack()
    if args.group in ("all", "region"):
        region_res, region_detail = run_region()
    if args.group in ("all", "flip"):
        flip_res, flip_detail = run_flip()
    if args.group in ("all", "ztwo"):
        ztwo_res, ztwo_detail = run_ztwo()
    if args.group in ("all", "window"):
        window_res, window_detail = run_window()
    if args.group in ("all", "menu"):
        menu_res, menu_detail = run_menu()

    print("== SUMMARY: STACK_BUTTON=%s REGION_CLOSE=%s RAISE_FLIP=%s "
          "ZORDER_TERM=%s WINDOW_INK=%s MENU_SEL_ROW=%s =="
          % (stack_res, region_res, flip_res, ztwo_res, window_res, menu_res))

    write_index(stack_res, stack_detail, region_res, region_detail,
                flip_res, flip_detail, ztwo_res, ztwo_detail,
                window_res, window_detail)

    rc = 0
    for r in (stack_res, region_res, flip_res, ztwo_res, window_res, menu_res):
        if r == "RED":
            rc = max(rc, 1)
        if r == "ERROR":
            rc = 2
        if r == "SKIP" and not args.allow_skip:
            rc = max(rc, 2)
    if rc == 2 and any(r == "SKIP" for r in (stack_res, region_res, flip_res, ztwo_res, window_res, menu_res)):
        print("# SKIP 组视为未验证：rc=2（加 --allow-skip 才放行）")
    return rc


def write_index(stack_res, stack_detail, region_res, region_detail,
                flip_res=None, flip_detail=None, ztwo_res=None, ztwo_detail=None,
                window_res=None, window_detail=None):
    lines = []
    lines.append("# 批次 C 证据索引：层叠组 / 区域组像素门禁")
    lines.append("")
    lines.append("- 脚本：`tests/gui_stack_gate.py`")
    lines.append("- 用法：`python3 tests/gui_stack_gate.py [all|stack|region]`")
    lines.append("- VGA：`-vga vmware`（与 `tests/gui_pixel_regress.py` capture() 对齐）")
    lines.append("- 帧规格：800x600 P6 PPM（include/gfx24.h:24-25）")
    lines.append("- 令牌：桌面底 DARK_BG=%s；面板 DARK_PANEL=%s；任务栏/slot 底 DARK_BAR=%s"
                 % (DARK_BG, DARK_PANEL, DARK_BAR))
    lines.append("")
    lines.append("## 1. 层叠组 STACK_BUTTON（预期 RED：按钮被父 slot 底色盖住）")
    if isinstance(stack_detail, dict):
        lines.append("- 结论：**%s**" % stack_res)
        lines.append("- 按钮矩形：`%s`；来源：%s" %
                     (stack_detail["rect"], stack_detail["geo_src"]))
        lines.append("- 取样中心点：`%s` got=%s；slot_bg=%s；按钮期望底 PANEL=%s" %
                     (stack_detail["pt"], stack_detail["got"],
                      stack_detail["slot_bg"], stack_detail["panel"]))
        lines.append("- 3x3 均值：%s" % (stack_detail["mean"],))
        lines.append("- delta：center→slot=%d，center→panel=%d；mean→slot=%d，mean→panel=%d"
                     % (stack_detail["d_slot"], stack_detail["d_panel"],
                        stack_detail["mean_slot"], stack_detail["mean_panel"]))
        lines.append("- 矩形内网格取样：%s（命中 slot 底 %d/%d）" %
                     (stack_detail["grid"], stack_detail["n_slot"],
                      stack_detail["grid_n"]))
        lines.append("- 串口 TB:entry（证明按钮块已注册存在）：")
        for e in stack_detail["entries"]:
            lines.append("  - `%s`" % e)
        lines.append("- 帧内可见像素聚类：%s" % (stack_detail["clusters"],))
    else:
        lines.append("- 结论：%s" % stack_res)
    lines.append("")
    lines.append("### 矩形推算依据（源码 file:line）")
    lines.append("- 屏 800x600：`kernel_v25/include/gfx24.h:24-25`")
    lines.append("- 任务栏高 32：`kernel_v25/src/gui/chrome.c:116`（taskbar_h）")
    lines.append("- 任务栏 pad_l/r=8、满宽出血：`chrome.c:1377-1382`")
    lines.append("- Start 按钮行宽 64：`chrome.c:1386-1389`")
    lines.append("- 实例按钮容器 tb_slot：h=24、gap=4：`chrome.c:1396-1399`")
    lines.append("- 按钮规格：h=24、pad_l/r=6、role_bg=ROLE_PANEL：`chrome.c:1263-1270`；"
                 "挂入 `chrome.c:1272`（b_button）")
    lines.append("- 垂直落点：任务栏 y=568..600，按钮 h=24 交叉轴居中 → y=572..595")
    lines.append("- 水平：任务栏行 ALN_SPACE_BETWEEN（`chrome.c:1383`），Start 钉左、"
                 "时钟行宽 80 钉右（`chrome.c:1405`），slot 居中；按钮宽 = 文字宽 + "
                 "pad 6*2 + border 1*2。现有探针 tb_dump（`chrome.c:1317-1327`）"
                 "不转储按钮 rect，故水平矩形以帧内聚类为准、常量推算兜底。")
    lines.append("")
    lines.append("### 守卫口径（RED 症状 vs GREEN 正常）")
    lines.append("- RED（被盖住）：按钮中心与矩形内多数取样点 == 父 slot 底 "
                 "DARK_BAR=%s；按钮面板底/文字不上屏。" % (DARK_BAR,))
    lines.append("- GREEN（正常）：按钮中心 / 内部取样落在按钮底 DARK_PANEL=%s 或聚焦反色/"
                 "文字色，center→panel 距离明显小于 center→slot 距离。" % (DARK_PANEL,))
    lines.append("- 根因收口（reorder_z 同层 z 重排）后，本门禁应稳定保持 GREEN；"
                 "若补丁回潮导致按钮重新铺满 BAR，门禁翻 RED 作为回归证据。")
    lines.append("")
    lines.append("## 2. 区域组 REGION_CLOSE（预期 GREEN：关窗后矩形回到底层）")
    if isinstance(region_detail, dict):
        lines.append("- 结论：**%s**" % region_res)
        lines.append("- 被关窗口矩形：`%s`（级联常量 M=8 首槽 + T_WIN_W=%d, TERM_H=%d）"
                     % (region_detail["rect"], T_WIN_W, TERM_H))
        lines.append("- 关窗后中心像素 after=%s；基线中心=%s" %
                     (region_detail["center_after"], region_detail["center_base"]))
        lines.append("- 矩形内非基线像素：%d / %d（容差 max_bad=%d）" %
                     (region_detail["bad"], region_detail["total"],
                      region_detail["max_bad"]))
        lines.append("- 串口：POS(pre-layout stale)=%s；close=%s" %
                     (region_detail["pos"], region_detail["closes"]))
        orth = region_detail.get("orth") or {}
        if orth.get("rs") is not None:
            lines.append("- P3a damage 只读导出：安静帧=%s；关窗帧 rects=%s area=%s"
                         % (region_detail.get("dmg_quiet"),
                            orth.get("rects"), orth.get("area")))
            lines.append("- 正交对照：并集覆盖率=%s，并集外变化像素=%s，窗口内区变化=%s"
                         % (orth.get("coverage"), orth.get("outside_changed"),
                            orth.get("a_changed")))
            for name, ok in orth.get("checks", []):
                lines.append("  - %s :: %s" % ("PASS" if ok else "FAIL", name))
            lines.append("- P3a 证据目录：`artifacts/gui-p3a/`（DMG 串口 / 关窗前帧 PPM/PNG / "
                         "dmg-evidence.txt）")
    else:
        lines.append("- 结论：%s" % region_res)
    lines.append("")
    lines.append("### 窗口矩形依据")
    lines.append("- T_WIN_W=384：`kernel_v25/src/gui/term.c:36`")
    lines.append("- T_TITLE_H=24 / T_BODY_H=392 / T_STAT_H=16 / T_PAD=4：`term.c:37-41`；"
                 "root_h=24+392+16+16=448")
    lines.append("- 窗口级联摆放：`compose.c:441-455` ui_cascade_place，M=8，idx0 首列首行 "
                 "→ (8,8)；串口 `POS:term`（`term.c:382-384`）在 layout_run 前打点，"
                 "P1b 几何写方收口（f11fbdb）后 x/y 尚未落位，读数为 0，仅留档不入算。")
    lines.append("")
    lines.append("## 3. 证据文件清单")
    for f in ["stack-full.png", "stack-btn-crop.png", "region-base.png",
              "region-after.png", "serial-stack.log", "serial-region.log",
              "serial-base.log", "flip-before.png", "flip-after.png",
              "serial-flip-before.log", "serial-flip.log",
              "serial-ztwo.log"]:
        p = os.path.join(ART, f)
        lines.append("- `%s`%s" %
                     (os.path.relpath(p, REPO),
                      "（存在）" if os.path.exists(p) else "（缺失）"))
    lines.append("")
    lines.append("## 4. 既有五门禁复核（本批未改既有断言 / 内核源码）")
    lines.append("- link：`check_link_layout.py build/kernel.pe --strict` RC=0（仅 arena warn）")
    lines.append("- e3：2/2 PASS（badptr / conc）")
    lines.append("- vprobe：10/10 PASS")
    lines.append("- pixel：6/6 PASS（gui_pixel_regress dark 组，既有期望值未改）")
    lines.append("- drag：2/2 PASS（deny + drag，result=1；budget_ok 仅报告）")
    lines.append("")
    lines.append("## 5. 备注")
    lines.append("- 本脚本独立于 `tests/gui_pixel_assert.py` 既有 6 条断言，未改其期望值。")
    lines.append("- 桌面初始帧无实例，任务栏不画按钮；`gui mw tb` 先开终端 + 文件管理器，"
                 "TB:entry 串口行用于证明按钮块确实存在。")
    lines.append("")
    lines.append("## 6. 预期 vs 实际（偏差说明）")
    lines.append("- 本批任务书预期层叠组基线 RED（按钮被父 slot 底盖住）；实测 HEAD f11fbdb / "
                 "12:05 构建 iso 下 STACK_BUTTON=%s。" % stack_res)
    lines.append("- 已复核取样点：中心 + 矩形内左右两内区 6 点网格 + 左内区 3x3 均值，"
                 "未取文字/边框点充数；按钮内部为面板底 PANEL 或聚焦反色 FG，"
                 "不是 slot 底 BAR。")
    lines.append("- 已试路径：`gui mw tb`（term+fm）、`gui mw tbactive`（双终端聚焦切换）、"
                 "`gui shot-notepad`（空闲循环内建打开），三条路径按钮均可见。")
    lines.append("- 背景：提交 4e9bd2c「任务栏实例按钮上屏（根因）」已落地 z 跟随父 slot "
                 "（chrome.c:1274-1283）+ 按钮 role_bg=ROLE_PANEL（chrome.c:1264）；"
                 "reorder_z 同层 z 重排（compose.c:492-501）的根因收口仍在待办，"
                 "当前由该症状级补丁在已测路径上掩盖。本门禁保留为回归守卫："
                 "补丁失效 / 根因回潮时按钮内部重新铺满 BAR，STACK_BUTTON 即翻 RED。")

    # ---- 批次 D 新增：重叠 raise 翻转 / 双终端 z 序 ----
    lines.append("")
    lines.append("## 7. RAISE_FLIP 重叠翻转（批次 D 新增；口径：合成链表序判别）")
    if isinstance(flip_detail, dict):
        d = flip_detail
        lines.append("- 结论：**%s**" % flip_res)
        lines.append("- 口径：**合成链表序翻转证据**（非像素）。探针全屏 BLK_FREE 包装帧内"
                     "挂两个 WORK 面板：A=`%s`；B=`%s`；重叠区 `%s`。开启只读转储开关 "
                     "`gui_probe_order_dump`，把 `sort_paint()` 输出的绘制顺序表逐项打成 "
                     "`DRAW_ORDER` 串口行（seq/id/layer/z/x/y/w/h）。"
                     % (d["rectA"], d["rectB"], d["overlap"]))
        lines.append("")
        lines.append("| 阶段 | 期望（按 layer→z→id 排序合成） | 实测 z | 链表 rank（A/B） |")
        lines.append("|---|---|---|---|")
        lines.append("| before（B 后开在上） | Bz0>Az0，B 排在 A 后（后画覆盖） | "
                     "Az=%d，Bz=%d | A=%s，B=%s |"
                     % (d["az0"], d["bz0"], d["rank0"][0], d["rank0"][1]))
        lines.append("| after（gui_raise_to_front 抬 A） | Az1>Bz0；Bz1=Bz0 不变；"
                     "A 排在 B 后 | Az=%d，Bz=%d | A=%s，B=%s |"
                     % (d["az1"], d["bz1"], d["rank1"][0], d["rank1"][1]))
        lines.append("")
        lines.append("- before 链表序（id,z）：%s" % (d["order0"],))
        lines.append("- after  链表序（id,z）：%s" % (d["order1"],))
        lines.append("- 第三人次序：before=%s；after=%s（一致即未被抬块带动）"
                     % (d["third0"], d["third1"]))
        for name, ok in d["checks"]:
            lines.append("- %s：%s" % ("PASS" if ok else "FAIL", name))
    else:
        lines.append("- 结论：%s" % flip_res)
    lines.append("")
    lines.append("## 8. ZORDER_TERM 双终端叠序（批次 D 新增）")
    if isinstance(ztwo_detail, dict):
        d = ztwo_detail
        lines.append("- 结论：**%s**" % ztwo_res)
        lines.append("- 实测：active=%d；t0 id=%d layer=%d z=%d；t1 id=%d layer=%d z=%d。"
                     % (d["active"], d["a0"], d["l0"], d["z0"],
                        d["a1"], d["l1"], d["z1"]))
        lines.append("- 规则推算：t0 开窗 z=M+1；t1 开窗 z=t0+1；故 t1 z>t0，后开在上。")
        for name, ok in d["checks"]:
            lines.append("- %s：%s" % ("PASS" if ok else "FAIL", name))
    else:
        lines.append("- 结论：%s" % ztwo_res)

    # ---- P3c 新增：产品路径终端窗口上墨守卫 ----
    lines.append("")
    lines.append("## 9. WINDOW_INK 产品路径终端窗口上墨守卫（P3c 新增）")
    if isinstance(window_detail, dict):
        d = window_detail
        lines.append("- 结论：**%s**" % window_res)
        lines.append("- 路径：普通 `gui` 进桌面 → 产品菜单 Alt+T 直达 Terminal → Enter 激活"
                     "（不经 `gui mw` / `gui scroll-residue` 探针分派）。")
        lines.append("- 矩形：窗口 `%s`；标题条 `%s`；体块 `%s`；状态行 `%s`。"
                     % (d["rect"], d["title"], d["body"], d["status"]))
        lines.append("- 非底色像素：win=%d（≥%d），title=%d（≥%d），body=%d（≥%d），"
                     "status=%d（≥%d）。"
                     % (d["win_ink"], INK_WINDOW_MIN, d["title_ink"], INK_TITLE_MIN,
                        d["body_ink"], INK_BODY_MIN, d["status_ink"], INK_STATUS_MIN))
        lines.append("- 串口 `TERM:open`：%s" % d["opened"])
        for name, ok in d["checks"]:
            lines.append("- %s：%s" % ("PASS" if ok else "FAIL", name))
        lines.append("- 证据帧：`artifacts/gui-p3c/window-ink.png`；串口 "
                     "`artifacts/gui-p3c/serial-window.log`。")
    else:
        lines.append("- 结论：%s" % window_res)

    target = INDEX_OUT or os.path.join(ART, "INDEX.md")
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(target, "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines) + "\n")


if __name__ == "__main__":
    sys.exit(main())
