#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""A7.4 frame-log probe: `FRAME` serial line carries dmg / z / clip.

Boots the kernel ISO, enables the frame log with `gui framelog on`, drives a
few GUI probe frames and parses the serial stream:

  P1  `gui framelog on` acknowledged on serial (`FRAME:log on`)
  P2  at least one FRAME line carries all required fields
      (t=, n=, px=, dmg=, z=, clip=)
  P3  every dmg/clip rectangle is normalized (w>0, h>0)
  P4  dmg rectangles are covered by the clip list (dmg subset of clip)
  P5  z range is well-ordered (min <= max)
  P6  at least one frame reports real work (n>0, px>0)
  P7  with the log off, no FRAME lines are emitted (zero-overhead default)

Usage: python3 tests/a74_framelog_probe.py [catos.iso]
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
OUT = os.path.join(ROOT, "artifacts", "v283", "a74")
os.makedirs(OUT, exist_ok=True)
PORT = 4582
results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-38s %s" % ("PASS" if ok else "FAIL", name, note))


def do(s, line, wait=1.0):
    q.type_text(s, line, 0.01)
    q.sendkey(s, "ret", wait)


def enter_shell(s):
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def start(port, serial):
    qemu = q.find_qemu()
    if not qemu:
        raise RuntimeError("qemu-system-i386 not found")
    if os.path.exists(serial):
        os.remove(serial)
    return q.boot(qemu, ISO, port, disk=SHIPPED,
                  extra_args=["-serial", "file:%s" % serial])


def parse_rect_list(tok):
    """`dmg=2:1,2,3,4;5,6,7,8` -> (2, [(1,2,3,4),(5,6,7,8)])."""
    m = re.match(r"^([a-z]+)=(\d+):(.*)$", tok)
    if not m:
        return None
    k = int(m.group(2))
    body = m.group(3).split("+")[0]
    rects = []
    if body and body != "-":
        for item in body.split(";"):
            xs = [int(v) for v in item.split(",") if v != ""]
            if len(xs) != 4:
                return None
            rects.append(tuple(xs))
    return k, rects


def parse_frames(lines):
    frames = []
    for ln in lines:
        ln = ln.strip()
        if not ln.startswith("FRAME t="):
            continue
        toks = ln.split()
        rec = {"raw": ln}
        for tok in toks[1:]:
            if tok.startswith("z="):
                zs = tok[2:].split(",")
                rec["z"] = (int(zs[0]), int(zs[1]))
            elif tok.startswith("dmg=") or tok.startswith("clip="):
                p = parse_rect_list(tok)
                if p is None:
                    rec["bad_tok"] = tok
                else:
                    rec[tok.split("=")[0]] = p
            elif "=" in tok:
                key, val = tok.split("=", 1)
                try:
                    rec[key] = int(val)
                except ValueError:
                    rec[key] = val
        frames.append(rec)
    return frames


def inside(r, clip):
    x, y, w, h = r
    for (cx, cy, cw, ch) in clip:
        if x >= cx and y >= cy and x + w <= cx + cw and y + h <= cy + ch:
            return True
    return False


def run_once(port, serial, enable):
    p, s = start(port, serial)
    try:
        if not enter_shell(s):
            return None
        do(s, "clear", 0.4)
        if enable:
            do(s, "gui framelog on", 0.8)
        for cmd in ("gui home", "gui b12", "gui home"):
            do(s, cmd, 2.0)
        time.sleep(2.0)
    finally:
        try:
            do(s, "poweroff", 0.5)
        except Exception:
            pass
        q.kill_qemu(p)
        time.sleep(1.5)
    if not os.path.exists(serial):
        return []
    with open(serial, "r", errors="replace") as f:
        return f.read().splitlines()


def main():
    global ISO
    if len(sys.argv) > 1:
        ISO = os.path.abspath(sys.argv[1])

    serial = os.path.join(OUT, "framelog_on.serial.log")
    lines = run_once(PORT, serial, enable=True)
    if lines is None:
        print("FATAL: no prompt (framelog on)")
        return 3

    check("P1 framelog on acknowledged",
          any(l.strip() == "FRAME:log on" for l in lines))
    frames = parse_frames(lines)
    check("P2 FRAME lines present", len(frames) >= 2, "n=%d" % len(frames))
    if frames:
        need = ("t", "n", "px", "dmg", "z", "clip")
        ok = all(all(k in f for k in need) for f in frames)
        check("P2b all fields present", ok, "first=%s" % frames[0]["raw"][:90])

        norm = True
        for f in frames:
            for key in ("dmg", "clip"):
                if key not in f:
                    continue
                for (x, y, w, h) in f[key][1]:
                    if w <= 0 or h <= 0:
                        norm = False
        check("P3 rectangles normalized", norm)

        subset = True
        clipped = 0
        for f in frames:
            if "dmg" not in f or "clip" not in f:
                continue
            if f["clip"][0] == 0:
                continue
            clipped += 1
            for r in f["dmg"][1]:
                if not inside(r, f["clip"][1]):
                    subset = False
        check("P4 dmg subset of clip", subset, "clipped_frames=%d" % clipped)

        zok = all(f["z"][0] <= f["z"][1] for f in frames if "z" in f)
        check("P5 z min<=max", zok)

        work = any(isinstance(f.get("n"), int) and isinstance(f.get("px"), int)
                   and f["n"] > 0 and f["px"] > 0 for f in frames)
        check("P6 real damage frame", work)

    serial_off = os.path.join(OUT, "framelog_off.serial.log")
    lines_off = run_once(PORT + 1, serial_off, enable=False)
    if lines_off is None:
        check("P7 log off emits nothing", False, "no prompt")
    else:
        off_frames = parse_frames(lines_off)
        check("P7 log off emits nothing", len(off_frames) == 0,
              "n=%d" % len(off_frames))

    total = len(results)
    ok = sum(1 for _, good in results if good)
    print("\na74_framelog_probe: %d/%d PASS" % (ok, total))
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.exit(main())
