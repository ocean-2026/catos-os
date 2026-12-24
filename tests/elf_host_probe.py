#!/usr/bin/env python3
"""Boot CatOS, inject an arbitrary host-built static i386 ELF and run it.

Reuses prep_disk from linux_elf_probe.py so the seed layout matches the L3
fixture flow.  Used to verify the loader on real glibc static binaries
(R_386_IRELATIVE, PT_TLS, auxv) that the hand-assembled lxsys probe does not
cover.

Usage:
  python3 tests/elf_host_probe.py --iso kernel_v25/catos.iso --out artifacts/... \
      --elf-path /tmp/ig.elf --elfname ig.elf --expect GLIBC_IFUNC_OK
"""
import argparse, os, shutil, sys, tempfile, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver
from linux_elf_probe import prep_disk


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--elf-path", required=True)
    ap.add_argument("--elfname", default="ig.elf")
    ap.add_argument("--expect", default="GLIBC_IFUNC_OK")
    ap.add_argument("--extra-file", default=None,
                    help="name=payload-path for a root-level file")
    ap.add_argument("--port", type=int, default=4801)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    stage = tempfile.mkdtemp(prefix="catos_hostelf_")
    disk = os.path.join(stage, "disk.img")
    elf_bytes = open(args.elf_path, "rb").read()
    extra = None
    if args.extra_file:
        nm, p = args.extra_file.split("=", 1)
        extra = (nm, open(p, "rb").read())
    errs = prep_disk(disk, elf_bytes, extra, elfname=args.elfname)
    print("staged /bin/%s (%d B), fs errs=%d" %
          (args.elfname, len(elf_bytes), len(errs or [])))

    qemu = qemu_driver.find_qemu()
    proc = sock = None
    try:
        serial_path = os.path.join(args.out, "serial.txt")
        proc, sock = qemu_driver.boot(qemu, args.iso, args.port, disk=disk,
                                      serial=serial_path)
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path,
                                            timeout=120.0):
            raise RuntimeError("guest shell prompt never appeared")
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("prompt unavailable")
        qemu_driver.clear_screen(sock)
        qemu_driver.type_text(sock, "/bin/" + args.elfname, 0.02)
        qemu_driver.sendkey(sock, "ret", 1.0)
        time.sleep(6.0)
        txt = qemu_driver.screen_text(sock)
        open(os.path.join(args.out, "screen.txt"), "w").write(txt)
        print("--- screen ---")
        print(txt[-1200:])
        expect = [e for e in args.expect.split(",") if e]
        missing = [m for m in expect if m not in txt]
        print("RESULT:", "PASS" if not missing else "FAIL")
        if missing:
            print("MISSING:", missing)
        qemu_driver.type_text(sock, "shutdown")
        qemu_driver.sendkey(sock, "ret", 1.0)
        try: proc.wait(timeout=15)
        except Exception: qemu_driver.kill_qemu(proc)
        return 0 if not missing else 1
    finally:
        if proc is not None: qemu_driver.kill_qemu(proc)
        shutil.rmtree(stage, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
