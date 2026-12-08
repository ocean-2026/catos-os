#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""conwrap_cjk_probe.py -- T-2026-12-07-03 console reentrancy judgement.

Question
--------
`be_text.c:text_note_cjk()` is called from `text_draw_cell()`, which is the
`be->draw_cell` callback painted by `render_flush()` -- i.e. from *inside*
`con_write_n()`.  It then calls `con_write()`.  That is a reentrant write of
the console from a draw callback, sharing the global UTF-8 decoder state
(`u_need`/`u_cp`, render.c:606-618) and the cursor (`cur_x`/`cur_y`).  If a
flush ever interleaves with a still-decoding buffer, render.c:613
(`(b & 0xC0) != 0x80 -> '?'`) turns the next ASCII byte into '?' and eats it
-- the symptom quoted in the todo: a '?' at the start of a line, "ocean"
turning into "?cea".

Method
------
1. Host serves a UTF-8 body over plain HTTP (slirp: guest -> 10.0.2.2:<port>).
   The body is one CJK run longer than 2x the 80-column line width, with the
   ASCII word "ocean" glued right after the hanzi, plus enough lines to force
   console scrolling.
2. Boot, force the text console, `format`, then `curl http://10.0.2.2:<port>/`
   with `-serial file:` attached, so the one-shot `TXT:cjk d=<depth> m=<max>`
   breadcrumb lands on disk.
3. Read the VGA frame buffer (80x25, byte exact, via the monitor `xp` dump) and
   compare the whole region to a *model* of render.c's own layout rules --
   UTF-8 decode, wide-cell pairing, wrap, scroll, output indent.
4. Verdict:
   - `d=1` in the breadcrumb  -> the hint ran outside con_write_n (no reentry)
   - `d>=2`                    -> reentrancy confirmed by measurement
   - any byte that the model does not predict -> corruption (with a per-row diff)

Judgement (machine readable, printed as `JUDGE:` lines)
  - MODEL_MATCH=1/0        byte-exact grid within the output region
  - OCEAN_INTACT=1/0       every modelled "ocean" survives; no "?cea" anywhere
  - LEAD_Q spurious        '?' at column 0 of a row where the model has none
  - TXT_CJK_D, TXT_CJK_M   the reentrancy breadcrumb

Exit code: 0 all judgements pass, 1 corruption, 2 setup failure (BLOCKED).

Usage
  python3 tests/conwrap_cjk_probe.py [iso] [--http-port N] [--monitor-port N]
                                     [--out DIR]
