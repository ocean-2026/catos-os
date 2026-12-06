#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""hw_nvme_probe.py -- feat/hw-1206 第 1 项：NVMe 最小可读，串口取证。

方法：QEMU 加一块原始盘挂在 -device nvme 上，ISO 从 cdrom 启动，
内核在 K7d 阶段跑 nvme_probe()，全程串口落文件，事后按行断言。

断言：
  N1 找到 NVMe 控制器（class 010802）
  N2 CC.EN=1 后 CSTS.RDY=1（"nvme: controller ready"）
  N3 Identify 控制器成功（"nvme: model=..."）
  N4 创建 I/O CQ/SQ qid=1（"nvme: io queues ready"）
  N5 NVM Read LBA0 成功且打印 64 字节（"nvme: LBA0[0..63]="）
  N6 读到的 0x1FE/0x1FF 是 55 AA（"nvme: mbr_sig55aa=yes"）
  N7 全程无 panic / #PF / BSOD

用法：python3 tests/hw_nvme_probe.py [catos.iso]
退出码 0 全过；1 有失败；2 环境错误。
"""
import os, re, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))
ISO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "kernel_v25", "catos.iso")
MEM = os.environ.get("HWPROBE_MEM", "256")
OUT = os.path.join(ROOT, "artifacts", "hw-20261206")
os.makedirs(OUT, exist_ok=True)
DISK = "/tmp/catos_nvmedisk.img"   # tmpfs: fcntl locking on the workdir fs misbehaves
SERIAL = os.path.join(OUT, "nvme-serial-%s.log" % MEM)

# ---- 造盘：8 MiB raw，LBA0 放可识别的 MBR ----
img = bytearray(8 * 1024 * 1024)
tag = b"CATOSNVME-LBA0-20261206"
img[0:len(tag)] = tag
img[446] = 0x80                      # boot flag, 可读性标记
img[446 + 2] = 0x83                  # type: Linux
img[446 + 4] = 0x01                  # start LBA 1 (LE)
img[446 + 6] = 0xFF; img[446 + 7] = 0x00
img[446 + 8] = 0xFF; img[446 + 9] = 0x00
img[446 + 10] = 0xFF; img[446 + 11] = 0x00
img[446 + 12] = 0x00                  # sectors (LE 0x00003FFF)
img[446 + 13] = 0x00; img[446 + 14] = 0xF0; img[446 + 15] = 0x3F
img[510] = 0x55; img[511] = 0xAA
with open(DISK, "wb") as f:
    f.write(img)

def find_qemu():
    for n in ("qemu-system-i386", "qemu-system-x86_64"):
        p = subprocess.run(["which", n], capture_output=True, text=True)
        if p.returncode == 0:
            return p.stdout.strip()
    return None

qemu = find_qemu()
if not qemu:
    print("SKIP qemu not found"); sys.exit(2)

cmd = [qemu, "-m", MEM, "-no-reboot", "-net", "none",
       "-cdrom", ISO, "-boot", "order=d", "-display", "none",
       "-serial", "file:%s" % SERIAL,
       "-drive", "file=%s,format=raw,if=none,id=nvmedisk,file.locking=off" % DISK,
       "-device", "nvme,serial=CATOSNVME01,drive=nvmedisk"]
if os.path.exists(SERIAL):
    os.remove(SERIAL)
log = open(os.path.join(OUT, "nvme-qemu-%s.cmd" % MEM), "w")
log.write(" ".join(cmd) + "\n"); log.close()

ERRF = open(os.path.join(OUT, "nvme-qemu.err"), "w")
proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=ERRF)
deadline = time.time() + 150
text = ""
while time.time() < deadline:
    time.sleep(3)
    if proc.poll() is not None:
        break
    if os.path.exists(SERIAL):
        text = open(SERIAL, "rb").read().decode("latin-1", "replace")
        if "nvme: " in text and ("shell_run enter" in text or "nvme: no controller" in text):
            break
        if "nvme: " in text and text.count("nvme: ") >= 6:
            break
if proc.poll() is None:
    proc.terminate()
    try:
        proc.wait(timeout=10)
    except subprocess.TimeoutExpired:
        proc.kill()
text = open(SERIAL, "rb").read().decode("latin-1", "replace") if os.path.exists(SERIAL) else ""

def has(pat):
    return re.search(pat, text) is not None

checks = [
    ("N1 controller found", has(r"nvme: ctrl [0-9a-f]{4}:[0-9a-f]{4}")),
    ("N2 controller ready", has(r"nvme: controller ready")),
    ("N3 identify model",    has(r"nvme: model=\S+")),
    ("N4 io queues ready",   has(r"nvme: io queues ready")),
    ("N5 read LBA0 64B",     has(r"nvme: LBA0\[0\.\.63\]=([0-9a-f]{2} ?){64}")),
    ("N6 mbr 55aa",          has(r"nvme: mbr_sig55aa=yes")),
    ("N7 no panic",          not has(r"PANIC|#PF|BSOD|page fault|Exception")),
]
ok = True
for name, res in checks:
    print("%-4s %s" % ("PASS" if res else "FAIL", name))
    ok = ok and res
print("serial log: %s (%d bytes)" % (SERIAL, len(text)))
print("RESULT: %s" % ("GREEN" if ok else "RED"))
sys.exit(0 if ok else 1)
