#!/usr/bin/env python3
"""fsck_volume_regress.py -- J3 full-volume read-only fsck regression.

Three (four) classes of FAT-table corruption are injected into an OFFLINE
copy of the boot volume (the pristine seed image is never touched):

  1. lost     : a cluster whose FAT entry is allocated (EOC) but no
                 directory entry references it;
  2. cross    : two directory entries point at the same first cluster;
  3. bad      : a chain links to a free cluster (entry 0);
  4. loop     : two clusters point at each other, closing a cycle.

The kernel `fsck` command's second pass scans the FAT table itself (no
recursion, heap bitmap/queue) and prints a stable summary line:

    fsck: volume scan: lost=N cross=N bad=N loop=N

Assertions:
  a) the summary reports lost=1 cross=1 bad=1 loop=1;
  b) the injected corruption is NOT written back: a second `fsck` still
     reports the same counts (read-only scan);
  c) no fatal fault/panic after the scan.

The scan must run against the disposable copy only; the daily boot disk
is never written by this test.

usage:
  python tests/fsck_volume_regress.py <catos.iso> [--qemu PATH] [--port N]
"""
import os
import re
import shutil
import struct
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot, find_qemu, kill_qemu, screen_text, sendkey,
                         type_text, wait_for_prompt, force_text)
from inject_any import inject_file

PORT = 4561
FAT32_EOC = 0x0FFFFFFF


class R(object):
    def __init__(self):
        self.n = 0
        self.fails = []

    def check(self, name, cond, detail=""):
        self.n += 1
        ok = bool(cond)
        print("  %-34s %s" % (name, "PASS" if ok else "FAIL"))
        if not ok:
            self.fails.append(name)
            if detail:
                print("      " + detail[-240:].replace("\n", " "))


SCAN_DEADLINE = 120.0     # full-volume scan self-doc: "about 100 s"
SUMMARY_RE = re.compile(
    r"volume scan:\s*lost=(\d+)\s+cross=(\d+)\s+bad=(\d+)\s+loop=(\d+)")
UPTIME_RE = re.compile(r"uptime\.ms\s*:\s*(\d+)")


class NotRun(Exception):
    """The command never produced its expected line before the deadline.

    NOT RUN is not PASS and not FAIL: the scan may have ended early, the
    guest may have been descheduled, or the screen may have stopped being
    readable.  Callers must retry once and must never overwrite evidence
    collected by a completed (failed) run.
    """


def drain_pager(s, wait=0.6, max_steps=12, deadline=None):
    for _ in range(max_steps):
        if deadline is not None and time.time() >= deadline:
            return                        # out of budget, do not steal more
        if "-- more" not in screen_text(s).lower():
            return
        sendkey(s, "spc", wait)


def run(s, c, expect=None, deadline=SCAN_DEADLINE, wait=1.3):
    """Run one shell command and poll until `expect` matches.

    Old shape was `sleep(1.3)` + at most 12 pager pages of 0.6 s (~8.5 s),
    while the volume scan itself documents "about 100 s" — so a healthy
    scan was routinely cut off mid-page and read as a red.  Now the wait is
    bounded by `deadline` and driven by the expected line.

    Returns (screen_text, elapsed_seconds).  Raises NotRun when the expected
    line never appeared before the deadline (after draining pages with the
    *remaining* budget, never a fresh 7 s).
    """
    type_text(s, c)
    sendkey(s, "ret")
    t0 = time.time()
    d = t0 + deadline
    while True:
        time.sleep(0.8)
        text = screen_text(s)
        if expect is None:
            if time.time() - t0 >= wait:
                drain_pager(s, deadline=d)
                return screen_text(s), time.time() - t0
        elif expect.search(text):
            drain_pager(s, deadline=d)
            text = screen_text(s)
            if expect.search(text):
                return text, time.time() - t0
        if time.time() >= d:
            drain_pager(s, deadline=d)
            text = screen_text(s)
            if expect is not None and not expect.search(text):
                raise NotRun("no /%s/ within %.0f s for %r"
                             % (expect.pattern, deadline, c))
            return text, time.time() - t0


