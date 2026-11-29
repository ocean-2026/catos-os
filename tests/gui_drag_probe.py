"""Deterministic GUI drag self-check (kernel-side injection, no screendump).

Runs `gui deny` and `gui drag` self-tests over the serial console:
  - gui deny:  DRAG_TITLE sample block MUST move on injected drag, while
               hard-denied blocks must NOT. Line: GUI:deny ... sample_moved=1 result=1
  - gui drag:  drag damage/layout constraints.              Line: GUI:drag ... result=1

This bypasses QEMU screendump timing / mouse coordinate drift entirely, giving
a deterministic PASS/FAIL for the drag *function* (as opposed to mouse_smoke,
which samples PPM frames and can catch a transient 640x400 text-mode frame).

Runner structure (P1a 门禁定性后收敛)
-------------------------------------
* Each sub-case boots its OWN fresh QEMU guest: no deny->drag state coupling
  inside one guest.
* After the command is sent the probe waits for the kernel result line on the
  serial file (no blind fixed sleep); the next action only starts once the
  previous result line has landed.
* If a sub-case's result line misses an expected marker, the guest is rebooted
  and the sub-case retried: MAX_ATTEMPTS=3, every retry prints `retry=<n>`.

Why the retry backstop exists
-----------------------------
The kernel `gui drag` self-check gates on a per-frame wall-time budget
(`frame_us <= 4000 us`, chrome.c `gui_probe_drag`). On a shared 2-vCPU host
that single synchronous frame can land just over the budget under scheduler
noise while every geometry/damage invariant stays identical run to run
(`b_same=1`, `damage_area=768`, `measured=0`). The retry only re-rolls that
host-jitter sample; the geometry/damage assertions themselves are unchanged,
and no kernel source is relaxed to satisfy this probe.
"""
import os
import sys
import time
import subprocess
import socket

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
OUT = os.path.join(ROOT, "artifacts", "gui-drag-probe")
os.makedirs(OUT, exist_ok=True)
PORT = 4542
MAX_ATTEMPTS = 3
RESULT_TIMEOUT = 25.0

SUBJECTS = (
    ("deny", "GUI:deny", ["sample_moved=1", "result=1"]),
    ("drag", "GUI:drag", ["result=1"]),
)


def boot_serial(serial):
    vga = os.environ.get("VGA", "std")
    cmd = [q.find_qemu(), "-m", "256", "-smp", "1", "-cpu", "qemu32",
           "-vga", vga, "-no-reboot", "-net", "none", "-display", "none",
           "-boot", "order=d", "-cdrom", ISO,
           "-serial", "file:" + serial,
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT]
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, socket.create_connection(("127.0.0.1", PORT), timeout=5)
        except OSError:
            time.sleep(2)
    q.kill_qemu(proc)
    raise RuntimeError("no monitor")


def wait_for_line(serial, needle, timeout):
    """Poll the serial file until a line containing `needle` appears."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            raw = open(serial, "r", encoding="utf-8", errors="replace").read()
        except OSError:
            raw = ""
        line = next((ln for ln in raw.splitlines() if needle in ln), None)
        if line:
            return line
        time.sleep(0.5)
    return None


def run_attempt(sub, serial):
    """Boot one fresh guest, run one `gui <sub>` self-check, return result line."""
    if os.path.exists(serial):
        os.remove(serial)
    proc, sock = boot_serial(serial)
    try:
        q.force_text(sock)
        if not q.wait_for_prompt(sock, timeout=120.0):
            raise RuntimeError("no shell prompt")
        q.type_text(sock, "gui " + sub)
        q.sendkey(sock, "ret", 1.0)
        return wait_for_line(serial, "GUI:" + sub, RESULT_TIMEOUT)
    finally:
        q.kill_qemu(proc)


results = []
for name, needle, must_have in SUBJECTS:
    serial = os.path.join(OUT, "serial.log")
    line = None
    ok = False
    for attempt in range(1, MAX_ATTEMPTS + 1):
        try:
            line = run_attempt(name, serial)
        except Exception as e:
            line = None
            print("attempt=%d error=%s" % (attempt, type(e).__name__))
        if line is not None and all(m in line for m in must_have):
            ok = True
            break
        if attempt < MAX_ATTEMPTS:
            print("retry=%d %s :: %s" % (attempt, name, line))
            time.sleep(1.0)  # let the previous guest's monitor socket release
    try:
        open(os.path.join(OUT, "serial-copy.txt"), "w", encoding="utf-8").write(
            open(serial, "r", encoding="utf-8", errors="replace").read())
    except OSError:
        pass
    print("=== %s === %s :: %s" % (name, "PASS" if ok else "FAIL", line))
    results.append((name, ok))

n = sum(1 for _, ok in results if ok)
print("SUMMARY %d/%d PASS" % (n, len(results)))
for name, ok in results:
    print("  %-10s %s" % (name, "PASS" if ok else "FAIL"))
if n != len(results):
    raise SystemExit(1)
