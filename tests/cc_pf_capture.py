#!/usr/bin/env python3
"""scratch: one-shot #PF capture for R7 step 2. Boot R5 ISO, run stage1 cc,
capture screen + monitor info registers/tlb + serial breadcrumb. Not committed."""
import os, sys, tempfile, time, re
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver
from cc_bootstrap_driver import prep_disk

iso = os.path.join(REPO, "kernel_v25", "catos.iso")
src = os.path.join(REPO, "kernel_v25", "extapp", "cc.c")
out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(REPO, "artifacts/cc-bootstrap/20261205-r7", "evidence", "pf")
os.makedirs(out, exist_ok=True)
stage = tempfile.mkdtemp(prefix="catos_qemu_stage_")
disk = os.path.join(stage, "disk.img")
serlog = os.path.join(stage, "serial.log")
prep_disk(disk, src)

qemu = qemu_driver.find_qemu()
proc, sock = qemu_driver.boot(qemu, iso, 4617, disk=disk,
                              extra_args=["-serial", "file:" + serlog])
try:
    qemu_driver.force_text(sock)
    if not qemu_driver.wait_for_prompt(sock, 90):
        print("PROMPT TIMEOUT")
    else:
        qemu_driver.clear_screen(sock)
        qemu_driver.type_text(sock, "/bin/cc.ce /SRC/CC.C /BIN/CC2.CE", 0.02)
        qemu_driver.sendkey(sock, "ret", 1.0)
        time.sleep(14)
    scr = qemu_driver.screen_text(sock)
    open(os.path.join(out, "screen.txt"), "w").write(scr + "\n")
    print("== screen ==\n" + scr[-600:])
    for cmd in ("info registers", "info tlb"):
        res = qemu_driver.cmd(sock, cmd, 1.0)
        fn = "regs.txt" if "registers" in cmd else "tlb.txt"
        open(os.path.join(out, fn), "w").write("$ " + cmd + "\n" + res + "\n")
        print("== %s ==" % fn)
        print(res[:1200])
    time.sleep(0.5)
finally:
    qemu_driver.kill_qemu(proc)
    try:
        import shutil
        if os.path.exists(serlog):
            shutil.copy(serlog, os.path.join(out, "serial.log"))
        shutil.rmtree(stage, ignore_errors=True)
    except Exception:
        pass
print("stage:", stage)
