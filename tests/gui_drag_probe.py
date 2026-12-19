"""Deterministic GUI drag self-check (kernel-side injection, no screendump).

Runs `gui deny` and `gui drag` self-tests over the serial console:
  - gui deny:  DRAG_TITLE sample block MUST move on injected drag, while
               hard-denied blocks must NOT. Line: GUI:deny ... sample_moved=1 result=1
  - gui drag:  drag damage/layout constraints.              Line: GUI:drag ... result=1

This bypasses QEMU screendump timing / mouse coordinate drift entirely, giving
a deterministic PASS/FAIL for the drag *function* (as opposed to mouse_smoke,
which samples PPM frames and can catch a transient 640x400 text-mode frame).

Gate口径（批次 A 后）
--------------------
drag 门禁只认**结构性判据**：`b_same=1`、脏标节点不超子树（`measured <=
subtree+1`）、损伤面积在上限内（`damage_area <= 120000`），以及场景构造决定的
基线常量（total/subtree/rects/area 等）。`frame_us` 与 `budget_ok`（`us<=4000`）
只是报告指标：单帧墙钟在共享 2-vCPU 宿主上受调度抖动支配，4000µs 阈值实际在
测 CI 机器负载，不参与 `result`，`budget_ok=0` 不得导致 FAIL。

Runner structure (P1a 门禁定性后收敛)
-------------------------------------
* Each sub-case boots its OWN fresh QEMU guest: no deny->drag state coupling
  inside one guest.
* After the command is sent the probe waits for the kernel result line on the
  serial file (no blind fixed sleep); the next action only starts once the
  previous result line has landed.
* Retry backstop MAX_ATTEMPTS=3, every retry prints `retry=<n>`: retry is
  ONLY a boot-level fallback (no result line / no prompt / guest exited).
  Once a result line has landed, structural mismatches are a hard FAIL --
  retrying must not be used to re-roll `frame_us`.
"""
import os
import sys as _sys
_sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from evid import evid_path  # noqa: E402  §4.3
import re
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

DENY_MUST = ["sample_moved=1", "result=1"]

# 场景构造决定的 drag 基线常量（与 gui_probe_drag 一一对应）：
# 根下 A(stack)+text、B(stack)+text，total=5；A 子树 subtree=2；
# v2.91.1：input.c 取消「drag_mode==0 回落标题带可拖」后，夹具显式给 A 声明
# DRAG_TITLE（真实窗口根同款）且 B 用 pos_x/pos_y 固定；于是拖拽真正把 A 从
# (0,0) 拖到 (110,100)，B 几何不变 (200,100)，1 条损伤矩形，面积 = 旧A∪新A
# = 120*80*2 + pad = 48216 px²（上限 120000 不变）。
DRAG_EXACT = {
    "ax": 110, "ay": 100, "bx": 200, "by": 100,
    "measured": 2, "total": 5, "subtree": 2,
    "damage_rects": 1, "damage_area": 48216, "b_same": 1,
}
DAMAGE_AREA_CAP = 120000

KV_RE = re.compile(r"(\w+)=(-?\d+)")


def parse_kv(line):
    return dict((k, int(v)) for k, v in KV_RE.findall(line))


def check_drag(line):
    """Structural gate only; returns (ok, fields, problems).

    `frame_us` / `budget_ok` are parsed for the report but never asserted.
    """
    f = parse_kv(line)
    problems = []
    for k, want in DRAG_EXACT.items():
        if f.get(k) != want:
            problems.append("%s=%s(want %s)" % (k, f.get(k), want))
    if f.get("result") != 1:
        problems.append("result=%s(want 1)" % f.get("result"))
    if f.get("measured") is not None and f.get("subtree") is not None:
        if f["measured"] > f["subtree"] + 1:
            problems.append("measured=%d > subtree+1=%d"
                            % (f["measured"], f["subtree"] + 1))
    if f.get("damage_area") is not None and f["damage_area"] > DAMAGE_AREA_CAP:
        problems.append("damage_area=%d > %d"
                        % (f["damage_area"], DAMAGE_AREA_CAP))
    return (not problems), f, problems


def check_deny(line):
    missing = [m for m in DENY_MUST if m not in line]
    return (not missing), parse_kv(line), missing


SUBJECTS = (
    ("deny", "GUI:deny", check_deny),
    ("drag", "GUI:drag", check_drag),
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
for name, needle, checker in SUBJECTS:
    serial = os.path.join(OUT, "serial.log")
    line = None
    ok = False
    fields = {}
    problems = []
    attempts = 0
    for attempt in range(1, MAX_ATTEMPTS + 1):
        attempts = attempt
        try:
            line = run_attempt(name, serial)
        except Exception as e:
            line = None
            print("attempt=%d error=%s" % (attempt, type(e).__name__))
        if line is None:
            # Boot-level failure only: no result line on serial. Retry allowed.
            if attempt < MAX_ATTEMPTS:
                print("retry=%d %s :: no result line" % (attempt, name))
                time.sleep(1.0)  # let the previous guest's monitor socket release
            continue
        # Result line landed: evaluate structural assertions, no re-roll.
        ok, fields, problems = checker(line)
        break
    try:
        open(evid_path(os.path.join(OUT, "serial-copy.txt")), "w", encoding="utf-8").write(
            open(serial, "r", encoding="utf-8", errors="replace").read())
    except OSError:
        pass
    extra = ""
    if name == "drag" and fields:
        extra = (" frame_us=%s budget_ok=%s"
                 % (fields.get("frame_us"), fields.get("budget_ok")))
    print("=== %s === %s :: attempt=%d%s%s"
          % (name, "PASS" if ok else "FAIL", attempts, extra,
             (" :: " + ",".join(problems)) if problems else ""))
    print("  raw: %s" % (line if line is not None else "<no result line>"))
    results.append((name, ok))

n = sum(1 for _, ok in results if ok)
print("SUMMARY %d/%d PASS" % (n, len(results)))
for name, ok in results:
    print("  %-10s %s" % (name, "PASS" if ok else "FAIL"))
if n != len(results):
    raise SystemExit(1)
