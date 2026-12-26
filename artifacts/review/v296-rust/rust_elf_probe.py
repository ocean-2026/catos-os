#!/usr/bin/env python3
"""rust_elf_probe.py — 把 rusthello.elf 作为 /bin/rusthello.elf 注入 CatOS 客态运行。

复用基线 tests/linux_elf_probe.py 的磁盘装配与 QEMU 驱动；期望屏幕出现：
  RUST_CATOS_BOOT / RUST_CATOS_HEAP_OK / RUST_CATOS_DONE。

用法：
  QEMU 租约先 acquire：sh tools/qemu_lease.sh acquire v296-rust 5
  python3 rust_elf_probe.py --elf <rusthello.elf> --out <dir>
结束后 release。
"""
import argparse, os, shutil, sys, tempfile, time

INTEG = "/home/user/wt/integ"
sys.path.insert(0, os.path.join(INTEG, "tests"))
sys.path.insert(0, os.path.join(INTEG, "kernel_v25", "build"))
import qemu_driver  # noqa: E402
from linux_elf_probe import prep_disk  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default=os.path.join(INTEG, "kernel_v25", "catos.iso"))
    ap.add_argument("--elf", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, default=4721)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    elf_bytes = open(args.elf, "rb").read()
    print("staged %s (%d B)" % (args.elf, len(elf_bytes)))

    stage = tempfile.mkdtemp(prefix="catos_rust_stage_")
    disk = os.path.join(stage, "disk.img")
    prep_disk(disk, elf_bytes, None, "rusthello.elf")

    qemu = qemu_driver.find_qemu()
    if qemu is None:
        print("QEMU not found", file=sys.stderr)
        return 2
    print("qemu:", qemu)

    proc = sock = None
    try:
        serial_path = os.path.join(args.out, "serial.txt")
        print("booting qemu...", flush=True)
        proc, sock = qemu_driver.boot(qemu, args.iso, args.port,
                                      disk=disk, serial=serial_path)
        print("waiting for shell...", flush=True)
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path,
                                            timeout=120.0):
            raise RuntimeError("guest shell prompt never appeared")
        print("shell reached, forcing text...", flush=True)
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("prompt unavailable")
        print("prompt ok, running /bin/rusthello.elf", flush=True)
        qemu_driver.clear_screen(sock)
        qemu_driver.type_text(sock, "/bin/rusthello.elf", 0.02)
        qemu_driver.sendkey(sock, "ret", 1.0)
        time.sleep(6.0)
        print("reading screen...", flush=True)
        txt = qemu_driver.screen_text(sock)
        open(os.path.join(args.out, "screen.txt"), "w").write(txt)
        print("--- screen tail ---", flush=True)
        print(txt[-1200:], flush=True)

        flat = "".join(txt.split())
        expect = [
            "RUST_CATOS_BOOT",
            "RUST_CATOS_VEC_A", "sum=0xdf0",
            "RUST_CATOS_VEC_B", "sum=0x7f80",
            "RUST_CATOS_MAP", "sum=0x150", "k7=16",
            "RUST_CATOS_MMAP", "sum=0x7f800",
            "RUST_CATOS_DONE",
        ]
        missing = [m for m in expect if m not in flat]
        print("MISSING:", missing, flush=True)
        print("RESULT:", "PASS" if not missing else "FAIL", flush=True)
        return 0 if not missing else 1
    finally:
        if proc is not None:
            qemu_driver.kill_qemu(proc)
        shutil.rmtree(stage, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
