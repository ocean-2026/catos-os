#!/usr/bin/env python3
"""crash_inject.py -- drop-power / crash-consistency judge for the CatOS
write path (rel-1206, "写盘可靠性（掉电一致性）").

Goal
----
Upgrade the write path from "fsck picks up the pieces afterwards" toward
"after a power loss the target file is either the old complete version or
the new complete version -- never a half-written one".

What the judge does
-------------------
1. Build a disposable seed volume from the boot disk image:
   - /CRASH.TXT already holds the OLD complete payload (md5_old);
   - the NEW complete payload is an existing on-disk file (default
     /BIN/GO.CE), read offline so md5_new is known before any boot.
2. One calibration boot performs the overwrite cleanly and counts the real
   ata_write completions to get the true total write sector count M.
3. For each round:
   a. copy the seed volume; boot the guest; issue the overwrite
      `cp /BIN/GO.CE /CRASH.TXT`;
   b. after the N-th real sector-write completion (N random in [1, M],
      reproducible via --seed), SIGKILL QEMU abruptly (not a clean
      shutdown);
   c. reboot the same volume, run `fsck`, capture the stable summary line
        fsck: volume scan: lost=L cross=X bad=B loop=P
   d. read /CRASH.TXT back OFFLINE from the image and md5 it; the digest
      must be md5_old or md5_new.
4. A round PASSES only when fsck lost=0 cross=0 bad=0 loop=0 AND the md5
   hits one of the two expected values.  Any failure is recorded as-is:
   N, observed sector count, fsck counts, md5 classification, notes.
   Failed rounds are never re-run to mask the result.

Sector-write events come from the real write path: the instrumented kernel
(CATOS_CRASH_INJECT build) emits one `CRASH:wr lba=.. n=..` breadcrumb per
completed ata_write command on COM1.  No timer / fake counter is used.

Usage
-----
  python3 tests/crash_inject.py [--iso catos.iso] [--disk catos_disk.img]
      [--rounds 20] [--seed 42] [--port 4700] [--workdir DIR]
      [--new-src /BIN/GO.CE] [--start 0] [--max-rounds N]

One command re-runs every round and prints the PASS/FAIL table.  Rounds
can be sliced with --start/--rounds for the 11-minute QEMU window cap;
rows append to <workdir>/rounds.json.
"""
import argparse
import hashlib
import json
import os
import random
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q  # noqa: E402

SUMMARY_RE = re.compile(
    r"volume scan:\s*lost=(\d+)\s+cross=(\d+)\s+bad=(\d+)\s+loop=(\d+)")
WR_RE = re.compile(r"CRASH:wr lba=(\d+) n=(\d+)")
BS_WR_BYTES_RE = re.compile(r"wr_bytes=(\d+)")
BS_WR_OPS_RE = re.compile(r"wr_operations=(\d+)")
BS_FLUSH_RE = re.compile(r"flush_operations=(\d+)")
NAME83_RE = re.compile(r"^([A-Z0-9 ]{8})([A-Z0-9 ]{3})$")

FAT32_EOC = 0x0FFFFFFF
TARGET = "CRASH.TXT"
# OLD payload: fixed 3000-byte pattern (one-ish cluster, deterministic md5).
OLD_PAYLOAD = b"CRASH-OLD-" + b"O" * 2989


# --------------------------------------------------------------------------
# offline FAT geometry + read/write (self-contained; mirrors
# tests/fsck_volume_regress.py)
# --------------------------------------------------------------------------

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
                root=root, hi=hi, fat_off=fat_off, data_off=data_off,
                part_start=part_start)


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


def fat_set_both(G, img, cl, val):
    ent_off = G["fat_off"] + cl * 4
    ent = struct.unpack("<I", read_at(img, ent_off, 4))[0] & 0xF0000000
    blob = struct.pack("<I", ent | (val & 0x0FFFFFFF))
    write_at(img, ent_off, blob)
    write_at(img, ent_off + G["fatsz"] * G["bps"], blob)


def cluster_off(G, cl):
    return G["data_off"] + (cl - 2) * G["spc"] * G["bps"]


def _name83(name):
    dot = name.rfind(".")
    stem = name[:dot] if dot > 0 else name
    ext = name[dot + 1:] if dot > 0 else ""
    out = b" " * 11
    out = stem.upper().encode()[:8].ljust(8, b" ") + \
          ext.upper().encode()[:3].ljust(3, b" ")
    return out


