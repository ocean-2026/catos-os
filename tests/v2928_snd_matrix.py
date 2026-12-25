#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.8 sndtest 判据矩阵实测（QEMU 6.2，用户网络无关）。

场景（每场景一次 QEMU，TEXTBOOT 盘停在文本 shell）：
  none    无 -device 声卡（应回落 PCSPK，UNSUPPORTED reason=no-hw）
  es1370  -device es1370,audiodev=snd0 （真实 PCM，应 PASS）
  ac97    -device AC97,audiodev=snd0  （真实 PCM，应 PASS）
  sb16    -device sb16,audiodev=snd0 （ISA PCM，按实测记录）
  hda     -device intel-hda + hda-duplex（按实测记录）

guest 内依次：snddiag；sndtest 440 600 44100 1 2 70 0；echo $?
证据落 artifacts/review/v2928/snd/<dev>.serial.log，摘要打印到 stdout。
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v2928", "snd")
ISO = os.environ.get("V2928_ISO", os.path.join(REPO, "kernel_v25", "catos.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2928-snd"
PORT = int(os.environ.get("V2928_SND_PORT", "4751"))


def lease(action, minutes=10):
    import subprocess
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    else:
        args += [OWNER]
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if action == "acquire" and r.returncode != 0:
        raise RuntimeError("lease denied: %s" % r.stdout)
    return r


def make_disk(path):
    sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
    import mkdisk  # noqa: E402
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    ok = b"ok 2026-12-24 snd-matrix\n"
    first = img.write_file(ok)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(ok))
    first_tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, first_tb, 2)
    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)


def rd(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def wait_serial(path, needle, timeout=70.0):
    dl = time.time() + timeout
    while time.time() < dl:
        if needle in rd(path):
            return True
        time.sleep(0.5)
    return False


def run_dev(dev, port, disk):
    print("== device %s ==" % dev)
    sp = os.path.join(ART, "%s.serial.log" % dev)
    wav = os.path.join(ART, "%s.wav" % dev)
    for p in (sp, wav):
        if os.path.exists(p):
            os.remove(p)

    extra = ["-net", "none"]
    if dev != "none":
        extra += ["-audiodev", "wav,id=snd0,path=%s" % wav]
        if dev == "es1370":
            extra += ["-device", "es1370,audiodev=snd0"]
        elif dev == "ac97":
            extra += ["-device", "AC97,audiodev=snd0"]
        elif dev == "sb16":
            extra += ["-device", "sb16,audiodev=snd0"]
        elif dev == "hda":
            extra += ["-device", "intel-hda", "-device", "hda-duplex,audiodev=snd0"]

    proc, sock = qd.boot(qd.find_qemu(), ISO, port, disk=disk,
                         extra_args=extra, serial=sp)
    summary = {}
    try:
        # The guest can run a GFX back-end where the text prompt is NOT at
        # 0xB8000, so wait_for_prompt()'s VGA readback can miss it.  Gate on
        # the serial breadcrumb "shell prompt ready" instead; sendkey injects
        # to the keyboard regardless of the readback path.
        if not wait_serial(sp, "shell prompt ready", 70):
            print("   no shell prompt (serial)")
            return summary
        time.sleep(1.5)
        qd.type_text(sock, "snddiag", 0.02)
        qd.sendkey(sock, "ret", 0.5)
        time.sleep(1.5)
        qd.type_text(sock, "sndtest 440 600 44100 1 2 70 0", 0.02)
        qd.sendkey(sock, "ret", 0.3)
        time.sleep(4.5)
        qd.type_text(sock, "echo rc=$?", 0.02)
        qd.sendkey(sock, "ret", 0.5)
        time.sleep(1.0)

        txt = rd(sp)
        for key in ("SNDTEST PASS", "SNDTEST FAIL", "SNDTEST UNSUPPORTED"):
            if key in txt:
                summary["verdict"] = key
        for line in txt.splitlines():
            if "[sndtest]" in line:
                print("   guest| " + line.strip()[:180])
            if "backend=" in line and "ready=" in line:
                print("   diag| " + line.strip()[:180])
        # persist full serial
        open(sp, "w").write(txt)
    finally:
        qd.kill_qemu(proc)
    if os.path.exists(wav):
        summary["wav_bytes"] = os.path.getsize(wav)
    print("   summary=%s" % summary)
    return summary


def main():
    os.makedirs(ART, exist_ok=True)
    disk = "/tmp/v2928_snd_disk.img"
    make_disk(disk)
    lease("acquire", 12)
    results = {}
    try:
        only = os.environ.get("V2928_SND_DEVS")
        devs = only.split(",") if only else ["none", "es1370", "ac97", "sb16", "hda"]
        for i, d in enumerate(devs):
            results[d] = run_dev(d, PORT + i, disk)
    finally:
        lease("release")
    print("\n=== matrix summary ===")
    for d, r in results.items():
        print("  %-8s %s" % (d, r))


if __name__ == "__main__":
    main()
