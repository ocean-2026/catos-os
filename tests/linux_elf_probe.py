#!/usr/bin/env python3
"""Boot CatOS, inject tests/gen_lxhello.py output as /bin/lxhello.elf, run it."""
import argparse, hashlib, os, shutil, sys, tempfile, time
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver, mkdisk
from gen_lxhello import build as build_hello
from gen_lxsys import build as build_sys

def prep_disk(disk_path, elf_bytes, extra_file=None, elfname="lxhello.elf"):
    g = mkdisk._load_gen_builtin()
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    selected = list(g.FILES)
    for path, src in g.OPTIONAL:
        if os.path.exists(src):
            selected.append((path, src))
    for path, src in getattr(g, "PKG_FILES", []):
        selected.append((path, src))
    for path, src in selected:
        if not os.path.exists(src):
            continue
        data = open(src, "rb").read()
        top = path.strip("/").split("/")[0]
        if top not in dirs:
            dirs[top] = img.mkdir(root, top)
        first = img.write_file(data)
        img.dir_add(dirs[top], os.path.basename(path), 0x20, first, len(data))
    bdir = dirs["bin"]
    first = img.write_file(elf_bytes)
    img.dir_add(bdir, elfname, 0x20, first, len(elf_bytes))
    if extra_file:
        nm, payload = extra_file
        first = img.write_file(payload)
        img.dir_add(root, nm, 0x20, first, len(payload))
    img.finalize_fsinfo()
    with open(disk_path, "wb") as fh:
        fh.write(img.img)
    return img.verify()

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, default=4721)
    ap.add_argument("--fixture", choices=["hello", "file", "sys"], default="hello")
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    stage = tempfile.mkdtemp(prefix="catos_lx_stage_")
    disk = os.path.join(stage, "disk.img")
    if args.fixture == "file":
        from gen_lxfile import build as build_file
        elf = build_file()
        extra = ("TEST.TXT", b"LINUX_FD_READ_OK\n")
        elfname = "lxfile.elf"
        expect = ["LINUX_FD_READ_OK"]
    elif args.fixture == "sys":
        elf = build_sys()
        extra = ("TEST.TXT", b"LINUX_L3_PROBE\n")
        elfname = "lxsys.elf"
        expect = [
            "LXSYS_START", "MMAP2_OK", "MUNMAP_OK", "OPEN_OK", "FSTAT_OK",
            "STAT_OK", "ACCESS_OK", "GETCWD_OK", "CGT_OK", "GTOD_OK",
            "UNAME_OK", "GETRAND_OK", "SETTA_OK", "SETTID_OK", "RTSIG_OK",
            "RTSIGMASK_OK", "IOCTL_OK", "FCNTL_OK", "POLL_OK", "SOCKET_OK",
            "WRITEV_OK",
        ]
    else:
        elf = build_hello()
        extra = None
        elfname = "lxhello.elf"
        expect = ["HELLO_LINUX_ABI_ELF"]
    errs = prep_disk(disk, elf, extra, elfname)
    print("staged /bin/%s (%d B), fs errs=%d" % (elfname, len(elf), len(errs or [])))
    qemu = qemu_driver.find_qemu()
    proc = sock = None
    try:
        serial_path = os.path.join(args.out, "serial.txt")
        proc, sock = qemu_driver.boot(qemu, args.iso, args.port, disk=disk, serial=serial_path)
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path, timeout=120.0):
            raise RuntimeError("guest shell prompt never appeared")
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("prompt unavailable")
        qemu_driver.clear_screen(sock)
        qemu_driver.type_text(sock, "/bin/" + elfname, 0.02)
        qemu_driver.sendkey(sock, "ret", 1.0)
        time.sleep(5.0)
        txt = qemu_driver.screen_text(sock)
        open(os.path.join(args.out, "screen.txt"), "w").write(txt)
        print("--- screen ---")
        print(txt[-800:])
        # 80-col VGA text wraps long marker lines mid-token ("CG T_OK");
        # compare with all whitespace removed.
        _flat = "".join(txt.split())
        missing = [m for m in expect if m not in _flat]
        ok = not missing
        if missing:
            print("MISSING:", missing)
        print("RESULT:", "PASS" if ok else "FAIL")
        qemu_driver.type_text(sock, "shutdown"); qemu_driver.sendkey(sock, "ret", 1.0)
        try: proc.wait(timeout=15)
        except Exception: qemu_driver.kill_qemu(proc)
        return 0 if ok else 1
    finally:
        if proc is not None: qemu_driver.kill_qemu(proc)
        shutil.rmtree(stage, ignore_errors=True)

if __name__ == "__main__":
    sys.exit(main())
