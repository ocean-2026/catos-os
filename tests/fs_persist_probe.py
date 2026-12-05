#!/usr/bin/env python3
"""fs_persist_probe.py -- R12 B 段：客人写盘持久化对照（一次性、可复跑）。

两组对照，判定“写盘真失败”还是“脏块未在强杀前落盘”的假象：
  1. graceful : 起 guest -> `echo hello > /TMP/P.TXT` -> `shutdown` 干净退出
                (走 sys_shutdown -> fs_sync_all) -> 宿主回读 P.TXT。
  2. kill     : 起 guest -> `echo hello > /TMP/Q.TXT` -> 不关机直接 kill_qemu
                -> 宿主回读 Q.TXT。

判定：
  两组都缺失  -> 真写失败（见 diagnosis.md D1/D2/D3/D4）。
  优雅在、kill 缺 -> 写盘成立，只是脏块未在强杀前落盘（D5 假象）。
  两组都在    -> 写盘成立，R11 现象另查回读路径。

用法：
  python3 tests/fs_persist_probe.py --iso kernel_v25/catos.iso \
      --src kernel_v25/extapp/cc.c --out artifacts/.../r12/persist [--port 4641]

不提交 guest 产物；跑完自行清理 stage 目录与进程。
"""
import argparse
import hashlib
import os
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))

import qemu_driver  # noqa: E402
import cc_bootstrap_driver as drv  # noqa: E402

EXPECT = b"hello"


def run_once(qemu, iso, src, out, port, mode, fname, wait_shutdown=20,
             drive_cache=None):
    stage = tempfile.mkdtemp(prefix="catos_qemu_stage_r13_")
    disk = os.path.join(stage, "disk.img")
    src_len, verrs = drv.prep_disk(disk, src)
    print("[%s] disk staged: source %d B, errs=%s cache=%s"
          % (mode, src_len, verrs, drive_cache or "default"))

    serial = os.path.join(out, mode + ".serial")
    proc = sock = None
    try:
        proc, sock = qemu_driver.boot(qemu, iso, port, disk=disk,
                                      drive_cache=drive_cache, serial=serial)
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("prompt never appeared (%s)" % mode)

        qemu_driver.clear_screen(sock)
        qemu_driver.type_text(sock, "echo hello > /TMP/%s" % fname, 0.02)
        qemu_driver.sendkey(sock, "ret", 1.0)
        time.sleep(3)
        wrote = qemu_driver.screen_text(sock)
        print("[%s] write screen: %s" % (mode, wrote[-200:]))

        if mode in ("graceful", "wt"):
            qemu_driver.type_text(sock, "shutdown")
            qemu_driver.sendkey(sock, "ret", 1.0)
            try:
                proc.wait(timeout=wait_shutdown)
            except Exception:
                qemu_driver.kill_qemu(proc)
        else:
            time.sleep(1)
            qemu_driver.kill_qemu(proc)
    finally:
        if proc is not None and mode == "kill":
            qemu_driver.kill_qemu(proc)

    r = drv.read_back(qemu_driver.boot.staged_disk or disk, fname)
    result = {"mode": mode, "file": fname, "stage": stage,
              "disk": qemu_driver.boot.staged_disk or disk}
    if r is None:
        result.update(exists=False, size=0, md5="", head=b"")
        print("[%s] readback: %s MISSING" % (mode, fname))
    else:
        data, size, md5 = r
        head = data[:32]
        ok = EXPECT in data
        result.update(exists=True, size=size, md5=md5, head=head, content_match=ok)
        print("[%s] readback: %s size=%d md5=%s head=%r match=%s"
              % (mode, fname, size, md5, head, ok))
    return result


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--src", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, default=4641)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    qemu = qemu_driver.find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 2

    results = []
    results.append(run_once(qemu, args.iso, args.src, args.out,
                           args.port, "graceful", "P.TXT"))
    results.append(run_once(qemu, args.iso, args.src, args.out,
                            args.port + 1, "kill", "Q.TXT"))
    results.append(run_once(qemu, args.iso, args.src, args.out,
                            args.port + 2, "wt", "W.TXT",
                            drive_cache="writethrough"))

    g = next(r for r in results if r["mode"] == "graceful")
    k = next(r for r in results if r["mode"] == "kill")
    w = next(r for r in results if r["mode"] == "wt")
    if w["exists"] and not g["exists"]:
        verdict = "cache/flush semantics: writethrough persists, default does not"
    elif not g["exists"] and not k["exists"] and not w["exists"]:
        verdict = "write NOT persisted (real write failure; all cache modes missing)"
    elif g["exists"] and not k["exists"]:
        verdict = "write works; dirty blocks not flushed before hard kill (cache-flush artifact)"
    elif g["exists"] and k["exists"]:
        verdict = "write persisted in both; R11 read-back path to recheck"
    else:
        verdict = "inconclusive (graceful missing, kill present)"

    print("\nVERDICT: %s" % verdict)
    with open(os.path.join(args.out, "persist-result.txt"), "w") as fh:
        for r in results:
            fh.write("%s: exists=%s size=%s md5=%s head=%r\n"
                     % (r["mode"], r["exists"], r.get("size"), r.get("md5"), r.get("head")))
        fh.write("VERDICT: %s\n" % verdict)
    return 0


if __name__ == "__main__":
    sys.exit(main())
