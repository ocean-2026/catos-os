#!/usr/bin/env python3
"""selftest_ot_exitcode.py -- prove ot_regress' exit contract without QEMU.

The suite reported "FAILURES PRESENT" while the caller still saw rc=0 (a
`| tee` ate the status), so a red run could be booked green.  This test
runs the two no-QEMU modes added to ot_regress and asserts the exit
status: an injected FAIL must yield 1, an all-pass run must yield 0.

usage: python tests/selftest_ot_exitcode.py
exit 0 = contract holds
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def run(mode):
    p = subprocess.run([sys.executable, os.path.join(HERE, "ot_regress.py"), mode],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.returncode, p.stdout.decode("latin-1", "replace")


def main():
    bad, out = run("--self-test")
    print("injected-FAIL run rc=%d (want 1)\n%s" % (bad, out.strip()))
    good, out2 = run("--self-test-allpass")
    print("all-PASS run rc=%d (want 0)\n%s" % (good, out2.strip()))
    ok = (bad == 1 and good == 0
          and "FAILURES PRESENT" in out and "ALL PASS" in out2)
    print("\nselftest: %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
