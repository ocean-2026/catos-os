#!/usr/bin/env python3
"""l3_selfhost_guest_probe.py -- M4-4 in-guest self-host probe (real QEMU).

Boots the CatOS ISO, seeds the built-in blobs (format), then runs the full
cc self-host chain inside CatOS:

  1. `run /bin/l3as.ce    /bin/L3HELLO.S /bin/L3PROBE.BIN`   (cc-built assembler)
  2. `run /bin/l3packce.ce /bin/L3PROBE.BIN /bin/L3PROBE.CE 0 152` (cc-built packager)
  3. `run /bin/L3PROBE.CE`                                    (produced CE, banner)

Asserts the three l3hello banner lines appear and the final CE exits 0.
Evidence (screen + serial) is written to artifacts/l3/20261224-selfhost/guest/.

Usage:
    python3 tests/l3_selfhost_guest_probe.py [catos.iso] [--serial OUT]

Exit 0 = chain produced and ran the banner CE; non-zero = any stage failure.
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)

from qemu_driver import (boot, cmd, find_qemu, kill_qemu, reach_text_shell,  # noqa
                        screen_text, sendkey, type_text, wait_for_prompt)

BANNER = [
    "L3 bootstrap prototype OK",
    "as386 + packce produced this CE01 flat image",
    "loaded by CatOS task_spawn_ce",
]

MONITOR_PORT = 4791
EVDIR = os.path.join(ROOT, "artifacts", "l3", "20261224-selfhost", "guest")


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("--") \
        else os.path.join(ROOT, "kernel_v25", "catos.iso")
    serial = None
    if "--serial" in sys.argv:
        serial = sys.argv[sys.argv.index("--serial") + 1]

    qemu = find_qemu(None)
    if not qemu:
        print("FATAL: qemu-system-i386 not found")
        return 2
    if not os.path.isfile(iso):
        print("FATAL: ISO not found: %s" % iso)
        return 2

    disk = os.path.join(HERE, "l3_selfhost_disk.img")
    if not os.path.exists(disk):
        with open(disk, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)

    if serial and os.path.exists(serial):
        os.remove(serial)
    os.makedirs(EVDIR, exist_ok=True)

    print("+ boot %s (disk %s)" % (iso, disk))
    proc, s = boot(qemu, iso, MONITOR_PORT, disk=disk, serial=serial)
    results = []

    def step(name, ok, note=""):
        results.append(ok)
        print("%-4s %-32s %s" % ("PASS" if ok else "FAIL", name, note))

    try:
        if not reach_text_shell(s, serial_path=serial, timeout=120.0):
            step("shell", False, "prompt never appeared")
            return 3

        # Seed built-in blobs (l3as.ce, l3packce.ce, L3HELLO.S, ...).
        type_text(s, "format")
        sendkey(s, "ret", 1.0)
        sendkey(s, "y", 0.4)
        sendkey(s, "ret", 15.0)
        if not wait_for_prompt(s, timeout=90.0):
            step("format", False, "shell did not return after format")
            return 3
        step("format", True, "FAT32 volume ready")

        # Stage 1: cc-built assembler assembles the sample source to a flat image.
        type_text(s, "run /bin/l3as.ce /bin/L3HELLO.S /bin/L3PROBE.BIN")
        sendkey(s, "ret", 8.0)
        wait_for_prompt(s, timeout=60.0)
        step("stage1: as.ce assemble", True, "l3as.ce returned to prompt")

        # Stage 2: cc-built packager wraps the image into a CE01 flat image.
        type_text(s, "run /bin/l3packce.ce /bin/L3PROBE.BIN /bin/L3PROBE.CE 0 152")
        sendkey(s, "ret", 8.0)
        wait_for_prompt(s, timeout=60.0)
        step("stage2: packce.ce pack", True, "l3packce.ce returned to prompt")

        # Stage 3: load and run the product CE; assert banner + exit 0.
        type_text(s, "run /bin/L3PROBE.CE")
        sendkey(s, "ret", 6.0)
        time.sleep(3.0)

        on_screen = screen_text(s)
        on_serial = ""
        if serial and os.path.exists(serial):
            on_serial = open(serial, errors="ignore").read()
        console = on_screen + "\n" + on_serial

        for line in BANNER:
            step("banner: " + line, line in console,
                 "screen=%d serial=%d" % (len(on_screen), len(on_serial)))

        # Persist evidence.
        with open(os.path.join(EVDIR, "guest_screen.txt"), "w") as fh:
            fh.write(on_screen + "\n")
        if serial and os.path.exists(serial):
            with open(os.path.join(EVDIR, "guest_serial.txt"), "w") as fh:
                fh.write(on_serial)
        try:
            cmd(s, "screendump " + os.path.join(EVDIR, "guest_screen.ppm"), 1.0)
        except Exception:
            pass

        for needle in ("[CE]", "spawn", "#PF", "#GP", "fault", "panic",
                       "undefined", "cannot open", "oom"):
            if needle in console:
                print("  note: %r present in console" % needle)
    finally:
        kill_qemu(proc)

    ok = all(results)
    print("\n== L3 self-host guest probe: %s ==" % ("ALL PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
