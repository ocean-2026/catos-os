#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""I1 write-disk verification driver (branch feat/i1-write-1205).

Phases:
  install  : boot from ISO with a brand-new raw -hda image, run `format`,
             answer y at the Proceed? gate, so the FAT32 volume + /bin are
             written onto the NEW image only.
  cold     : boot the SAME image with NO cdrom (kernel loaded via multiboot
             -kernel), confirm S9 shell prompt and that /bin has entries.

Red lines honoured:
  * only the freshly created .img under artifacts/v283/i1-1205/img/ is touched
  * no host block device, no shipped catos_disk.img, no D:\\CatOs
  * own monitor port 4543 / own serial file / VNC :43 only
  * QEMU killed by PID at the end; no broad taskkill
"""
import os, re, sys, time, socket, subprocess, hashlib, shutil, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tests"))
import qemu_driver as qd  # noqa: E402

QEMU   = "/home/user/.local/bin/qemu-system-i386"
ISO    = os.path.join(REPO, "kernel_v25", "catos.iso")
KERNEL = os.path.join(REPO, "kernel_v25", "build", "kernel.bin")
IMG    = os.path.join(HERE, "img", "catos-i1-256m.img")
EVID   = os.path.join(HERE, "evidence")
INSTALL_LOG = os.path.join(EVID, "install-serial.log")
COLD_LOG    = os.path.join(EVID, "cold-serial.log")
MON_PORT = 4543
VNC      = ":43"

os.makedirs(EVID, exist_ok=True)

# /home/user is hpvs_fs (network fs): QEMU's OFD write lock on an image
# opened there fails even with no other process.  Stage the raw disk onto the
# local overlay (/tmp) for the guest, copy the volume back to artifacts after
# the QEMU process has closed it.  (Mirrors tests/qemu_driver.py _stage_image.)
STAGE = tempfile.mkdtemp(prefix="catos_i1_stage_")
STAGE_IMG = os.path.join(STAGE, "disk.img")


def stage_from_artifact():
    shutil.copy2(IMG, STAGE_IMG)
    print("[stage] %s -> %s" % (IMG, STAGE_IMG))


def persist_to_artifact():
    shutil.copy2(STAGE_IMG, IMG)
    print("[stage] persisted -> %s (%d bytes)" % (IMG, os.path.getsize(IMG)))


def make_stage_kernel():
    """Host-side multiboot header patch for the QEMU raw -kernel loader.

    The repo kernel.bin's multiboot header carries load_end/bss_end = the
    reserved-arena vaddr (_load_end/_bss_end), which is ~18 MiB ahead of the
    1.73 MiB flat file.  GRUB tolerates that (it loads by file size), but the
    QEMU 6.2 raw multiboot loader freads load_end-load_addr bytes and fails
    with "fread() failed".  On a /tmp COPY only, clamp load_end/bss_end to
    load_addr + file size.  The repo kernel.bin is never modified.
    """
    import struct
    kdst = os.path.join(STAGE, "kernel.bin")
    data = bytearray(open(KERNEL, "rb").read())
    LOAD = 0x1000000
    lend = LOAD + len(data)
    struct.pack_into("<I", data, 20, lend)   # load_end_addr
    struct.pack_into("<I", data, 24, lend)  # bss_end_addr
    open(kdst, "wb").write(data)
    print("[stage] patched multiboot kernel -> %s (%d bytes)" % (kdst, len(data)))
    return kdst


def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def base_cmd(log):
    return [QEMU, "-m", "256", "-no-reboot", "-net", "none",
            "-display", "none", "-vga", "vmware",
            "-monitor", "tcp:127.0.0.1:%d,server,nowait" % MON_PORT,
            "-vnc", VNC,
            "-serial", "file:" + log,
            "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % STAGE_IMG]


def boot(cmdline, wait_prompt=True, timeout=120.0):
    print("[boot] " + " ".join(cmdline))
    proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    sock = None
    deadline = time.time() + 30.0
    while time.time() < deadline:
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            sock = socket.create_connection(("127.0.0.1", MON_PORT), timeout=5)
            break
        except OSError:
            time.sleep(1.0)
    if sock is None:
        qd.kill_qemu(proc)
        raise RuntimeError("no monitor on %d" % MON_PORT)
    if wait_prompt:
        if not qd.wait_for_prompt(sock, timeout=timeout):
            print("[boot] NO PROMPT; screen:\n" + qd.read_screen(sock))
    return proc, sock


def wait_proceed(sock, timeout=15.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if "Proceed?" in qd.read_screen(sock):
            return True
        time.sleep(0.5)
    return False


def dump_png(sock, ppm, png):
    qd.cmd(sock, "screendump %s" % ppm, wait=1.5)
    if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
        from PIL import Image
        Image.open(ppm).save(png)
        os.remove(ppm)
        print("[shot] " + png)
        return True
    print("[shot] MISSING " + ppm)
    return False


def do(sock, line, wait=1.2):
    qd.type_text(sock, line, 0.01)
    qd.sendkey(sock, "ret", wait)


def phase_install():
    if os.path.exists(INSTALL_LOG):
        os.remove(INSTALL_LOG)
    before = sha256_file(IMG)
    print("[img] pre-format sha256 %s" % before)
    stage_from_artifact()
    cmd = base_cmd(INSTALL_LOG) + ["-cdrom", ISO, "-boot", "order=d"]
    proc, s = boot(cmd)
    ok = False
    try:
        time.sleep(12.0)
        qd.sendkey(s, "esc", 1.0)
        if not qd.force_text(s, settle=14.0):
            print("[warn] force_text did not settle")
        if not qd.wait_for_prompt(s, 90.0):
            print("[FATAL] install: no shell prompt")
            return 3

        do(s, "format", 1.0)
        if not wait_proceed(s, 15.0):
            print("[FATAL] format: no Proceed? gate on screen")
            print(qd.read_screen(s))
            return 4
        time.sleep(0.4)
        qd.sendkey(s, "y", 0.4)
        qd.sendkey(s, "ret", 12.0)
        if not qd.wait_for_prompt(s, 60.0):
            print("[FATAL] format: no prompt after y")
            print(qd.read_screen(s))
            return 5

        do(s, "clear", 0.6)
        do(s, "ls /bin", 1.5)
        time.sleep(1.0)
        txt = qd.screen_text(s)
        open(os.path.join(EVID, "install-ls-bin.txt"), "w").write(txt)
        print("[install] ls /bin screen:\n" + txt)
        dump_png(s, os.path.join(EVID, "install-shell.ppm"),
                 os.path.join(EVID, "install-shell.png"))

        do(s, "poweroff", 1.0)
        time.sleep(2.0)
        ok = True
        return 0
    finally:
        qd.kill_qemu(proc)
        if ok:
            persist_to_artifact()
            after = sha256_file(IMG)
            print("[img] post-format sha256 %s" % after)
            print("[img] changed on disk: %s" % (before != after))
        else:
            print("[stage] install failed; artifact image left as pre-format")


def phase_cold():
    if os.path.exists(COLD_LOG):
        os.remove(COLD_LOG)
    # NO -cdrom: install media removed. Kernel loaded straight via multiboot.
    stage_from_artifact()
    stage_kernel = make_stage_kernel()
    cmd = base_cmd(COLD_LOG) + ["-kernel", stage_kernel]
    proc, s = boot(cmd)
    prompted = False
    try:
        time.sleep(10.0)
        qd.sendkey(s, "esc", 1.0)
        if not qd.force_text(s, settle=14.0):
            print("[warn] force_text did not settle")
        prompted = qd.wait_for_prompt(s, 90.0)
        if not prompted:
            print("[FATAL] cold: no shell prompt")
            print(qd.read_screen(s))

        # desktop attempt (block declarative GUI); Esc returns to shell.
        do(s, "gui", 2.5)
        time.sleep(2.0)
        dump_png(s, os.path.join(EVID, "cold-desktop.ppm"),
                 os.path.join(EVID, "cold-desktop.png"))
        qd.sendkey(s, "esc", 1.5)
        time.sleep(1.0)

        do(s, "clear", 0.6)
        do(s, "ls /bin", 1.5)
        time.sleep(1.0)
        txt = qd.screen_text(s)
        open(os.path.join(EVID, "cold-ls-bin.txt"), "w").write(txt)
        print("[cold] ls /bin screen:\n" + txt)
        dump_png(s, os.path.join(EVID, "cold-shell.ppm"),
                 os.path.join(EVID, "cold-shell.png"))

        do(s, "poweroff", 1.0)
        time.sleep(2.0)
        return 0 if prompted else 6
    finally:
        qd.kill_qemu(proc)
        if prompted:
            persist_to_artifact()
            print("[img] cold-boot final sha256 %s" % sha256_file(IMG))


if __name__ == "__main__":
    phase = sys.argv[1] if len(sys.argv) > 1 else "install"
    rc = {"install": phase_install, "cold": phase_cold}[phase]()
    sys.exit(rc or 0)
