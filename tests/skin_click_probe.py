#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
CatOS v2.92 鼠标注入实测：在「设置 → 个性化」窗内用真 PS/2 鼠标点击主题卡片切主题。

与 skin_292_probe.py 的区别：这里**不带** skin 关键字启动（`gui shot-settings 1 0`），
gui_probe_skin_override 保持 -1 → 走真实路径 cdeconf_skin()/gui_skin_apply()，
点卡片会走 st_skin_click → st_skin_apply_ui → gui_skin_apply(persist=1)
→ gui_settings_on_skin_change → st_pending_skin → 下一帧 close+reopen（带窗控/圆角/配色换装）。

流程（一次 boot，三次真鼠标点击）：
  初始 classic → 点「小清新」卡 → 点「上游主题」卡 → 点「原本的主题」卡
每次点击后 HMP screendump 留证 + 扫串口 `SETTINGS:skin=<name>` 与 `ST:path=open` 计数。

用法（必须走单实例闸门）：
  sh tools/qemu_window.sh run skin-click 10 -- \
      python3 tests/skin_click_probe.py artifacts/delivery/catos-v2.91.2.iso artifacts/skin-292-click
退出码：0 全过 / 1 有 FAIL / 2 NOT RUN（缺 ISO）
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402
from PIL import Image  # noqa: E402

PORT = int(os.environ.get("SKIN_PORT", "4667"))
BAD = ("PANIC", "TRIPLE", "CRASH", "BAD-BE", "BAD-cur", "GUARD-CLOBBER")

# 卡片预览中心（1280x1024，实测在 classic/fresh/upstream 三套皮肤下绝对坐标一致：
# 预览图自身用固定配色绘制，三张卡 x=504..668 / 673..835 / 845..1007，y≈130..262）
CARD = {"classic": (586, 185), "fresh": (752, 185), "upstream": (925, 185)}

# 采样点：标题条 / 侧栏 / 任务栏 / 桌面壁纸（三套主题应两两明显不同）
# 任务栏取 (1000,1012)：避开居中的当前窗任务栏按钮（其高亮带随窗口宽度浮动）
SAMPLES = [("titlebar", (300, 30)), ("sidebar", (290, 400)),
           ("taskbar", (1000, 1012)), ("desk", (60, 900))]

# 期望色（取自 skin-292 r2/r3 取证图）
EXPECT = {
    "classic":  {"titlebar": "3A3A48", "sidebar": "3A3A48", "taskbar": "343441"},
    "fresh":    {"titlebar": "AAE3D2", "sidebar": "C8EADD", "taskbar": "B5E4DA"},
    "upstream": {"titlebar": "42699A", "sidebar": "9CA3AF", "taskbar": "2E4B76"},
}


def hexrgb(px):
    return "%02X%02X%02X" % px


def dist(a, b):
    return abs(a[0] - b[0]) + abs(a[1] - b[1]) + abs(a[2] - b[2])


def move_by(s, dx, dy, step=120, wait=0.22):
    while dx or dy:
        sx = max(-step, min(step, dx))
        sy = max(-step, min(step, dy))
        qd.cmd(s, "mouse_move %d %d" % (sx, sy), wait)
        dx -= sx
        dy -= sy


def click(s, dx, dy, settle=3.5):
    move_by(s, dx, dy)
    time.sleep(0.4)
    qd.cmd(s, "mouse_button 1", 0.35)   # 左键按下（卡片无 click_on_up → 按下即派发）
    time.sleep(0.2)
    qd.cmd(s, "mouse_button 0", 0.35)   # 松开
    time.sleep(settle)


def shot(s, png, timeout=10.0):
    ppm = png[:-4] + ".ppm"
    for p in (ppm, png):
        if os.path.exists(p):
            os.remove(p)
    qd.cmd(s, "screendump %s" % ppm, 1.0)
    deadline = time.time() + timeout
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    if not (os.path.exists(ppm) and os.path.getsize(ppm) > 0):
        return None
    im = Image.open(ppm).convert("RGB")
    im.save(png)
    try:
        os.remove(ppm)
    except OSError:
        pass
    return im


def read_serial(path):
    try:
        return open(path, "rb").read().decode("utf-8", "replace")
    except OSError:
        return ""