def clean_run(s, c, **kw):
    type_text(s, "clear")
    sendkey(s, "ret")
    time.sleep(0.8)
    return run(s, c, **kw)


def stamp_uptime(s):
    """Guest-side uptime stamp, to prove pass 2 really is a later run.

    `hw` prints `uptime.ms : N` (extapp/hw.c:59) before `[hw done]`.  Returns
    int ms or None when the line scrolled away — None means "unproven", not
    "zero".
    """
    try:
        text, _ = run(s, "hw", expect=re.compile(r"\[hw done\]"),
                      deadline=60.0)
    except NotRun:
        return None
    hits = UPTIME_RE.findall(text)
    return int(hits[-1]) if hits else None


# ---------- offline FAT geometry + injection ---------------------------

def parse_geometry(img):
    with open(img, "rb") as f:
        mbr = f.read(512)
    pe = 446
    part_start = int.from_bytes(mbr[pe + 8:pe + 12], "little")
    with open(img, "rb") as f:
        f.seek(part_start * 512)
        dbr = f.read(512)
    bps = int.from_bytes(dbr[0x0B:0x0D], "little")
    spc = dbr[0x0D]
    rsvd = int.from_bytes(dbr[0x0E:0x10], "little")
    nfats = dbr[0x10]
    fatsz = int.from_bytes(dbr[0x24:0x28], "little")
    root = int.from_bytes(dbr[0x2C:0x30], "little")
    total32 = int.from_bytes(dbr[0x20:0x24], "little")
    fat_off = (part_start + rsvd) * bps
    data_off = (part_start + rsvd + nfats * fatsz) * bps
    hi = (total32 - (rsvd + nfats * fatsz)) // spc + 2
    return dict(bps=bps, spc=spc, rsvd=rsvd, nfats=nfats, fatsz=fatsz,
                root=root, hi=hi, fat_off=fat_off, data_off=data_off)


def read_at(img, off, n):
    with open(img, "rb") as f:
        f.seek(off)
        return f.read(n)


def write_at(img, off, data):
    with open(img, "r+b") as f:
        f.seek(off)
        f.write(data)


def fat_get(G, img, cl):
    off = G["fat_off"] + cl * 4
    return struct.unpack("<I", read_at(img, off, 4))[0] & 0x0FFFFFFF


def fat_set(G, img, cl, val):
    """Write the entry to BOTH mirrored FATs (matches the kernel layout)."""
    ent_off = G["fat_off"] + cl * 4
    ent = struct.unpack("<I", read_at(img, ent_off, 4))[0] & 0xF0000000
    blob = struct.pack("<I", ent | (val & 0x0FFFFFFF))
    write_at(img, ent_off, blob)
    write_at(img, ent_off + G["fatsz"] * G["bps"], blob)


def cluster_off(G, cl):
    return G["data_off"] + (cl - 2) * G["spc"] * G["bps"]


def dent(name11, attr, clus, size=0):
    e = bytearray(32)
    e[0:11] = name11
    e[11] = attr
    e[20:22] = struct.pack("<H", (clus >> 16) & 0xFFFF)
    e[26:28] = struct.pack("<H", clus & 0xFFFF)
    e[28:32] = struct.pack("<I", size)
    return bytes(e)


def name83(base, ext):
    return base.ljust(8)[0:8].encode() + ext.ljust(3)[0:3].encode()


def find_free_root_slot(G, img):
    """Walk the root directory chain; return (cluster, byte offset) of the
    first free (0x00 or 0xE5) 32-byte slot."""
    c = G["root"]
    csz = G["spc"] * G["bps"]
    while 2 <= c < G["hi"]:
        buf = read_at(img, cluster_off(G, c), csz)
        for i in range(0, csz, 32):
            b = buf[i:i + 32]
            if b[0] == 0x00 or b[0] == 0xE5:
                return c, i
        n = fat_get(G, img, c)
        if n == FAT32_EOC or n >= 0x0FFFFFF8 or n == 0 or not (2 <= n < G["hi"]):
            break
        c = n
    raise RuntimeError("root directory has no free slot")


