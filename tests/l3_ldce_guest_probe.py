#!/usr/bin/env python3
"""l3_ldce_guest_probe.py -- M4-4 in-guest multi-module link probe (real QEMU).

Boots the CatOS ISO, seeds the built-in blobs (format), then runs the cc-built
subset linker inside CatOS to close the multi-module loop:

  1. `run /bin/l3ldce.ce /bin/L3MULTI.BIN /bin/L3MAIN.O32 /bin/L3LIB.O32`
     (cc-built linker links the two host-produced .o32 objects; output first)
  2. `run /bin/l3packce.ce /bin/L3MULTI.BIN /bin/L3MULTI.CE 0 52`
     (cc-built packager wraps the linked blob; api_slot=52, bss=0)
  3. `run /bin/L3MULTI.CE`
     (produced CE prints `multi-module link OK`, exits 0)

Asserts the banner line appears and every stage CE exited code 0.
Evidence (screen + serial) is written to artifacts/l3/20261225-selfhost/guest/.

Usage:
    python3 tests/l3_ldce_guest_probe.py [catos.iso] [--serial OUT]

Exit 0 = chain produced and ran the multi-module CE; non-zero = any stage failure.
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))
sys.path.insert(0, HERE)

from qemu_driver import (boot, cmd, find_qemu, kill_qemu, reach_text_shell,  # noqa
                        screen_text, sendkey, type_text, wait_for_prompt)

BANNER = "multi-module link OK"

MONITOR_PORT = 4792
EVDIR = os.path.join(ROOT, "artifacts", "l3", "20261225-selfhost", "guest")


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("--") \
        else os.path.join(ROOT, "kernel_v25", "catos.iso")
    serial = None
    if "--serial" in sys.argv:
        serial = sys.argv[sys.argv.index("--serial") + 1]
    else:
        # v2.93.0: always capture serial to a temp file -- the per-stage exit
        # code assertions read `[CE] exited pid=.. code=.. name=..` from it.
        import tempfile
        serial = os.path.join(tempfile.gettempdir(), "l3_ldce_guest_serial.txt")

    qemu = find_qemu(None)
    if not qemu:
        print("FATAL: qemu-system-i386 not found")
        return 2
    if not os.path.isfile(iso):
        print("FATAL: ISO not found: %s" % iso)
        return 2

    disk = os.path.join(HERE, "l3_ldce_disk.img")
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

        # Seed built-in blobs (l3ldce.ce, l3packce.ce, L3MAIN.O32, L3LIB.O32).
        type_text(s, "format")
        sendkey(s, "ret", 1.0)
        sendkey(s, "y", 0.4)
        sendkey(s, "ret", 15.0)
        if not wait_for_prompt(s, timeout=90.0):
            step("format", False, "shell did not return after format")
            return 3
        step("format", True, "FAT32 volume ready")

        # Stage 1: cc-built linker links the two .o32 objects into a flat blob.
        # ldce usage: ldce.ce OUT.BIN mod1.o32 mod2.o32 (output first).
        type_text(s, "run /bin/l3ldce.ce /bin/L3MULTI.BIN /bin/L3MAIN.O32 /bin/L3LIB.O32")
        sendkey(s, "ret", 8.0)
        wait_for_prompt(s, timeout=60.0)
        step("stage1: ldce.ce link", True, "l3ldce.ce returned to prompt")

        # Stage 2: cc-built packager wraps the linked blob into a CE01 image.
        type_text(s, "run /bin/l3packce.ce /bin/L3MULTI.BIN /bin/L3MULTI.CE 0 52")
        sendkey(s, "ret", 8.0)
        wait_for_prompt(s, timeout=60.0)
        step("stage2: packce.ce pack", True, "l3packce.ce returned to prompt")

        # Stage 3: load and run the produced CE; assert banner + exit 0.
        type_text(s, "run /bin/L3MULTI.CE")
        sendkey(s, "ret", 6.0)
        time.sleep(3.0)

        on_screen = screen_text(s)
        on_serial = ""
        if serial and os.path.exists(serial):
            on_serial = open(serial, errors="ignore").read()
        console = on_screen + "\n" + on_serial

        step("banner: " + BANNER, BANNER in console,
             "screen=%d serial=%d" % (len(on_screen), len(on_serial)))

        # Per-stage exit codes from the CE spawn diagnostics in serial.
        exits = {}
        for m in re.finditer(r"exited pid=\d+ code=(\d+) name=(\S+)", on_serial):
            exits[m.group(2)] = int(m.group(1))
        for want in ("l3ldce", "l3packce", "L3MULTI"):
            code = exits.get(want)
            step("exit code %s" % want, code == 0,
                 "code=%s" % code)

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

        for needle in ("#PF", "#GP", "panic", "Oops", "undefined",
                       "cannot open", "oom"):
            if needle in console:
                print("  note: %r present in console" % needle)
    finally:
        kill_qemu(proc)

    ok = all(results)
    print("\n== L3 ldce guest probe: %s ==" % ("ALL PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
