#!/usr/bin/env python3
"""T-2026-12-04-12 缩放残影取证 runner（串行、QEMU 单实例，端口 4746）。

跑已合并探针 `gui g1204ghost`（chrome.c gui_probe_g1204_ghost）：
  段一 缩小 120×90→70×50；段二 放大 120×90→160×120。
探针在 idle 循环里保留 post-resize 帧供宿主 screendump。

口径见 README.md。
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q  # noqa: E402

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
DISK = os.path.join(REPO, "kernel_v25", "catos_disk.img")
ART = HERE
PORT = 4746


def main():
    serial = os.path.join(ART, "probe-ghost.log")
    qemu = q.find_qemu(None)
    if not qemu:
        print("FATAL: no qemu")
        return 2
    if os.path.exists(serial):
        os.remove(serial)
    proc, sock = q.boot(qemu, ISO, PORT, disk=DISK,
                        extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                    "-serial", "file:" + serial])
    shrink = grow = None
    try:
        time.sleep(12.0)
        q.sendkey(sock, "esc", 1.0)
        time.sleep(1.0)
        q.force_text(sock)
        if not q.wait_for_prompt(sock, timeout=120.0):
            print("FATAL: no prompt")
            return 3

        # 探针触发前的干净桌面参考帧（背景采样基准）。
        ppm0 = os.path.join(ART, "before.png")
        if os.path.exists(ppm0):
            os.remove(ppm0)
        q.cmd(sock, "screendump " + ppm0.replace(".png", ".ppm"), 1.0)
        time.sleep(1.0)
        from PIL import Image
        Image.open(ppm0.replace(".png", ".ppm")).convert("RGB").save(ppm0)
        print("SHOT", ppm0)

        q.type_text(sock, "gui g1204ghost", 0.05)
        q.sendkey(sock, "ret", 1.0)

        # 等两段串口行：shrink 先、grow 后。
        def wait(needle, timeout=40.0):
            deadline = time.time() + timeout
            while time.time() < deadline:
                raw = open(serial, errors="replace").read()
                hit = next((ln for ln in raw.splitlines() if needle in ln), None)
                if hit:
                    return hit
                time.sleep(0.5)
            return None

        shrink = wait("G1204:ghost shrink", 40.0)
        grow = wait("G1204:ghost grow", 40.0)
        time.sleep(1.5)

        ppm1 = os.path.join(ART, "after.png")
        if os.path.exists(ppm1):
            os.remove(ppm1)
        q.cmd(sock, "screendump " + ppm1.replace(".png", ".ppm"), 2.0)
        time.sleep(1.0)
        Image.open(ppm1.replace(".png", ".ppm")).convert("RGB").save(ppm1)
        print("SHOT", ppm1)

        q.sendkey(sock, "esc", 1.0)
        time.sleep(1.0)
    finally:
        q.kill_qemu(proc)

    print("=== shrink:", shrink or "<none>")
    print("=== grow  :", grow or "<none>")
    with open(os.path.join(ART, "runner-summary.txt"), "w") as f:
        f.write("shrink: %s\n" % (shrink or "<no result line>"))
        f.write("grow: %s\n" % (grow or "<no result line>"))
    return 0 if shrink and grow else 1


if __name__ == "__main__":
    sys.exit(main())
