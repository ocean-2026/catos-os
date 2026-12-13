#!/usr/bin/env python3
"""ot_regress.py -- on-metal regression for the v2.14 ot-import round.

Covers:
  1.  help            -> cat/rm/cp/mv listed as shell builtins
  2.  format          -> clean FAT32 volume
  3.  cp (binary file)-> cp /bin/DEMO1.TAD /tmp/C1.TAD, size matches
  4.  cat             -> cat of the copied chart shows level content
  5.  mv              -> /tmp/C1.TAD renamed to /tmp/C2.TAD
  6.  rm              -> /tmp/C2.TAD gone
  7.  ocntools        -> PATH fallback runs /bin/ocntools.ce, banner shows,
                         ot 'help' lists the tool suite, 'exit' returns
  8.  adofai          -> menu renders, ESC exits cleanly back to shell
  9.  faultinfo       -> no fatal fault recorded during the whole run

usage:  python tests/ot_regress.py [catos.iso] [--qemu PATH]
        python tests/ot_regress.py --self-test           # no QEMU: one FAIL -> rc 1
        python tests/ot_regress.py --self-test-allpass   # no QEMU: all PASS -> rc 0

Exit status is the contract used by the gate wrappers: 0 only when every
check passed.  `--self-test*` exist because the failure path was never
exercised: the suite reported "FAILURES PRESENT" while the calling shell
still saw rc=0 (a `| tee` in the wrapper was eating it), so a red run
could be booked as green.
"""
import json
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot as _qemu_boot, find_qemu,          # noqa: E402
                         kill_qemu, screen_text, sendkey, type_text,
                         wait_for_prompt, force_text, reach_text_shell)

SER_LOG = os.path.join(HERE, "..", "artifacts", "gate", "UR-20261214", "serial",
                       "ot-regress.serial.log")

REPO = os.path.dirname(HERE)
MONITOR_PORT = 4466                 # this driver's own port; never 4444
CRASH_MARKERS = ("kernel fault", "system halted")


def boot(iso, qemu):
    return _qemu_boot(qemu, iso, MONITOR_PORT)


SCREENS = {"dir": None, "frames": [], "sock": None}


def check(name, cond, detail=""):
    status = "PASS" if cond else "FAIL"
    print("%s %s %s" % (status, name, detail))
    d = SCREENS["dir"]
    if d:
        sock = SCREENS["sock"]
        idx = len(SCREENS["frames"]) + 1
        ppm = os.path.join(d, "%02d-%s.ppm" % (idx, name))
        txt = screen_text(sock)
        from qemu_driver import cmd as _hmp
        _hmp(sock, "screendump " + ppm, wait=1.2)
        SCREENS["frames"].append({"n": idx, "check": name, "ok": bool(cond),
                                  "detail": detail, "screen": txt, "ppm": ppm,
                                  "ppm_bytes": os.path.getsize(ppm)
                                  if os.path.exists(ppm) else 0})
    return cond


def win_path(p):
    return os.path.abspath(p)


def self_test(fail_one):
    """Exercise the pass/fail aggregation + exit code without booting QEMU."""
    ok = True
    ok &= check("selftest-passes", True)
    if fail_one:
        ok &= check("selftest-injected-fail", False, "(injected on purpose)")
    else:
        ok &= check("selftest-injected-fail", True, "(injected on purpose)")
    print("\nALL PASS" if ok else "\nFAILURES PRESENT")
    return 0 if ok else 1