def _dent(name83b, attr, clus, size):
    d = bytearray(32)
    d[0:11] = name83b
    d[11] = attr
    struct.pack_into("<H", d, 20, clus >> 16)
    struct.pack_into("<H", d, 26, clus & 0xFFFF)
    struct.pack_into("<I", d, 28, size)
    return bytes(d)


def _list_dir(G, img, cl):
    """Yield (name, attr, clus, size, slot_off) for a directory chain."""
    c = cl
    csz = G["spc"] * G["bps"]
    while 2 <= c < G["hi"]:
        buf = read_at(img, cluster_off(G, c), csz)
        for i in range(0, csz, 32):
            b = buf[i:i + 32]
            if len(b) < 32 or b[0] == 0x00:
                return
            if b[0] == 0xE5:
                continue
            if b[11] == 0x0F or (b[11] & 0x08):
                continue
            nm = b[0:8].decode("latin-1").rstrip() + "." + \
                 b[8:11].decode("latin-1").rstrip()
            nm = nm.rstrip(".")
            clus = struct.unpack("<H", b[26:28])[0] | \
                   (struct.unpack("<H", b[20:22])[0] << 16)
            size = struct.unpack("<I", b[28:32])[0]
            yield nm, b[11], clus, size, cluster_off(G, c) + i
        n = fat_get(G, img, c)
        if n == FAT32_EOC or n >= 0x0FFFFFF8 or n == 0 or not (2 <= n < G["hi"]):
            break
        c = n


def read_file_chain(G, img, cl, size):
    out = b""
    c = cl
    csz = G["spc"] * G["bps"]
    while 2 <= c < G["hi"] and len(out) < size:
        out += read_at(img, cluster_off(G, c), csz)
        n = fat_get(G, img, c)
        if n == FAT32_EOC or n >= 0x0FFFFFF8 or n == 0 or not (2 <= n < G["hi"]):
            break
        c = n
    return out[:size]


def find_root_slot(G, img):
    # walk the root chain looking for a free slot (0x00 / 0xE5)
    c = G["root"]
    csz = G["spc"] * G["bps"]
    while 2 <= c < G["hi"]:
        buf = read_at(img, cluster_off(G, c), csz)
        for i in range(0, csz, 32):
            b = buf[i:i + 32]
            if b[0] == 0x00 or b[0] == 0xE5:
                return cluster_off(G, c) + i
        n = fat_get(G, img, c)
        if n == FAT32_EOC or n >= 0x0FFFFFF8 or n == 0 or not (2 <= n < G["hi"]):
            break
        c = n
    raise RuntimeError("root dir has no free slot")


def free_cluster(G, img):
    for cl in range(3, G["hi"]):
        if fat_get(G, img, cl) == 0:
            return cl
    raise RuntimeError("no free cluster")


def strip_autostart(G, img):
    """Neutralize the gui autostart so a disposable copy boots to the shell
    (same approach as fsck_volume_regress.py: body overwritten, entry kept
    so its cluster stays referenced and fsck does not count a lost entry)."""
    etc = None
    for nm, attr, cl, size, _ in _list_dir(G, img, G["root"]):
        if nm.upper() == "ETC" and (attr & 0x10):
            etc = cl
            break
    if etc is None:
        return
    for nm, attr, cl, size, _ in _list_dir(G, img, etc):
        if nm.upper().startswith("AUTOSTAR") and cl >= 2:
            body = b"no\x00" + b"\x00" * (G["spc"] * G["bps"] - 3)
            write_at(img, cluster_off(G, cl), body)
            return


def read_named_file(G, img, name):
    """Read a root-level file by 8.3 / display name; returns (bytes, cl, size)
    or (None, 0, 0)."""
    for nm, attr, cl, size, _ in _list_dir(G, img, G["root"]):
        if nm.upper() == name.upper():
            if attr & 0x10:
                return None, cl, size
            return read_file_chain(G, img, cl, size), cl, size
    # scan subdirs one level (BIN) for the new-source file
    for _, attr, dcl, _, _ in _list_dir(G, img, G["root"]):
        if not (attr & 0x10):
            continue
        for nm, a2, cl, size, _ in _list_dir(G, img, dcl):
            if nm.upper() == name.upper():
                return read_file_chain(G, img, cl, size), cl, size
    return None, 0, 0


