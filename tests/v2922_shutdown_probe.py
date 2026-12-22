#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92.2 shutdown 复现探针：两条口径
  Case A（无盘/新鲜启动，initstate=pending）: 进 shell 敲 `shutdown`，看串口
    SHUTDOWN: 行与 QEMU 进程是否退出（预期：首启闸门拦截）。
  Case B（磁盘完成 setup → committed done）: 进 shell 敲 `shutdown`，看
    SHUTDOWN: 行 / [acpi] 行 / QEMU 进程是否真的退出（返回码）。
输出: artifacts/review/v2922/shut-{A,B}.serial.log  + stdout 摘要
用法: python3 tests/v2922_shutdown_probe.py [A|B|AB]
"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver as qd  # noqa: E402
import mkdisk  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v2922")
ISO = os.environ.get("V2922_ISO", os.path.join(REPO, "artifacts", "delivery", "catos-v2.91.3.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v2922-shut"
PORT = int(os.environ.get("V2922_PORT", "4710"))
DISK = "/tmp/catos_v2922_shut_disk.img"
USER, PW = "alice", "pw12345"


def lease(action, minutes=8):
    args = ["sh", LEASE_SH, action]
    if action == "acquire":
        args += [OWNER, str(minutes)]
    elif action == "release":
        args += [OWNER]
    r = subprocess.run(args, capture_output=True, text=True, timeout=1800)
    if action == "acquire" and r.returncode != 0:
        raise RuntimeError("lease acquire denied: %s %s" % (r.stdout, r.stderr))
    return r


def read_serial(path):
    try:
        return open(path, "rb").read().decode("latin-1", "replace")
    except OSError:
        return ""


def seed_fresh_disk(path):
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    ok = b"v2922 shutdown probe\n"
    first = img.write_file(ok)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(ok))
    tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, tb, 2)
    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)


def boot(port, serial, disk=None, mem=None):
    cmdline = [qd.find_qemu(), "-m", mem or os.environ.get("QEMU_MEM", "256"),
               "-no-reboot", "-net", "none", "-display", "none",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
               "-cdrom", ISO, "-boot", "order=d",
               "-serial", "file:%s" % serial]
    if disk:
        cmdline += ["-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % disk]
    proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, __import__("socket").create_connection(
                ("127.0.0.1", port), timeout=5)
        except OSError:
            time.sleep(2)
    qd.kill_qemu(proc)
    raise RuntimeError("no monitor on port %d" % port)


def wait_serial(serial, needle, timeout=90.0):
    dl = time.time() + timeout
    while time.time() < dl:
        if needle in read_serial(serial):
            return True
        time.sleep(0.5)
    return False


def run_shell(s, cmd, wait=1.6):
    qd.type_text(s, cmd, wait=0.05)
    qd.sendkey(s, "ret", wait=0.2)
    time.sleep(wait)


def show_lines(txt, keys=("SHUTDOWN", "acpi", "INIT:", "ACCT:")):
    for l in txt.splitlines():
        if any(k in l for k in keys):
            print("   | " + l.strip()[:200])


def case_a():
    print("== Case A: fresh (no disk) -> shutdown ==")
    sp = os.path.join(ART, "shut-A.serial.log")
    if os.path.exists(sp):
        os.remove(sp)
    proc, sock = boot(PORT, sp, disk=None)
    try:
        qd.force_text(sock, settle=12.0)
        qd.wait_for_prompt(sock, timeout=90)
        run_shell(sock, "shutdown", wait=3.0)
        time.sleep(5.0)
        rc = proc.poll()
        txt = read_serial(sp)
        print("   proc.poll() after 8s =", rc)
        show_lines(txt)
        print("   has SHUTDOWN:refused =", "result=refused" in txt)
    finally:
        qd.kill_qemu(proc)


def case_b():
    print("== Case B: fresh disk -> useradd/passwd -> committed done -> shutdown ==")
    seed_fresh_disk(DISK)
    sp = os.path.join(ART, "shut-B.serial.log")
    if os.path.exists(sp):
        os.remove(sp)
    proc, sock = boot(PORT + 1, sp, disk=DISK)
    try:
        wait_serial(sp, "INIT: phase=", timeout=60)
        qd.force_text(sock, settle=12.0)
        qd.wait_for_prompt(sock, timeout=90)
        run_shell(sock, "useradd %s 101 101 0" % USER)
        run_shell(sock, "passwd %s %s" % (USER, PW))
        time.sleep(1.0)
        txt = read_serial(sp)
        print("   committed =", "INIT: committed done" in txt)
        run_shell(sock, "shutdown", wait=2.0)
        t0 = time.time()
        rc = None
        while time.time() - t0 < 25.0:
            rc = proc.poll()
            if rc is not None:
                break
            time.sleep(0.5)
        print("   proc.poll() after %.1fs = %r" % (time.time() - t0, rc))
        txt = read_serial(sp)
        show_lines(txt, ("SHUTDOWN", "acpi", "poweroff", "power"))
    finally:
        qd.kill_qemu(proc)


def main():
    os.makedirs(ART, exist_ok=True)
    which = sys.argv[1] if len(sys.argv) > 1 else "AB"
    lease("acquire", 10)
    try:
        if "A" in which:
            case_a()
        if "B" in which:
            case_b()
    finally:
        lease("release")


if __name__ == "__main__":
    main()