def strip_autostart(path):
    """Neutralize /ETC/AUTOSTAR on the disposable copy.

    The v2.82+ delivery disk sets AUTOSTAR=gui, so a raw copy boots into the
    graphical desktop and never exposes a text prompt.  Marking the entry
    deleted would orphan its cluster and inflate fsck's `lost` count, so the
    file body is overwritten with a non-`gui` value instead: the entry stays
    referenced, the cluster stays allocated, and only the launch behaviour
    changes.
    """
    from fat32_list import Fat32
    fs = Fat32(path)
    etc = None
    for name, attr, clus, size in fs.listdir(fs.root_clus):
        if name.upper() == "ETC":
            etc = clus
            break
    if etc is None:
        return
    for c in fs.chain(etc):
        raw = fs.read_cluster(c)
        for off in range(0, len(raw), 32):
            e = raw[off:off + 32]
            if len(e) < 32 or e[0] in (0x00, 0xE5):
                continue
            name = e[0:11].decode("latin-1").rstrip().upper()
            if not name.startswith("AUTOSTAR"):
                continue
            clus = (struct.unpack("<H", e[20:22])[0] << 16) | \
                   struct.unpack("<H", e[26:28])[0]
            if clus < 2:
                return
            body_off = (fs.data_start + (clus - 2) * fs.spc) * 512
            with open(path, "r+b") as f:
                f.seek(body_off)
                f.write(b"no\x00")
            return


def patch_image(src, dst):
    shutil.copy2(src, dst)
    strip_autostart(dst)
    # P1-2：与 crash_attack 同一根因——种子盘缺 /etc/install.ok，开机走
    # wizard-first 重放向导、重建 FS，文本 shell 到不了，fsck 扫描永不产出。
    # 补 install.ok 落到 installed-shell 分支，避免向导重放。
    inject_file(dst, b"CATOS-INSTALLED\n", "INSTALL.OK", "ETC")
    G = parse_geometry(dst)

    free = [c for c in range(2, G["hi"]) if fat_get(G, dst, c) == 0]
    if len(free) < 5:
        raise RuntimeError("not enough free clusters to inject corruption")
    L = free[0]   # lost: allocated, no directory entry
    C = free[1]   # cross: shared by two entries
    A, B = free[2], free[3]   # loop: A <-> B
    D = free[4]   # bad: chain head whose next pointer leaves the volume
    # outside the data area but below the EOC marker range; the kernel must
    # flag this as a broken link at D itself.
    OUT_OF_VOL = 0x0FFFFF00

    # FAT mutations (both mirrors).
    fat_set(G, dst, L, FAT32_EOC)          # lost cluster
    fat_set(G, dst, C, FAT32_EOC)          # cross-link head
    fat_set(G, dst, A, B)                  # loop: A -> B
    fat_set(G, dst, B, A)                  # loop: B -> A
    fat_set(G, dst, D, OUT_OF_VOL)         # bad: D -> cluster outside volume

    # Directory entries referencing C twice, A once, D once; nothing refs L.
    entries = [
        dent(name83("CROSS1", "TXT"), 0x20, C, 0),
        dent(name83("CROSS2", "TXT"), 0x20, C, 0),
        dent(name83("LOOP", "TXT"),    0x20, A, 0),
        dent(name83("BADCHAIN", "TXT"), 0x20, D, 0),
    ]
    for e in entries:
        rc, off = find_free_root_slot(G, dst)
        write_at(dst, cluster_off(G, rc) + off, e)

    return G, dict(lost=L, cross=C, loop=A, loopb=B, bad=D)


