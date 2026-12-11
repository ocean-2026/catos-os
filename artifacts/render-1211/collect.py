#!/usr/bin/env python3
"""render-1211 evidence collector.

Usage:
  python3 collect.py <scenario>
Scenarios:
  static  - idle-loop desktop (notepad + term) -> static.png
  idle3   - 3s idle zero-redraw probe -> serial counters
  busy    - framelog interval series + perf ring + six-stage table
  shots   - ovlterm overlap.png, draghold drag.png, occl RENDER line

Serial is attached over a TCP socket so host can timestamp each FRAME line.
"""
import os, sys, time, socket, subprocess, threading, re, statistics
ROOT = "/home/user/work/catos-merge"
sys.path.insert(0, os.path.join(ROOT, "tests"))
import qemu_driver as q

OUT = os.path.join(ROOT, "artifacts/render-1211")
WORK = os.path.join(OUT, "work")
os.makedirs(WORK, exist_ok=True)
ISO = os.environ.get("CATOS_ISO", os.path.join(ROOT, "kernel_v25/catos.iso"))
QEMU = q.find_qemu("/home/user/.local/bin/qemu-system-i386")

MON_PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 4581
SER_PORT = MON_PORT + 1


class SerialReader(threading.Thread):
    def __init__(self, port, logpath):
        super().__init__(daemon=True)
        self.port = port
        self.logpath = logpath
        self.lines = []          # (t, text)
        self.buf = ""
        self.sock = None
        self.stop = threading.Event()

    def run(self):
        deadline = time.time() + 30
        while time.time() < deadline:
            try:
                self.sock = socket.create_connection(("127.0.0.1", self.port), timeout=2)
                break
            except OSError:
                time.sleep(0.3)
        if self.sock is None:
            return
        self.sock.setblocking(False)
        with open(self.logpath, "w", encoding="utf-8") as lf:
            while not self.stop.is_set():
                try:
                    b = self.sock.recv(65536)
                except BlockingIOError:
                    time.sleep(0.02); continue
                except OSError:
                    break
                if not b:
                    break
                self.buf += b.decode("latin-1", "replace")
                while "\n" in self.buf:
                    line, self.buf = self.buf.split("\n", 1)
                    self.lines.append((time.time(), line))
                    lf.write(line + "\n"); lf.flush()

    def text(self):
        return "\n".join(l for _, l in self.lines)

    def grep(self, needle):
        return [(t, l) for t, l in self.lines if needle in l]


def boot(reader):
    iso = q._stage_image(ISO)
    cmd = [QEMU, "-m", "256", "-no-reboot", "-net", "none", "-display", "none",
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % MON_PORT,
           "-cdrom", iso, "-boot", "order=d",
           "-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
           "-serial", "tcp:127.0.0.1:%d,server,nowait" % SER_PORT]
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    sock = None
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            sock = socket.create_connection(("127.0.0.1", MON_PORT), timeout=5)
            break
        except OSError:
            time.sleep(2)
    if sock is None:
        q.kill_qemu(proc); raise RuntimeError("no monitor")
    return proc, sock


def screendump(sock, ppm):
    if os.path.exists(ppm):
        os.remove(ppm)
    q.cmd(sock, "screendump %s" % ppm, 1.0)
    deadline = time.time() + 10
    while time.time() < deadline:
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            return True
        time.sleep(0.3)
    return False


def to_png(ppm, png):
    from PIL import Image
    Image.open(ppm).convert("RGB").save(png)


