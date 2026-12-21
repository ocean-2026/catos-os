#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.92 E3 断电重演（事务化首启状态）实测探针（r2 轮，ISO catos-v2.91.2.iso）。

对照代码：kernel_v25/src/initstate.c:31-55 `write_phase()` 先写 staging
(`/etc/init.state.tmp`)，成功后再删除旧终态、写终态标记 (`/etc/init.state`)、
删 staging；中途掉电/中断保留旧终态（pending），下次开机重演 setup。

夹具流程（同一块持久盘，三次冷启）：
  Boot1 新鲜盘（只种 /etc/install.ok + /etc/TEXTBOOT，无 init.state）：
        等串口 `INIT: phase=pending`（staging/终态 pending 已落盘），随即
        HMP `quit` 强制掉电（未走 OS 关机路径）。宿主侧回读 /etc/init.state
        内容，断言仍为 pending（未被推进成 done）。
  Boot2 同一盘冷启：断言串口 `INIT: phase=pending`（重演，不是 done）；
        进 shell `useradd alice` + `passwd alice pw12345`，满足
        「有普通账号 + 有口令」后收口，断言 `INIT: committed done; system account hidden`。
  Boot3 同一盘冷启：断言串口 `INIT: phase=done`（终态持久化，不再重演）。

证据：
  artifacts/review/v291/e-r2/e3-boot1.serial.log
  artifacts/review/v291/e-r2/e3-boot2.serial.log
  artifacts/review/v291/e-r2/e3-boot3.serial.log
  artifacts/review/v291/e-r2/e3-readback.txt

