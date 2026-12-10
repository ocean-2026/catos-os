#!/usr/bin/env python3
"""T-2026-12-10-35 host-side synthetic assertions for shell_liveness().

Requirement (task step 1): the fix must be a criterion correction, not
"paint red green":
  ① a real non-response (neither fault record nor prompt) still reads dead;
  ② A16-style screens that only echo the boot-cleanliness line with the
     root prompt back are NOT dead.

Synthesised strings only -- no QEMU, no real guest in this step.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests"))

from crash_attack import shell_liveness  # noqa: E402

CASES = [
    # (label, screen text, expect alive, expect prompt_back, expect boot_dirty)
    ("prompt back (user '$') + fault record",
     "catos:~$ faultinfo\nlast fault: ring3 at 0x00012345\ncatos:~$ ",
     True, True, False),
    ("boot-cleanliness line ONLY, root prompt '#' back (no fault dump)",
     "previous boot did not finish cleanly\ncatos:~# ",
     True, True, True),
    ("empty screen: no fault record, no prompt -> non alive",
     "\n\n\n",
     False, False, False),
    ("guard: boot-cleanliness line ALONE, no prompt, no fault -> still non alive",
     "previous boot did not finish cleanly\n",
     False, False, True),
    ("guard: fault dump alone, no prompt -> alive (record proves shell answered)",
     "last fault: ring0x0 0x00020000",
     True, False, False),
    ("guard: root prompt '#' with no fault -> alive (old regex \\$ missed '#')",
     "catos:/root# ",
     True, True, False),
]

fail = 0
for label, txt, exp_alive, exp_prompt, exp_dirty in CASES:
    lv = shell_liveness(txt)
    ok = (lv["alive"] == exp_alive and lv["prompt_back"] == exp_prompt
          and lv["boot_dirty"] == exp_dirty)
    print("[%s] %s" % ("PASS" if ok else "FAIL", label))
    print("      alive=%s prompt_back=%s fault_dump=%s boot_dirty=%s"
          % (lv["alive"], lv["prompt_back"], lv["fault_dump"], lv["boot_dirty"]))
    if not ok:
        fail += 1
        print("      EXPECTED alive=%s prompt_back=%s boot_dirty=%s"
              % (exp_alive, exp_prompt, exp_dirty))

# rule check (criterion, not code): run_one() maps "OK and not alive" -> C5.
# i.e. the empty-screen case above still yields C5, the dirty+prompt case
# does not. Assert the mapping explicitly against the source text.
src = open(os.path.join(ROOT, "tests", "crash_attack.py"), encoding="utf-8").read()
assert 'if rec["result"] == "OK" and not alive' in src, "C5 mapping lost"
print("[PASS] C5 mapping retained: OK + not alive -> C5 in run_one()")

sys.exit(1 if fail else 0)