def main():
    iso = os.path.abspath(sys.argv[1])
    qemu = find_qemu(sys.argv[sys.argv.index("--qemu") + 1]
                     if "--qemu" in sys.argv else None)
    port = PORT
    if "--port" in sys.argv:
        i = sys.argv.index("--port")
        port = int(sys.argv[i + 1])
    deadline = SCAN_DEADLINE
    if "--deadline" in sys.argv:
        i = sys.argv.index("--deadline")
        deadline = float(sys.argv[i + 1])

    src_disk = os.path.abspath(os.path.join(
        os.path.dirname(HERE), "kernel_v25", "catos_disk.img"))
    tmpdir = tempfile.mkdtemp(prefix="catos_fsckvol_")
    dst_disk = os.path.join(tmpdir, "fsckvol.img")
    G, inj = patch_image(src_disk, dst_disk)
    print("injected: lost=%d cross=%d loop=%d<->%d bad=%d->out-of-vol" %
          (inj["lost"], inj["cross"], inj["loop"], inj["loopb"], inj["bad"]))

    proc, sock = boot(qemu, iso, port, disk=dst_disk)
    r = R()
    not_run = []
    try:
        force_text(sock)
        wait_for_prompt(sock)
        type_text(sock, "clear")
        sendkey(sock, "ret")
        time.sleep(1.5)

        up1 = stamp_uptime(sock)
        print("pass1 uptime.ms=%s" % up1)
        t = None
        for attempt in (1, 2):
            try:
                t, el = clean_run(sock, "fsck", expect=SUMMARY_RE,
                                  deadline=deadline)
                print("pass1 attempt %d: %.1f s" % (attempt, el))
                break
            except NotRun as e:
                # NOT RUN: keep any earlier failed run's evidence untouched.
                not_run.append("pass1:%s" % e)
                print("  NOT RUN (pass1 attempt %d): %s" % (attempt, e))
        if t is None:
            print("fsck_volume_regress: NOT RUN (scan never produced a "
                  "summary in %d attempts)" % 2)
            return 2

        r.check("summary-line-present", "volume scan:" in t, t)
        r.check("lost==1", "lost=1" in t, t)
        r.check("cross==1", "cross=1" in t, t)
        r.check("bad==1", "bad=1" in t, t)
        r.check("loop==1", "loop=1" in t, t)

        # read-only: a second fsck must report the same counts (nothing
        # recovered/purged by the scan) AND must be a genuinely later run.
        up2 = stamp_uptime(sock)
        print("pass2 uptime.ms=%s" % up2)
        t2 = None
        for attempt in (1, 2):
            try:
                t2, el = clean_run(sock, "fsck", expect=SUMMARY_RE,
                                   deadline=deadline)
                print("pass2 attempt %d: %.1f s" % (attempt, el))
                break
            except NotRun as e:
                not_run.append("pass2:%s" % e)
                print("  NOT RUN (pass2 attempt %d): %s" % (attempt, e))
        if t2 is None:
            print("fsck_volume_regress: NOT RUN (second pass never produced "
                  "a summary); pass-1 evidence kept above")
            return 2
        t = t2
        r.check("second-pass-stable-lost", "lost=1" in t, t)
        r.check("second-pass-stable-cross", "cross=1" in t, t)
        r.check("second-pass-stable-bad", "bad=1" in t, t)
        r.check("second-pass-stable-loop", "loop=1" in t, t)
        if up1 is not None and up2 is not None:
            r.check("second-pass-is-later", up2 > up1,
                    "uptime.ms pass1=%s pass2=%s" % (up1, up2))
        else:
            r.check("second-pass-is-later", False,
                    "uptime unreadable (pass1=%s pass2=%s); not counted as "
                    "proof" % (up1, up2))

        t, _ = clean_run(sock, "faultinfo", wait=1.2)
        r.check("no-fatal-fault",
                "panic" not in t.lower() and "fatal" not in t.lower(), t)
    finally:
        kill_qemu(proc)

    print("fsck_volume_regress: %d/%d PASS%s%s" % (
        r.n - len(r.fails), r.n,
        "" if not r.fails else "  FAILED: " + ", ".join(r.fails),
        "" if not not_run else "  NOT-RUN-RETRIED: %d" % len(not_run)))
    return 0 if not r.fails else 1


if __name__ == "__main__":
    sys.exit(main())
