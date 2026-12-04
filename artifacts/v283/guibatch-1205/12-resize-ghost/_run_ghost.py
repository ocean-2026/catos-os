#!/usr/bin/env python3
"""T-2026-12-04-12 缩放残影 —— 宿主像素取证 runner（两次独立 QEMU 运行）。

与上一轮背靠背两段不同：本轮缩小、放大各起一次独立 guest，宿主在各自相位
结束、画面稳定后单独截屏，避免两段之间插不进中间帧。

  段一 shrink：`gui g1204ghost-shrink` 120×90@(200,150) → 70×50@(200,150)
  段二 grow  ：`gui g1204ghost-grow`   120×90@(200,150) → 160×120@(200,150)

判据（闭环以宿主整帧扫描为准，探针内部读数仅辅助）：
  与桌面底色三通道差 ≤10 记背景；预期面板包围盒之外的非背景像素记残留。

端口：monitor 4747 / 4748（各自独占），不分配 VNC；串口文件落在本证据目录。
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

PHASES = [
    ("shrink", "g1204ghost-shrink", "G1204:ghost shrink", 4747),
    ("grow",   "g1204ghost-grow",   "G1204:ghost grow",   4748),
]


def wait_serial(serial, needle, timeout=40.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            raw = open(serial, errors="replace").read()
        except OSError:
            raw = ""
        hit = next((ln for ln in raw.splitlines() if needle in ln), None)
        if hit:
            return hit
        time.sleep(0.5)
    return None


def shoot(sock, ppm_path):
    if os.path.exists(ppm_path):
        os.remove(ppm_path)
    q.cmd(sock, "screendump " + ppm_path, 2.0)
    time.sleep(1.0)
    png_path = ppm_path.replace(".ppm", ".png")
    from PIL import Image
    Image.open(ppm_path).convert("RGB").save(png_path)
    print("SHOT", png_path)


def run_phase(tag, cmd, needle, port):
    serial = os.path.join(ART, "probe-%s.log" % tag)
    if os.path.exists(serial):
        os.remove(serial)
    qemu = q.find_qemu("/home/user/.local/bin/qemu-system-i386")
    if not qemu:
        print("FATAL: no qemu")
        return None
    proc, sock = q.boot(
        qemu, ISO, port, disk=DISK,
        extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                    "-serial", "file:" + serial])
    line = None
    try:
        time.sleep(12.0)
        q.sendkey(sock, "esc", 1.0)
        time.sleep(1.0)
        q.force_text(sock)
        if not q.wait_for_prompt(sock, timeout=120.0):
            print("FATAL: no prompt (%s)" % tag)
            return None

        # 触发前干净桌面参考帧。
        shoot(sock, os.path.join(ART, "before-%s.ppm" % tag))

        q.type_text(sock, "gui " + cmd, 0.05)
        q.sendkey(sock, "ret", 1.0)

        line = wait_serial(serial, needle)
        time.sleep(1.5)  # 等画面稳定后再截 after 帧

        shoot(sock, os.path.join(ART, "after-%s.ppm" % tag))
        q.sendkey(sock, "esc", 1.0)
        time.sleep(1.0)
    finally:
        q.kill_qemu(proc)

    print("=== %s: %s" % (tag, line or "<none>"))
    return line


def main():
    results = {}
    for tag, cmd, needle, port in PHASES:
        results[tag] = run_phase(tag, cmd, needle, port)
    with open(os.path.join(ART, "runner-summary.txt"), "w") as f:
        for tag, _, _, _ in PHASES:
            f.write("%s: %s\n" % (tag, results[tag] or "<no result line>"))
    ok = all(results.values())
    print("RESULT", "ok" if ok else "incomplete")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
