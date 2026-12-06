#!/usr/bin/env python3
"""r15_stage1_probe.py -- R15: stage1-only cc compile, serial write trace.

Stage1: /bin/cc.ce /SRC/CC.C /BIN/CC2.CE  (no stage2).
Captures the SYS_FILE_WRITE serial breadcrumbs ([W] ... rc=...) and reads
CC2.CE back from the staged disk. Reads boot.staged_disk, never the seed copy.
"""
import argparse, os, sys, time, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver, cc_bootstrap_driver as drv


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--src", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, default=4641)
    ap.add_argument("--stage-wait", type=float, default=25.0)
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)

    stage = tempfile.mkdtemp(prefix="catos_qemu_stage_r15_")
    disk = os.path.join(stage, "disk.img")
    src_size, errs = drv.prep_disk(disk, args.src)
    print("src %d B, fs errs=%d" % (src_size, len(errs or [])))

    qemu = qemu_driver.find_qemu()
    serial = os.path.join(args.out, "serial.txt")
    proc = sock = None
    try:
        proc, sock = qemu_driver.boot(qemu, args.iso, args.port, disk=disk, serial=serial)
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("no prompt")
        qemu_driver.clear_screen(sock)
        qemu_driver.type_text(sock, "/bin/cc.ce /SRC/CC.C /BIN/CC2.CE", 0.02)
        qemu_driver.sendkey(sock, "ret", 1.0)
        time.sleep(args.stage_wait)
        scr = qemu_driver.screen_text(sock)
        open(os.path.join(args.out, "stage1-screen.txt"), "w").write(scr)
        print("=== screen tail ===\n" + scr[-400:])
        qemu_driver.type_text(sock, "shutdown")
        qemu_driver.sendkey(sock, "ret", 1.0)
        try:
            proc.wait(timeout=20)
        except Exception:
            qemu_driver.kill_qemu(proc)
    finally:
        rb = qemu_driver.boot.staged_disk or disk
        # R16/G2: 判读器只认这条路径（boot.staged_disk），绝不读种子副本
        open(os.path.join(args.out, "staged_disk.txt"), "w").write(rb)
        open(os.path.join(args.out, "seed_disk.txt"), "w").write(disk)
        rb2 = drv.read_back(rb, "CC2.CE")
        if rb2 is None:
            print("CC2.CE missing")
        else:
            data, size, md5 = rb2
            open(os.path.join(args.out, "cc2.ce"), "wb").write(data)
            print("CC2.CE size=%d md5=%s" % (size, md5))
        if proc is not None:
            qemu_driver.kill_qemu(proc)

    serial_txt = open(serial, "rb").read().decode("latin-1", "replace")
    open(serial, "w").write(serial_txt)
    wlines = [l for l in serial_txt.splitlines() if "[W]" in l]
    open(os.path.join(args.out, "w-traces.txt"), "w").write("\n".join(wlines) + "\n")
    print("=== [W] traces (%d) ===" % len(wlines))
    for l in wlines:
        print(l)
    # crash frame?
    crash = [l for l in serial_txt.splitlines() if any(k in l for k in ("eip=", "cr2=", "panic", "exception"))]
    open(os.path.join(args.out, "crash.txt"), "w").write("\n".join(crash) + "\n")
    print("crash lines: %d" % len(crash))
    return 0


if __name__ == "__main__":
    sys.exit(main())