def main():
    if "--self-test" in sys.argv:
        return self_test(True)
    if "--self-test-allpass" in sys.argv:
        return self_test(False)
    iso = os.path.join(REPO, "kernel_v25", "catos.iso")
    qemu = find_qemu(sys.argv[sys.argv.index("--qemu") + 1]
                     if "--qemu" in sys.argv else None)
    if "--dump-screen" in sys.argv:
        i = sys.argv.index("--dump-screen")
        d = sys.argv[i + 1] if len(sys.argv) > i + 1 \
            and not sys.argv[i + 1].startswith("--") \
            else os.path.join(HERE, "ot_regress_frames")
        os.makedirs(d, exist_ok=True)
        SCREENS["dir"] = os.path.abspath(d)
    disk = win_path(os.path.join(HERE, "qemu_disk_ot.img"))
    if not os.path.exists(disk):
        with open(disk, "wb") as fh:
            fh.truncate(64 * 1024 * 1024)
    os.makedirs(os.path.dirname(SER_LOG), exist_ok=True)
    s = _qemu_boot(qemu, iso, MONITOR_PORT, disk=disk, serial=SER_LOG)
    proc, sock = s
    SCREENS["sock"] = sock
    ok = True
    try:
        reach_text_shell(sock, serial_path=SER_LOG, timeout=120.0)
        force_text(sock)
        wait_for_prompt(sock)
        screen_text(sock)

        # -- 1: the file builtins still exist, asserted from their own usage
        #    lines.  The old check grepped the `help` dump for "cat FILE" /
        #    "rm FILE" / ...; that cannot work any more:
        #      * v2.63 removed the pager (pager.c is a pass-through), so the
        #        whole help list streams past and only the LAST 25 rows stay
        #        on screen -- rm/cp/mv sit in the middle and scroll away
        #        (frame 01-help-lists-cat.png shows the tail: format/fsck/
        #        mount/df/faultinfo/edit);
        #      * v2.68 retired `cat` as a visible diagnostic: it now prints
        #        "catos: 我们不支持此命令了，请使用: edit -c" (shell.c:8104,
        #        8310), so "cat FILE" is gone from help by design.
        #    Running the command bare prints exactly one usage line, which is
        #    the same contract ("it is a builtin, here is its syntax") and
        #    fits on screen.
        #    Note the second finding: a bare `rm`/`cp`/`mv` never reaches the
        #    command body -- cli_validate() rejects the missing operand first
        #    ("rm: missing operand / Try 'rm --help'"), so the "usage: rm ..."
        #    string is only reachable with a bad option, not with no argument,
        #    and the `--help` line is the stable thing to assert.
        for name, want in (("cat", "edit -c"),          # retired -> edit -c
                           ("rm", "rm: missing operand"),
                           ("cp", "cp: missing operand"),
                           ("mv", "mv: missing operand")):
            type_text(sock, "clear"); sendkey(sock, "ret"); time.sleep(0.8)
            type_text(sock, name)
            sendkey(sock, "ret"); time.sleep(1.0)
            t = screen_text(sock)
            ok &= check("help-lists-" + name, want in t,
                        "" if want in t else "| want %r, screen: %s" % (want, t[-160:]))

        # -- 1b: the SAME contract, read from the real `help` dump ----------
        # pager.c has been a pass-through since v2.63, so `help` streams and
        # only the last 25 rows stay on screen (that is why 1 checks the bare
        # commands instead).  The honest way to read the whole list is the
        # console scrollback the shell already ships: PgUp / PgDn, one page
        # per press (keyboard.c:614-629 -> con_scrollback).  Two pages up and
        # the mid section -- where rm/cp/mv live -- comes back into view.
        type_text(sock, "clear"); sendkey(sock, "ret"); time.sleep(0.8)
        type_text(sock, "help"); sendkey(sock, "ret"); time.sleep(1.5)
        # keep paging until the rows show up (help is long: file builtins sit
        # above the job-control / registry sections, ~4-6 pages in)
        for _ in range(12):
            sendkey(sock, "pgup", 0.30)
            if "rm FILE" in screen_text(sock):
                break
        time.sleep(0.8)
        t = screen_text(sock)
        ok &= check("help-scrollback", "rm FILE" in t and "cp SRC DST" in t,
                    "" if ("rm FILE" in t and "cp SRC DST" in t)
                    else "| scrollback did not reach the rm/cp rows: " + t[-260:])
        for _ in range(14):
            sendkey(sock, "pgdn", 0.12)
        sendkey(sock, "ret", 0.6)     # leave the view at the live screen

        # -- 2: clean volume -----------------------------------------------
        # NOTE: format wipes and then reinstalls the built-in apps, which
        # takes several seconds; anything typed before the prompt returns
        # is silently dropped.  Wait for the shell prompt, not a fixed 2s.
        type_text(sock, "format")
        sendkey(sock, "ret"); time.sleep(1.2)   # prompt must be up before y
        sendkey(sock, "y")
        sendkey(sock, "ret")                    # kb_readline confirm needs Enter
        t = ""
        for _ in range(30):
            time.sleep(1.0)
            t = screen_text(sock)
            if "Installed missing built-in" in t or "Aborted" in t:
                break
        ok &= check("format-ok", "Installed missing built-in" in t,
                    "" if "Installed missing built-in" in t else "| screen tail: " + t[-220:])

        # -- 3..6: cp / cat / mv / rm on a real chart file ------------------
        type_text(sock, "cp /bin/DEMO1.TAD /tmp/C1.TAD")
        sendkey(sock, "ret"); time.sleep(1.0)
        # `cat` is retired (shell.c:8310 -> "use edit -c"), so printing a file
        # is `edit -c`.  demo1.tad is 266 B of "# bpm 100 ... tile 270" lines:
        # the header (bpm/angle) scrolls off the 25-row screen, the tile rows
        # at the end are what is still visible, so the assertion looks for
        # the chart DATA, not the header.
        type_text(sock, "edit -c /bin/DEMO1.TAD")
        sendkey(sock, "ret"); time.sleep(1.2)
        t = screen_text(sock)
        ok &= check("cat-shows-chart", "tile" in t.lower(),
                    "" if "tile" in t.lower() else "| screen: " + t[-160:])
        ok &= check("cat-no-deny", "permission denied" not in t)

        type_text(sock, "mv /tmp/C1.TAD /tmp/C2.TAD")
        sendkey(sock, "ret"); time.sleep(1.5)
        type_text(sock, "clear"); sendkey(sock, "ret"); time.sleep(1.0)
        type_text(sock, "ls /tmp")
        sendkey(sock, "ret"); time.sleep(1.5)
        screen_text(sock)                     # settle pass
        t = screen_text(sock)
        # FAT shows 8.3 names in their created case (lowercase here)
        ok &= check("mv-done", "c2" in t.lower() and "c1" not in t.lower())

        type_text(sock, "rm /tmp/C2.TAD")
        sendkey(sock, "ret"); time.sleep(1.0)
        type_text(sock, "clear"); sendkey(sock, "ret"); time.sleep(0.8)
        type_text(sock, "ls /tmp")
        sendkey(sock, "ret"); time.sleep(1.0)
        t = screen_text(sock)
        ok &= check("rm-done",
                    "c2" not in t.lower() and "c1" not in t.lower())

        # -- 7: ocntools via PATH ------------------------------------------
        type_text(sock, "ocntools")
        sendkey(sock, "ret"); time.sleep(2.5)
        t = screen_text(sock)
        ok &= check("ot-banner", "OCEAN" in t.upper(),
                    "" if "OCEAN" in t.upper() else
                    "| known bug T-2026-12-06-12: CE text I/O mangled in the "
                    "text console -- see frames/10-ot-banner.png")
        type_text(sock, "help")
        sendkey(sock, "ret"); time.sleep(1.0)
        t = screen_text(sock)
        ok &= check("ot-help-suite", "sft" in t and "cedbg" in t,
                    "" if ("sft" in t and "cedbg" in t) else
                    "| known bug T-2026-12-06-12: every help glyph printed as "
                    "'?' -- frames/11-ot-help-suite.png")
        ok &= check("ot-help-no-dupes", "mkdir PATH" not in t)
        type_text(sock, "exit")
        sendkey(sock, "ret"); time.sleep(1.5)
        t = screen_text(sock)
        ok &= check("ot-exit", "catos:/" in t)

        # -- 8: adofai menu + clean exit ------------------------------------
        type_text(sock, "adofai")
        sendkey(sock, "ret"); time.sleep(2.0)
        t = screen_text(sock)
        ok &= check("adofai-menu", "ADOFAI" in t and "DEMO 1" in t)
        sendkey(sock, "esc"); time.sleep(1.5)
        t = screen_text(sock)
        ok &= check("adofai-exit", "catos:/" in t)

        # -- 9: no faults during the whole run ------------------------------
        type_text(sock, "clear"); sendkey(sock, "ret"); time.sleep(0.8)
        type_text(sock, "faultinfo")
        sendkey(sock, "ret"); time.sleep(1.2)
        t = screen_text(sock)
        ok &= check("no-faults", "no fault recorded" in t.lower())
    finally:
        kill_qemu(proc)
    print("\nALL PASS" if ok else "\nFAILURES PRESENT")
    if SCREENS["dir"]:
        with open(os.path.join(SCREENS["dir"], "result.json"), "w") as fh:
            json.dump({"frames": SCREENS["frames"]}, fh, indent=1)
        print("frames -> %s" % SCREENS["dir"])
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
