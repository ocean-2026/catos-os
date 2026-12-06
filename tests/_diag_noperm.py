#!/usr/bin/env python3
"""_diag_noperm.py -- §18.3 evidence run: one guest, screendump after every
action, plus ink-ratio so a blank console is caught instead of being
silently recorded as "no output".

Why screendump and not the 0xB8000 text dump: the boot default is the gfx24
console, so `read_screen()` (xp /4000 0xb8000) returns empty there -- that is
exactly what made the earlier two diagnostic attempts useless.  `screendump`
captures what is actually on the display, and `ppm2png.py` turns the frames
into something a human (or a Read) can look at.

usage: python tests/_diag_noperm.py <iso> [--port N] [--out DIR]
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot as _qemu_boot, cmd, find_qemu,  # noqa: E402
                         force_text, kill_qemu, screen_text, sendkey,
                         type_text, wait_for_prompt)
from ppm2png import convert, ink_ratio  # noqa: E402

REPO = os.path.dirname(HERE)
FRAMES = os.path.join(REPO, "artifacts", "nightshift", "t04-03",
                      "user-regress", "frames")


def main():
    args = sys.argv[1:]
    iso = os.path.abspath(args[0]) if args and not args[0].startswith("--") \
        else os.path.join(REPO, "kernel_v25", "catos.iso")
    port = 4479
    if "--port" in args:
        port = int(args[args.index("--port") + 1])
    out_dir = FRAMES
    if "--out" in args:
        out_dir = os.path.abspath(args[args.index("--out") + 1])
    os.makedirs(out_dir, exist_ok=True)

    qemu = find_qemu(None)
    disk = os.path.abspath(os.path.join(HERE, "qemu_disk_diag.img"))
    if not os.path.exists(disk):
        with open(disk, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)
    proc, s = _qemu_boot(qemu, iso, port, disk=disk.replace("\\", "/"))
    log = []
    n = [0]

    def do(line, wait=1.4):
        type_text(s, line)
        sendkey(s, "ret", wait)

    def dump(tag):
        n[0] += 1
        base = "%02d-%s" % (n[0], tag.replace(" ", "_").replace("/", "_"))
        ppm = os.path.join(out_dir, base + ".ppm")
        txt = screen_text(s)
        cmd(s, "screendump " + ppm, wait=1.4)
        ink = ink_ratio(ppm) if os.path.exists(ppm) else -1.0
        png = convert(ppm) if ink >= 0 else ""
        log.append({"n": n[0], "tag": tag, "text": txt,
                    "ink": round(ink, 4), "ppm": ppm, "png": png})
        print("%02d %-34s ink=%.4f  %s" % (n[0], tag, ink, png))

    try:
        force_text(s)
        if not wait_for_prompt(s, timeout=120.0):
            print("FATAL: no prompt")
            return 3
        dump("prompt")

        do("format")
        sendkey(s, "y", 0.4)
        sendkey(s, "ret", 14.0)
        wait_for_prompt(s, timeout=90.0)
        dump("after-format")

        do("userdel guest", 1.2)
        do("useradd guest 101 101 0", 1.4)
        dump("after-useradd-guest")

        do("cp /bin/hello.ce /home/user/noperm.ce", 1.6)
        dump("after-cp-hello-to-noperm")
        do("chmod 700 /home/user/noperm.ce", 1.6)
        dump("after-chmod-700")
        do("ls /home/user", 1.4)
        dump("after-ls-home-user")

        do("run /bin/hello.ce", 2.2)
        dump("root-run-hello")
        do("run /home/user/noperm.ce", 2.2)
        dump("root-run-noperm")

        do("login guest", 1.8)
        dump("after-login-guest")
        do("run /bin/hello.ce", 2.4)
        dump("guest-run-hello")
        do("run /home/user/noperm.ce", 2.4)
        dump("guest-run-noperm")

        do("su", 2.2)
        dump("after-su")
        do("whoami", 1.6)
        dump("after-whoami")
    finally:
        kill_qemu(proc)
        with open(os.path.join(out_dir, "diag.txt"), "w") as fh:
            for e in log:
                fh.write("===== %02d %s (ink=%.4f) =====\n%s\n"
                         % (e["n"], e["tag"], e["ink"], e["text"]))
        print("frames -> %s" % out_dir)
    return 0


if __name__ == "__main__":
    sys.exit(main())
