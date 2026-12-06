#!/usr/bin/env python3
"""_diag_noperm.py -- throwaway diagnostic: dump raw screens for the
noperm/-13 vector and the su step of user_regress.  Not part of the suite.

usage: python tests/_diag_noperm.py <iso> [--port N]
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot as _qemu_boot, find_qemu, kill_qemu,  # noqa: E402
                         screen_text, sendkey, type_text, force_text,
                         wait_for_prompt)

REPO = os.path.dirname(HERE)


def main():
    args = sys.argv[1:]
    iso = os.path.abspath(args[0]) if args and not args[0].startswith("--") \
        else os.path.join(REPO, "kernel_v25", "catos.iso")
    port = 4479
    if "--port" in args:
        port = int(args[args.index("--port") + 1])
    qemu = find_qemu(None)
    disk = os.path.abspath(os.path.join(HERE, "qemu_disk_diag.img"))
    if not os.path.exists(disk):
        with open(disk, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)
    proc, s = _qemu_boot(qemu, iso, port, disk=disk.replace("\\", "/"))
    out = []

    def do(line, wait=1.2):
        type_text(s, line)
        sendkey(s, "ret", wait)

    def dump(tag):
        txt = screen_text(s)
        out.append("===== %s =====\n%s\n" % (tag, txt))
        print(out[-1])

    try:
        time.sleep(6)
        force_text(s)
        wait_for_prompt(s, timeout=120.0)
        do("clear", 0.8)
        do("format", 3.0)
        do("lsuser", 1.0)
        do("useradd guest", 1.5)
        do("id guest", 1.0)
        dump("after useradd guest")
        do("cp /bin/hello.ce /home/user/noperm.ce", 1.5)
        dump("after cp hello->noperm")
        do("ls /home/user", 1.2)
        dump("after ls /home/user")
        do("chmod 700 /home/user/noperm.ce", 1.5)
        dump("after chmod 700")
        do("ls -l /home/user", 1.2)
        do("run /bin/hello.ce", 2.0)
        dump("root run /bin/hello.ce")
        do("login guest", 2.0)
        dump("after login guest")
        do("run /bin/hello.ce", 2.5)
        dump("guest run /bin/hello.ce")
        do("run /home/user/noperm.ce", 2.5)
        dump("guest run /home/user/noperm.ce")
        do("su", 2.5)
        dump("after su")
        do("whoami", 1.5)
        dump("after whoami (expect root)")
    finally:
        kill_qemu(proc)
        with open(os.path.join(HERE, "..", "artifacts", "nightshift",
                               "t04-03", "user-regress", "diag.log"),
                  "w") as fh:
            fh.write("\n".join(out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
