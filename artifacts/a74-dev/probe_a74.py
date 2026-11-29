#!/usr/bin/env python3
"""A7.4 on-metal acceptance: virtual /dev character devices.

Boots the freshly built ISO off a seeded sparse disk, drives the shell over
the QEMU monitor, and checks:
  * ls /dev lists null/zero/random/full/console/version/uptime/meminfo
  * /dev/version   -> CatOS v<ver>
  * /dev/meminfo   -> disk + heap numbers
  * /dev/uptime    -> milliseconds
  * echo > /dev/null  : no error, nothing lands on disk
  * echo > /dev/full  : clear ENOSPC error
  * /dev/zero / /dev/random : bounded read, prompt returns, no fault
  * touch/cp/rm under /dev are refused with an error message
"""
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(REPO, "tests"))
from qemu_driver import (boot, find_qemu, force_text, kill_qemu,  # noqa: E402
                         type_text, sendkey, screen_text, read_screen,
                         wait_for_prompt, cmd)

ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
WORK_DISK = os.path.join(HERE, "probe_disk.img")
SHOT_DIR = HERE
PORT = 4471
CRASH = ("page fault", "kernel fault", "system halted", "panic")

results = []


def step(name, ok, note=""):
    results.append((name, ok, note))
    print("%s %-28s %s" % ("PASS" if ok else "FAIL", name, note))


def run(s, text, wait=1.0):
    type_text(s, text, 0.02)
    sendkey(s, "ret", wait)


def screen_ok(s):
    t = screen_text(s).lower()
    return not any(m in t for m in CRASH)


def main():
    if not os.path.isfile(ISO):
        print("ISO not found:", ISO); return 2
    if not os.path.exists(WORK_DISK):
        with open(WORK_DISK, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)
    qemu = find_qemu()
    if not qemu:
        print("qemu not found"); return 2

    proc, s = boot(qemu, ISO, PORT, disk=WORK_DISK)
    try:
        force_text(s, settle=10)
        wait_for_prompt(s)
        # fresh sparse volume: format + reseed builtins from the ISO image
        run(s, "format", 0.8)
        sendkey(s, "y", 0.2)
        sendkey(s, "ret", 3.5)
        wait_for_prompt(s, timeout=30)

        # 1) ls /dev lists all eight virtual nodes
        run(s, "clear", 0.6)
        run(s, "ls /dev", 1.2)
        t = screen_text(s)
        nodes = ["null", "zero", "random", "full", "console",
                 "version", "uptime", "meminfo"]
        missing = [n for n in nodes if n not in t]
        step("ls /dev lists 8 nodes", not missing and screen_ok(s),
             "missing=%s" % missing if missing else "all present")

        # 2) /dev/version
        run(s, "edit -c /dev/version", 1.0)
        t = screen_text(s)
        step("cat /dev/version", "CatOS v" in t and screen_ok(s), t[-120:])

        # 3) /dev/meminfo has numbers
        run(s, "clear", 0.5)
        run(s, "edit -c /dev/meminfo", 1.0)
        t = screen_text(s)
        step("cat /dev/meminfo", ("disk" in t and "heap" in t and screen_ok(s)),
             t[-160:])

        # 4) /dev/uptime reports milliseconds
        run(s, "clear", 0.5)
        run(s, "edit -c /dev/uptime", 1.0)
        t = screen_text(s)
        step("cat /dev/uptime", re.search(r"\d+\s*ms", t) is not None and screen_ok(s),
             t[-80:])

        # 5) echo > /dev/null : no error, no disk entry
        run(s, "clear", 0.5)
        run(s, "echo hello > /dev/null", 1.0)
        t = screen_text(s)
        null_err = ("space left" in t.lower() or "read-only" in t.lower()
                    or "只读" in t or "剩余空间" in t)
        run(s, "ls /", 1.0)
        t = screen_text(s)
        landed = bool(re.search(r"(^|\s)null(\s|$)", t))
        step("echo > /dev/null silent, no disk entry",
             (not null_err) and (not landed) and screen_ok(s),
             "err=%s landed=%s" % (null_err, landed))

        # 6) echo > /dev/full : explicit ENOSPC
        run(s, "clear", 0.5)
        run(s, "echo hi > /dev/full", 1.0)
        t = screen_text(s).lower()
        step("echo > /dev/full errors ENOSPC",
             ("space left" in t or "剩余空间" in t or "enospc" in t) and screen_ok(s),
             t[-120:])

        # 7) bounded read of /dev/zero, prompt returns
        run(s, "clear", 0.5)
        run(s, "edit -c /dev/zero", 1.2)
        ok = screen_ok(s)
        wait_for_prompt(s, timeout=15)
        step("cat /dev/zero bounded, no hang", ok and screen_ok(s))

        # 8) create under /dev refused.  NOTE: the shell `touch` command is
        # retired in this tree (alias -> edit); the fs_touch() create guard
        # is exercised through the editor's create path instead.
        run(s, "clear", 0.5)
        run(s, "edit /dev/foo", 1.2)
        t = screen_text(s).lower()
        step("create /dev/foo refused",
             ("cannot create" in t or "无法create" in t or "read-only" in t)
             and screen_ok(s), t[-120:])
        run(s, "clear", 0.5)
        run(s, "ls /dev", 1.0)
        t = screen_text(s)
        step("no stray /dev/foo node", "foo" not in t, t[-120:])

        # 9) cp into /dev refused
        run(s, "clear", 0.5)
        run(s, "cp /bin/hello.ce /dev/foo", 1.0)
        t = screen_text(s).lower()
        step("cp -> /dev refused",
             ("read-only" in t or "只读" in t or "cannot create" in t) and screen_ok(s),
             t[-100:])

        # 10) rm /dev/null refused
        run(s, "clear", 0.5)
        run(s, "rm /dev/null", 1.0)
        t = screen_text(s).lower()
        step("rm /dev/null refused",
             ("read-only" in t or "只读" in t) and screen_ok(s), t[-100:])

        # 11) bounded read of /dev/random
        run(s, "clear", 0.5)
        run(s, "edit -c /dev/random", 1.2)
        wait_for_prompt(s, timeout=15)
        step("cat /dev/random bounded, no hang", screen_ok(s))

        # terminal screenshot: /dev listing + version visible
        run(s, "clear", 0.5)
        run(s, "ls /dev", 1.0)
        run(s, "edit -c /dev/version", 1.0)
        ppm = os.path.join(SHOT_DIR, "dev-term.ppm")
        png = os.path.join(SHOT_DIR, "dev-term.png")
        cmd(s, "screendump %s" % ppm, 1.0)
        for _ in range(10):
            if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
                break
            time.sleep(0.3)
        if os.path.exists(ppm):
            subprocess.run(["convert", ppm, png], check=False)
            os.remove(ppm)
        print("shot:", png)
    finally:
        kill_qemu(proc)

    fails = [r for r in results if not r[1]]
    print("steps=%d ok=%d fail=%d" % (len(results), len(results) - len(fails), len(fails)))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