def wait_serial(reader, needle, timeout=30.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if reader.grep(needle):
            return True
        time.sleep(0.3)
    return False


def p95(vals):
    if not vals:
        return 0
    s = sorted(vals)
    return s[(len(s) * 95) // 100]


def dump_frame_csv(reader, path):
    """Persist FRAME line host timestamps; return interval ms list."""
    fr = [(t, l) for t, l in reader.lines if l.startswith("FRAME ")]
    prev = None
    intervals = []
    with open(path, "w", encoding="utf-8") as cf:
        cf.write("t,frame,n,px\n")
        for t, l in fr:
            m = re.search(r"t=(\d+) n=(\d+) px=(\d+)", l)
            if m:
                if prev is not None:
                    intervals.append((t - prev) * 1000.0)
                prev = t
                cf.write("%.3f,%s,%s,%s\n" % (t, m.group(1), m.group(2), m.group(3)))
    return intervals


def run(scenario):
    log = os.path.join(WORK, "serial-%s.txt" % scenario)
    reader = SerialReader(SER_PORT, log)
    reader.start()
    proc, sock = boot(reader)
    try:
        q.force_text(sock)
        if not q.wait_for_prompt(sock, 90.0):
            print("FAIL: no prompt"); return 3
        time.sleep(1.0)

        if scenario == "static":
            q.type_text(sock, "gui mw term"); q.sendkey(sock, "ret", 3.0)
            wait_serial(reader, "MW:term", 8.0)
            time.sleep(1.0)
            ppm = os.path.join(WORK, "static.ppm")
            if screendump(sock, ppm):
                to_png(ppm, os.path.join(OUT, "static.png"))
                print("static.png saved")
            wait_serial(reader, "GUI:frame", 5.0)

        elif scenario == "idle3":
            q.type_text(sock, "gui idle3"); q.sendkey(sock, "ret", 2.0)
            wait_serial(reader, "GUI:idle3 frames1=", 15.0)
            time.sleep(1.0)

        elif scenario == "busy":
            q.type_text(sock, "gui framelog on"); q.sendkey(sock, "ret", 1.0)
            q.type_text(sock, "gui perf reset"); q.sendkey(sock, "ret", 0.5)
            q.type_text(sock, "gui mw open2"); q.sendkey(sock, "ret", 3.0)
            time.sleep(1.5)
            q.type_text(sock, "gui perf"); q.sendkey(sock, "ret", 1.0)
            q.type_text(sock, "gui renderstat"); q.sendkey(sock, "ret", 2.0)
            wait_serial(reader, "RENDER: stage_us:", 5.0)
            # 进空闲桌面稳态采集连续 FRAME 行（≥20 帧），帧间隔由宿主机按
            # 串口行到达时间戳差分。
            q.type_text(sock, "gui shot-notepad"); q.sendkey(sock, "ret", 4.0)
            time.sleep(4.0)
            wait_serial(reader, "FRAME ", 5.0)

        elif scenario == "shots":
            q.type_text(sock, "gui mw ovlterm"); q.sendkey(sock, "ret", 3.0)
            wait_serial(reader, "MW:ovlterm B", 8.0)
            time.sleep(0.6)
            ppm = os.path.join(WORK, "overlap.ppm")
            if screendump(sock, ppm):
                to_png(ppm, os.path.join(OUT, "overlap.png"))
                print("overlap.png saved")
            q.type_text(sock, "gui mw draghold"); q.sendkey(sock, "ret", 3.0)
            wait_serial(reader, "MW:draghold", 8.0)
            time.sleep(0.6)
            ppm = os.path.join(WORK, "drag.ppm")
            if screendump(sock, ppm):
                to_png(ppm, os.path.join(OUT, "drag.png"))
                print("drag.png saved")
            q.type_text(sock, "gui mw occl"); q.sendkey(sock, "ret", 3.0)
            wait_serial(reader, "RENDER: occl_win=", 8.0)
            time.sleep(1.0)

        csv = os.path.join(WORK, "frame-%s.csv" % scenario)
        intervals = dump_frame_csv(reader, csv)
        if intervals:
            print("=== frame intervals (ms), n=%d ===" % len(intervals))
            print("min=%.2f max=%.2f median=%.2f p95=%.2f"
                  % (min(intervals), max(intervals),
                     statistics.median(intervals), p95(intervals)))
            print("series=" + ",".join("%.1f" % v for v in intervals))
        reader.stop.set()
        time.sleep(0.3)
        print("=== relevant serial ===")
        for _, l in reader.lines:
            if re.search(r"GFX:mode|RENDER:|GLASS:|GUI:perf|FRAME |MW:|GUI:idle3|POS:|TERM:open|DMG:", l):
                print(l)
    finally:
        q.kill_qemu(proc)
        reader.stop.set()


if __name__ == "__main__":
    sys.exit(run(sys.argv[1]) or 0)
