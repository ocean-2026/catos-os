#!/usr/bin/env python3
"""T-31/T-33 QEMU driver: boot CatOS (ISO and/or disk), drive the shell over
the HMP monitor, capture COM1 serial and VGA frames, assert on serial text.

Always run it *through* the single-instance gate:

    sh tools/qemu_window.sh run t31-... 8 -- python3 artifacts/t31/t31_qemu.py ...

Why a separate driver: images on this workspace filesystem fail QEMU's OFD
write lock ("Failed to get write lock") even with no other guest running, so
every image is copied into a per-process /tmp staging dir first; the copy is
what QEMU opens and what the caller reads back.

Steps (repeatable, executed in order):
  wait:<text>        wait until the serial log contains <text>
  key:<text>         type <text> at the guest keyboard (sendkey), Enter sent
  sleep:<seconds>
  shot:<name>        screendump -> <frames>/<name>.ppm/.png
  need:<text>        assert the serial log contains <text>  (exit 3 on miss)
  forbid:<text>      assert the serial log does NOT contain <text>
"""
import argparse
import os
import re
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time

QEMU = "/home/user/.local/bin/qemu-system-i386"


def stage(path, stage_dir):
    if not path:
        return None
    dst = os.path.join(stage_dir, os.path.basename(path))
    shutil.copy2(path, dst)
    return dst


def read(path):
    if not os.path.exists(path):
        return ""
    with open(path, "r", errors="replace") as fh:
        return fh.read()


def mon_cmd(sock, cmd, wait=0.4):
    try:
        sock.sendall((cmd + "\n").encode())
    except Exception:
        return ""
    time.sleep(wait)
    sock.setblocking(False)
    time.sleep(0.1)
    out = b""
    try:
        while True:
            try:
                b = sock.recv(65536)
            except BlockingIOError:
                break
            if not b:
                break
            out += b
    finally:
        sock.setblocking(True)
    return out.decode("latin-1", "replace")


SPECIAL = {" ": "spc", "-": "minus", "=": "equal", ".": "dot", "/": "slash",
           "_": "shift-minus", ":": "shift-semicolon", "\\": "backslash",
           ";": "semicolon", ",": "comma"}


def type_text(sock, text, delay=0.09):
    for ch in text:
        k = SPECIAL.get(ch)
        if k is None:
            k = ("shift-" + ch.lower()) if ch.isupper() else ch
        mon_cmd(sock, "sendkey " + k, delay)
    mon_cmd(sock, "sendkey ret", 0.3)


