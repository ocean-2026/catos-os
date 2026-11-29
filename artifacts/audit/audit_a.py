#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""A 批次上机取证（只读）：播种 SVG 变体到独立 FAT 镜像，-vga std 起客人机，
跑 icon-audit / shot-decl-img / shot-icons-bad / shot-icons-hover，抓串口与截图。"""
import os, sys, struct, subprocess, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as q
from desk_r4_probe import Seeder, lfn_entries, alias_for, PART_START, ROOT_CLUS

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
MKDISK = os.path.join(REPO, "kernel_v25", "build", "mkdisk.py")
TMP = "/tmp/audit_a_disk"
os.makedirs(TMP, exist_ok=True)

OK_VALID = (
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16">\n'
    '<rect x="1" y="1" width="14" height="14" fill="#4C8DFF"/>\n'
    '<path d="M4.5 8.2 L6.8 10.5 L11.5 5.5 L12.5 6.5 L6.8 12 L3.5 8.7 Z" fill="#FFFFFF"/>\n'
    '</svg>\n').encode()
FOLDER_VALID = (
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16">\n'
    '<rect x="1" y="3" width="5" height="2.5" fill="#F0D060"/>\n'
    '<rect x="1" y="5" width="14" height="8" fill="#E8C53A"/>\n'
    '</svg>\n').encode()
# 截断 XML：缺 </svg>，path/rect 均未闭合。
OK_TRUNC = (
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16">\n'
    '<rect x="1" y="1" width="14" height="14" fill="#4C8DFF"/>\n'
    '<path d="M4.5 8.2 L6.8 10.5 L11.5 5.5 Z" fill="#FFFFFF"/>\n').encode()
# 未知元素：gradient / filter / text 夹杂一个支持的 rect。
OK_UNKNOWN = (
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16">\n'
    '<linearGradient id="g" x1="0" y1="0" x2="1" y2="1">\n'
    '  <stop offset="0" stop-color="#fff"/>\n</linearGradient>\n'
    '<filter id="f"><feGaussianBlur stdDeviation="2"/></filter>\n'
    '<text x="2" y="8">hello</text>\n'
    '<rect x="1" y="1" width="14" height="14" fill="#4C8DFF"/>\n'
    '</svg>\n').encode()
OK_BIG = b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16">\n' + \
         b'<!-- padding -->\n' * 3400 + b'<rect x="1" y="1" width="14" height="14" fill="#4C8DFF"/>\n</svg>\n'

VARIANTS = {
    "valid":    (OK_VALID, FOLDER_VALID),
    "truncated":(OK_TRUNC, FOLDER_VALID),
    "unknown":  (OK_UNKNOWN, FOLDER_VALID),
    "big":      (OK_BIG, FOLDER_VALID),
}

def base_disk():
    base = os.path.join(TMP, "base.img")
    if not os.path.exists(base):
        subprocess.run([sys.executable, MKDISK, "-o", base, "-m", "64", "--no-files"],
                       check=True, capture_output=True)
    return base

def make_disk(name, ok, folder):
    out = os.path.join(TMP, name + ".img")
    subprocess.run(["cp", base_disk(), out], check=True)
    sd = Seeder(out)
    icons_clus = sd.alloc()
    buf = bytearray(sd.csz)
    d = bytearray(32); d[0] = ord('.'); d[11] = 0x10
    struct.pack_into("<H", d, 26, icons_clus & 0xFFFF)
    d2 = bytearray(32); d2[0] = ord('.'); d2[1] = ord('.'); d2[11] = 0x10
    struct.pack_into("<H", d2, 26, ROOT_CLUS & 0xFFFF)
    buf[0:32] = bytes(d); buf[32:64] = bytes(d2)
    sd.img[sd.clus_off(icons_clus):sd.clus_off(icons_clus) + sd.csz] = buf
    slot = sd.free_slot(ROOT_CLUS)
    for ent in lfn_entries("icons", alias_for("icons", 1), 0x10, icons_clus, 0):
        sd.img[slot:slot + 32] = ent; slot = sd.free_slot(ROOT_CLUS)
    files = {"ok.svg": ok, "folder.svg": folder}
    for idx, (nm, data) in enumerate(files.items(), start=2):
        clus = sd.write_file(data)
        for ent in lfn_entries(nm, alias_for(nm, idx), 0x20, clus, len(data)):
            s = sd.free_slot(icons_clus); sd.img[s:s + 32] = ent
    sd.finalize(out)
    return out

def boot(disk, port, serial):
    qemu = q.find_qemu() or os.path.expanduser("~/bin/qemu-system-i386")
    proc, s = q.boot(qemu, ISO, port, disk=disk,
                     extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "std",
                                 "-serial", "file:" + serial])
    q.force_text(s, settle=10)
    if not q.wait_for_prompt(s, timeout=90):
        raise RuntimeError("no prompt")
    return proc, s

def shoot(s, png):
    ppm = png.replace(".png", ".ppm")
    if os.path.exists(ppm): os.remove(ppm)
    q.cmd(s, "screendump " + ppm, 1.0)
    dl = time.time() + 10
    while time.time() < dl:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0: break
        time.sleep(0.3)
    try:
        from PIL import Image
        Image.open(ppm).convert("RGB").save(png); os.remove(ppm)
    except Exception as e:
        print("  PNG fail", e)

def gui(s, cmd, wait=6.0):
    q.type_text(s, cmd, 0.05); q.sendkey(s, "ret", 1.0); time.sleep(wait)

def main():
    only = sys.argv[1:] or list(VARIANTS)
    port = 4760
    for name in only:
        ok, folder = VARIANTS[name]
        disk = make_disk(name, ok, folder)
        serial = os.path.join(HERE, "serial-a-%s.log" % name)
        if os.path.exists(serial): os.remove(serial)
        proc, s = boot(disk, port, serial); port += 1
        try:
            gui(s, "gui icon-audit", 8.0)
            txt = open(serial, encoding="utf-8", errors="replace").read()
            for ln in txt.splitlines():
                if "GUI:icon" in ln or "fallback" in ln or "fault" in ln.lower():
                    print("[%s] %s" % (name, ln.strip()))
            shoot(s, os.path.join(HERE, "a-icon-audit-%s.png" % name))
        finally:
            q.kill_qemu(proc); time.sleep(1)

if __name__ == "__main__":
    main()
