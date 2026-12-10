#!/usr/bin/env python3
"""关闭钮真机探针（2026-12-10）。

背景：titlebar 三色圆点曾把 `usr` 占成 kind（0=关/1=最小/2=全屏），而
filemgr / browser / term 的 on_close 都靠 `b->usr` 回取实例指针 → 读到 0
判空 return，表现为"点关闭钮没反应"。修复后 usr 归还调用方。

本探针不做几何假设：先在 screendump 里按关钮颜色（0xE5484D）找出最右一团
红像素，点它的中心，然后核：
  1) 串口出现 `<APP>:close idx=0`
  2) 点击后该团红像素消失（窗口真的没了，不是只掉焦点）

用法：
  python3 tests/closebtn_probe.py artifacts/closebtn-<ts> --app files
  python3 tests/closebtn_probe.py <outdir> --app term|browser|images
"""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qemu_driver as qd  # noqa: E402

PORT = 4493
RED = (0xE5, 0x48, 0x4D)


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    # P6\n<w> <h>\n<max>\n<bin>
    idx = 0
    fields = []
    while len(fields) < 4:
        while data[idx:idx + 1].isspace():
            idx += 1
        if data[idx:idx + 1] == b'#':
            while data[idx:idx + 1] != b'\n':
                idx += 1
            continue
        start = idx
        while not data[idx:idx + 1].isspace():
            idx += 1
        fields.append(data[start:idx])
    idx += 1
    w, h = int(fields[1]), int(fields[2])
    bpp = 3 if fields[0] == b'P6' else 3
    return w, h, data[idx:], bpp


def red_clusters(w, h, px):
    """返回关钮色像素的连通块包围盒列表（只做粗聚类：按行扫描聚合）。"""
    pts = []
    for y in range(h):
        row = y * w * 3
        for x in range(w):
            o = row + x * 3
            if (abs(px[o] - RED[0]) <= 6 and abs(px[o + 1] - RED[1]) <= 6
                    and abs(px[o + 2] - RED[2]) <= 6):
                pts.append((x, y))
    if not pts:
        return []
    # 简单聚类：按 x 方向 24px 内、y 方向 24px 内归并
    clusters = []
    for (x, y) in pts:
        hit = None
        for c in clusters:
            if c[0] - 24 <= x <= c[2] + 24 and c[1] - 24 <= y <= c[3] + 24:
                hit = c
                break
        if hit:
            hit[0] = min(hit[0], x); hit[1] = min(hit[1], y)
            hit[2] = max(hit[2], x); hit[3] = max(hit[3], y)
        else:
            clusters.append([x, y, x, y])
    return clusters


def shot(s, path):
    ppm = path[:-4] + ".ppm"
    if os.path.exists(ppm):
        os.remove(ppm)
    qd.cmd(s, "screendump " + ppm, wait=1.0)
    deadline = time.time() + 15
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    from PIL import Image
    Image.open(ppm).convert("RGB").save(path)
    return path


def serial_text(serial):
    if not os.path.exists(serial):
        return ""
    with open(serial, "r", errors="ignore") as f:
        return f.read()


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "artifacts/closebtn-probe"
    app = "files"
    if "--app" in sys.argv:
        app = sys.argv[sys.argv.index("--app") + 1]
    os.makedirs(out, exist_ok=True)
    iso = "kernel_v25/catos.iso"
    serial = os.path.join(out, "serial-%s.log" % app)
    disk = "/tmp/closebtn-disk-%s.img" % app
    subprocess.call([sys.executable, "kernel_v25/build/mkdisk.py",
                     "-o", disk, "-m", "64"])
    q = qd.find_qemu()
    proc, s = qd.boot(q, iso, PORT, disk=disk, serial=serial)
    report = []
    try:
        got = qd.wait_for_prompt(s, timeout=45)
        if not got:
            # 本机 read_screen 对文本屏常取不到；串口已到 "S9 shell prompt ready"，
            # 按固定静默时间继续，不在此判失败。
            report.append("prompt-detect=miss (serial S9 ready, continue)")
            time.sleep(20)
        qd.type_text(s, "gui " + app, wait=0.3)
        qd.sendkey(s, "ret", wait=1.0)
        time.sleep(12)
        pre = shot(s, os.path.join(out, "pre-%s.png" % app))
        w, h, px, _ = read_ppm(pre[:-4] + ".ppm")
        cl = red_clusters(w, h, px)
        report.append("screen %dx%d red_clusters=%d" % (w, h, len(cl)))
        if not cl:
            report.append("FAIL no-close-dot")
        else:
            # 最右一团 = 关钮
            c = max(cl, key=lambda k: k[2])
            cx, cy = (c[0] + c[2]) // 2, (c[1] + c[3]) // 2
            report.append("close_dot rect %d,%d..%d,%d center=%d,%d"
                          % (c[0], c[1], c[2], c[3], cx, cy))
            # HMP 只有相对位移，且单次超 PS/2 9 位范围（±255）会被丢；分块推。
            def move_by(dx, dy):
                step = 120
                while dx or dy:
                    sx = max(-step, min(step, dx))
                    sy = max(-step, min(step, dy))
                    qd.cmd(s, "mouse_move %d %d" % (sx, sy), 0.3)
                    dx -= sx
                    dy -= sy
            move_by(-1200, -1200)      # 怼到左上角
            time.sleep(0.4)
            move_by(cx, cy)            # 走到圆点中心
            time.sleep(0.5)
            qd.cmd(s, "mouse_button 1", 0.6)
            time.sleep(0.3)
            qd.cmd(s, "mouse_button 0", 0.6)
            time.sleep(2.5)
            post = shot(s, os.path.join(out, "post-%s.png" % app))
            w2, h2, px2, _ = read_ppm(post[:-4] + ".ppm")
            left = red_clusters(w2, h2, px2)
            txt = serial_text(serial)
            close_lines = [l for l in txt.splitlines()
                           if re.search(r":close( idx=| )", l)]
            ok_serial = any((":close" in l) for l in close_lines)
            # 该团红色是否消失：新图在原点周围 32px 内是否还有同色
            gone = True
            for c2 in left:
                if c2[0] - 32 <= cx <= c2[2] + 32 and c2[1] - 32 <= cy <= c2[3] + 32:
                    gone = False
                    break
            report.append("serial_close=%s lines=%s" % (ok_serial, close_lines[-3:]))
            report.append("red_at_click_point_gone=%s clusters_after=%d"
                          % (gone, len(left)))
            report.append("RESULT=%s" % ("GREEN" if (ok_serial and gone) else "RED"))
    finally:
        txt = serial_text(serial)
        with open(os.path.join(out, "serial-tail-%s.txt" % app), "w") as f:
            f.write(txt[-6000:])
        qd.kill_qemu(proc)
        with open(os.path.join(out, "RESULT-%s.md" % app), "w") as f:
            f.write("\n".join(report) + "\n")
        print("\n".join(report))


if __name__ == "__main__":
    main()