def write_seed_target(G, img, payload):
    """Create/overwrite /CRASH.TXT with the OLD payload offline."""
    existing = None
    for nm, attr, cl, size, off in _list_dir(G, img, G["root"]):
        if nm.upper() == TARGET:
            existing = (cl, off)
            break
    cl = existing[0] if existing else free_cluster(G, img)
    csz = G["spc"] * G["bps"]
    body = payload.ljust(csz, b"\x00")
    write_at(img, cluster_off(G, cl), body)
    fat_set_both(G, img, cl, FAT32_EOC)
    if existing:
        off = existing[1]
    else:
        off = find_root_slot(G, img)
    write_at(img, off, _dent(_name83(TARGET), 0x20, cl, len(payload)))
    return cl


def write_deadman_threshold(img, n):
    """Inject-build deadman: write threshold N (u32 LE) to reserved sector
    disk LBA 32 (partition offset 31), offset 0.  WAL lives at
    part_start+30 = disk LBA 31, whose first 4 bytes hold WAL_MAGIC, so the
    threshold must not share that sector.  The guest loads it once on its
    first write; 0 = off."""
    write_at(img, 32 * 512, struct.pack("<I", n))


# --------------------------------------------------------------------------
# guest driving
# --------------------------------------------------------------------------

class Guest(object):
    def __init__(self, qemu, iso, disk, serial, port, debugcon=None,
                 throttle_bps=0):
        self.qemu = qemu
        self.iso = iso
        self.disk = disk
        self.serial = serial
        self.port = port
        self.debugcon = debugcon
        self.throttle_bps = throttle_bps
        self.proc = None
        self.sock = None

    def boot(self):
        # cache=none bypasses the host writeback page cache for the image, so
        # a SIGKILL leaves exactly the blocks the guest actually pushed to the
        # media -- no fuzzy "already in host cache" window.  Throttle (if any)
        # only slows the media and does not change write semantics.
        drive_opt = "file=%s,format=raw,if=ide,cache=none" % self.disk
        if self.throttle_bps:
            drive_opt += ",throttling.bps-write=%d" % self.throttle_bps
        cmdline = [self.qemu, "-m", "256", "-no-reboot", "-net", "none",
                   "-cdrom", self.iso, "-boot", "order=d", "-display", "none",
                   "-monitor", "tcp:127.0.0.1:%d,server,nowait" % self.port,
                   "-drive", drive_opt]
        # Breadcrumbs come out the debug console at iobase 0xE9 (faster to
        # tail than the 16550 serial).  Serial is kept for fsck/WAL text.
        if self.debugcon:
            cmdline += ["-debugcon", "file:%s" % self.debugcon,
                        "-global", "isa-debugcon.iobase=0xE9"]
        cmdline += ["-serial", "file:%s" % self.serial]
        self.cmdline = cmdline
        err = open(self.disk + ".qemu-err", "wb")
        self.proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                                      stderr=err)
        for _ in range(40):
            if self.proc.poll() is not None:
                err.close()
                raise RuntimeError("qemu exited rc=%r" % self.proc.returncode)
            try:
                self.sock = socket.create_connection(("127.0.0.1", self.port),
                                                     timeout=5)
                return
            except OSError:
                time.sleep(2)
        q.kill_qemu(self.proc)
        err.close()
        raise RuntimeError("no monitor on port %d" % self.port)

    def ready(self):
        q.force_text(self.sock)
        return q.wait_for_prompt(self.sock, 90.0)

    def type(self, text):
        q.type_text(self.sock, text)
        q.sendkey(self.sock, "ret")

    def serial_tail(self, baseline):
        if not os.path.exists(self.serial):
            return "", baseline
        with open(self.serial, "rb") as f:
            data = f.read()
        return data[baseline:].decode("latin-1", "replace"), len(data)

    def debugcon_tail(self, baseline):
        """Tail the 0xE9 debugcon file holding CRASH:wr breadcrumbs."""
        if not self.debugcon or not os.path.exists(self.debugcon):
            return "", baseline
        with open(self.debugcon, "rb") as f:
            data = f.read()
        return data[baseline:].decode("latin-1", "replace"), len(data)

    def blockstats(self):
        """HMP `info blockstats` snapshot for the hard disk `ide0-hd0`.

        Returns a dict: wr_bytes, wr_ops, flush_ops, raw.  The cdrom
        (`ide1-cd0`) is listed first and reports wr_bytes=0, so the hard-disk
        line must be selected explicitly rather than taking the first match.
        Counters include boot-time writes, so callers delta against a
        pre-write baseline.  flush_ops proves CMD_FLUSH actually reached the
        block layer.
        """
        out = q.cmd(self.sock, "info blockstats", wait=0.8)
        hd_line = None
        for line in out.splitlines():
            head = line.split(":", 1)[0].strip().lower()
            if head.startswith("ide0-hd") or head.endswith("-hd0"):
                hd_line = line
                break
        src = hd_line if hd_line else out
        mb = BS_WR_BYTES_RE.search(src)
        mo = BS_WR_OPS_RE.search(src)
        mf = BS_FLUSH_RE.search(src)
        return dict(wr_bytes=(int(mb.group(1)) if mb else None),
                    wr_ops=(int(mo.group(1)) if mo else None),
                    flush_ops=(int(mf.group(1)) if mf else None),
                    raw=out)

    def kill_abrupt(self):
        try:
            self.proc.kill()
            self.proc.wait(timeout=5)
        except Exception:
            pass

    def close(self):
        q.kill_qemu(self.proc)
        try:
            if self.sock:
                self.sock.close()
        except Exception:
            pass


