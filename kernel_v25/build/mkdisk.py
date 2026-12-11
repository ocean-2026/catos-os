#!/usr/bin/env python3
"""mkdisk.py - build a FAT32 disk image with /bin pre-populated.

This is the host-side twin of kernel fat_mkfs() (src/fat.c).  It
replicates the EXACT on-disk layout the kernel produces -- MBR with one
FAT32 partition (type 0x0C) at LBA 1, RESERVED=32, NUM_FATS=2,
ROOT_CLUS=2, the same spc/fatsz iteration, the same standard directory
list -- so CatOS mounts the image without running `format`.

Why: the kernel image embeds the CE apps only as a *fallback*.  With a
pre-populated disk, ce_install_builtins() finds every file already on
the volume and installs nothing, so apps on the disk are the real
source of truth and the kernel copy is just a bootstrap.  That decouples
the application set from kernel builds without any GRUB tooling.

2026-12-10 install-line: the image is now BOOTABLE on its own.
  * bytes 0..445 of sector 0 are the real stage1 boot code
    (build/stage1.bin, assembled from boot/stage1.S); the partition
    table at 0x1BE and the 0x55AA signature are preserved exactly,
  * stage2 (build/stage2.bin) is written into the reserved area at
    absolute LBA 9..32 (volume sectors 8..31), the slots fat_mkfs()
    zeroes and no FAT/dir structure references,
  * the kernel image is stored as /boot/KERNEL.BIN so stage1 can find
    it by walking the FAT32 root directory -> /boot exactly like it
    does on a formatted disk.
  Passing --stage1/--stage2/--kernel is optional for scratch images;
  build.sh's `disk` target always passes all three.

File list comes from gen_builtin.py (single source of truth shared with
build.sh and the kernel image), so an image always matches what the
kernel would install.

usage:
  python mkdisk.py -o catos_disk.img [-m 64] [--no-files]
  python mkdisk.py --verify catos_disk.img   (self-check only)
"""
import importlib.util
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)          # kernel_v25/

# --- layout constants: MUST match src/fat.c fat_mkfs() ---
PART_START = 1                        # partition starts right after MBR
PART_TYPE = 0x0C                      # FAT32 LBA (same byte fat_mkfs writes)
RESERVED = 32
NUM_FATS = 2
ROOT_CLUS = 2
FAT_CACHE_MAX = 4 * 1024 * 1024       # same cap as fat.c
FAT32_EOC = 0x0FFFFFFF

STD_DIRS = ["dev", "etc", "bin", "sbin", "lib", "usr",
            "home", "root", "tmp", "var", "proc", "sys",
            "mnt", "boot", "appdevelop", "pkg"]

# fixed FAT timestamp: 2026-01-01 00:00
DOS_DATE = ((2026 - 1980) << 9) | (1 << 5) | 1
DOS_TIME = 0


