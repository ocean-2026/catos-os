#!/usr/bin/env python3
"""Audit the FAT32 BPB + FSInfo emitted by mkdisk.py / fat_mkfs().

J9: the BPB's FSInfo field is volume-relative.  Our FSInfo lives at LBA 2
with the DBR at LBA 1, so BPB_FSInfo must be 1.  This probe catches the
"point at an all-zero sector" class of bug before an external mounter does.

Usage:
  python tests/fat_bpb_probe.py                 # build a temp 64 MiB image
  python tests/fat_bpb_probe.py path/to.img     # audit an existing image
"""
import os
import struct
import subprocess
import sys
import tempfile

SECTOR = 512


def u16(buf, off):
    return struct.unpack_from("<H", buf, off)[0]


def u32(buf, off):
    return struct.unpack_from("<I", buf, off)[0]


def audit(path):
    with open(path, "rb") as fh:
        disk = fh.read()

    checks = []

    def check(name, ok, detail=""):
        checks.append((name, bool(ok), detail))

    check("image >= 2 sectors", len(disk) >= 2 * SECTOR, "%d bytes" % len(disk))
    if len(disk) < 2 * SECTOR:
        return checks

    mbr = disk[0:SECTOR]
    check("MBR 55AA", mbr[510:512] == b"\x55\xaa", mbr[510:512].hex())

    part_lba = u32(mbr, 446 + 8)
    check("partition starts at LBA 1", part_lba == 1, "LBA %d" % part_lba)
    boot_off = part_lba * SECTOR
    if boot_off + SECTOR > len(disk):
        check("DBR readable", False, "offset %d" % boot_off)
        return checks

    bpb = disk[boot_off:boot_off + SECTOR]
    check("DBR 55AA", bpb[510:512] == b"\x55\xaa", bpb[510:512].hex())
    check("bytes/sector 512", u16(bpb, 0x0B) == 512, str(u16(bpb, 0x0B)))
    spc = bpb[0x0D]
    check("sectors/cluster power of two", spc and (spc & (spc - 1)) == 0, str(spc))
    check("reserved >= 32", u16(bpb, 0x0E) >= 32, str(u16(bpb, 0x0E)))
    check("2 FATs", bpb[0x10] == 2, str(bpb[0x10]))
    check("root cluster 2", u32(bpb, 0x2C) == 2, str(u32(bpb, 0x2C)))

    fsinfo_rel = u16(bpb, 0x30)
    backup_rel = u16(bpb, 0x32)
    check("BPB_FSInfo == 1", fsinfo_rel == 1, str(fsinfo_rel))
    check("backup boot == 6", backup_rel == 6, str(backup_rel))
    check("extended boot signature 0x29", bpb[0x42] == 0x29, hex(bpb[0x42]))
    check("volume label non-empty", bpb[0x47:0x52].strip() != b"", bpb[0x47:0x52].decode("latin1"))
    check("FS type FAT32", bpb[0x52:0x5A].startswith(b"FAT32"), bpb[0x52:0x5A].decode("latin1"))

    fs_off = (part_lba + fsinfo_rel) * SECTOR
    check("FSInfo within image", fs_off + SECTOR <= len(disk), "offset %d" % fs_off)
    if fs_off + SECTOR <= len(disk):
        fs = disk[fs_off:fs_off + SECTOR]
        check("FSInfo lead RRaA", fs[0:4] == b"RRaA", fs[0:4].hex())
        check("FSInfo struct rrAa", fs[0x1E4:0x1E8] == b"rrAa", fs[0x1E4:0x1E8].hex())
        check("FSInfo trail 0xAA550000", fs[0x1FC:0x200] == b"\x00\x00\x55\xaa", fs[0x1FC:0x200].hex())
        free = u32(fs, 0x1E8)
        nxt = u32(fs, 0x1EC)
        check("FSInfo free count plausible", 0 < free < 0xFFFFFFFF, str(free))
        check("FSInfo next-free >= 3", 3 <= nxt < 0xFFFFFFFF, str(nxt))

    return checks


def build_temp_image():
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    mkdisk = os.path.join(repo, "kernel_v25", "build", "mkdisk.py")
    fd, path = tempfile.mkstemp(prefix="catos-bpb-", suffix=".img")
    os.close(fd)
    try:
        subprocess.run(
            [sys.executable, mkdisk, "-o", path, "-m", "64", "--no-files"],
            check=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
    except Exception:
        try:
            os.unlink(path)
        except OSError:
            pass
        raise
    return path


def main():
    generated = len(sys.argv) == 1
    path = build_temp_image() if generated else sys.argv[1]
    try:
        checks = audit(path)
    finally:
        if generated:
            os.unlink(path)

    bad = 0
    for name, ok, detail in checks:
        print("%s %s%s" % ("PASS" if ok else "FAIL", name, (" (" + detail + ")") if detail else ""))
        if not ok:
            bad += 1
    print("RESULT: %s (%d checks, %d failed)" % ("PASS" if bad == 0 else "FAIL", len(checks), bad))
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
