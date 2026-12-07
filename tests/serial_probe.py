#!/usr/bin/env python3
"""serial_probe.py -- T-2026-12-06-02: is COM1 dead after the GUI takes over,
or is the GUI merely not logging?

The report was "serial goes silent (~2 KB) once GUI owns the console".
`serial_log.c` is a polled writer with no drain ring, and `net.c:com1_init()`
is a SECOND owner of COM1 that flips IER to 0x0B (interrupts on) + FIFO 0xC7;
`net_init()` runs once at boot (kernel.c:99), so by the time the GUI starts
the UART can be in either mode depending on who wrote last.

That leaves two very different worlds, and this probe separates them by byte
counts on a real `-serial file:` capture:

  A. the channel is alive -> every CE spawn ([CE] spawn pid=...) appends
     bytes; GUI keypresses alone append nothing (the GUI paints pixels and
     has no logging statement).  Then "silence" is a logging gap, not a dead
     UART, and the 2 KB is just boot volume.
  B. the channel is dead after GUI -> the post-GUI CE spawn adds zero bytes.
     Then the UART state was clobbered, and the next step is to read back
     IER/LSR/FCR (0x3F9/0x3FD/0x3FA) on both sides of `desktop`.

usage: python tests/serial_probe.py [iso] [--port N]
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot as _qemu_boot, find_qemu, force_text,  # noqa: E402
                         kill_qemu, screen_text, sendkey, type_text,
                         wait_for_prompt)

REPO = os.path.dirname(HERE)
OUT = os.path.join(REPO, "artifacts", "nightshift", "ser")


def main():
    args = sys.argv[1:]
    iso = os.path.abspath(args[0]) if args and not args[0].startswith("--") \
        else os.path.join(REPO, "kernel_v25", "catos.iso")
    port = 4487
    if "--port" in args:
        port = int(args[args.index("--port") + 1])
    os.makedirs(OUT, exist_ok=True)
    serial = os.path.join(OUT, "serial.log")
    if os.path.exists(serial):
        os.remove(serial)

    qemu = find_qemu(None)
    disk = os.path.join(HERE, "qemu_disk_ot.img")  # FAT32-formatted by the ot suite
    if not os.path.exists(disk):
        with open(disk, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)
    proc, s = _qemu_boot(qemu, iso, port, disk=disk.replace("\\", "/"),
                         serial=serial)

    def size():
        try:
            return os.path.getsize(serial)
        except OSError:
            return 0

    def mark(tag, scr=None):
        n = size()
        print("%-26s %6d B" % (tag, n))
        if scr is not None:
            tail = " ".join(scr.split())[-150:]
            print("   screen: %s" % tail)
        return n

    def do(line, wait=1.6):
        type_text(s, line)
        sendkey(s, "ret", wait)

    try:
        force_text(s)
        if not wait_for_prompt(s, timeout=120.0):
            print("FATAL: no shell prompt")
            return 3
        a = mark("boot+prompt")

        # /bin lives on the FAT32 volume and is empty on a fresh image: the
        # `format` builtin is what (re)installs the .ce apps, so a CE spawn
        # without it just says "unknown command" and proves nothing.
        type_text(s, "format")
        sendkey(s, "ret", 1.2)
        sendkey(s, "y", 0.3)
        sendkey(s, "ret", 1.0)
        for _ in range(30):
            time.sleep(1.0)
            if "Installed missing built-in" in screen_text(s):
                break
        print("format: %s" % ("ok" if "Installed missing built-in" in
                              screen_text(s) else "MISSING"))

        do("ocntools", 3.0)          # CE app via PATH fallback -> /bin/*.ce
        b = mark("after CE spawn (text)", screen_text(s))
        do("exit", 1.5)

        do("desktop", 3.0)
        for k in ("a", "b", "c", "left", "right", "esc"):
            sendkey(s, k, 0.35)
        c = mark("after GUI keys")

        time.sleep(1.0)
        # back to the console and spawn one more CE: does COM1 still append?
        sendkey(s, "esc", 1.5)
        do("ocntools", 3.0)
        d = mark("after CE spawn (post-GUI)", screen_text(s))

        print("\ntext-mode spawn  +%d B" % (b - a))
        print("GUI keys         +%d B" % (c - b))
        print("post-GUI spawn   +%d B" % (d - c))
        if d > c:
            print("VERDICT: A -- channel alive after GUI; GUI itself logs nothing")
        else:
            print("VERDICT: B -- channel silent after GUI; UART state clobbered")
    finally:
        kill_qemu(proc)
    return 0


if __name__ == "__main__":
    sys.exit(main())
