#!/usr/bin/env python3
"""cc2_serial_probe.py -- R14: serial-based stage-2 self-bootstrap diagnosis.

Stage 1: /bin/cc.ce  /SRC/CC.C /BIN/CC2.CE
Stage 2: /BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE

Judgement (per R14 brief):
  * serial (not VGA) is the liveness source after a long CE task -- the VGA
    framebuffer read-back has been observed to freeze after the first heavy CE
    run.  R7 dumps the exception frame to the serial port as eip=/cr2=/...;
    seeing those means "loaded then crashed/flew off".
  * Loader reject / not-found shows up in the guest console (VGA) and in the
    serial kernel log as a resolve/permission failure.
  * The fixed point holds only when CC2.CE and CC3.CE are byte-identical
    (size + md5 equal); CC3 present but different still fails B1.

Reads back the actual staged disk (boot.staged_disk), never the seed copy.
"""
import argparse, hashlib, os, re, sys, time, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver, cc_bootstrap_driver as drv

CRASH_RE = re.compile(r"eip=|cr2=|exception|#PF|general protection|GP\(|fault at|panic", re.I)
REJECT_RE = re.compile(r"not found|cannot open|no such|permission|denied|cannot exec|invalid|reject|ENOENT|EACCES", re.I)


def read_serial(path):
    try:
        with open(path, "rb") as fh:
            return fh.read().decode("latin-1", "replace")
    except OSError:
        return ""


def classify(text):
    if CRASH_RE.search(text):
        return "CRASH"
    if REJECT_RE.search(text):
        return "REJECT"
    return "NONE"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--src", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, default=4621)
    ap.add_argument("--stage-wait", type=float, default=18.0)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    serial_path = os.path.join(args.out, "stage-serial.txt")
    if os.path.exists(serial_path):
        os.remove(serial_path)

    stage = tempfile.mkdtemp(prefix="catos_qemu_stage_r14_")
    disk = os.path.join(stage, "disk.img")
    src_size, errs = drv.prep_disk(disk, args.src)
    print("disk staged: source %d B, fs verify errs=%d" % (src_size, len(errs or [])))
    for e in (errs or []):
        print("  fs verify: %s" % e)

    qemu = qemu_driver.find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 2

    proc = sock = None
    try:
        proc, sock = qemu_driver.boot(qemu, args.iso, args.port, disk=disk,
                                      serial=serial_path)
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("guest shell prompt never appeared")

        def runcmd(cmd, wait):
            qemu_driver.clear_screen(sock)
            qemu_driver.type_text(sock, cmd, 0.02)
            qemu_driver.sendkey(sock, "ret", 1.0)
            time.sleep(wait)
            return qemu_driver.screen_text(sock)

        print("== stage 1: /bin/cc.ce /SRC/CC.C /BIN/CC2.CE ==")
        s1 = runcmd("/bin/cc.ce /SRC/CC.C /BIN/CC2.CE", args.stage_wait)
        open(os.path.join(args.out, "stage1-screen.txt"), "w").write(s1)
        print(s1[-400:])

        print("== stage 2: /BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE ==")
        s2 = runcmd("/BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE", args.stage_wait)
        open(os.path.join(args.out, "stage2-screen.txt"), "w").write(s2)
        print(s2[-400:])

        qemu_driver.type_text(sock, "shutdown")
        qemu_driver.sendkey(sock, "ret", 1.0)
        try:
            proc.wait(timeout=20)
        except Exception:
            qemu_driver.kill_qemu(proc)
    finally:
        rb_disk = qemu_driver.boot.staged_disk or disk
        results = {}
        for name in ("CC2.CE", "CC3.CE"):
            rb = drv.read_back(rb_disk, name)
            if rb is None:
                print("readback: %s missing" % name)
                results[name] = None
                continue
            data, size, md5 = rb
            host = os.path.join(args.out, name.lower())
            with open(host, "wb") as fh:
                fh.write(data)
            results[name] = (size, md5)
            print("readback: %s size=%d md5=%s" % (name, size, md5))
        if proc is not None:
            qemu_driver.kill_qemu(proc)

    serial = read_serial(serial_path)
    open(os.path.join(args.out, "stage-serial.txt"), "w").write(serial)
    verdict = classify(serial)
    print("== serial classification: %s ==" % verdict)

    cc2, cc3 = results.get("CC2.CE"), results.get("CC3.CE")
    fixed = bool(cc2 and cc3 and cc2[0] == cc3[0] and cc2[1] == cc3[1])
    print("== fixed point cc2==cc3: %s ==" % ("HOLD" if fixed else "NOT HOLD"))

    with open(os.path.join(args.out, "verdict.txt"), "w") as fh:
        fh.write("src_size=%d\n" % src_size)
        fh.write("serial_class=%s\n" % verdict)
        fh.write("cc2=%s\n" % ("size=%d md5=%s" % cc2 if cc2 else "missing"))
        fh.write("cc3=%s\n" % ("size=%d md5=%s" % cc3 if cc3 else "missing"))
        fh.write("fixed_point=%s\n" % ("HOLD" if fixed else "NOT HOLD"))
    return 0 if fixed else 1


if __name__ == "__main__":
    sys.exit(main())