"""
import os
import re
import socket
import sys
import threading
import time
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from qemu_driver import (boot, cmd, find_qemu, force_text, kill_qemu,  # noqa: E402
                         read_screen, sendkey, type_text, wait_for_prompt)

HTTP_PORT = 8123
MONITOR_PORT = 4619
COLS, ROWS = 80, 25
BODY_PATH = "/cjkwrap.txt"
HANZI = "海"

# The one-shot hint text_note_cjk() emits (be_text.c); the model has to
# account for it: it is written while the body's flush is still running.
HINT = "\nnote: 切 gfx 模式可显示中文 (switch to gfx mode to display CJK)\n"          # one 16x16 glyph, two text cells, one '?' in text mode


# --------------------------------------------------------------------------
# body: "海ocean" is 2 + 5 = 7 columns; 11 of them (77 cols) + the 12th hanzi
# (78..79) fills the row exactly, so the wrap lands on the ASCII "ocean" --
# a wrapped row can never legitimately start with '?' and the "ocean -> ?cea"
# symptom has a stable place to show up.
# --------------------------------------------------------------------------
def make_body():
    unit = "ocean" + HANZI                     # 7 columns; wrap lands on ASCII,
                                               # so no row can start with a bare '?'
    long_line = "L01|" + unit * 24             # ~171 cols -> two wraps
    lines = []
    for i in range(3, 21):                     # force console scrolls first
        lines.append("R%02d|%s" % (i, unit * 4))
    # the long CJK line sits near the bottom so it stays on screen while the
    # rows above it have already scrolled away
    lines += [long_line,
              "ANCHOR-ocean-0123456789-abcdefghij",   # pure ASCII control row
              "L02|tail-" + unit * 3 + "-end",
              "MARKER-ocean-END"]
    return ("\n".join(lines) + "\n").encode("utf-8")


# --------------------------------------------------------------------------
# model: reproduce render.c's cell placement, byte for byte
# --------------------------------------------------------------------------
def model_screen(body, header, footer, hint="", indent=2):
    """Return (rows, meta) for the whole command output.

    header/footer are the two ASCII lines the shell prints around a curl
    body (`--- url ---` / `--- N bytes ---`).  `indent` is the v2.73 CLI
    output indent applied to every line that *starts* at column 0; a
    wrapped continuation is not indented.
    """
    grid = [[' '] * COLS for _ in range(ROWS)]
    cur_x = cur_y = 0
    line_start = 1
    stats = {"q": 0, "wide": 0, "scrolls": 0, "q_at_col0": 0}

    def scroll():
        grid.pop(0)
        grid.append([' '] * COLS)
        stats["scrolls"] += 1

    def put_ascii(ch, at_line_start):
        nonlocal cur_x, cur_y
        w = 1
        if at_line_start and indent:
            for _ in range(indent):
                if cur_x + 1 > COLS:
                    cur_x = 0; cur_y += 1
                    while cur_y >= ROWS:
                        scroll(); cur_y = ROWS - 1
                grid[cur_y][cur_x] = ' '; cur_x += 1
        if cur_x + w > COLS:
            cur_x = 0; cur_y += 1
            while cur_y >= ROWS:
                scroll(); cur_y = ROWS - 1
        grid[cur_y][cur_x] = ch
        cur_x += w

    def put_wide(at_line_start):
        nonlocal cur_x, cur_y
        if at_line_start and indent:
            for _ in range(indent):
                if cur_x + 1 > COLS:
                    cur_x = 0; cur_y += 1
                    while cur_y >= ROWS:
                        scroll(); cur_y = ROWS - 1
                grid[cur_y][cur_x] = ' '; cur_x += 1
        if cur_x + 2 > COLS:
            cur_x = 0; cur_y += 1
            while cur_y >= ROWS:
                scroll(); cur_y = ROWS - 1
        grid[cur_y][cur_x] = '?'; grid[cur_y][cur_x + 1] = ' '
        cur_x += 2
        stats["q"] += 1; stats["wide"] += 1

    def feed(text):
        nonlocal line_start, cur_x, cur_y
        for ch in text:
            if ch == '\n':
                cur_x = 0; cur_y += 1
                while cur_y >= ROWS:
                    scroll(); cur_y = ROWS - 1
                line_start = 1
                continue
            if ch == '\r':
                cur_x = 0
                continue
            if ch == '\t':
                nx = (cur_x + 4) & ~3
                while cur_x < nx:
                    put_ascii(' ', 0)
                continue
            at_start = line_start
            if ord(ch) >= 0x80:
                put_wide(at_start)
            else:
                put_ascii(ch, at_start)
            if at_start and cur_x == 0:
                stats["q_at_col0"] += 0
            line_start = 0

    feed(header + "\n")
    feed(body.decode("utf-8"))
    if hint:
        feed(hint)
    feed(footer + "\n")
    return grid, stats


def region_of(grid):
    """Rows of the grid that belong to the curl output (header..footer)."""
    return grid


def diff_rows(got, want):
    out = []
    for y in range(ROWS):
        g = "".join(got[y]).rstrip()
        w = "".join(want[y]).rstrip()
        if g != w:
            out.append((y, w, g))
    return out


# --------------------------------------------------------------------------
# HTTP server (single-shot, in-process)
# --------------------------------------------------------------------------
class _Handler(object):
    def __init__(self, body):
        self.body = body

    def __call__(self, handler_cls):
        body = self.body

        class H(handler_cls):
            def do_GET(self):
                if self.path.split("?")[0] != BODY_PATH:
                    self.send_response(404); self.end_headers(); return
                self.send_response(200)
                self.send_header("Content-Type", "text/plain; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *a):
                pass
        return H


def serve(body, port):
    import http.server
    srv = http.server.HTTPServer(("0.0.0.0", port),
                                 _Handler(body)(http.server.BaseHTTPRequestHandler))
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()
    return srv


def read_serial_breadcrumb(path):
    d = m = None
    if not path or not os.path.exists(path):
        return d, m
    with open(path, "rb") as fh:
        for line in fh.read().decode("latin1").splitlines():
            m2 = re.match(r"TXT:cjk d=(\d) m=(\d)", line)
            if m2:
                d, m = int(m2.group(1)), int(m2.group(2))
    return d, m



def judge(got, want, stats, serial_path):
    """Score one screen against the model.  Shared by the live run and
    --replay so a saved capture can be re-judged byte for byte."""
    d, m = read_serial_breadcrumb(serial_path)
    footer_row = next((y for y in range(ROWS - 1, -1, -1)
                       if "bytes ---" in "".join(got[y])), None)
    if footer_row is None:
        print("BLOCKED: footer line not on screen (curl output missing)")
        print("SCREEN:")
        for ln in got:
            print("  " + "".join(ln).rstrip())
        return 2
    # Suffix alignment: the guest also echoes the typed command line, so the
    # real screen scrolls a couple of rows more than the model.  Both end at
    # the footer, so compare backwards from it -- the whole visible output
    # region stays byte exact, including rows that scrolled away.
    mfoot = max(y for y in range(ROWS) if "bytes ---" in "".join(want[y]))
    diffs = []
    for k in range(0, mfoot + 1):
        gy = footer_row - k
        wy = mfoot - k
        if gy < 0:
            break
        g = "".join(got[gy]).rstrip()
        w = "".join(want[wy]).rstrip()
        if g != w:
            diffs.append((gy, wy, w, g))

    nrows = min(mfoot + 1, footer_row + 1)   # only rows present on screen
    cmp_got = [got[footer_row - k] for k in range(0, nrows)]
    cmp_want = [want[mfoot - k] for k in range(0, nrows)]
    cmp_got.reverse(); cmp_want.reverse()
    got_text = "\n".join("".join(r) for r in cmp_got)
    want_text = "\n".join("".join(r) for r in cmp_want)
    model_match = (not diffs)
    ocean_got = got_text.count("ocean")
    ocean_want = want_text.count("ocean")
    ocean_intact = (ocean_got == ocean_want) and ("?cea" not in got_text)

    lead_q_got = [y for y in range(ROWS) if "".join(got[y])[:1] == "?"]
    lead_q_want = [y for y in range(ROWS) if "".join(want[y])[:1] == "?"]
    spurious_lead_q = [y for y in lead_q_got if y not in lead_q_want]

    print("JUDGE: MODEL_MATCH=%d" % (1 if model_match else 0))
    print("JUDGE: OCEAN_INTACT=%d ocean_got=%d ocean_want=%d"
          % (1 if ocean_intact else 0, ocean_got, ocean_want))
    print("JUDGE: LEAD_Q spurious=%r model=%r" % (spurious_lead_q, lead_q_want))
    print("JUDGE: TXT_CJK_D=%r TXT_CJK_M=%r" % (d, m))
    print("JUDGE: MODEL wide_cells=%d scrolls=%d" % (stats["wide"], stats["scrolls"]))
    if diffs:
        print("DIFF rows=%d" % len(diffs))
        for gy, wy, w, g in diffs[:8]:
            print("  got%2d/model%2d want=%r" % (gy, wy, w))
            print("                got =%r" % (g,))
    ok = model_match and ocean_intact and not spurious_lead_q
    print("RESULT: %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


def judge_replay(out):
    """Re-judge a saved screen.txt/serial.log without booting a guest."""
    body = make_body()
    url_arg = "http://10.0.2.2:%d%s" % (HTTP_PORT, BODY_PATH)
    header = "--- %s ---" % url_arg
    footer = "--- %d bytes ---" % len(body)
    path = os.path.join(out, "screen.txt")
    with open(path, encoding="utf-8") as fh:
        lines = fh.read().splitlines()
    got = [list(ln.ljust(COLS)[:COLS]) for ln in lines]
    got += [[' '] * COLS for _ in range(ROWS - len(got))]
    got = got[:ROWS]
    want, stats = model_screen(body, header, footer, HINT)
    print("REPLAY: %s" % path)
    return judge(got, want, stats, os.path.join(out, "serial.log"))


def main(argv):
    iso = os.path.join(REPO, "kernel_v25", "catos.iso")
    out = os.path.join(REPO, "artifacts", "conwrap-1207")
    args = list(argv)
    while args:
        a = args.pop(0)
        if a == "--http-port":
            globals()["HTTP_PORT"] = int(args.pop(0))
        elif a == "--monitor-port":
            globals()["MONITOR_PORT"] = int(args.pop(0))
        elif a == "--out":
            out = args.pop(0)
        elif a == "--replay":
            globals()["REPLAY"] = True
        elif not a.startswith("-"):
            iso = os.path.abspath(a)

    if globals().get("REPLAY"):
        return judge_replay(out)
    qemu = find_qemu(None)
    if not qemu or not os.path.isfile(iso):
        print("BLOCKED: need QEMU and a built ISO (got %r / %r)" % (qemu, iso))
        return 2

    os.makedirs(out, exist_ok=True)
    body = make_body()
    url_arg = "http://10.0.2.2:%d%s" % (HTTP_PORT, BODY_PATH)
    header = "--- %s ---" % url_arg
    footer = "--- %d bytes ---" % len(body)

    srv = serve(body, HTTP_PORT)
    # Stage the disk under /tmp: qemu takes a write-lock on the image and
    # fails with "Failed to get write lock" when the file lives on this
    # workspace's filesystem (same trap qemu_driver._stage_image avoids).
    disk = "/tmp/cjkwrap_disk_%d.img" % MONITOR_PORT
    with open(disk, "wb") as fh:
        fh.truncate(64 * 1024 * 1024)
    serial_path = os.path.join(out, "serial.log")
    if os.path.exists(serial_path):
        os.remove(serial_path)

    proc = s = None
    try:
        # qemu_driver.boot() pins "-net none", which would make `curl`
        # unreachable; this probe needs slirp, so build the command line the
        # way tests/console_row_offset_probe.py does and reuse the driver's
        # monitor helpers on the socket.
        import subprocess
        cmdline = [qemu, "-m", "256", "-no-reboot", "-display", "none",
                   "-vga", "std",
                   "-netdev", "user,id=n0", "-device", "e1000,netdev=n0",
                   "-serial", "file:" + serial_path,
                   "-monitor", "tcp:127.0.0.1:%d,server,nowait" % MONITOR_PORT,
                   "-cdrom", iso, "-boot", "order=d",
                   "-drive", "file=%s,format=raw,if=ide" % disk]
        qerr = open(os.path.join(out, "qemu.stderr.log"), "wb")
        proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                                stderr=qerr)
        for _ in range(40):
            if proc.poll() is not None:
                print("BLOCKED: qemu exited rc=%r" % proc.returncode)
                try:
                    with open(os.path.join(out, "qemu.stderr.log"), "rb") as fh:
                        print(fh.read().decode("latin1")[-600:])
                except Exception:
                    pass
                return 2
            try:
                s = socket.create_connection(("127.0.0.1", MONITOR_PORT),
                                             timeout=5)
                break
            except OSError:
                time.sleep(2)
        if s is None:
            print("BLOCKED: no monitor")
            return 2
        s.settimeout(20.0)

        force_text(s)
        if not wait_for_prompt(s, timeout=120.0):
            print("BLOCKED: no shell prompt")
            return 2
        type_text(s, "format"); sendkey(s, "ret", 1.0)
        sendkey(s, "y", 0.5); sendkey(s, "ret", 20.0)
        if not wait_for_prompt(s, timeout=120.0):
            print("BLOCKED: no prompt after format")
            return 2
        type_text(s, "clear"); sendkey(s, "ret", 1.0)
        time.sleep(0.8)

        type_text(s, "curl " + url_arg)
        sendkey(s, "ret", 6.0)
        time.sleep(2.0)
        screen = read_screen(s)

        got = [list(ln.ljust(COLS)[:COLS]) for ln in screen.splitlines()]
        got += [[' '] * COLS for _ in range(ROWS - len(got))]
        got = got[:ROWS]

        with open(os.path.join(out, "screen.txt"), "w", encoding="utf-8") as fh:
            for ln in got:
                fh.write("".join(ln).rstrip() + "\n")

        want, stats = model_screen(body, header, footer, HINT)
        with open(os.path.join(out, "model.txt"), "w", encoding="utf-8") as fh:
            for ln in want:
                fh.write("".join(ln).rstrip() + "\n")

        return judge(got, want, stats, serial_path)
    finally:
        try:
            if proc:
                kill_qemu(proc)
        except Exception:
            pass
        srv.shutdown()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
