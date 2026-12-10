#!/usr/bin/env python3
"""穿层点击回归：跑 `gui stackclick`（内核探针），取串口 STK 行 + 截图。

用法：python3 tests/stackclick_probe.py <outdir>
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qemu_driver as qd  # noqa: E402

PORT = 4494


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "artifacts/stackclick-probe"
    os.makedirs(out, exist_ok=True)
    serial = os.path.join(out, "serial.log")
    if os.path.exists(serial):
        os.remove(serial)
    q = qd.find_qemu()
    import subprocess
    subprocess.call([sys.executable, "kernel_v25/build/mkdisk.py",
                     "-o", "/tmp/stackclick-disk.img", "-m", "64"])
    proc, s = qd.boot(q, "kernel_v25/catos.iso", PORT,
                      disk="/tmp/stackclick-disk.img", serial=serial)
    try:
        got = qd.wait_for_prompt(s, timeout=45)
        if not got:
            time.sleep(20)
        qd.type_text(s, "gui stackclick", wait=0.3)
        qd.sendkey(s, "ret", wait=1.0)
        time.sleep(10)
        ppm = os.path.join(out, "stack.ppm")
        qd.cmd(s, "screendump " + ppm, wait=2)
        from PIL import Image
        if os.path.exists(ppm):
            Image.open(ppm).convert("RGB").save(os.path.join(out, "stack.png"))
    finally:
        txt = ""
        if os.path.exists(serial):
            with open(serial, "r", errors="ignore") as f:
                txt = f.read()
        lines = [l for l in txt.splitlines() if l.startswith("STK:")]
        with open(os.path.join(out, "RESULT.md"), "w") as f:
            f.write("\n".join(lines) + "\n")
        print("\n".join(lines))
        qd.kill_qemu(proc)


if __name__ == "__main__":
    main()