def main():
    iso = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else \
        os.path.join(REPO, "kernel_v25", "catos.iso")
    out = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else \
        os.path.join(REPO, "artifacts", "skin-292-click")
    if not os.path.exists(iso):
        print("NOT RUN: missing ISO", iso)
        return 2
    os.makedirs(out, exist_ok=True)
    serial = os.path.join(out, "skin-click.serial.log")
    if os.path.exists(serial):
        os.remove(serial)

    rep = []

    def R(line):
        print(line, flush=True)
        rep.append(line)

    R("iso %s" % iso)
    proc = sock = None
    rc = 1
    try:
        proc, sock = qd.boot(qd.find_qemu(), iso, PORT, disk=None,
                             serial=serial, extra_args=["-vga", "vmware"])
        qd.force_text(sock)
        if not qd.wait_for_prompt(sock, timeout=90.0):
            R("FAIL no shell prompt")
            rc = 3
        else:
            # 关键：不带 skin 关键字 → gui_probe_skin_override 保持 -1（真实路径）
            qd.type_text(sock, "gui shot-settings 1 0", wait=0.05)
            qd.sendkey(sock, "ret", wait=0.3)
            time.sleep(6.0)
            frames = {}
            im = shot(sock, os.path.join(out, "0-start-classic.png"))
            frames["classic"] = im
            if im is None:
                R("FAIL screendump 0-start-classic")
            # 依次点击：小清新 → 上游 → 原本
            seq = [("fresh", "1-fresh"), ("upstream", "2-upstream"), ("classic", "3-classic-again")]
            # HMP 只有相对位移：先怼到左上角 (0,0) 归零，再按绝对坐标走
            move_by(sock, -1200, -1200)
            time.sleep(0.5)
            prev = (0, 0)
            for name, tag in seq:
                tgt = CARD[name]
                click(sock, tgt[0] - prev[0], tgt[1] - prev[1], settle=4.0)
                prev = tgt
                im = shot(sock, os.path.join(out, "%s.png" % tag))
                frames[name + "@" + tag] = im
                if im is None:
                    R("FAIL screendump %s" % tag)

            txt = read_serial(serial)
            # 1) 串口：SETTINGS:skin= 三次，顺序 fresh / upstream / classic
            skin_lines = [l.split("SETTINGS:skin=", 1)[1].strip()
                          for l in txt.splitlines() if "SETTINGS:skin=" in l]
            R("serial SETTINGS:skin= %s" % ",".join(skin_lines))
            ok_serial = (skin_lines == ["fresh", "upstream", "classic"])
            R("%s serial skin order fresh,upstream,classic" %
              ("PASS" if ok_serial else "FAIL"))
            # 2) 延迟重开：每次切换一帧后 close+reopen → ST:path=open 至少 4 次
            opens = sum(1 for l in txt.splitlines() if l.startswith("ST:path=open"))
            n_w = txt.count("SETTINGS:write-fail")
            R("serial ST:path=open count=%d (expect >=4)  write-fail=%d" % (opens, n_w))
            ok_open = opens >= 4
            R("%s settings close+reopen after each click" %
              ("PASS" if ok_open else "FAIL"))
            bad = [b for b in BAD if b in txt]
            R("serial BAD=%s" % (",".join(bad) if bad else "-"))
            ok_bad = not bad

            # 3) 像素：三套主题的标题条/侧栏/任务栏采样与期望一致，且两两可区分
            ok_pix = True
            for name, fname in [("classic", "0-start-classic.png"),
                                ("fresh", "1-fresh.png"),
                                ("upstream", "2-upstream.png"),
                                ("classic", "3-classic-again.png")]:
                p = os.path.join(out, fname)
                if not os.path.exists(p):
                    ok_pix = False
                    continue
                img = Image.open(p).convert("RGB")
                got = {k: hexrgb(img.getpixel(pt)) for k, pt in SAMPLES}
                exp = EXPECT[name]
                hit = all(got[k] == v for k, v in exp.items())
                if not hit:
                    ok_pix = False
                R("pix %-22s %s expect(title/side/task)=%s/%s/%s : %s" % (
                    fname, " ".join("%s=%s" % (k, got[k]) for k, _ in SAMPLES),
                    exp["titlebar"], exp["sidebar"], exp["taskbar"],
                    "PASS" if hit else "FAIL"))
            # 4) 帧间差异：每次点击后整屏应有大范围重绘（窗口配色+任务栏+壁纸）
            pairs = [("0-start-classic.png", "1-fresh.png"),
                     ("1-fresh.png", "2-upstream.png"),
                     ("2-upstream.png", "3-classic-again.png")]
            ok_diff = True
            for a, b in pairs:
                pa, pb = os.path.join(out, a), os.path.join(out, b)
                if not (os.path.exists(pa) and os.path.exists(pb)):
                    ok_diff = False
                    continue
                ia = Image.open(pa).convert("RGB")
                ib = Image.open(pb).convert("RGB")
                da = ia.tobytes()
                db = ib.tobytes()
                diff = sum(1 for i in range(0, len(da), 3 * 7)
                           if dist(da[i:i + 3], db[i:i + 3]) > 24)
                total = len(da) // (3 * 7)
                pct = 100.0 * diff / total
                hit = pct >= 15.0
                if not hit:
                    ok_diff = False
                R("diff %s -> %s changed=%.1f%% %s" % (
                    a, b, pct, "PASS" if hit else "FAIL"))
            # 5) 回到 classic 后应与起始帧几乎一致（零漂移回归）
            pa, pb = os.path.join(out, "0-start-classic.png"), os.path.join(out, "3-classic-again.png")
            ok_rt = False
            if os.path.exists(pa) and os.path.exists(pb):
                ia = Image.open(pa).convert("RGB")
                ib = Image.open(pb).convert("RGB")
                da, db = ia.tobytes(), ib.tobytes()
                n = sum(1 for i in range(0, len(da), 3) if da[i:i + 3] != db[i:i + 3])
                pct = 100.0 * n / (len(da) // 3)
                ok_rt = pct <= 1.0
                R("classic round-trip 0-start vs 3-classic-again diff=%.3f%% %s" % (
                    pct, "PASS" if ok_rt else "FAIL"))

            rc = 0 if (ok_serial and ok_open and ok_bad and ok_pix and ok_diff and ok_rt) else 1
            R("RESULT=%s" % ("PASS" if rc == 0 else "FAIL"))
    except Exception as e:  # noqa
        R("EXC %r" % (e,))
        rc = 5
    finally:
        try:
            qd.kill_qemu(proc)
        except Exception:
            pass
        with open(os.path.join(out, "REPORT.txt"), "w", encoding="utf-8") as f:
            f.write("\n".join(rep) + "\n")
    return rc


if __name__ == "__main__":
    sys.exit(main())