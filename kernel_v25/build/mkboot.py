#!/usr/bin/env python3
"""mkboot.py -- assemble and check the CatOS disk boot chain (stage1/stage2).

The disk boot chain is *not* the GRUB/ISO path: boot/boot.s only carries a
multiboot header, while boot/stage1.S is a real 512-byte MBR boot sector and
boot/stage2.S is the protected-mode kernel loader.  This script

  1. assembles both stages into build/stage1.bin and build/stage2.bin
     (16-bit gas code, linked flat at 0x7C00 / 0x8000),
  2. enforces the hard size bounds: stage1 <= 446 bytes (the MBR partition
     table starts at 0x1BE), stage2 <= STAGE2_SECS*512,
  3. cross-checks the FAT32 layout constants against src/fat.c fat_mkfs()
     and build/mkdisk.py -- the agent contract says the two sides of the
     layout must be byte-identical and any change must be mirrored, so a
     divergence FAILS THE BUILD here instead of producing a disk whose
     stage1 looks for the wrong LBA,
  4. verifies the fingerprints the kernel's T-32 boot-device probe relies
     on ("CATS1" at MBR offset 3, "CSC2" at stage2 offset 0).

usage:
  python build/mkboot.py            # assemble + all checks
  python build/mkboot.py --check    # checks only (no assembler run)
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)             # kernel_v25/
REPO = os.path.dirname(ROOT)

STAGE1_MAX = 446                         # 0x1BE: partition table starts here
STAGE2_LBA = 9                           # absolute LBA inside the image
STAGE2_SECS = 24                         # reserved-area slots vol 8..31


def _fail(msg):
    print("mkboot: FAIL: %s" % msg)
    sys.exit(1)


def _asm(src, out, base):
    obj = out[:-4] + ".o"
    subprocess.check_call(["gcc", "-m32", "-c", src, "-o", obj])
    subprocess.check_call(["ld", "-m", "elf_i386", "-Ttext", base,
                           "--oformat", "binary", "-o", out, obj])
    return out


def _fatc_constants():
    """Read the authoritative FAT32 layout constants from src/fat.c."""
    path = os.path.join(ROOT, "src", "fat.c")
    text = open(path).read()
    out = {}
    for name in ("PART_START", "RESERVED", "NUM_FATS", "ROOT_CLUS"):
        m = re.search(r"#define\s+%s\s+(\d+)u?" % name, text)
        if not m:
            _fail("src/fat.c: cannot find #define %s" % name)
        out[name] = int(m.group(1))
    m = re.search(r"pe\[4\]\s*=\s*(0x[0-9A-Fa-f]+)", text)
    if not m:
        _fail("src/fat.c: cannot find the partition type assignment")
    out["PART_TYPE"] = int(m.group(1), 16)
    return out


def _mkdisk_constants():
    path = os.path.join(HERE, "mkdisk.py")
    text = open(path).read()
    out = {}
    for name in ("PART_START", "RESERVED", "NUM_FATS", "ROOT_CLUS"):
        m = re.search(r"^%s\s*=\s*(\d+)" % name, text, re.M)
        if not m:
            _fail("mkdisk.py: cannot find %s" % name)
        out[name] = int(m.group(1))
    m = re.search(r"^PART_TYPE\s*=\s*(0x[0-9A-Fa-f]+|\d+)", text, re.M)
    if not m:
        _fail("mkdisk.py: cannot find PART_TYPE")
    out["PART_TYPE"] = int(m.group(1), 0)
    return out


def _stage1_asm_constants():
    path = os.path.join(ROOT, "boot", "stage1.S")
    text = open(path).read()
    out = {}
    for name in ("STAGE2_LBA", "STAGE2_SECS"):
        m = re.search(r"\.set\s+%s,\s*(\d+)" % name, text)
        if not m:
            _fail("stage1.S: cannot find .set %s" % name)
        out[name] = int(m.group(1))
    return out


def check_layout():
    """Every side of the FAT32 layout must agree, byte for byte."""
    fatc = _fatc_constants()
    mkd = _mkdisk_constants()
    s1 = _stage1_asm_constants()

    for k in ("PART_START", "RESERVED", "NUM_FATS", "ROOT_CLUS"):
        if fatc[k] != mkd[k]:
            _fail("constant %s diverges: src/fat.c=%d mkdisk.py=%d "
                  "(mirror the change on both sides and document it)"
                  % (k, fatc[k], mkd[k]))
    if fatc["PART_TYPE"] != mkd["PART_TYPE"] or fatc["PART_TYPE"] != 0x0C:
        _fail("partition type diverges (fat.c=0x%02X mkdisk.py=0x%02X, "
              "expected 0x0C FAT32 LBA)"
              % (fatc["PART_TYPE"], mkd["PART_TYPE"]))

    # stage1 loads stage2 from the first free reserved-sector slot; that
    # slot is *derived* from PART_START + reserved-layout, so assert it.
    want_lba = fatc["PART_START"] + 8          # vol 8 == DBR/FSInfo/backup
    if s1["STAGE2_LBA"] != want_lba:
        _fail("stage1 STAGE2_LBA=%d but PART_START+8=%d"
              % (s1["STAGE2_LBA"], want_lba))
    if s1["STAGE2_SECS"] != STAGE2_SECS:
        _fail("stage1 STAGE2_SECS=%d but mkboot expects %d"
              % (s1["STAGE2_SECS"], STAGE2_SECS))
    last = s1["STAGE2_LBA"] + s1["STAGE2_SECS"] - 1
    if last >= fatc["PART_START"] + fatc["RESERVED"]:
        _fail("stage2 (LBA %d..%d) runs past the reserved area "
              "(ends at LBA %d)" % (s1["STAGE2_LBA"], last,
                                    fatc["PART_START"] + fatc["RESERVED"] - 1))

    print("mkboot: layout ok (PART_START=%d RESERVED=%d NUM_FATS=%d "
          "ROOT_CLUS=%d type=0x%02X, stage2 LBA %d..%d)"
          % (fatc["PART_START"], fatc["RESERVED"], fatc["NUM_FATS"],
             fatc["ROOT_CLUS"], fatc["PART_TYPE"],
             s1["STAGE2_LBA"], last))
    return True


def check_blobs(stage1, stage2):
    d1 = open(stage1, "rb").read()
    if len(d1) > STAGE1_MAX:
        _fail("stage1 is %d bytes, limit is %d (partition table at 0x1BE)"
              % (len(d1), STAGE1_MAX))
    if d1[3:8] != b"CATS1":
        _fail("stage1 fingerprint 'CATS1' is not at offset 3 (got %r)"
              % d1[3:8])
    d2 = open(stage2, "rb").read()
    if len(d2) > STAGE2_SECS * 512:
        _fail("stage2 is %d bytes, reserved area holds %d"
              % (len(d2), STAGE2_SECS * 512))
    if d2[0:4] != b"CSC2":
        _fail("stage2 magic 'CSC2' missing at offset 0 (got %r)" % d2[0:4])
    print("mkboot: blobs ok (stage1=%d/%d B, stage2=%d/%d B)"
          % (len(d1), STAGE1_MAX, len(d2), STAGE2_SECS * 512))
    return True


def main():
    check_only = "--check" in sys.argv
    s1 = os.path.join(HERE, "stage1.bin")
    s2 = os.path.join(HERE, "stage2.bin")
    if not check_only:
        _asm(os.path.join(ROOT, "boot", "stage1.S"), s1, "0x7c00")
        _asm(os.path.join(ROOT, "boot", "stage2.S"), s2, "0x8000")
    for p in (s1, s2):
        if not os.path.exists(p):
            _fail("missing %s (run without --check)" % p)
    check_blobs(s1, s2)
    check_layout()
    return 0


if __name__ == "__main__":
    sys.exit(main())