def png(ppm, out_png):
    try:
        from PIL import Image
        Image.open(ppm).save(out_png)
        os.remove(ppm)
        return out_png
    except Exception as e:                      # keep the ppm either way
        print("WARN: ppm->png failed: %s" % e)
        return ppm


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default="")
    ap.add_argument("--disk", default="")
    ap.add_argument("--second-disk", default="")
    ap.add_argument("--serial", required=True)
    ap.add_argument("--frames", default="")
    ap.add_argument("--step", action="append", default=[])
    ap.add_argument("--timeout", type=float, default=180.0)
    ap.add_argument("--mem", default="256")
    args = ap.parse_args()

    for p in (args.serial,):
        os.makedirs(os.path.dirname(os.path.abspath(p)), exist_ok=True)
    if args.frames:
        os.makedirs(args.frames, exist_ok=True)
    if os.path.exists(args.serial):
        os.remove(args.serial)

    stage_dir = tempfile.mkdtemp(prefix="catos_t31_")
    iso = stage(args.iso, stage_dir)
    disk = stage(args.disk, stage_dir)
    disk2 = stage(args.second_disk, stage_dir)
    serial = os.path.abspath(args.serial)

    port = 14000 + (os.getpid() % 2000)
    cmd = [QEMU, "-m", args.mem, "-no-reboot", "-display", "none", "-net", "none",
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
           "-serial", "file:" + serial]
    if iso:
        cmd += ["-cdrom", iso, "-boot", "order=d"]
    else:
        cmd += ["-boot", "order=c"]
    if disk:
        cmd += ["-drive", "file=%s,format=raw,if=ide,index=0" % disk]
    if disk2:
        cmd += ["-drive", "file=%s,format=raw,if=ide,index=1" % disk2]

    print("+ " + " ".join(cmd))
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    sock = None
    deadline = time.time() + 40
    while time.time() < deadline:
        if proc.poll() is not None:
            print("FATAL: qemu exited rc=%r" % proc.returncode)
            return 4
        try:
            sock = socket.create_connection(("127.0.0.1", port), timeout=5)
            break
        except OSError:
            time.sleep(1)
    if sock is None:
        proc.kill()
        print("FATAL: no monitor socket")
        return 4

    rc = 0
    try:
        for step in args.step:
            kind, _, arg = step.partition(":")
            if kind == "wait":
                t0 = time.time()
                while time.time() - t0 < args.timeout:
                    if arg in read(serial):
                        print("STEP wait ok: %r (+%.1fs)" % (arg, time.time() - t0))
                        break
                    if proc.poll() is not None:
                        print("STEP wait: guest exited while waiting %r" % arg)
                        rc = 5
                        break
                    time.sleep(1.0)
                else:
                    print("STEP wait TIMEOUT: %r" % arg)
                    rc = 3
            elif kind == "key":
                print("STEP key: %r" % arg)
                type_text(sock, arg)
            elif kind == "keyraw":
                print("STEP keyraw: %r" % arg)
                mon_cmd(sock, "sendkey " + arg, 0.4)
            elif kind == "vga":
                out = mon_cmd(sock, "xp /4000 0xb8000", 1.5)
                data = bytearray()
                for line in out.splitlines():
                    line = line.strip()
                    if not re.match(r"^[0-9a-fA-F]{8,16}:", line):
                        continue
                    for w in re.findall(r"0x([0-9a-fA-F]{8})", line):
                        v = int(w, 16)
                        data += bytes((v & 0xFF, (v >> 8) & 0xFF,
                                       (v >> 16) & 0xFF, (v >> 24) & 0xFF))
                rows = []
                for r in range(25):
                    row = "".join(chr(data[(r * 80 + c) * 2])
                                  if 32 <= data[(r * 80 + c) * 2] < 127 else " "
                                  for c in range(80)).rstrip()
                    if row:
                        rows.append(row)
                print("VGA TEXT>>>")
                print("\n".join(rows))
                print("<<<VGA TEXT")
            elif kind == "sleep":
                time.sleep(float(arg))
            elif kind == "shot":
                ppm = os.path.join(tempfile.gettempdir(), "shot_%d.ppm" % os.getpid())
                if os.path.exists(ppm):
                    os.remove(ppm)
                mon_cmd(sock, "screendump " + ppm, 1.0)
                if os.path.exists(ppm):
                    out = png(ppm, os.path.join(args.frames, arg + ".png"))
                    print("STEP shot: %s" % out)
                else:
                    print("STEP shot FAILED: no ppm")
                    rc = 6
            elif kind == "need":
                if arg in read(serial):
                    print("STEP need ok: %r" % arg)
                else:
                    print("STEP need MISSING: %r" % arg)
                    rc = 3
            elif kind == "forbid":
                if arg in read(serial):
                    print("STEP forbid VIOLATED: %r" % arg)
                    rc = 7
                else:
                    print("STEP forbid ok: %r" % arg)
            else:
                print("STEP unknown: %r" % step)
                rc = 2
            if rc:
                break
    finally:
        try:
            mon_cmd(sock, "quit", 0.2)
        except Exception:
            pass
        try:
            proc.wait(timeout=6)
        except Exception:
            proc.terminate()
            try:
                proc.wait(timeout=4)
            except Exception:
                proc.kill()
        # read-back copy of the (possibly modified) disk
        if disk:
            dst = os.path.join(os.path.dirname(os.path.abspath(args.serial)),
                               "readback-" + os.path.basename(args.disk))
            shutil.copy2(disk, dst)
            print("READBACK: %s" % dst)
        shutil.rmtree(stage_dir, ignore_errors=True)

    print("---- serial tail ----")
    print("\n".join(read(serial).splitlines()[-30:]))
    print("RESULT:", "OK" if rc == 0 else "FAIL rc=%d" % rc)
    return rc


if __name__ == "__main__":
    sys.exit(main())