def _load_gen_builtin():
    """Import gen_builtin.py for the shared file list (no side effects:
    its emit path is guarded by __main__)."""
    spec = importlib.util.spec_from_file_location(
        "gen_builtin", os.path.join(HERE, "gen_builtin.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def name83(name):
    """Same rules as fat_name83(): 8.3 upper-case, no LFN."""
    out = bytearray(b" " * 11)
    dot = name.rfind(".")
    stem = name[:dot] if dot > 0 else name
    ext = name[dot + 1:] if dot > 0 else ""
    for i, ch in enumerate(stem.upper()[:8]):
        out[i] = ord(ch)
    for i, ch in enumerate(ext.upper()[:3]):
        out[8 + i] = ord(ch)
    return bytes(out)


def dent(name83bytes, attr, clus, size):
    """Same field layout as struct dent (standard FAT32)."""
    assert len(name83bytes) == 11, "83-name must be exactly 11 bytes"
    d = bytearray(32)
    d[0:11] = name83bytes
    d[11] = attr
    d[13] = 0                                   # CrtTimeTenth
    struct.pack_into("<H", d, 14, DOS_TIME)     # CrtTime
    struct.pack_into("<H", d, 16, DOS_DATE)     # CrtDate
    struct.pack_into("<H", d, 18, DOS_DATE)     # LstAccDate
    struct.pack_into("<H", d, 20, clus >> 16)   # FstClusHI
    struct.pack_into("<H", d, 22, DOS_TIME)     # WrtTime
    struct.pack_into("<H", d, 24, DOS_DATE)     # WrtDate
    struct.pack_into("<H", d, 26, clus & 0xFFFF)  # FstClusLO
    struct.pack_into("<I", d, 28, size)
    return bytes(d)


def needs_lfn(name):
    """True when `name` cannot be represented losslessly in 8.3.

    Deliberately narrow: names that merely differ in case are left alone
    (the kernel's fat_name_show() folds everything to lower case, and the
    image has always stored those as 8.3).  Only length overflow and
    characters 8.3 cannot hold force an LFN run, so every existing entry
    keeps its exact on-disk bytes.
    """
    dot = name.rfind(".")
    stem = name[:dot] if dot > 0 else name
    ext = name[dot + 1:] if dot > 0 else ""
    if len(stem) > 8 or len(ext) > 3:
        return True
    if "." in stem:
        return True
    return any(c in name for c in ' "*/:<>?\\|+,;=[]')


def lfn_checksum(n83):
    """FAT spec LFN checksum over the 11-byte short alias."""
    s = 0
    for b in n83:
        s = (((s & 1) << 7) + (s >> 1) + b) & 0xFF
    return s


LFN_SLOT = (1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30)


def lfn_run(name, alias):
    """All 32-byte LFN entries for `name`, highest sequence first (the
    order FAT requires on disk), matching src/fat.c lfn_fill_part()."""
    ucs = [ord(c) for c in name]
    n = (len(ucs) + 12) // 13
    if n > 20:
        raise RuntimeError("name too long for LFN: %r" % name)
    sum_ = lfn_checksum(alias)
    out = []
    for seq in range(n, 0, -1):
        b = bytearray(32)
        b[0] = seq | (0x40 if seq == n else 0)   # 0x40 marks the last part
        b[11] = 0x0F
        b[13] = sum_
        base = (seq - 1) * 13
        for k, off in enumerate(LFN_SLOT):
            if base + k < len(ucs):
                v = ucs[base + k]
            elif base + k == len(ucs):
                v = 0                            # terminating NUL
            else:
                v = 0xFFFF                       # padding
            b[off] = v & 0xFF
            b[off + 1] = (v >> 8) & 0xFF
        out.append(bytes(b))
    return b"".join(out)


def dots_dents(parent_clus):
    """'.' and '..' entries exactly as fat_mkfs/fat_mkdir write them."""
    a = bytearray(b" " * 11)
    b = bytearray(b" " * 11)
    a[0] = ord(".")
    b[0:2] = b".."
    return dent(bytes(a), 0x10, parent_clus, 0) + \
           dent(bytes(b), 0x10, parent_clus, 0)


class FatImage(object):
    def __init__(self, miB):
        self.stage1_code = b""
        self.stage2_code = b""
        self.total_sec = miB * 2048
        self.part_sec = self.total_sec - 1
        # spc selection, identical to fat_mkfs()
        self.spc = 1
        if self.part_sec >= 524288:
            self.spc = 8
        if self.part_sec >= 16777216:
            self.spc = 16
        if self.part_sec >= 33554432:
            self.spc = 32
        if self.part_sec >= 67108864:
            self.spc = 64
        # Kernel fat_mkfs() uses spc=1 below 256 MiB, which gives a
        # 16-entry root cluster -- too small for 15 std dirs + files.
        # fat_probe() reads spc from the DBR, so pick 8 (4 KiB, 128
        # entries/dir) like the FAT32 convention for this size class.
        if self.spc < 8:
            self.spc = 8
        # fatsz iteration, identical to fat_mkfs()
        for _ in range(32):
            fatsz = 1
            while True:
                data_sec = self.part_sec - RESERVED - NUM_FATS * fatsz
                nclus = data_sec // self.spc
                need = ((nclus + 2) * 4 + 511) // 512
                if need <= fatsz:
                    break
                fatsz = need
            if fatsz * 512 <= FAT_CACHE_MAX:
                self.fat_sz = fatsz
                break
            self.spc *= 2
        self.data_start = PART_START + RESERVED + NUM_FATS * self.fat_sz
        self.next_free = 3
        self.max_clus = self.fat_sz * 512 // 4
        # whole image in memory; 64 MiB is the default and plenty
        self.img = bytearray(self.total_sec * 512)
        # FAT entries 0..2, identical to fat_mkfs()
        self.fat = bytearray(self.fat_sz * 512)
        struct.pack_into("<I", self.fat, 0, 0x0FFFFFF8)
        struct.pack_into("<I", self.fat, 4, FAT32_EOC)
        struct.pack_into("<I", self.fat, 8, FAT32_EOC)   # root = EOC

    # ---- low-level helpers ----
    def wsec(self, lba, data):
        assert len(data) % 512 == 0
        off = lba * 512
        self.img[off:off + len(data)] = data

    def clus_off(self, clus):
        return (self.data_start + (clus - 2) * self.spc) * 512

    def fat_get(self, c):
        return struct.unpack_from("<I", self.fat, c * 4)[0]

    def fat_set(self, c, v):
        struct.pack_into("<I", self.fat, c * 4, v)

    def alloc(self):
        c = self.next_free
        if c >= self.max_clus:
            raise RuntimeError("image too small for all files: raise -m MiB")
        self.fat_set(c, FAT32_EOC)
        self.next_free = c + 1
        return c

    def write_clus(self, clus, buf):
        assert len(buf) == self.spc * 512
        off = self.clus_off(clus)
        self.img[off:off + len(buf)] = buf

    def write_file(self, data):
        """Allocate a chain and write data; returns first cluster."""
        csz = self.spc * 512
        first = prev = None
        for i in range(0, max(len(data), 1), csz):
            c = self.alloc()
            if first is None:
                first = c
            else:
                self.fat_set(prev, c)
            prev = c
            chunk = data[i:i + csz]
            self.write_clus(c, chunk.ljust(csz, b"\x00"))
        return first

    # ---- directory helpers ----
    def _dir_region(self, dir_clus):
        off = self.clus_off(dir_clus)
        csz = self.spc * 512
        return off, csz

    def _alias_for(self, dir_clus, name):
        """8.3 alias for an LFN entry: plain truncation when free, else the
        classic ~N tail so fat_lookup() still finds it by short name."""
        off, csz = self._dir_region(dir_clus)
        taken = set()
        for i in range(0, csz, 32):
            b = self.img[off + i:off + i + 32]
            if not b or b[0] == 0x00:
                break
            if b[0] == 0xE5 or b[11] == 0x0F:
                continue
            taken.add(bytes(b[0:11]))
        base = name83(name)
        if base not in taken:
            return base
        dot = name.rfind(".")
        stem = (name[:dot] if dot > 0 else name).upper()
        ext = (name[dot + 1:] if dot > 0 else "").upper()[:3]
        for n in range(1, 100):
            cand = bytearray(b" " * 11)
            tail = "~%d" % n
            head = stem[:8 - len(tail)] + tail
            for i, ch in enumerate(head):
                cand[i] = ord(ch)
            for i, ch in enumerate(ext):
                cand[8 + i] = ord(ch)
            if bytes(cand) not in taken:
                return bytes(cand)
        raise RuntimeError("99 aliases taken in clus %d" % dir_clus)

    def dir_add(self, dir_clus, name, attr, clus, size):
        """Append an entry (LFN run + short entry when 8.3 cannot hold the
        name) into the first run of free slots of a single-cluster dir."""
        off, csz = self._dir_region(dir_clus)
        alias = name83(name)
        blob = b""
        if needs_lfn(name):
            alias = self._alias_for(dir_clus, name)
            blob = lfn_run(name, alias)
        blob += dent(alias, attr, clus, size)
        need = len(blob) // 32
        region = self.img[off:off + csz]
        run, start = 0, -1
        for i in range(0, csz, 32):
            if region[i] == 0x00 or region[i] == 0xE5:
                if run == 0:
                    start = i
                run += 1
                if run == need:
                    self.img[off + start:off + start + need * 32] = blob
                    return
            else:
                run = 0
        raise RuntimeError("directory cluster full (clus %d)" % dir_clus)

    def dir_names(self, dir_clus):
        """Parse a directory back: {8.3 alias: long name or None}.
        Used by build() to prove the LFN round-trip on the written bytes.
        Characters are assembled per sequence number -- never by splitting
        on NUL bytes, because every ASCII char is "61 00" in UTF-16LE and
        a byte-wise split would cut the string mid-character."""
        off, csz = self._dir_region(dir_clus)
        out, parts, sum_, total = {}, {}, 0, 0
        for i in range(0, csz, 32):
            b = self.img[off + i:off + i + 32]
            if b[0] == 0x00:
                break
            if b[0] == 0xE5:
                parts, total = {}, 0
                continue
            if b[11] == 0x0F:
                seq = b[0] & 0x1F
                if b[0] & 0x40:
                    parts, sum_, total = {}, b[13], seq
                if seq < 1 or seq > total or b[13] != sum_:
                    parts, total = {}, 0
                    continue
                parts[seq] = [b[o] | (b[o + 1] << 8) for o in LFN_SLOT]
                continue
            alias = bytes(b[0:11])
            name = None
            if total and len(parts) == total:
                ucs = []
                for s in range(1, total + 1):
                    ucs.extend(parts[s])
                name = "".join(chr(c) for c in ucs if c not in (0, 0xFFFF))
            out[alias] = name
            parts, total = {}, 0
        return out

    def mkdir(self, parent_clus, name):
        nc = self.alloc()
        buf = bytearray(self.spc * 512)
        buf[0:64] = dots_dents(nc)
        self.write_clus(nc, bytes(buf))
        self.dir_add(parent_clus, name, 0x10, nc, 0)
        return nc

    # ---- metadata sectors: byte-for-byte fat_mkfs() layout ----
    def write_metadata(self):
        # 1) MBR, one FAT32 partition (0x0C) at LBA 1
        mbr = bytearray(512)
        if self.stage1_code:
            if len(self.stage1_code) > 446:
                raise RuntimeError("stage1 code is %d bytes, MBR code area "
                                   "ends at 0x1BE" % len(self.stage1_code))
            mbr[0:len(self.stage1_code)] = self.stage1_code
        pe = 446
        mbr[pe + 4] = PART_TYPE
        struct.pack_into("<I", mbr, pe + 8, PART_START)
        struct.pack_into("<I", mbr, pe + 12, self.part_sec)
        mbr[510] = 0x55
        mbr[511] = 0xAA
        self.wsec(0, bytes(mbr))

        # 2) DBR / BPB
        sec = bytearray(512)
        sec[0:3] = b"\xEB\x58\x90"
        sec[3:11] = b"CATOS   "
        struct.pack_into("<H", sec, 0x0B, 512)
        sec[0x0D] = self.spc
        struct.pack_into("<H", sec, 0x0E, RESERVED)
        sec[0x10] = NUM_FATS
        sec[0x15] = 0xF8
        struct.pack_into("<H", sec, 0x18, 63)
        struct.pack_into("<H", sec, 0x1A, 255)
        struct.pack_into("<I", sec, 0x1C, PART_START)   # hidden sectors
        struct.pack_into("<I", sec, 0x20, self.part_sec)
        struct.pack_into("<I", sec, 0x24, self.fat_sz)
        struct.pack_into("<I", sec, 0x2C, ROOT_CLUS)
        struct.pack_into("<H", sec, 0x30, 1)            # FSInfo sector (LBA 2, volume-relative)
        struct.pack_into("<H", sec, 0x32, 6)            # backup boot
        sec[0x40] = 0x80
        sec[0x42] = 0x29
        struct.pack_into("<I", sec, 0x43, 0x78563412)   # serial
        sec[0x47:0x52] = b"CATOSVOL   "[:11]
        sec[0x52:0x5A] = b"FAT32   "
        sec[510] = 0x55
        sec[511] = 0xAA
        self.wsec(PART_START, bytes(sec))               # DBR at LBA 1
        self.wsec(PART_START + 6, bytes(sec))           # backup at LBA 7

        # 3) FSInfo (filled after allocation for free counts)
        self.fsinfo = bytearray(512)
        self.fsinfo[0:4] = b"RRaA"
        self.fsinfo[0x1E4:0x1E8] = b"rrAa"
        self.fsinfo[0x1FC:0x200] = b"\x00\x00\x55\xaa"
        self.wsec(PART_START + 1, bytes(self.fsinfo))

        # 3b) stage2 in the reserved area: volume sector 8 => absolute LBA 9
        if self.stage2_code:
            slots = RESERVED - 8          # vol 8..31 == 24 sectors
            if len(self.stage2_code) > slots * 512:
                raise RuntimeError("stage2 is %d bytes, reserved area holds %d"
                                   % (len(self.stage2_code), slots * 512))
            self.wsec(PART_START + 8,
                      bytes(self.stage2_code).ljust(slots * 512, b"\x00"))

        # 4) FAT #1 + #2 (mirror, verified by fat_verify_mirror at mount)
        self.wsec(PART_START + RESERVED, bytes(self.fat))
        self.wsec(PART_START + RESERVED + self.fat_sz, bytes(self.fat))

    def finalize_fsinfo(self):
        used = self.next_free - 3          # clusters 3.. allocated
        vol_clusters = (self.part_sec - RESERVED - NUM_FATS * self.fat_sz) \
            // self.spc
        free = vol_clusters - used - 1     # -1: root cluster 2
        fs = self.fsinfo
        struct.pack_into("<I", fs, 0x1E8, max(free, 0))
        struct.pack_into("<I", fs, 0x1EC, self.next_free)
        self.wsec(PART_START + 1, bytes(fs))
        # re-write both FATs: alloc() mutated self.fat after write_metadata
        self.wsec(PART_START + RESERVED, bytes(self.fat))
        self.wsec(PART_START + RESERVED + self.fat_sz, bytes(self.fat))

    # ---- verification (host-side fsck) ----
    def verify(self):
        errs = []
        if self.img[510:512] != b"\x55\xAA":
            errs.append("MBR signature")
        if self.stage1_code:
            if self.img[0:len(self.stage1_code)] != self.stage1_code:
                errs.append("MBR stage1 code was not preserved")
            if self.img[3:8] != b"CATS1":
                errs.append("MBR stage1 fingerprint (CATS1 @ 3)")
        if self.stage2_code:
            off = (PART_START + 8) * 512
            if self.img[off:off + len(self.stage2_code)] != self.stage2_code:
                errs.append("stage2 bytes in the reserved area")
            if self.img[off:off + 4] != b"CSC2":
                errs.append("stage2 magic (CSC2 @ reserved LBA 9)")
        # the partition table must survive whatever the boot code wrote
        if self.img[446:462].count(0) == 16:
            errs.append("MBR partition entry is empty")
        pe = 446
        if self.img[pe + 4] not in (0x0B, 0x0C):
            errs.append("MBR partition type")
        if struct.unpack_from("<I", self.img, pe + 8)[0] != PART_START:
            errs.append("MBR partition start")
        if struct.unpack_from("<I", self.img, pe + 12)[0] != self.part_sec:
            errs.append("MBR partition size")
        dbr = self.img[PART_START * 512:(PART_START + 1) * 512]
        if struct.unpack_from("<I", dbr, 0x2C)[0] != ROOT_CLUS:
            errs.append("DBR root cluster")
        f1 = PART_START + RESERVED
        f2 = f1 + self.fat_sz
        if self.img[f1 * 512:(f1 * 512) + 8] == b"\x00" * 8:
            errs.append("FAT #1 head is empty")
        f1 = PART_START + RESERVED
        f2 = f1 + self.fat_sz
        for c in range(0, self.next_free):
            a = struct.unpack_from("<I", self.img, (f1 * 512) + c * 4)[0]
            b = struct.unpack_from("<I", self.img, (f2 * 512) + c * 4)[0]
            if a != b:
                errs.append("FAT mirror mismatch at cluster %d" % c)
                break
        # walk every file chain end-to-end, reading the FAT from the
        # IMAGE bytes (not the in-memory mirror) so a stale/unwritten
        # FAT region is caught
        fat1_off = (PART_START + RESERVED) * 512

        def img_fat(c):
            return struct.unpack_from("<I", self.img, fat1_off + c * 4)[0] \
                & 0x0FFFFFFF

        for path, clus, size in getattr(self, "_file_index", []):
            cur = clus
            remaining = size
            seen = set()
            while True:
                if cur in seen:
                    errs.append("cluster loop in %s" % path)
                    break
                seen.add(cur)
                v = img_fat(cur)
                if remaining <= self.spc * 512:
                    if v != (FAT32_EOC & 0x0FFFFFFF):
                        errs.append("%s: chain not EOC-terminated" % path)
                    break
                if v < 3 or v >= self.max_clus:
                    errs.append("%s: bad next-cluster %d" % (path, v))
                    break
                remaining -= self.spc * 512
                cur = v
        return errs


# R21 交付盘种子：/etc/autostart 内容 `gui`，含该文件的镜像开机直接进块桌面。
# 门禁 / 探针镜像用 scratch 盘且编译开关默认 0，不受此文件影响。
AUTOSTART_SEED_NAME = "autostart"
AUTOSTART_SEED_DATA = b"gui\n"


def _dbr_geometry(img):
    """Read spc / fatsz back out of the DBR at partition LBA 1."""
    sec = img[PART_START * 512:(PART_START + 1) * 512]
    spc = sec[0x0D]
    fatsz = struct.unpack_from("<H", sec, 0x24)[0]
    data_start = PART_START + RESERVED + NUM_FATS * fatsz
    return spc, fatsz, data_start


def seed_autostart_image(path):
    """Patch an existing delivery disk in place: add /etc/autostart=gui.

    Deliberately does NOT rebuild the frozen app set -- only one dirent +
    one cluster are allocated, every other byte of the image is preserved.
    """
    with open(path, "rb") as fh:
        img = bytearray(fh.read())
    spc, fatsz, data_start = _dbr_geometry(img)

    def clus_off(c):
        return (data_start + (c - 2) * spc) * 512

    def fat_off(c):
        return (PART_START + RESERVED) * 512 + c * 4

    # locate the ETC directory cluster from the root directory.
    root_buf = img[clus_off(ROOT_CLUS):clus_off(ROOT_CLUS) + spc * 512]
    etc_clus = None
    for i in range(0, spc * 512, 32):
        d = root_buf[i:i + 32]
        if d[0] in (0x00, 0xE5) or d[11] != 0x10:
            continue
        if d[0:8].decode("ascii", "replace").strip() == "ETC":
            etc_clus = struct.unpack_from("<H", d, 26)[0] | \
                       (struct.unpack_from("<H", d, 20)[0] << 16)
            break
    if etc_clus is None:
        raise RuntimeError("etc directory not found in root")

    # free slot in the ETC directory.
    ebuf_off = clus_off(etc_clus)
    slot = None
    for i in range(0, spc * 512, 32):
        if img[ebuf_off + i] in (0x00, 0xE5):
            slot = ebuf_off + i
            break
    if slot is None:
        raise RuntimeError("etc directory full")

    # allocate one free cluster from FAT #1.
    max_clus = fatsz * 512 // 4
    new_clus = None
    for c in range(3, max_clus):
        v = struct.unpack_from("<I", img, fat_off(c))[0] & 0x0FFFFFFF
        if v == 0:
            new_clus = c
            break
    if new_clus is None:
        raise RuntimeError("no free cluster")

    # write the seed content (cluster padded with NULs).
    chunk = AUTOSTART_SEED_DATA.ljust(spc * 512, b"\x00")
    img[clus_off(new_clus):clus_off(new_clus) + spc * 512] = chunk
    struct.pack_into("<I", img, fat_off(new_clus), FAT32_EOC)

    # dirent, 8.3 name matching fat_name83() truncation.
    d = bytearray(32)
    d[0:11] = name83(AUTOSTART_SEED_NAME)
    d[11] = 0x20
    struct.pack_into("<H", d, 14, DOS_TIME)
    struct.pack_into("<H", d, 16, DOS_DATE)
    struct.pack_into("<H", d, 18, DOS_DATE)
    struct.pack_into("<H", d, 20, new_clus >> 16)
    struct.pack_into("<H", d, 22, DOS_TIME)
    struct.pack_into("<H", d, 24, DOS_DATE)
    struct.pack_into("<H", d, 26, new_clus & 0xFFFF)
    struct.pack_into("<I", d, 28, len(AUTOSTART_SEED_DATA))
    img[slot:slot + 32] = d

    # mirror FAT #1 -> FAT #2.
    f1 = (PART_START + RESERVED) * 512
    f2 = f1 + fatsz * 512
    img[f2:f2 + fatsz * 512] = img[f1:f1 + fatsz * 512]

    with open(path, "wb") as fh:
        fh.write(img)
    print("OK -> seeded /etc/%s (%d bytes) on cluster %d" %
          (AUTOSTART_SEED_NAME, len(AUTOSTART_SEED_DATA), new_clus))


def build(out_path, miB, with_files=True, stage1=None, stage2=None,
          kernel=None, seed_lnk=None):
    g = _load_gen_builtin()
    img = FatImage(miB)
    if stage1 and os.path.exists(stage1):
        img.stage1_code = open(stage1, "rb").read()
    if stage2 and os.path.exists(stage2):
        img.stage2_code = open(stage2, "rb").read()
    img.write_metadata()

    # root cluster + standard dirs, same order as fat_mkfs()
    root = ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {}
    for d in STD_DIRS:
        dirs[d] = img.mkdir(root, d)

    # files, single-sourced from gen_builtin.py
    selected = list(g.FILES)
    for path, src in g.OPTIONAL:
        if os.path.exists(src):
            selected.append((path, src))
    # NIGHT-P4: packaged .catpkg containers + index live under /pkg/
    for path, src in getattr(g, "PKG_FILES", []):
        selected.append((path, src))
    img._file_index = []
    if with_files:
        for path, src in selected:
            if not os.path.exists(src):
                print("note: skip %s (not built)" % path, file=sys.stderr)
                continue
            with open(src, "rb") as fh:
                data = fh.read()
            top = path.strip("/").split("/")[0]
            if top not in dirs:
                # gen_builtin.py can list files under a top-level directory
                # that STD_DIRS does not create (e.g. /docs, /samples);
                # create it on demand so the file still lands on the disk.
                dirs[top] = img.mkdir(root, top)
            parent = dirs[top]
            first = img.write_file(data)
            img.dir_add(parent, os.path.basename(path), 0x20, first,
                        len(data))
            img._file_index.append((path, first, len(data)))
        # NIGHT-P4: write the package index so a pre-populated disk has
        # the same /pkg/PKGS.TXT the kernel seeds on a fresh volume.
        if getattr(g, "PACKAGES", []):
            idx = "".join("%s|%s|%s|%s\n" % (p["name"], p["version"],
                                             p["desc"], p["file"])
                          for p in g.PACKAGES)
            pkg_clus = dirs.get("pkg")
            if pkg_clus is not None:
                first = img.write_file(idx.encode("utf-8"))
                img.dir_add(pkg_clus, "PKGS.TXT", 0x20, first, len(idx))
        # install-line: the kernel stage1 boots.  Stage1 walks
        # root -> /boot -> KERNEL.BIN, so the file must exist and be
        # named exactly 8.3 "KERNEL.BIN" in the /boot directory.
        if kernel and os.path.exists(kernel):
            kdata = open(kernel, "rb").read()
            kclus = img.write_file(kdata)
            img.dir_add(dirs["boot"], "KERNEL.BIN", 0x20, kclus, len(kdata))
            img._file_index.append(("/boot/KERNEL.BIN", kclus, len(kdata)))
        # tests: 预置一个指向安装器的 .lnk（8.3 名字 install.lnk），用来验证
        # 「.lnk -> 安装器」的专用文案。只在测试显式传 --seed-lnk 时写入。
        if seed_lnk:
            ldata = (seed_lnk + "\n").encode("utf-8")
            lclus = img.write_file(ldata)
            img.dir_add(root, "install.lnk", 0x20, lclus, len(ldata))
            img._file_index.append(("/install.lnk", lclus, len(ldata)))
        # 2026-12-11 需求：桌面默认常用应用快捷方式。
        # .lnk 只存单行绝对路径（gui/lnk.c 方案 A）；/bin/<app> 是内建应用的
        # 伪目标，由 chrome.c 的 desk 分派直接开窗（磁盘上并没有这些文件，
        # 所以不能像普通 .lnk 那样走 fs_resolve_file）。
        dsk = dirs.get("Desktop") or img.mkdir(root, "Desktop")
        dirs["Desktop"] = dsk
        for nm, tgt in (("TERMINAL.LNK", "/bin/term"),
                        ("FILES.LNK", "/bin/files"),
                        ("SETTINGS.LNK", "/bin/settings"),
                        ("BROWSER.LNK", "/bin/browser"),
                        ("NOTEPAD.LNK", "/bin/notepad")):
            ldata = (tgt + "\n").encode("utf-8")
            lclus = img.write_file(ldata)
            img.dir_add(dsk, nm, 0x20, lclus, len(ldata))
            img._file_index.append(("/Desktop/" + nm, lclus, len(ldata)))
        # LFN round-trip self-check: every build-time name that 8.3 cannot
        # hold must come back byte-exact from the directory just written.
        # This guards the defect that shipped files as BC.CAT / DESKTOP.CAT:
        # a silently lossy name passes every structural check but loses the
        # file's identity in the UI.
        lfn_checked = 0
        for path, _c, _n in img._file_index:
            base = os.path.basename(path)
            if not needs_lfn(base):
                continue
            top = path.strip("/").split("/")[0]
            parent = dirs.get(top, root)
            if base not in img.dir_names(parent).values():
                raise RuntimeError("LFN round-trip failed for %s" % base)
            lfn_checked += 1
        if lfn_checked:
            print("LFN round-trip OK (%d long name(s))" % lfn_checked)
    img.finalize_fsinfo()

    with open(out_path, "wb") as fh:
        fh.write(img.img)
    errs = img.verify()
    n_files = len(img._file_index)
    print("OK -> %s (%d MiB, spc=%d, fatsz=%d, %d dirs, %d files, "
          "%d clusters used)" % (out_path, miB, img.spc, img.fat_sz,
                                 len(STD_DIRS), n_files,
                                 img.next_free - 2))
    if errs:
        for e in errs:
            print("VERIFY FAIL: %s" % e, file=sys.stderr)
        return 1
    return 0


def main():
    args = sys.argv[1:]
    if args and args[0] == "--seed-autostart":
        seed_autostart_image(args[1])
        return 0
    out = "catos_disk.img"
    miB = 64
    with_files = True
    stage1 = stage2 = kernel = None
    seed_lnk = None
    i = 0
    while i < len(args):
        a = args[i]
        if a == "-o":
            out = args[i + 1]
            i += 2
        elif a == "-m":
            miB = int(args[i + 1])
            i += 2
        elif a == "--stage1":
            stage1 = args[i + 1]
            i += 2
        elif a == "--stage2":
            stage2 = args[i + 1]
            i += 2
        elif a == "--kernel":
            kernel = args[i + 1]
            i += 2
        elif a == "--no-files":
            with_files = False
            i += 1
        elif a == "--seed-lnk":
            seed_lnk = args[i + 1]
            i += 2
        else:
            print("usage: mkdisk.py -o catos_disk.img [-m 64] [--no-files] "
                  "[--stage1 FILE --stage2 FILE --kernel FILE] [--seed-lnk TARGET]")
            return 2
    return build(out, miB, with_files, stage1, stage2, kernel, seed_lnk)


if __name__ == "__main__":
    sys.exit(main())
