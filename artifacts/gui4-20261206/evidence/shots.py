#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""GUI4 取证：canvas 演示（方块是否自己在动 / 背景整块上屏）+ 记事本关闭弹窗（圆角缺口）。

用法：
  G4_REPO=<repo> python3 shots.py canvas <tag>
  G4_REPO=<repo> python3 shots.py dlg    <tag>

要点：
- 无盘启动（带盘镜像会直接进桌面，拿不到 shell 提示符）。
- 串口走 unix socket。实测 GUI 接管后内核串口静音（停在 ~2KB），所以几何不依赖
  [corner] 探针，直接从帧缓冲定位；判据是"左右边框像素列连续、直边段缺口行数=0"。
"""
import os
import socket
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.environ.get("G4_REPO") or os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
BORDER_DARK = 40


def shoot(s, ppm):
    q.cmd(s, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    return ppm


def ppm_rgb(path):
    with open(path, "rb") as f:
        data = f.read()
    assert data[:2] == b"P6", "not P6: %s" % path
    pos, vals = 2, []
    while len(vals) < 3:
        while data[pos:pos + 1].isspace():
            pos += 1
        if data[pos:pos + 1] == b"#":
            while data[pos:pos + 1] not in (b"\n", b""):
                pos += 1
            continue
        n = 0
        while data[pos:pos + 1].isdigit():
            n = n * 10 + int(data[pos:pos + 1])
            pos += 1
        vals.append(n)
    pos += 1
    w, h, _mx = vals
    px = data[pos:pos + w * h * 3]
    rows = []
    for y in range(h):
        off = y * w * 3
        rows.append([(px[off + 3 * x], px[off + 3 * x + 1], px[off + 3 * x + 2])
                     for x in range(w)])
    return w, h, rows


def crop(src, out, box=None, scale=1):
    from PIL import Image
    im = Image.open(src).convert("RGB")
    if box:
        im = im.crop(box)
    if scale > 1:
        im = im.resize((im.width * scale, im.height * scale), Image.NEAREST)
    im.save(out)
    return out


def find_light_rect(rows, w, h, thresh=150, min_area=600):
    """找选中态按钮的高亮填充（88x24 按钮里扣掉 1px 边框 => 86x22）。
    返回按钮外框 (x-1, y-1, 88, 24)；尺寸不合的一律丢弃（桌面/标题栏也有亮块）。"""
    seen = set()
    best = None
    for y in range(h):
        row = rows[y]
        for x in range(w):
            if (x, y) in seen or max(row[x]) < thresh:
                continue
            stack = [(x, y)]
            xs0, xs1, ys0, ys1 = x, x, y, y
            seen.add((x, y))
            while stack:
                cx, cy = stack.pop()
                xs0 = min(xs0, cx); xs1 = max(xs1, cx)
                ys0 = min(ys0, cy); ys1 = max(ys1, cy)
                for nx, ny in ((cx + 1, cy), (cx - 1, cy), (cx, cy + 1), (cx, cy - 1)):
                    if 0 <= nx < w and 0 <= ny < h and (nx, ny) not in seen:
                        if max(rows[ny][nx]) >= thresh:
                            seen.add((nx, ny))
                            stack.append((nx, ny))
            bw, bh = xs1 - xs0 + 1, ys1 - ys0 + 1
            area = bw * bh
            if area < min_area:
                continue
            if not (80 <= bw <= 92 and 18 <= bh <= 26):
                continue
            if best is None or area > best[4]:
                best = (xs0 - 1, ys0 - 1, 88, 24, area)
    return best[:4] if best else None


def modal(col):
    from collections import Counter
    return Counter(col).most_common(1)[0][0]


def dev(c, m):
    return max(abs(c[0] - m[0]), abs(c[1] - m[1]), abs(c[2] - m[2]))


def border_assert(rows, w, h, blocks, out_txt):
    """沿每块左右边界像素列逐行扫：直边段（去掉四角 r 行）内偏离该列众数的行数
    必须为 0。机械判据，不靠肉眼。"""
    lines, ok_all = [], True
    for b in blocks:
        x, y, bw, bh = b["x"], b["y"], b["w"], b["h"]
        rr = max(b["r"])
        if x < 0 or y < 0 or x + bw > w or y + bh > h:
            lines.append("SKIP id=%s rect=(%d,%d,%d,%d) 超出屏幕" % (b["id"], x, y, bw, bh))
            continue
        for side, cx in (("L", x), ("R", x + bw - 1)):
            y0, y1 = y + rr, y + bh - rr
            if y1 - y0 < 4:
                y0, y1 = y + 2, y + bh - 2
            col = [rows[yy][cx] for yy in range(y0, y1)]
            m = modal(col)
            bad = [y0 + i for i, c in enumerate(col) if dev(c, m) > BORDER_DARK]
            full = [rows[yy][cx] for yy in range(y, y + bh)]
            nall = sum(1 for c in full if dev(c, m) > BORDER_DARK)
            if bad:
                ok_all = False
            lines.append("%s id=%-6s %s x=%d 行=%d..%d 缺口行数=%d %s (含角区共%d) "
                         "r=%d w=%d h=%d straight=%d"
                         % ("PASS" if not bad else "FAIL", b["id"], side, cx, y0, y1 - 1,
                            len(bad), bad[:8], nall, rr, bw, bh, bw - 2 * rr))
    lines.append("BORDER_ASSERT = %s" % ("PASS" if ok_all else "FAIL"))
    with open(out_txt, "w") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines))
    return ok_all



# ---------------------------------------------------------------- FAT16 回读
def fat_read(img, path):
    """从裸盘按路径读文件内容（自动识别 FAT16/FAT32，分区起始扇区 1）。
    返回 dict(content=bytes|None, size=int|None, note=str)。"""
    import struct
    f = open(img, "rb")
    try:
        f.seek(512)
        b = f.read(512)
        if len(b) < 512 or b[510:512] != b"\x55\xaa":
            return {"content": None, "size": None, "note": "no boot sector"}
        bps, spc, rsv, nfat = struct.unpack_from("<HBHB", b, 11)
        rootn = struct.unpack_from("<H", b, 17)[0]
        fatsz = struct.unpack_from("<H", b, 22)[0]
        fstype = b[54:62].decode("latin1", "replace").strip(" \x00")
        fat32 = fatsz == 0
        if fat32:
            fatsz = struct.unpack_from("<I", b, 36)[0]
            root_clus = struct.unpack_from("<I", b, 44)[0]
            fstype = b[82:90].decode("latin1", "replace").strip(" \x00")
        fat_off = 512 + rsv * bps
        root_off = 512 + (rsv + nfat * fatsz) * bps
        data_off = root_off + rootn * 32
        f.seek(fat_off)
        fat = f.read(fatsz * bps)
        entsz = 4 if fat32 else 2
        mask = 0x0FFFFFFF if fat32 else 0xFFFF

        def chain(clus):
            out, guard = [], 0
            while 2 <= clus < (0x0FFFFFF8 if fat32 else 0xFFF8) and guard < 8192:
                out.append(clus)
                clus = struct.unpack_from("<I" if fat32 else "<H", fat, clus * entsz)[0] & mask
                guard += 1
            return out

        def read_clus(clus):
            f.seek(data_off + (clus - 2) * spc * bps)
            return f.read(spc * bps)

        def listing(clus, is_root):
            if is_root and not fat32:
                f.seek(root_off)
                return f.read(rootn * 32)
            out = b""
            for c in chain(clus):
                out += read_clus(c)
            return out

        parts = [p for p in path.replace("\\", "/").split("/") if p]
        cur = root_clus if fat32 else 0
        is_root = True
        for idx, comp in enumerate(parts):
            want = comp.upper()
            base, ext = (want.split(".", 1) + [""])[:2] if "." in want else (want, "")
            wb, we = base[:8].rstrip(), ext[:3].rstrip()
            data = listing(cur, is_root)
            hit = None
            # CatOS 的 FAT 写法把名字截到 8 字符、扩展名列留空（实测 /etc/AUTOSTAR），
            # 所以先按基名匹配、扩展名空也算命中，再优先取扩展名完全一致的那条。
            for i in range(len(data) // 32):
                e = data[i * 32:(i + 1) * 32]
                if e[0] == 0:
                    break
                if e[0] == 0xE5 or (e[11] & 0x0F):
                    continue
                nb = e[0:8].decode("latin1").rstrip().upper()
                ne = e[8:11].decode("latin1").rstrip().upper()
                if nb == wb and ne == we:
                    hit = e
                    break
                if hit is None and nb == wb:
                    hit = e
            if hit is None:
                return {"content": None, "size": None,
                        "note": "%s: not found (%s)" % (comp, fstype)}
            is_root = False
            cur = struct.unpack_from("<H", hit, 26)[0]
            if fat32:
                cur = (cur | (struct.unpack_from("<H", hit, 20)[0] << 16))
            size = struct.unpack_from("<I", hit, 28)[0]
            if idx == len(parts) - 1:
                body = b""
                for c in chain(cur):
                    body += read_clus(c)
                return {"content": body[:size], "size": size, "note": fstype}
        return {"content": None, "size": None, "note": "empty path"}
    finally:
        f.close()


def fat_delete_entry(img, path):
    """把某个 8.3 条目的首字节改成 0xE5（软删）。用于去掉 /etc/autostart，
    让带盘启动停在 shell 而不是直接进桌面。"""
    import struct
    f = open(img, "r+b")
    try:
        f.seek(512)
        b = f.read(512)
        bps, spc, rsv, nfat = struct.unpack_from("<HBHB", b, 11)
        fatsz = struct.unpack_from("<I", b, 36)[0]
        fat_off = 512 + rsv * bps
        data_off = 512 + (rsv + nfat * fatsz) * bps
        f.seek(fat_off)
        fat = f.read(fatsz * bps)

        def chain(c):
            out = []
            while 2 <= c < 0x0FFFFFF8:
                out.append(c)
                c = struct.unpack_from("<I", fat, c * 4)[0] & 0x0FFFFFFF
            return out

        def find(dir_clus, base):
            for c in chain(dir_clus):
                off = data_off + (c - 2) * spc * bps
                f.seek(off)
                d = f.read(spc * bps)
                for i in range(len(d) // 32):
                    e = d[i * 32:(i + 1) * 32]
                    if e[0] == 0:
                        return None
                    if e[0] == 0xE5:
                        continue
                    if e[0:8].decode("latin1").rstrip().upper() == base.upper()[:8]:
                        return off + i * 32, struct.unpack_from("<H", e, 26)[0]
            return None

        hit = find(2, "ETC")
        if not hit:
            return "no /etc"
        hit2 = find(hit[1], path.split("/")[-1])
        if not hit2:
            return "no entry"
        f.seek(hit2[0])
        f.write(b"\xE5")
        return "deleted"
    finally:
        f.close()


def main():
    what = sys.argv[1] if len(sys.argv) > 1 else "canvas"
    tag = sys.argv[2] if len(sys.argv) > 2 else what
    art = os.path.join(HERE, tag)
    os.makedirs(art, exist_ok=True)
    serial = os.path.join(art, "serial.log")
    sock_path = os.path.join(art, "ser.sock")
    for f in (serial, sock_path):
        if os.path.exists(f):
            os.remove(f)
    buf, stop = [], threading.Event()

    def ser_pump():
        deadline, cs = time.time() + 25, None
        while time.time() < deadline and cs is None:
            try:
                cs = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                cs.connect(sock_path)
            except OSError:
                cs = None
                time.sleep(0.15)
        if cs is None:
            return
        cs.settimeout(0.5)
        while not stop.is_set():
            try:
                chunk = cs.recv(65536)
                if not chunk:
                    break
                buf.append(chunk)
            except socket.timeout:
                continue
            except OSError:
                break
        try:
            cs.close()
        except Exception:
            pass

    threading.Thread(target=ser_pump, daemon=True).start()
    disk = None
    if what == "save":
        import shutil
        disk = os.path.join(art, "disk.img")
        shutil.copyfile(os.path.join(REPO, "kernel_v25", "catos_disk.img"), disk)
        print("AUTOSTART", fat_delete_entry(disk, "/etc/autostart"))
    qemu = q.find_qemu(None)
    proc, s = q.boot(qemu, ISO, 4629 + {"canvas": 0, "dlg": 1, "enter": 2, "save": 3}[what],
                     disk=disk, drive_cache="writethrough" if disk else None,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                 "-serial", "unix:%s,server,nowait" % sock_path])
    disk_read = getattr(q.boot, "staged_disk", None) or disk
    print("STAGED_DISK %s" % disk_read)
    try:
        q.force_text(s, settle=10)
        if not q.wait_for_prompt(s, timeout=150):
            raise RuntimeError("no shell prompt")
        if what == "save":
            # D 判据（带盘）：连续两次 Ctrl+S，各落一次盘；断电式收机后离线回读
            # FAT32，内容与 size 必须对得上（旧 bug 第二次保存写进 stale 句柄）。
            q.type_text(s, "gui notepad /t.txt", 0.05)
            q.sendkey(s, "ret", 1.5)
            time.sleep(3.0)
            q.type_text(s, "one", 0.12)
            time.sleep(0.5)
            q.sendkey(s, "ctrl-s", 1.5)
            q.type_text(s, "two", 0.12)
            time.sleep(0.5)
            q.sendkey(s, "ctrl-s", 2.0)
            shoot(s, os.path.join(art, "save-screen.ppm"))
            try:
                q.cmd(s, "system_powerdown", 0.5)   # 走 ACPI 关机，让内核有机会 sync
                for _ in range(40):
                    if proc.poll() is not None:
                        print("GUEST_SHUTDOWN rc=%r" % proc.returncode)
                        break
                    time.sleep(0.5)
                else:
                    print("GUEST_SHUTDOWN timeout(20s)")
            except Exception as e:
                print("POWERDOWN_ERR %r" % e)
            crop(os.path.join(art, "save-screen.ppm"),
                 os.path.join(art, "save-screen.png"), box=(140, 100, 700, 400), scale=1)
        elif what == "enter":
            # C 判据：记事本里按回车不得被桌面抢走（抢走会重开同一文件、内容清空）。
            # 只看帧缓冲：回车前后文本区"墨量"必须基本不变。
            q.type_text(s, "gui notepad", 0.05)
            q.sendkey(s, "ret", 1.5)
            time.sleep(2.0)
            q.type_text(s, "abc", 0.1)
            time.sleep(0.5)
            pa = shoot(s, os.path.join(art, "enter-a.ppm"))
            q.sendkey(s, "ret", 1.0)
            time.sleep(0.6)
            pb = shoot(s, os.path.join(art, "enter-b.ppm"))
            w, h, ra = ppm_rgb(pa)
            _w, _h, rb = ppm_rgb(pb)
            box = (150, 100, 640, 420)      # 记事本窗口正文区（1280x1024 屏）
            ink_a = ink_b = 0
            for y in range(box[1], min(box[3], h)):
                for x in range(box[0], min(box[2], w)):
                    if max(ra[y][x]) > 150:
                        ink_a += 1
                    if max(rb[y][x]) > 150:
                        ink_b += 1
            print("ENTER_INK a=%d b=%d ratio=%.3f" % (ink_a, ink_b, ink_b / max(ink_a, 1)))
            keep = ink_b >= ink_a * 0.9
            print("ENTER_ASSERT = %s（回车后文本仍在，未被桌面抢键清空）"
                  % ("PASS" if keep else "FAIL"))
            open(os.path.join(art, "assert.txt"), "w").write(
                "ENTER_INK a=%d b=%d ratio=%.3f\nENTER_ASSERT=%s\n"
                % (ink_a, ink_b, ink_b / max(ink_a, 1), "PASS" if keep else "FAIL"))
            for src, name in ((pa, "enter-a.png"), (pb, "enter-b.png")):
                crop(src, os.path.join(art, name), box=box, scale=1)
        elif what == "canvas":
            q.type_text(s, "gui canvas", 0.05)
            q.sendkey(s, "ret", 1.5)
            time.sleep(3.0)
            p1 = shoot(s, os.path.join(art, "canvas-a.ppm"))
            t0 = time.time()
            time.sleep(1.5)                      # 无鼠标无 hover：方块应自己推进
            p2 = shoot(s, os.path.join(art, "canvas-b.ppm"))
            print("CANVAS_GAP_SEC %.2f" % (time.time() - t0))
            w, h, ra = ppm_rgb(p1)
            _w, _h, rb = ppm_rgb(p2)
            diff = sum(1 for y in range(0, h, 2) for x in range(0, w, 2)
                       if dev(ra[y][x], rb[y][x]) > 12)
            print("CANVAS_DIFF_PX %d (1/4 全屏采样)" % diff)
            for src, name in ((p1, "canvas-a.png"), (p2, "canvas-b.png")):
                crop(src, os.path.join(art, name), box=(140, 60, 420, 300), scale=2)
        else:
            q.type_text(s, "gui notepad", 0.05)
            q.sendkey(s, "ret", 1.5)
            time.sleep(2.0)
            q.type_text(s, "abc", 0.08)
            time.sleep(0.4)
            q.sendkey(s, "esc", 1.0)
            time.sleep(0.6)
            t0 = time.time()
            p = shoot(s, os.path.join(art, "dlg.ppm"))
            print("DLG_SHOT_DELAY_SEC %.2f" % (time.time() - t0))
            w, h, rows = ppm_rgb(p)
            b1 = find_light_rect(rows, w, h)
            blocks = []
            if b1:
                x1, y1, bw1, bh1 = b1
                print("LIGHT_RECT x=%d y=%d w=%d h=%d (选中态按钮)" % b1)
                dx, dy = x1 - 10, y1 - 37
                blocks = [
                    {"id": "DLG", "x": dx, "y": dy, "w": 300, "h": 120, "r": [16]},
                    {"id": "SAVE", "x": x1, "y": y1, "w": 88, "h": 24, "r": [8]},
                    {"id": "NOSAVE", "x": x1 + 94, "y": y1, "w": 88, "h": 24, "r": [8]},
                    {"id": "CANCEL", "x": x1 + 188, "y": y1, "w": 88, "h": 24, "r": [8]},
                ]
                with open(os.path.join(art, "probes.txt"), "w") as f:
                    for b in blocks:
                        f.write("%s x=%d y=%d w=%d h=%d\n"
                                % (b["id"], b["x"], b["y"], b["w"], b["h"]))
                for b in blocks:
                    crop(p, os.path.join(art, "blk-%s-2x.png" % b["id"]),
                         box=(b["x"] - 2, b["y"] - 2, b["x"] + b["w"] + 2, b["y"] + b["h"] + 2),
                         scale=2)
                crop(p, os.path.join(art, "dlg-2x.png"),
                     box=(dx - 4, dy - 4, dx + 304, dy + 124), scale=2)
            else:
                print("WARN 未找到亮底按钮，几何定位失败")
            # 只对"带 1px 边框"的块做连续性断言：弹窗本体 + 三颗按钮。
            # 标题文字块 border_w=0，没有边框列，断言它没有意义。
            border_assert(rows, w, h, blocks, os.path.join(art, "assert.txt"))
    finally:
        q.kill_qemu(proc)
        time.sleep(0.3)
        stop.set()
        with open(serial, "wb") as f:
            f.write(b"".join(buf))

    if what == "save" and disk:
        r = fat_read(disk_read, "/t.txt")
        body = r["content"] or b""
        ok = body == b"onetwo"
        print("SAVE_READBACK content=%r size=%s (%s)" % (body, r["size"], r["note"]))
        print("SAVE_ASSERT = %s" % ("PASS" if ok else "FAIL"))
        with open(os.path.join(art, "assert.txt"), "w") as f:
            f.write("content=%r size=%s\nSAVE_ASSERT=%s\n"
                    % (body, r["size"], "PASS" if ok else "FAIL"))
    txt = open(serial, errors="replace").read()
    hints = [l for l in txt.splitlines()
             if l.startswith("[corner]") or l.startswith("[cv]")]
    with open(os.path.join(art, "hints.txt"), "w") as f:
        f.write("\n".join(hints[-80:]) + "\n")
    print("SERIAL_BYTES %d HINTS %d" % (len(txt), len(hints)))


if __name__ == "__main__":
    main()
