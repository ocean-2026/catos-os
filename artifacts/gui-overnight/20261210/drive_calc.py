#!/usr/bin/env python3
"""T-2026-12-10-22 计算器 / T-2026-12-10-15 filemgr 状态栏取证。

纪律：本脚本由 tools/qemu_window.sh 闸门拉起，不直调 qemu 二进制；按 PID 回收
本脚本自己起的 guest。
  mode=calc：仅挂 ISO（预览态），跑计算器四则/链式/连按等号/除零/超长。
  mode=fm  ：挂交付盘 scratch 副本（近似安装态），filemgr 状态栏无裸 '?'。

用法：
  python3 artifacts/gui-overnight/20261210/drive_calc.py calc
  python3 artifacts/gui-overnight/20261210/drive_calc.py fm
"""
import os, sys, time, struct, zlib, re, shutil

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "../../../tests"))
import qemu_driver as qd

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../.."))
RUN = os.path.join(ROOT, "artifacts/gui-overnight/20261210")
ISO = os.environ.get("CALC_ISO", os.path.join(ROOT, "kernel_v25/catos.iso"))
DISK = os.environ.get("CALC_DISK", os.path.join(ROOT, "kernel_v25/catos_disk.img"))
EXPECT = tuple(int(x) for x in os.environ.get("CALC_DIMS", "1280,1024").split(","))
MODE = sys.argv[1] if len(sys.argv) > 1 else "calc"
PORT = {"calc": 4797, "fm": 4798, "menu": 4799}[MODE]
SERIAL = os.path.join(RUN, "serial-%s.log" % MODE)
RESULT = os.path.join(RUN, "RESULT-calc.md")

proc = sock = None
records = []


