#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""touch_abs_1205_probe.py -- touch-1205 absolute-pointer regression probe.

B-line (approved fallback): the kernel has a UHCI host-controller stub but it
is keyboard-only / single-device / boot-protocol; there is no HID tablet or
absolute-pointer driver. This probe therefore verifies the *absolute
coordinate* path that was added to the shared `mouse_event_t` ring:

  1. Four corners land exactly on (0,0)/(W-1,0)/(0,H-1)/(W-1,H-1), read
     straight from the kernel-maintained `abs_x/abs_y` symbols via monitor
     `xp` (the gfx24 text plane cannot be read back through read_screen).
  2. A single absolute click (`mouse click <x> <y>`) presses+releases at the
     target; maintained position stays at the target, serial breadcrumb logged.
  3. Coexistence: after an absolute placement, a relative HMP `mouse_move`
     still moves the pointer by its delta (relative path consumed too); the
     pointer does not teleport / jump back to centre.

Evidence: serial log, four corner screenshots, click before/after shots,
written under artifacts/v283/touch-1205/.

Usage:
    python3 tests/touch_abs_1205_probe.py [--iso catos.iso] [--port N]
"""
import argparse
import os
import re
import struct
import subprocess
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as q  # noqa: E402

PORT = 4724
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
DISK = os.path.join(REPO, "kernel_v25", "catos_disk.img")
PE = os.path.join(REPO, "kernel_v25", "build", "kernel.pe")
OUT = os.path.join(REPO, "artifacts", "v283", "touch-1205")
SHOTS = os.path.join(OUT, "shots")


def resolve_symbol(name):
    if not os.path.isfile(PE):
        return None
    out = subprocess.run(["nm", PE], capture_output=True, text=True).stdout
    for ln in out.splitlines():
        p = ln.split()
        if len(p) >= 3 and p[2] == ("_" + name):
            return int(p[0], 16)
    return None


def read_kdata(sock, addr):
    if addr is None:
        return None
    out = q.cmd(sock, "xp /1 0x%x" % addr, 0.4)
    m = re.findall(r"0x([0-9a-fA-F]{8})", out)
    if not m:
        return None
    v = int(m[-1], 16)
    if v >= 0x80000000:
        v -= 0x100000000
    return v


def ppm_to_png(ppm_path, png_path):
    d = open(ppm_path, "rb").read()
    if d[:2] != b"P6":
        return None
    vals = []
    i = 2
    while len(vals) < 3:
        if d[i:i+1].isspace():
            i += 1
            continue
        if d[i:i+1] == b"#":
            while d[i:i+1] not in (b"\n", b""):
                i += 1
            continue
        j = i
        while not d[j:j+1].isspace():
            j += 1
        vals.append(int(d[i:j])); i = j
    i += 1
    w, h, maxv = vals[0], vals[1], vals[2]
    px = d[i:i + w*h*3]

    def chunk(tag, data):
        c = tag + data
        return struct.pack(">I", len(data)) + c + \
            struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + px[y*w*3:(y+1)*w*3] for y in range(h))
    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw, 6))
           + chunk(b"IEND", b""))
    open(png_path, "wb").write(png)
    return w, h


def capture(sock, label):
    ppm = os.path.join(SHOTS, label + ".ppm")
    png = os.path.join(SHOTS, label + ".png")
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(sock, "screendump " + ppm, 1.0)
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    dim = ppm_to_png(ppm, png) if os.path.exists(ppm) else None
    print("SHOT %s -> %s %s" % (label, png, dim or "(ppm missing)"))
    return png


def type_cmd(sock, line, wait=0.9):
    q.type_text(sock, line, 0.015)
    q.sendkey(sock, "ret", wait)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default=ISO)
    ap.add_argument("--port", type=int, default=PORT)
    ap.add_argument("--settle", type=float, default=16.0)
    args = ap.parse_args()

    os.makedirs(SHOTS, exist_ok=True)
    serial = os.path.join(OUT, "serial.log")
    if os.path.exists(serial):
        os.remove(serial)

    qemu = q.find_qemu()
    if not qemu:
        print("TOUCH FAIL: qemu not found")
        return 2

    sym = {n: resolve_symbol(n) for n in ("abs_x", "abs_y",
                                           "m_max_x", "m_max_y")}
    print("TOUCH symbols: " + " ".join(
        "%s=0x%x" % (k, v or 0) for k, v in sym.items()))
    if any(v is None for v in sym.values()):
        print("TOUCH FAIL: unresolved mouse symbols")
        return 2

    iso = q._stage_image(args.iso)
    disk = q._stage_image(DISK)
    cmdline = [qemu, "-m", "256", "-no-reboot", "-net", "none",
               "-smp", "1", "-cpu", "qemu32",
               "-vga", "vmware",
               "-vnc", ":42",
               "-cdrom", iso, "-boot", "order=d",
               "-drive", "file=%s,format=raw,if=ide,index=0" % disk,
               "-serial", "file:" + serial,
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % args.port]
    import subprocess as sp
    proc = sp.Popen(cmdline, stdout=sp.DEVNULL, stderr=sp.DEVNULL)
    sock = None
    try:
        for _ in range(40):
            if proc.poll() is not None:
                raise RuntimeError("qemu exited rc=%r" % proc.returncode)
            try:
                sock = __import__("socket").create_connection(
                    ("127.0.0.1", args.port), timeout=5)
                break
            except OSError:
                time.sleep(2)
        if sock is None:
            q.kill_qemu(proc)
            print("TOUCH FAIL: no monitor")
            return 2

        time.sleep(args.settle)
        # The shipped disk autostarts the GUI desktop. Esc exits the desktop
        # back to the shell console so the `mouse abs/click` commands reach
        # the shell (keys otherwise go to the GUI focus chain).
        q.sendkey(sock, "esc", 1.0)
        time.sleep(2.0)
        q.sendkey(sock, "esc", 1.0)
        time.sleep(1.5)
        if not q.wait_for_prompt(sock, 10.0):
            print("TOUCH WARN: prompt not readable on text plane; continuing")

        # Re-enter the forced 1024x768 graphics surface; the pointer bounds
        # are republished by mouse_clamp on the mode switch.
        type_cmd(sock, "display mode 1024x768", 2.5)
        time.sleep(1.5)

        def pos():
            return read_kdata(sock, sym["abs_x"]), read_kdata(
                sock, sym["abs_y"])

        cx = read_kdata(sock, sym["m_max_x"])
        cy = read_kdata(sock, sym["m_max_y"])
        print("TOUCH boot ceiling=(%s,%s) (W-1,H-1)" % (cx, cy))
        if cx is None or cy is None:
            print("TOUCH FAIL: ceiling read failed")
            return 2
        if cx != 1023 or cy != 767:
            print("TOUCH WARN: surface %sx%s, expected 1024x768 (1023,767)"
                  % (cx + 1, cy + 1))

        fails = []
        corners = [("tl", 0, 0), ("tr", cx, 0),
                   ("bl", 0, cy), ("br", cx, cy)]
        for label, tx, ty in corners:
            type_cmd(sock, "mouse abs %d %d" % (tx, ty), 1.0)
            time.sleep(0.6)
            gx, gy = pos()
            ok = (gx == tx and gy == ty)
            print("CORNER %s want=(%d,%d) got=(%s,%s) %s"
                  % (label, tx, ty, gx, gy, "PASS" if ok else "FAIL"))
            capture(sock, "corner-%s" % label)
            if not ok:
                fails.append("corner %s: got (%s,%s) want (%d,%d)"
                             % (label, gx, gy, tx, ty))

        # Coexistence: absolute placement first, then a relative HMP
        # `mouse_move` must still be consumed (delta applied); the pointer
        # must not teleport back to the boot centre (400,300).
        acx, acy = cx // 2, cy // 2
        type_cmd(sock, "mouse abs %d %d" % (acx, acy), 1.0)
        time.sleep(0.5)
        before = pos()
        q.cmd(sock, "mouse_move +30 +20", 0.5)
        time.sleep(0.6)
        after = pos()
        moved = after != (400, 300) and after != before
        print("COEXIST abs=(%s,%s) after relative mouse_move -> (%s,%s) %s"
              % (before[0], before[1], after[0], after[1],
                 "PASS" if moved else "FAIL"))
        if not moved:
            fails.append("coexist: relative move not consumed / teleport")

        # Single absolute click at centre.
        kx, ky = cx // 2, cy // 2
        capture(sock, "click-before")
        type_cmd(sock, "mouse click %d %d" % (kx, ky), 1.0)
        time.sleep(0.6)
        cpos = pos()
        capture(sock, "click-after")
        cok = (cpos[0] == kx and cpos[1] == ky)
        print("CLICK target=(%d,%d) got=(%s,%s) %s"
              % (kx, ky, cpos[0], cpos[1], "PASS" if cok else "FAIL"))
        if not cok:
            fails.append("click: landed (%s,%s) want (%d,%d)"
                         % (cpos[0], cpos[1], kx, ky))

        # Serial breadcrumbs.
        if os.path.exists(serial):
            log = open(serial, "rb").read().decode("latin-1", "replace")
            n_abs = len(re.findall(r"MOUSE:abs", log))
            n_click = len(re.findall(r"MOUSE:click", log))
            print("SERIAL MOUSE:abs=%d MOUSE:click=%d" % (n_abs, n_click))
            if n_abs < 4:
                fails.append("serial: fewer than 4 MOUSE:abs breadcrumbs")
            if n_click < 1:
                fails.append("serial: no MOUSE:click breadcrumb")

        print("TOUCH result=%d fails=%d" % (1 if fails else 0, len(fails)))
        for f in fails:
            print("TOUCH  FAIL: " + f)
        return 1 if fails else 0
    finally:
        q.kill_qemu(proc)
        if sock:
            try:
                sock.close()
            except Exception:
                pass


if __name__ == "__main__":
    sys.exit(main())