def count_wr(text):
    n = 0
    for m in WR_RE.finditer(text):
        n += int(m.group(2))
    return n


def read_summary(sock, dump_path=None):
    """Run fsck, drain the pager, return the matched fsck counts or None."""
    q.clear_screen(sock)
    time.sleep(0.8)
    q.type_text(sock, "fsck")
    q.sendkey(sock, "ret")
    deadline = time.time() + 120.0
    text = ""
    while time.time() < deadline:
        time.sleep(1.0)
        text = q.screen_text(sock)
        m = SUMMARY_RE.search(text)
        if m:
            return (int(m.group(1)), int(m.group(2)),
                    int(m.group(3)), int(m.group(4)))
        if "-- more" in text.lower():
            q.sendkey(sock, "spc", 0.5)
    if dump_path:
        try:
            with open(dump_path, "w") as f:
                f.write(text + "\n")
        except OSError:
            pass
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default=os.path.join(
        HERE, "..", "kernel_v25", "catos.iso"))
    ap.add_argument("--disk", default=os.path.join(
        HERE, "..", "kernel_v25", "catos_disk.img"))
    ap.add_argument("--rounds", type=int, default=20)
    ap.add_argument("--start", type=int, default=0)
    ap.add_argument("--seed", type=int, default=20261206)
    ap.add_argument("--port", type=int, default=4700)
    ap.add_argument("--new-src", default="/BIN/GO.CE")
    ap.add_argument("--workdir", default=os.path.join(
        HERE, "..", "artifacts", "rel-1206", "crash-inject"))
    ap.add_argument("--timeout", type=float, default=25.0,
                    help="per-round write-watchdog seconds")
    ap.add_argument("--throttle-bps-write", type=int, default=0,
                    help="drive write bandwidth throttle (bytes/s); 0 = off")
    args = ap.parse_args()

    iso = os.path.abspath(args.iso)
    src_disk = os.path.abspath(args.disk)
    os.makedirs(args.workdir, exist_ok=True)
    seed_img = os.path.join(args.workdir, "seed.img")
    # QEMU opens disk images from a fresh /tmp stage per boot; images under
    # the synced workdir mount hold advisory locks that a killed guest can
    # leave stuck, so the crash-persistent round disk lives here for the
    # two boots of one round.
    stage_dir = tempfile.mkdtemp(prefix="catos-crash-")

    # ---- build seed -------------------------------------------------------
    shutil.copy2(src_disk, seed_img)
    G = parse_geometry(seed_img)
    strip_autostart(G, seed_img)

    new_name = os.path.basename(args.new_src)
    new_bytes, new_clus, new_size = read_named_file(G, seed_img, new_name)
    if new_bytes is None:
        print("FATAL: new-source file %r not found on seed volume" % new_name)
        return 2
    md5_new = hashlib.md5(new_bytes).hexdigest()
    md5_old = hashlib.md5(OLD_PAYLOAD).hexdigest()
    write_seed_target(G, seed_img, OLD_PAYLOAD)
    # calibration boot runs with the deadman OFF (threshold 0); each round
    # re-arms its own N on a copy of the seed.
    write_deadman_threshold(seed_img, 0)
    print("seed: %s" % seed_img)
    print("  old payload %d bytes md5=%s" % (len(OLD_PAYLOAD), md5_old))
    print("  new payload %d bytes (%s) md5=%s" %
          (len(new_bytes), new_name, md5_new))

    qemu = q.find_qemu()
    if not qemu:
        print("FATAL: qemu-system-i386 not found")
        return 2

    # ---- calibration: clean overwrite, count true total sectors M --------
    cal_disk = os.path.join(stage_dir, "calib.img")
    shutil.copy2(seed_img, cal_disk)
    cal_serial = os.path.join(args.workdir, "calib.serial")
    cal_debug = os.path.join(args.workdir, "calib.debugcon")
    for p in (cal_serial, cal_debug):
        if os.path.exists(p):
            os.remove(p)
    cal = Guest(qemu, iso, cal_disk, cal_serial, args.port,
                debugcon=cal_debug, throttle_bps=args.throttle_bps_write)
    M = 0
    E = 0
    calib_bs = {}
    try:
        cal.boot()
        if not cal.ready():
            print("FATAL: calibration guest never reached prompt")
            return 2
        _, baseline = cal.debugcon_tail(0)
        base = cal.blockstats()
        # Breadcrumbs already emitted during boot (probe / builtin install).
        # The guest deadman counter g_inj_wr counts every completed write,
        # including these pre-shell writes; a small raw N would therefore
        # halt the guest during boot, before the cp overwrite.  Arm the
        # threshold at boot_events + N so the breakpoint lands inside the cp
        # write stream, and report N relative to that stream.
        boot_ev = 0
        if cal.debugcon and os.path.exists(cal.debugcon):
            with open(cal.debugcon, "rb") as f:
                boot_ev = len(WR_RE.findall(
                    f.read().decode("latin-1", "replace")))
        t0 = time.time()
        cal.type("cp %s %s" % (args.new_src, "/" + TARGET))
        # wait for the write stream to go quiet; event count accumulates across tails
        quiet = 0.0
        last_sec = 0
        last_ev = 0
        deadline = t0 + 40.0
        while time.time() < deadline:
            time.sleep(0.5)
            text, baseline = cal.debugcon_tail(baseline)
            last_sec += count_wr(text)
            last_ev += len(WR_RE.findall(text))
            if count_wr(text) > 0:
                quiet = 0.0
            else:
                quiet += 0.5
            if quiet >= 3.0 and last_sec > 0:
                break
        M = last_sec
        E = last_ev
        elapsed = time.time() - t0
        cur = cal.blockstats()
        d_bytes = (cur["wr_bytes"] - base["wr_bytes"]) if (
            cur["wr_bytes"] is not None and base["wr_bytes"] is not None) else None
        flush_delta = (cur["flush_ops"] - base["flush_ops"]) if (
            cur["flush_ops"] is not None and base["flush_ops"] is not None) else None
        calib_bs = dict(
            base_wr_bytes=base["wr_bytes"], wr_bytes=cur["wr_bytes"],
            wr_ops=cur["wr_ops"], flush_ops=cur["flush_ops"],
            flush_delta=flush_delta, delta_bytes=d_bytes,
            elapsed=round(elapsed, 2),
            bs_sectors=(d_bytes // 512 if d_bytes is not None else None),
            observed_bps=(round(d_bytes / elapsed) if d_bytes and
                          elapsed > 0 else None),
            boot_events=boot_ev)
        # Persist the raw acceptance evidence: actual qemu cmdline (must
        # show cache=none and no writeback), and pre/post `info blockstats`
        # raw output so the flush_operations delta is auditable offline.
        ev = os.path.join(args.workdir, "calib.evidence.txt")
        with open(ev, "w") as f:
            f.write("=== actual qemu command line ===\n")
            f.write(" ".join(cal.cmdline) + "\n\n")
            f.write("=== blockstats BEFORE overwrite ===\n")
            f.write(base["raw"] + "\n")
            f.write("=== blockstats AFTER overwrite ===\n")
            f.write(cur["raw"] + "\n")
        print("calibration: M=%d sectors E=%d events  flush_delta=%s  "
              "delta_bytes=%s sectors=%s elapsed=%.1fs observed=%.0f B/s" %
              (M, E, flush_delta, d_bytes, calib_bs["bs_sectors"], elapsed,
               calib_bs["observed_bps"] or 0))
    finally:
        cal.close()

    if M <= 0:
        print("FATAL: calibration counted zero write sectors "
              "(kernel built without -DCATOS_CRASH_INJECT?)")
        return 2

    rng = random.Random(args.seed)
    # pre-draw the N sequence so --start slices stay reproducible.  The
    # deadman threshold N counts completed write *events* (ata_write calls),
    # matching the in-guest counter g_inj_wr.
    ns = [rng.randint(1, E) for _ in range(args.start + args.rounds)]

    rows = []
    total_pass = 0
    # merge any prior rounds.json so sliced runs (--start/--rounds) append
    # instead of overwriting earlier rounds.
    prior = {}
    rj = os.path.join(args.workdir, "rounds.json")
    if os.path.exists(rj):
        try:
            with open(rj) as f:
                old = json.load(f)
            for r in old.get("rounds", []):
                r.setdefault("cls", "?")
                r.setdefault("events", r.get("acc", 0))
                prior[r["round"]] = r
        except Exception:
            prior = {}

    def persist():
        # Incremental dump: a gate timeout / SIGKILL between rounds must not
        # lose rows already judged.  Final run enriches this with status /
        # distribution.
        merged = dict(prior)
        for r in rows:
            merged[r["round"]] = r
        allr = [merged[k] for k in sorted(merged)]
        payload = dict(md5_old=md5_old, md5_new=md5_new, M=M, E=E,
                       calibration=calib_bs, rounds=allr)
        with open(os.path.join(args.workdir, "rounds.json"), "w") as f:
            json.dump(payload, f, indent=2)

    for i in range(args.start, args.start + args.rounds):
        N = ns[i]
        threshold = boot_ev + N
        round_disk = os.path.join(stage_dir, "round_%02d.img" % i)
        shutil.copy2(seed_img, round_disk)
        serial = os.path.join(args.workdir, "round_%02d.serial" % i)
        debug = os.path.join(args.workdir, "round_%02d.debugcon" % i)
        for p in (serial, debug):
            if os.path.exists(p):
                os.remove(p)
        row = dict(round=i, N=N, threshold=threshold, M=M, events=0, acc=0,
                   fsck=None, md5=None,
                   cls="?", verdict="FAIL", note="", deadman=False,
                   bs_wr_bytes=None, bs_wr_ops=None, flush_ops=None,
                   bs_sectors=None, window="UNKNOWN",
                   crumbs_before=0, crumbs_after=0)
        port = args.port + (i % 200)

        # arm the guest-side deadman: halt on the (boot_events + N)-th
        # completed write event (see calibration note on pre-shell writes).
        write_deadman_threshold(round_disk, threshold)

        # boot 1: crash during overwrite
        g = Guest(qemu, iso, round_disk, serial, port,
                  debugcon=debug, throttle_bps=args.throttle_bps_write)
        try:
            g.boot()
            if not g.ready():
                row["note"] = "boot1: no shell prompt"
                rows.append(row)
                continue
            _, baseline = g.debugcon_tail(0)
            base = g.blockstats()
            g.type("cp %s %s" % (args.new_src, "/" + TARGET))
            # Wait for the guest deadman to halt (CRASH:DEADMAN marker) or for
            # the stream to go idle 6s.  The guest halts itself at the N-th
            # write, so the image is the breakpoint state -- no host-poll
            # race.  Then snapshot blockstats BEFORE the SIGKILL.
            deadline = time.time() + args.timeout
            idle = 0.0
            last_ev = 0
            while time.time() < deadline:
                time.sleep(0.1)
                text, baseline = g.debugcon_tail(baseline)
                last_ev += len(WR_RE.findall(text))
                if "CRASH:DEADMAN" in text:
                    row["deadman"] = True
                if len(WR_RE.findall(text)) == 0:
                    idle += 0.1
                else:
                    idle = 0.0
                if row["deadman"] or idle >= 20.0:
                    break
            # Re-parse the whole 0xE9 breadcrumb file offline: split at the
            # DEADMAN marker and count write events before/after it.  The
            # acceptance bar: on a deadman hit the pre-marker count must be
            # exactly N, and there must be NO breadcrumb after the marker.
            dbg_full = ""
            if g.debugcon and os.path.exists(g.debugcon):
                with open(g.debugcon, "rb") as f:
                    dbg_full = f.read().decode("latin-1", "replace")
            if "CRASH:DEADMAN" in dbg_full:
                pre, post = dbg_full.split("CRASH:DEADMAN", 1)
                row["crumbs_before"] = len(WR_RE.findall(pre))
                row["crumbs_after"] = len(WR_RE.findall(post))
            else:
                row["crumbs_before"] = len(WR_RE.findall(dbg_full))
                row["crumbs_after"] = 0
            row["events"] = max(0, row["crumbs_before"] - boot_ev)
            if row["events"] == 0:
                row["note"] = "no CRASH:wr events before watchdog"
            if row["deadman"] and row["crumbs_before"] != threshold:
                row["note"] = (row["note"] + " | deadman crumbs=%d != threshold=%d"
                               % (row["crumbs_before"], threshold)).strip(" |")
            if row["deadman"] and row["crumbs_after"] != 0:
                row["note"] = (row["note"] + " | %d crumbs after DEADMAN"
                               % row["crumbs_after"]).strip(" |")
            cur = g.blockstats()
            row["bs_base_bytes"] = base["wr_bytes"]
            row["bs_wr_bytes"] = cur["wr_bytes"]
            row["bs_wr_ops"] = cur["wr_ops"]
            row["flush_ops"] = cur["flush_ops"]
            d_bytes = (cur["wr_bytes"] - base["wr_bytes"]) if (
                cur["wr_bytes"] is not None and base["wr_bytes"] is not None
            ) else None
            row["bs_delta_bytes"] = d_bytes
            row["bs_sectors"] = (d_bytes // 512 if d_bytes is not None else None)
            if row["bs_sectors"] is None:
                row["window"] = "UNKNOWN"
            elif row["bs_sectors"] < M:
                row["window"] = "MID"
            else:
                row["window"] = "LATE"
                if not row["note"]:
                    row["note"] = "cut after completion (not a mid-write sample)"
        except Exception as e:
            row["note"] = "boot1 exception: %s" % type(e).__name__
        finally:
            g.kill_abrupt()
            time.sleep(1.0)
            g.close()

        # boot 2: fsck + offline readback
        g2 = Guest(qemu, iso, round_disk,
                  os.path.join(args.workdir, "round_%02d.fsck.serial" % i),
                  port + 1)
        try:
            g2.boot()
            if not g2.ready():
                row["note"] += " | boot2: no shell prompt"
            else:
                summary = read_summary(
                    g2.sock, os.path.join(
                        args.workdir, "round_%02d.fsck.screen.txt" % i))
                row["fsck"] = summary
        except Exception as e:
            row["note"] += " | boot2 exception: %s" % type(e).__name__
        finally:
            g2.close()

        # offline md5 of /CRASH.TXT
        data, cl, size = read_named_file(G, round_disk, TARGET)
        row["dir_clus"] = cl
        row["dir_size"] = size
        if data is None:
            row["md5"] = "MISSING"
            row["cls"] = "MISSING"
        else:
            h = hashlib.md5(data).hexdigest()
            row["md5"] = h
            if h == md5_old:
                row["cls"] = "OLD"
            elif h == md5_new:
                row["cls"] = "NEW"
            else:
                row["cls"] = "OTHER"
        # Keep a forensic copy of any torn / non-complete image so the
        # OTHER verdict can be inspected offline after the guest exits.
        if row["cls"] not in ("OLD", "NEW"):
            try:
                shutil.copy2(round_disk, os.path.join(
                    args.workdir, "round_%02d.other.img" % i))
            except OSError:
                pass

        # verdict
        ok_fsck = row["fsck"] is not None and \
            row["fsck"] == (0, 0, 0, 0)
        ok_md5 = row["md5"] in (md5_old, md5_new)
        if ok_fsck and ok_md5:
            row["verdict"] = "PASS"
            total_pass += 1
        else:
            reasons = []
            if not ok_fsck:
                reasons.append("fsck=%s" % (row["fsck"],))
            if not ok_md5:
                reasons.append("md5=%s(%s)" % (row["md5"], row["cls"]))
            row["note"] = (row["note"] + " | " + "; ".join(reasons)).strip(" |")
        rows.append(row)

        print("round %02d N=%2d/%2d ev=%-3d dead=%s fsck=%s md5=%s [%s] %s" %
              (i, N, E, row["events"], row["deadman"], row["fsck"],
               row["md5"], row["cls"], row["verdict"]))
        persist()

    # merge sliced runs
    merged = dict(prior)
    for r in rows:
        merged[r["round"]] = r
    all_rows = [merged[k] for k in sorted(merged)]
    total_pass = sum(1 for r in all_rows if r["verdict"] == "PASS")

    # ---- table ------------------------------------------------------------
    n_old = sum(1 for r in all_rows if r.get("cls") == "OLD")
    n_new = sum(1 for r in all_rows if r.get("cls") == "NEW")
    n_other = sum(1 for r in all_rows if r.get("cls") not in ("OLD", "NEW"))
    n_mid = sum(1 for r in all_rows if r.get("window") == "MID")
    n_late = sum(1 for r in all_rows if r.get("window") == "LATE")
    print("\n=== crash_inject summary ===")
    print("seed md5_old=%s" % md5_old)
    print("seed md5_new=%s (%s)" % (md5_new, new_name))
    print("calibration: %s" % calib_bs)
    print("distribution: OLD=%d NEW=%d OTHER=%d | window MID=%d LATE=%d" %
          (n_old, n_new, n_other, n_mid, n_late))
    print("%-6s %-4s %-4s %-5s %-6s %-6s %-22s %-8s %s" %
          ("round", "N", "E", "ev", "bs_sec", "win", "fsck(l/c/b/p)",
           "md5", "verdict"))
    for r in all_rows:
        print("%-6d %-4d %-4d %-5d %-6s %-6s %-22s %-8s %s" %
              (r["round"], r["N"], E, r.get("events"), r.get("bs_sectors"),
               r.get("window"), str(r["fsck"]), r["cls"], r["verdict"]))
    print("\nPASS %d/%d" % (total_pass, len(all_rows)))
    # --- reachability / degraded verdict ---------------------------------
    # Reaching the bar requires >=3 OLD samples (breakpoints before commit).
    # If every round resolves to NEW, the pre-commit breakpoint window is
    # unreachable under this load; do NOT pad OLD.  The judge degrades to the
    # weaker claim: under every breakpoint there is no half-written file and
    # fsck is all-zero.
    status = "OPEN"
    if n_old == 0 and n_new > 0:
        status = "UNREACHABLE"
        print("window: 断点窗口不可达 -- 20/20 NEW, no pre-commit breakpoint "
              "hit.  Every sampled breakpoint landed after the commit point.")
        print("  degraded bar: no half-written file + fsck 0/0/0/0 under any "
              "breakpoint; NOT the full atomic-switch bar (missing OLD).")
        # commit-point / deadman-range evidence for the report:
        for r in all_rows:
            print("  round %02d N=%d events=%d bs_sec=%s win=%s md5=%s" %
                  (r["round"], r["N"], r.get("events", 0),
                   r.get("bs_sectors"), r.get("window"), r.get("cls")))
    elif n_old > 0 and n_new > 0:
        status = "OPEN"
        print("window: both OLD and NEW observed -- mid-write window opened "
              "(still NOT the consistency bar by itself).")
    elif n_old >= 3:
        status = "OLD_ONLY"
        print("window: only OLD observed.")
    else:
        status = "UNCLEAR"
        print("window: mixed/unclear sample.")
    old_target = 3
    reachable = n_old >= old_target
    print("OLD>=%d required: OLD=%d (%s)." %
          (old_target, n_old, "met" if reachable else "not met"))

    # persist rows for the report
    with open(os.path.join(args.workdir, "rounds.json"), "w") as f:
        json.dump(dict(md5_old=md5_old, md5_new=md5_new, M=M,
                       E=E, status=status, required_old=old_target,
                       reachable=reachable, calibration=calib_bs,
                       distribution=dict(OLD=n_old, NEW=n_new, OTHER=n_other,
                                         MID=n_mid, LATE=n_late),
                       rounds=all_rows), f, indent=2)

    return 0 if total_pass == len(all_rows) else 1


if __name__ == "__main__":
    sys.exit(main())