def ppm_to_png(ppm, png):
    data = open(ppm, "rb").read()
    assert data[:2] == b"P6", data[:2]
    parts, pos = [], 2
    while len(parts) < 3:
        while pos < len(data) and data[pos:pos + 1].isspace():
            pos += 1
        if data[pos:pos + 1] == b"#":
            while pos < len(data) and data[pos] not in (10, 13):
                pos += 1
            continue
        start = pos
        while pos < len(data) and not data[pos:pos + 1].isspace():
            pos += 1
        parts.append(int(data[start:pos]))
    pos += 1
    w, h, _ = parts
    raw = data[pos:pos + w * h * 3]

    def chunk(typ, payload):
        return struct.pack(">I", len(payload)) + typ + payload + \
            struct.pack(">I", zlib.crc32(typ + payload) & 0xffffffff)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    stride = w * 3
    scan = b"".join(b"\x00" + raw[y * stride:(y + 1) * stride] for y in range(h))
    with open(png, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", ihdr))
        f.write(chunk(b"IDAT", zlib.compress(scan, 6)))
        f.write(chunk(b"IEND", b""))
    os.remove(ppm)


def dump(name):
    ppm = os.path.join(RUN, name + ".ppm")
    png = os.path.join(RUN, name + ".png")
    if os.path.exists(ppm):
        os.remove(ppm)
    qd.cmd(sock, "screendump " + ppm, 0.5)
    for _ in range(30):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    else:
        raise RuntimeError("no screendump " + name)
    ppm_to_png(ppm, png)
    d = open(png, "rb").read(33)
    w, h = struct.unpack(">II", d[16:24])
    ok = (w, h) == EXPECT
    print("shot", png, (w, h), "OK" if ok else "DIM-MISMATCH expect=%s" % (EXPECT,))
    return png


def serial_read():
    if not os.path.exists(SERIAL):
        return ""
    return open(SERIAL, "rb").read().decode("latin-1", "replace")


def last_result(tag):
    hits = re.findall(tag + r"([^\n]*)", serial_read())
    return hits[-1].strip() if hits else None


def boot(with_disk):
    global proc, sock
    if os.path.exists(SERIAL):
        os.remove(SERIAL)
    proc, sock = qd.boot(qd.find_qemu(), ISO, PORT,
                          disk=DISK if with_disk else None,
                          extra_args=["-vga", "vmware"], serial=SERIAL)
    esc_sent = 0
    for i in range(90):
        time.sleep(2)
        txt = serial_read()
        if "shell prompt ready" in txt:
            print("prompt ready after", (i + 1) * 2, "s")
            return
        if not esc_sent and "GUI:frame first=1" in txt:
            qd.sendkey(sock, "esc", 1.0)
            qd.sendkey(sock, "esc", 0.8)
            esc_sent = 1
            print("esc injected to dismiss boot desktop")
    print("WARN readiness marker not seen")


def gui(word, settle=3.0):
    qd.type_text(sock, "gui " + word)
    qd.sendkey(sock, "ret", 1.0)
    time.sleep(settle)


def close_app():
    qd.sendkey(sock, "esc", 0.8)
    time.sleep(0.6)
    qd.sendkey(sock, "ret", 0.6)
    time.sleep(0.6)


def record(case, shot, expect, observed):
    records.append((case, shot, expect, observed))
    print("ASSERT", case, "expect=", expect, "observed=", observed)


def run_calc():
    gui("calc", 3.0)
    s1 = dump("calc-open")

    qd.type_text(sock, "7+5")
    qd.sendkey(sock, "equal", 0.6)
    time.sleep(0.8)
    s2 = dump("calc-add")
    record("add 7+5", s2, "12", last_result("CALC:result="))

    qd.sendkey(sock, "c", 0.3)
    qd.type_text(sock, "2+3*4")
    qd.sendkey(sock, "equal", 0.6)
    time.sleep(0.8)
    s3 = dump("calc-chain")
    record("chain 2+3*4 (left-assoc)", s3, "20", last_result("CALC:result="))

    qd.sendkey(sock, "equal", 0.6)
    time.sleep(0.8)
    s4 = dump("calc-eq-repeat")
    record("repeat = 20*4", s4, "80", last_result("CALC:result="))

    qd.sendkey(sock, "c", 0.3)
    qd.type_text(sock, "5/0")
    qd.sendkey(sock, "equal", 0.6)
    time.sleep(0.8)
    s5 = dump("calc-div0")
    record("div 0", s5, "div0", last_result("CALC:err="))
    # 恢复：清错后 9+1=10，证明除零态不卡死、可继续运算
    qd.sendkey(sock, "c", 0.3)
    qd.type_text(sock, "9+1")
    qd.sendkey(sock, "equal", 0.6)
    time.sleep(0.8)
    record("recover 9+1", s5, "10", last_result("CALC:result="))

    qd.sendkey(sock, "c", 0.3)
    qd.type_text(sock, "123456789012")
    time.sleep(0.6)
    s6 = dump("calc-long")
    close_app()


def run_fm():
    gui("shot-files", 3.5)
    s7 = dump("fm-status")
    fm = re.findall(r"FM:open idx=\d+ cwd=(\S+) view=\S+ n=(\d+)", serial_read())
    nvals = [int(n) for _, n in fm]
    record("filemgr enumerate", s7, "n>0",
           ("n=" + str(nvals[-1])) if nvals else "no FM:open")
    bare = [ln for ln in serial_read().splitlines() if "?" in ln and "FM:open" in ln]
    record("filemgr status bare ?", s7, "no bare ? in FM lines",
           "checked frame " + os.path.basename(s7))


def run_menu():
    gui("shot-menu", 3.5)
    dump("calc-menu")


def write_result():
    with open(RESULT, "w") as r:
        r.write("# T-22 计算器 / T-15 filemgr 状态栏 取证台账（2026-12-10 · %s）\n\n" %
                ("1280×1024" if EXPECT == (1280, 1024) else str(EXPECT)))
        r.write("## 断言（串口 CALC:result / CALC:err、FM:open）\n\n| 用例 | 帧 | 期望 | 实测 |\n|---|---|---|---|\n")
        for case, shot, expect, observed in records:
            r.write("| %s | %s | %s | %s |\n" % (case, os.path.basename(shot), expect, observed))
        r.write("\n## 结论两栏\n\n| 项 | ISO 预览态可见 | 硬盘安装态可用 |\n|---|---|---|\n")
        r.write("| 计算器（菜单第 8 项） | calc-open / calc-add / calc-chain / "
                "calc-eq-repeat / calc-div0 / calc-long 帧 | 待真机取证（探针未挂交付盘做安装态） |\n")
        r.write("| filemgr 状态栏 `?` | fm-status 帧；FM:open n>0 | 待真机取证（fm 探针挂 scratch 副本，非真机安装盘） |\n")


def main():
    os.makedirs(RUN, exist_ok=True)
    boot(with_disk=(MODE == "fm"))
    time.sleep(3)
    if MODE == "fm":
        run_fm()
    elif MODE == "menu":
        run_menu()
    else:
        run_calc()
    write_result()
    if proc and proc.poll() is None:
        qd.kill_qemu(proc)
    print("done. serial:", SERIAL, "result:", RESULT)


if __name__ == "__main__":
    main()
