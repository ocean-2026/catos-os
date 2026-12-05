#!/usr/bin/env python3
"""cc2_launch_probe.py -- R13: capture why stage-2 CC2.CE does not produce CC3."""
import argparse, os, sys, time, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver, cc_bootstrap_driver as drv

ap = argparse.ArgumentParser()
ap.add_argument("--iso", required=True)
ap.add_argument("--src", required=True)
ap.add_argument("--out", required=True)
ap.add_argument("--port", type=int, default=4741)
args = ap.parse_args()
os.makedirs(args.out, exist_ok=True)

stage = tempfile.mkdtemp(prefix="catos_qemu_stage_r13_")
disk = os.path.join(stage, "disk.img")
drv.prep_disk(disk, args.src)
qemu = qemu_driver.find_qemu()
proc = sock = None
try:
    proc, sock = qemu_driver.boot(qemu, args.iso, args.port, disk=disk)
    qemu_driver.force_text(sock)
    if not qemu_driver.wait_for_prompt(sock, 90):
        raise RuntimeError("no prompt")

    def run(cmd, wait=12.0):
        qemu_driver.clear_screen(sock)
        qemu_driver.type_text(sock, cmd, 0.02)
        qemu_driver.sendkey(sock, "ret", 1.0)
        time.sleep(wait)
        return qemu_driver.screen_text(sock)

    s1 = run("/bin/cc.ce /SRC/CC.C /BIN/CC2.CE")
    open(os.path.join(args.out, "cc2-stage1.txt"), "w").write(s1)
    print("== stage1 tail ==\n" + s1[-300:])

    s_ls = run("ls /BIN", 3.0)
    open(os.path.join(args.out, "cc2-ls.txt"), "w").write(s_ls)
    print("== ls /BIN ==\n" + s_ls[-400:])

    s2 = run("/BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE", 14.0)
    open(os.path.join(args.out, "cc2-stage2.txt"), "w").write(s2)
    print("== stage2 tail ==\n" + s2[-500:])

    rb2 = drv.read_back(qemu_driver.boot.staged_disk or disk, "CC2.CE")
    rb3 = drv.read_back(qemu_driver.boot.staged_disk or disk, "CC3.CE")
    print("CC2:", rb2 and (rb2[1], rb2[2]))
    print("CC3:", rb3 and (rb3[1], rb3[2]))
    qemu_driver.type_text(sock, "shutdown")
    qemu_driver.sendkey(sock, "ret", 1.0)
    try: proc.wait(timeout=20)
    except Exception: qemu_driver.kill_qemu(proc)
finally:
    if proc is not None: qemu_driver.kill_qemu(proc)
