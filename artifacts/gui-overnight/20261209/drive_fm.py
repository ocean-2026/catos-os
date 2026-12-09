#!/usr/bin/env python3
"""UI-G2 取证据本：ISO 启动 → 逐态全屏 screendump（1024x768 / 1280x1024）。

用法：python3 artifacts/gui-overnight/20261209/drive_fm.py [boot|shots|all]
串口日志：artifacts/gui-overnight/20261209/serial-fm.log（含 FM:/GUI: 断言）
"""
import os, sys, time, socket, subprocess, struct, zlib, re

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../.."))
RUN = os.path.join(ROOT, "artifacts/gui-overnight/20261209")
ISO = os.path.join(ROOT, "kernel_v25/catos.iso")
QEMU = "/home/user/.local/bin/qemu-system-i386"
SHARE = "/home/user/qemu-local/root/usr/share/qemu"
PORT = 4792
serial = os.path.join(RUN, "serial-fm.log")

proc = sock = None


def cmd(c, wait=0.5, quiet=True):
    sock.sendall((c + "\n").encode())
    time.sleep(wait)
    sock.setblocking(False)
    time.sleep(0.15)
    chunks = []
    try:
        while True:
            try:
                b = sock.recv(65536)
            except BlockingIOError:
                break
            if not b:
                break
            chunks.append(b)
    finally:
        sock.setblocking(True)
    return b"".join(chunks).decode("latin-1", "replace")


def sendkey(k, wait=0.15):
    cmd("sendkey " + k, wait)


def type_text(text, wait=0.1):
    special = {" ": "spc", "-": "minus", "=": "equal", ".": "dot",
               "/": "slash", "\n": "ret", "_": "shift-minus",
               ":": "shift-semicolon"}
    for ch in text:
        k = special.get(ch)
        if k is None:
            k = "shift-%s" % ch.lower() if ch.isupper() else ch
        sendkey(k, wait)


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
    cmd("screendump " + ppm, 0.5)
    for _ in range(30):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    else:
        raise RuntimeError("no screendump " + name)
    ppm_to_png(ppm, png)
    print("shot", png)


def boot():
    global proc, sock
    if os.path.exists(serial):
        os.remove(serial)
    cmdline = [QEMU, "-L", SHARE, "-m", "256", "-no-reboot", "-net", "none",
               "-cdrom", ISO, "-boot", "d", "-display", "none", "-cpu", "qemu32",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
               "-serial", "file:" + serial]
    print("boot:", " ".join(cmdline))
    proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            sock = socket.create_connection(("127.0.0.1", PORT), timeout=5)
            break
        except OSError:
            time.sleep(2)
    if sock is None:
        raise RuntimeError("no monitor")
    for i in range(45):
        time.sleep(2)
        if os.path.exists(serial) and b"shell prompt ready" in open(serial, "rb").read():
            print("prompt ready after", (i + 1) * 2, "s")
            return
    print("WARN prompt marker not seen")


def run_case(case, shot, settle=3.0, esc=True, close_notepad=False):
    type_text("gui " + case)
    sendkey("ret", 1.0)
    time.sleep(settle)
    dump(shot)
    if close_notepad:
        sendkey("esc", 0.8)
        time.sleep(0.4)
    if esc:
        sendkey("esc", 0.8)
        time.sleep(1.0)


def shots_group(res, prefix):
    cmd("display mode " + res, 0.8)
    time.sleep(0.8)
    run_case("fm2", prefix + "-icon")
    run_case("fm2-list", prefix + "-list")
    run_case("fm2-sort", prefix + "-sort-size")
    run_case("fm2-menu", prefix + "-menu")
    run_case("fm2-props", prefix + "-props")
    run_case("fm2-collapse", prefix + "-sidebar-collapsed")
    run_case("fm2-empty", prefix + "-empty")
    run_case("fm2-tour", prefix + "-tour", settle=5.0)


def main():
    os.makedirs(RUN, exist_ok=True)
    boot()
    if "boot" in sys.argv:
        print("booted; monitor on", PORT)
        return
    cmd("theme dark", 0.8)
    shots_group("1024x768", "fm-1024")
    cmd("theme light", 0.8)
    run_case("fm2-list", "fm-1024-light-list")
    cmd("theme dark", 0.8)
    shots_group("1280x1024", "fm-1280")
    print("done. serial:", serial)


if __name__ == "__main__":
    main()
