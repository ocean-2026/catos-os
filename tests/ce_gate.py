#!/usr/bin/env python3
"""ce_gate.py -- `ce` gate wrapper.

Runs the existing CE single-source check, then the J8 N4 loader negative
case (10 malformed CE01 headers).  Keeping both under the existing `ce`
gate avoids changing the public 14-gate count while making "loader must
reject and survive" a real gate.

usage: python3 tests/ce_gate.py <catos.iso> <attack-log-dir>
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, ".."))


def run(argv):
    print("+ " + " ".join(argv), flush=True)
    return subprocess.call(argv, cwd=ROOT)


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    iso = os.path.abspath(sys.argv[1])
    logs = os.path.abspath(sys.argv[2])
    os.makedirs(logs, exist_ok=True)

    rc = run([sys.executable, os.path.join(HERE, "ce_single_source_gate.py")])
    if rc != 0:
        return rc

    # The attack CEs are not part of `build.sh iso`; compile on demand so the
    # gate is self-sufficient on a clean tree.
    bin_dir = os.path.join(ROOT, "kernel_v25", "extapp", "bin")
    src_dir = os.path.join(ROOT, "kernel_v25", "extapp", "attacks")
    for name in ("atk_pipe",):
        ce = os.path.join(bin_dir, name + ".ce")
        if not os.path.isfile(ce):
            rc = run(["sh", os.path.join(ROOT, "kernel_v25", "extapp",
                                        "build_ce.sh"),
                      os.path.join(src_dir, name + ".c"), "bin"])
            if rc != 0:
                print("FAIL: could not build %s" % name)
                return rc

    # J8 negative set: N2 pipe close-abuse (A11) + N4 malformed CE01 headers
    # (A16).  A14 (ring3 stack overflow) stays out: its long-standing verdict
    # is C5 "attacker killed, shell does not return to a prompt", which is a
    # known behaviour, not a gate-able pass/fail.
    rc = run([sys.executable, os.path.join(HERE, "crash_attack.py"),
              "--only", "A11,A16", "--iso", iso, "--logs", logs])
    if rc != 0:
        return rc

    # J8 N5: corrupted FAT chain on a disposable volume copy -> read-only
    # full-volume fsck must report lost=1 cross=1 bad=1 loop=1, stay stable
    # on a second pass and never panic.
    rc = run([sys.executable, os.path.join(HERE, "fsck_volume_regress.py"),
              iso, "--port", "4571"])
    if rc != 0:
        return rc
    return 0


if __name__ == "__main__":
    sys.exit(main())
