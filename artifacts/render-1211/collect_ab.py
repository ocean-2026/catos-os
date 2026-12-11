#!/usr/bin/env python3
"""render-1211 A/B 玻璃取证采集器（配合 `gui glab` / `gui glscope` 只读探针）。

用法（门禁跑完、QEMU 空闲后再执行）：
  python3 collect_ab.py [mon_port]

场景：
  1. `gui glab`：受控双层场景（整屏黑白竖条背景 + 180x140 中灰玻璃窗 B）。
     F1 条纹在下面；F2 条纹统一改中灰。探针输出 GL:sample / GL:blur / GL:hl /
     GL:final / GL:scope 行；主机存 F1 帧截图 ab-frame1.png。
  2. `gui glscope`：开一个终端窗，逐块打 role/keep，供作用域口径核对。

解析结果写 ab-summary.txt；原始串口 work/serial-ab.txt。
注意：探针在 chrome.c，需先按默认配置重建内核 ISO 才会进入镜像；本脚本不构建、
不起 QEMU 之外的任何进程。
"""
import os, sys, time, re, subprocess
ROOT = "/home/user/work/catos-merge"
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q

OUT = os.path.join(ROOT, "artifacts/render-1211")
WORK = os.path.join(OUT, "work")
os.makedirs(WORK, exist_ok=True)
ISO = os.environ.get("CATOS_ISO", os.path.join(ROOT, "kernel_v25/catos.iso"))
QEMU = q.find_qemu("/home/user/.local/bin/qemu-system-i386")
MON_PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 4621

SERIAL = os.path.join(WORK, "serial-ab.txt")
if os.path.exists(SERIAL):
    os.remove(SERIAL)


def screendump(sock, ppm):
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(sock, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            return True
        time.sleep(0.3)
    return False


def wait_line(sock, reader_needle, timeout=15.0):
    """轮询串口文件直到出现 needle。"""
    deadline = time.time() + timeout
    while time.time() < deadline:
        if os.path.exists(SERIAL) and reader_needle in open(SERIAL, errors="replace").read():
            return True
        time.sleep(0.3)
    return False


def lum(rgb):
    rgb = rgb.lower()
    r = int(rgb[2:4], 16); g = int(rgb[4:6], 16); b = int(rgb[6:8], 16)
    return (r * 30 + g * 59 + b * 11) // 100


def main():
    proc, sock = q.boot(QEMU, ISO, MON_PORT,
                        extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                    "-serial", "file:" + SERIAL])
    try:
        q.force_text(sock)
        if not q.wait_for_prompt(sock, 90.0):
            print("FAIL: no prompt"); return 3
        time.sleep(1.0)

        # 场景 1：受控 A/B 双层场景
        q.type_text(sock, "gui glab"); q.sendkey(sock, "ret", 3.0)
        wait_line(sock, "GL:final", 15.0)
        time.sleep(0.8)
        ppm = os.path.join(WORK, "ab-f1.ppm")
        if screendump(sock, ppm):
            from PIL import Image
            Image.open(ppm).convert("RGB").save(os.path.join(OUT, "ab-frame1.png"))
            print("ab-frame1.png saved")

        # 场景 2：终端窗作用域树
        q.type_text(sock, "gui glscope"); q.sendkey(sock, "ret", 3.0)
        wait_line(sock, "GL:scope term_root", 15.0)
        time.sleep(1.0)
    finally:
        q.kill_qemu(proc)

    raw = open(SERIAL, errors="replace").read()
    lines = [l for l in raw.splitlines() if l.startswith("GL:")]

    summary = ["render-1211 A/B 玻璃取证摘要", "=" * 40, ""]
    sample = [l for l in lines if l.startswith("GL:sample")]
    blur = [l for l in lines if l.startswith("GL:blur")]
    hl = [l for l in lines if l.startswith("GL:hl")]
    scope = [l for l in lines if l.startswith("GL:scope")]

    if sample:
        m = re.search(r"c0=(0x[0-9A-F]+) c1=(0x[0-9A-F]+) lum0=(\d+) lum1=(\d+) diff=(\d+)", sample[0])
        if m:
            c0, c1, l0, l1, diff = m.groups()
            summary.append("[判据1 背景采样随动] %s" % sample[0])
            summary.append("  lum0=%s lum1=%s diff=%s；diff≥20 判采样随动生效，diff=0 判背景采样未生效。" % (l0, l1, diff))
    if blur:
        summary.append("[判据2 可分离模糊] %s" % blur[0])
        summary.append("  对照 raw0（原始采样）与 blur0（两趟盒式模糊）：模糊后邻域对比度应下降、"
                       "色块边界应被摊平。")
    for h in hl:
        summary.append("[判据2b 边缘高光] %s" % h)
    summary.append("[判据4 作用域]")
    for s in scope:
        summary.append("  " + s)

    with open(os.path.join(OUT, "ab-summary.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(summary) + "\n")
    print("\n".join(summary))
    return 0


if __name__ == "__main__":
    sys.exit(main())