用法: python3 tests/v292_e3_powercycle.py
"""
import os
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver as qd  # noqa: E402
import mkdisk  # noqa: E402

ART = os.path.join(REPO, "artifacts", "review", "v291", "e-r2")
# 新候选载荷（只读，不重建）：kernel_v25/catos.iso sha f98405ff… / kernel.bin 6598c9d1…
ISO = os.environ.get("V292_ISO", os.path.join(REPO, "kernel_v25", "catos.iso"))
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "e-r2"
PORT = int(os.environ.get("V292_E3_PORT", "4690"))
DISK = "/tmp/catos_e3_disk.img"
USER = "alice"
PW = "pw12345"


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
    ok = b"e3 powercycle probe\n"
    first = img.write_file(ok)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(ok))
    tb = img.write_file(b"1\n")
    img.dir_add(etc, "TEXTBOOT", 0x20, tb, 2)
    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)
    errs = img.verify()
    if errs:
        raise RuntimeError("FAT32 verify: %s" % errs[:3])


def boot_fixed(port, serial):
    """QEMU 直挂持久盘（不走 qemu_driver 暂存拷贝），保证跨次写入落同一文件。"""
    cmdline = [qd.find_qemu(), "-m", "256", "-no-reboot", "-net", "none",
               "-display", "none",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
               "-cdrom", ISO, "-boot", "order=d",
               "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % DISK,
               "-serial", "file:%s" % serial]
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


def wait_serial(serial, needle, timeout=60.0):
    dl = time.time() + timeout
    while time.time() < dl:
        if needle in read_serial(serial):
            return True
        time.sleep(0.5)
    return False


def host_read_initstate():
    """宿主侧回读 /etc/init.state 文本（8.3 别名 INIT.STA）。"""
    PART_START = 1
    with open(DISK, "rb") as f:
        img = f.read()
    dbr = img[PART_START * 512:(PART_START + 1) * 512]
    spc = dbr[13]
    fatsz = struct.unpack_from("<H", dbr, 0x24)[0]
    num_fats = dbr[16]
    reserved = struct.unpack_from("<H", dbr, 14)[0]
    data_start = PART_START + reserved + num_fats * fatsz
    csz = spc * 512
    fat1_off = (PART_START + reserved) * 512

    def fat_get(c):
        return struct.unpack_from("<I", img, fat1_off + c * 4)[0] & 0x0FFFFFFF

    def clus_off(c):
        return (data_start + (c - 2) * spc) * 512

    # root -> ETC dir cluster
    root = mkdisk.ROOT_CLUS
    rbuf = img[clus_off(root):clus_off(root) + csz]
    etc_clus = None
    for i in range(0, csz, 32):
        e = rbuf[i:i + 32]
        if e[0] in (0x00, 0xE5):
            break
        if e[11] == 0x10 and e[0:8].decode("ascii", "replace").strip() == "ETC":
            etc_clus = struct.unpack_from("<H", e, 26)[0] | \
                        (struct.unpack_from("<H", e, 20)[0] << 16)
            break
    if etc_clus is None:
        return None, "etc dir not found"
    ebuf = img[clus_off(etc_clus):clus_off(etc_clus) + csz]
    target = None
    for i in range(0, csz, 32):
        e = ebuf[i:i + 32]
        if e[0] == 0x00:
            break
        if e[0] == 0xE5:
            continue
        if e[11] == 0x0F:  # LFN 段，跳过
            continue
        name8 = e[0:8].decode("ascii", "replace").strip()
        ext = e[8:11].decode("ascii", "replace").strip()
        full = (name8 + "." + ext).upper()
        # 短别名可能是 INIT.STA 或 INIT~1.STA（LFN 碰撞），都归到 init.state
        if name8.upper().startswith("INIT") and ext.upper() == "STA":
            clus = struct.unpack_from("<H", e, 26)[0] | \
                   (struct.unpack_from("<H", e, 20)[0] << 16)
            size = struct.unpack_from("<I", e, 28)[0]
            target = (clus, size)
            break
    if target is None:
        return None, "init.state dent not found"
    clus, size = target
    out = bytearray()
    c = clus
    while 2 <= c < 0x0FFFFFF0:
        out += img[clus_off(c):clus_off(c) + csz]
        c = fat_get(c)
    return out[:size].decode("latin-1", "replace"), "ok"


def run_shell(s, cmd, wait=1.6):
    qd.type_text(s, cmd, wait=0.05)
    qd.sendkey(s, "ret", wait=0.2)
    time.sleep(wait)


def main():
    os.makedirs(ART, exist_ok=True)
    fails = []
    proc = sock = None
    try:
        lease("acquire", 8)
        # ---- Boot1: fresh pending -> 强制掉电 ----
        seed_fresh_disk(DISK)
        s1 = os.path.join(ART, "e3-boot1.serial.log")
        if os.path.exists(s1):
            os.remove(s1)
        proc, sock = boot_fixed(PORT, s1)
        ok1 = wait_serial(s1, "INIT: phase=pending", timeout=60)
        txt1 = read_serial(s1)
        phase_pending = "INIT: phase=pending" in txt1
        print("E3 boot1 pending-seen=%d phase-pending=%d" % (ok1, phase_pending))
        for l in txt1.splitlines():
            if "INIT:" in l:
                print("  " + l.strip())
        # 强制掉电：HMP quit 让 QEMU 立即退出（未走 OS 关机）
        try:
            qd.cmd(sock, "quit", 0.5)
        except OSError:
            pass
        time.sleep(1.0)
        qd.kill_qemu(proc)
        proc = sock = None

        # 宿主回读终态标记
        rb, note = host_read_initstate()
        rb_line = "host readback /etc/init.state: %r (%s)" % (rb, note)
        print(rb_line)
        with open(os.path.join(ART, "e3-readback.txt"), "w") as f:
            f.write("disk=%s\n%s\n" % (DISK, rb_line))
        rb_pending = rb is not None and "pending" in rb and "done" not in rb
        if not rb_pending:
            fails.append("readback-marker-not-pending")

        # ---- Boot2: 同盘冷启，重演 pending -> 收口 done ----
        s2 = os.path.join(ART, "e3-boot2.serial.log")
        if os.path.exists(s2):
            os.remove(s2)
        proc, sock = boot_fixed(PORT + 1, s2)
        ok2 = wait_serial(s2, "INIT: phase=", timeout=60)
        txt2 = read_serial(s2)
        boot2_pending = "INIT: phase=pending" in txt2
        boot2_done_marker = "INIT: phase=done" in txt2
        print("E3 boot2 re-entered-pending=%d done-at-boot=%d" %
              (boot2_pending, boot2_done_marker))
        for l in txt2.splitlines():
            if "INIT:" in l:
                print("  " + l.strip())
        if not boot2_pending:
            fails.append("boot2-not-reentered-pending")

        # 进 shell 收口
        qd.force_text(sock, settle=12.0)
        if not qd.wait_for_prompt(sock, timeout=60):
            if not qd._serial_has(s2, "shell prompt ready"):
                raise RuntimeError("boot2 no shell prompt")
        run_shell(sock, "useradd %s 101 101 0" % USER)
        run_shell(sock, "passwd %s %s" % (USER, PW))
        time.sleep(1.0)
        txt2 = read_serial(s2)
        committed = "INIT: committed done; system account hidden" in txt2
        acct = "ACCT:created uid=101" in txt2
        print("E3 boot2 committed-done=%d acct-created=%d" % (committed, acct))
        for l in txt2.splitlines():
            if "INIT:" in l or "ACCT:" in l:
                print("  " + l.strip())
        if not committed:
            fails.append("committed-done-missing")
        if not acct:
            fails.append("account-created-missing")
        qd.kill_qemu(proc)
        proc = sock = None

        # ---- Boot3: 同盘冷启，断言 done 持久化 ----
        s3 = os.path.join(ART, "e3-boot3.serial.log")
        if os.path.exists(s3):
            os.remove(s3)
        proc, sock = boot_fixed(PORT + 2, s3)
        ok3 = wait_serial(s3, "INIT: phase=", timeout=60)
        txt3 = read_serial(s3)
        boot3_done = "INIT: phase=done" in txt3
        boot3_pending = "INIT: phase=pending" in txt3
        print("E3 boot3 done=%d pending=%d" % (boot3_done, boot3_pending))
        for l in txt3.splitlines():
            if "INIT:" in l:
                print("  " + l.strip())
        if not boot3_done:
            fails.append("boot3-not-done")
        with open(s3, "w") as f:
            f.write(txt3)

        print("E3 SUMMARY fails=%s" % (fails or "none"))
        return 0 if not fails else 2
    finally:
        try:
            qd.kill_qemu(proc)
        except Exception:
            pass
        lease("release")


if __name__ == "__main__":
    sys.exit(main())
