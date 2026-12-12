#!/usr/bin/env python3
"""render-1211 A/B 玻璃取证采集器（配合 `gui glwhite` / `gui glscope` 只读探针）。

用法（门禁跑完、QEMU 空闲后再执行）：
  python3 collect_ab.py [mon_port]

场景（各起一次独立 guest，避免 GUI 会话留活后第二条 shell 命令被按键吞掉）：
  1. `gui glwhite`：下层白底窗 W 压在玻璃窗 B 正下方；帧1 W 在下方，帧2 W 移开。
     探针输出 GL:sample / GL:blur / GL:hl-in / GL:hl / GL:final / GL:scope 行；
     主机存帧截图 ab-frame1.png。
  2. `gui glscope`：开一个终端窗，逐块打 role/keep，供作用域口径核对。

解析结果写 ab-summary.txt；原始串口 work/serial-ab-white.txt、work/serial-ab-scope.txt。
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

SERIAL_WHITE = os.path.join(WORK, "serial-ab-white.txt")
SERIAL_SCOPE = os.path.join(WORK, "serial-ab-scope.txt")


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


def wait_line(serial, needle, timeout=15.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if os.path.exists(serial) and needle in open(serial, errors="replace").read():
            return True
        time.sleep(0.3)
    return False


def boot_guest(serial):
    if os.path.exists(serial):
        os.remove(serial)
    proc, sock = q.boot(QEMU, ISO, MON_PORT,
                        extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                    "-serial", "file:" + serial])
    q.force_text(sock)
    if not q.wait_for_prompt(sock, 90.0):
        raise RuntimeError("no prompt")
    time.sleep(1.0)
    return proc, sock


def main():
    # 场景 1：白底窗 A/B 判采样
    proc, sock = boot_guest(SERIAL_WHITE)
    try:
        q.type_text(sock, "gui glwhite"); q.sendkey(sock, "ret", 3.0)
        wait_line(SERIAL_WHITE, "GL:final", 15.0)
        time.sleep(0.8)
        ppm = os.path.join(WORK, "ab-f1.ppm")
        if screendump(sock, ppm):
            from PIL import Image
            Image.open(ppm).convert("RGB").save(os.path.join(OUT, "ab-frame1.png"))
            print("ab-frame1.png saved")
    finally:
        q.kill_qemu(proc)

    # 场景 2：终端窗作用域树（独立 guest）
    proc, sock = boot_guest(SERIAL_SCOPE)
    try:
        q.type_text(sock, "gui glscope"); q.sendkey(sock, "ret", 3.0)
        wait_line(SERIAL_SCOPE, "GL:scope term_root", 15.0)
        time.sleep(1.0)
    finally:
        q.kill_qemu(proc)

    white = open(SERIAL_WHITE, errors="replace").read() if os.path.exists(SERIAL_WHITE) else ""
    scope = open(SERIAL_SCOPE, errors="replace").read() if os.path.exists(SERIAL_SCOPE) else ""
    white_lines = [l for l in white.splitlines() if l.startswith("GL:")]
    scope_lines = [l for l in scope.splitlines() if l.startswith("GL:")]

    sample = [l for l in white_lines if l.startswith("GL:sample")]
    blur = [l for l in white_lines if l.startswith("GL:blur")]
    hlin = [l for l in white_lines if l.startswith("GL:hl-in")]
    hl = [l for l in white_lines if l.startswith("GL:hl ") or l.startswith("GL:hl side")]
    scope_gl = [l for l in white_lines if l.startswith("GL:scope")]
    mode = [l for l in white.splitlines() if l.startswith("GFX:mode")]

    summary = ["render-1211 A/B 玻璃取证摘要", "=" * 40, ""]
    if mode:
        summary.append("显示模式：" + mode[0])
    summary.append("")
    if sample:
        m = re.search(r"c0=(0x[0-9A-F]+) c1=(0x[0-9A-F]+) lum0=(\d+) lum1=(\d+) diff=(\d+)", sample[0])
        if m:
            c0, c1, l0, l1, diff = m.groups()
            verdict = "接通（diff≥20）" if int(diff) >= 20 else "未接通（diff=0）"
            summary.append("[判据1 背景采样随动] " + sample[0])
            summary.append("  判定：%s；lum0=%s lum1=%s diff=%s。" % (verdict, l0, l1, diff))
    else:
        summary.append("[判据1 背景采样随动] 未取到 GL:sample 行")
    if blur:
        summary.append("[判据2a 可分离模糊] " + blur[0])
        summary.append("  对照 raw0/raw1（原始采样）与 blur0/blur1（两趟盒式模糊）："
                       "仅当输入有相邻对比度时，模糊后邻域对比度才应下降。")
    else:
        summary.append("[判据2a 可分离模糊] 未取到 GL:blur 行")
    for h in hlin:
        summary.append("[判据2b 高光输入项] " + h)
    for h in hl:
        summary.append("[判据2b 边缘高光] " + h)
    summary.append("[判据4 作用域]")
    for s in scope_gl:
        summary.append("  " + s)
    for s in scope_lines:
        summary.append("  " + s)

    with open(os.path.join(OUT, "ab-summary.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(summary) + "\n")
    print("\n".join(summary))
    return 0


if __name__ == "__main__":
    sys.exit(main())
