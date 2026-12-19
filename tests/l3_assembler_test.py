#!/usr/bin/env python3
"""l3_assembler_test.py -- M4-1 host verification for the L3 assembler + packager.

Pure-host (no QEMU):
  1. gcc-compiles tools/l3/as386.c and tools/l3/packce.c on the host;
  2. assembles a set of §2.1 subset snippets and asserts the emitted machine
     bytes against known-good encodings (Intel SDM / objdump cross-check);
  3. packs the l3hello sample and asserts the 20-byte CE01 header layout.

Usage: python3 tests/l3_assembler_test.py
Exit 0 = all assertions PASS; non-zero = first failure.
"""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
L3 = os.path.join(ROOT, "tools", "l3")

PASS = 0
FAIL = 0


def check(name, cond, detail=""):
    global PASS, FAIL
    if cond:
        PASS += 1
        print("  PASS %-40s" % name)
    else:
        FAIL += 1
        print("  FAIL %-40s %s" % (name, detail))


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def main():
    tmp = tempfile.mkdtemp(prefix="l3test_")
    as386 = os.path.join(tmp, "as386")
    packce = os.path.join(tmp, "packce")

    r = run(["gcc", "-O2", "-std=c99", "-o", as386,
             os.path.join(L3, "as386.c")])
    check("gcc as386", r.returncode == 0, r.stderr)
    r = run(["gcc", "-O2", "-std=c99", "-o", packce,
             os.path.join(L3, "packce.c")])
    check("gcc packce", r.returncode == 0, r.stderr)
    if FAIL:
        return 1

    def assemble(src):
        s = os.path.join(tmp, "in.s")
        b = os.path.join(tmp, "in.bin")
        with open(s, "w") as f:
            f.write(src)
        r = run([as386, s, b, "--base", "0"])
        if r.returncode != 0:
            raise AssertionError("as386 failed: " + r.stderr)
        return open(b, "rb").read()

    # ---- one/two-byte register forms -----------------------------------
    cases = [
        ("mov eax, ebx",            b"\x8b\xc3"),
        ("mov eax, 123456",         b"\xb8\x40\xe2\x01\x00"),
        ("mov eax, [ebx]",          b"\x8b\x03"),
        ("mov [ebx], eax",          b"\x89\x03"),
        ("lea eax, [ebx]",          b"\x8d\x03"),
        ("push ebx",                b"\x53"),
        ("pop ebx",                 b"\x5b"),
        ("add eax, ebx",            b"\x03\xc3"),
        ("sub eax, ebx",            b"\x2b\xc3"),
        ("imul eax, ebx",           b"\x0f\xaf\xc3"),
        ("and eax, ebx",            b"\x23\xc3"),
        ("or eax, ebx",             b"\x0b\xc3"),
        ("xor eax, eax",            b"\x33\xc0"),
        ("cmp eax, ebx",            b"\x3b\xc3"),
        ("neg eax",                 b"\xf7\xd8"),
        ("not eax",                 b"\xf7\xd0"),
        ("add esp, 4",              b"\x81\xc4\x04\x00\x00\x00"),
    ]
    for src, expect in cases:
        data = assemble("    " + src + "\n")
        check(src, data == expect,
              "got %s want %s" % (data.hex(), expect.hex()))

    # ---- data definitions ------------------------------------------------
    data = assemble('    db 1, 2, 0x0a, "AB", 0\n')
    check("db bytes/string", data == b"\x01\x02\x0a\x41\x42\x00", data.hex())

    data = assemble('    dw 0x1234, 100\n')
    check("dw little-endian", data == struct.pack("<HH", 0x1234, 100), data.hex())

    data = assemble('    dd 0x20000000\n')
    check("dd little-endian", data == struct.pack("<I", 0x20000000), data.hex())

    # ---- control-flow relocations ---------------------------------------
    src = """\
    jmp l1
l1: call l2
l2: je l1
    ret
"""
    data = assemble(src)
    # jmp rel32 = E9 + 0 ; call rel32 = E8 + 0 ; je rel32 = 0F 84 + -11
    check("jmp rel32", data[0] == 0xE9 and data[1:5] == b"\x00" * 4, data.hex())
    check("call rel32", data[5] == 0xE8 and data[6:10] == b"\x00" * 4, data.hex())
    check("je rel32", data[10] == 0x0F and data[11] == 0x84 and
          struct.unpack("<i", data[12:16])[0] == -11, data.hex())
    check("ret", data[16] == 0xC3, data.hex())

    # ---- absolute label reference ---------------------------------------
    src = """\
    mov eax, [api_slot]
api_slot: dd 0
"""
    data = assemble(src)
    # 8B 05 <disp32> ; api_slot offset = 6
    check("mov eax,[abs]", data[0] == 0x8B and data[1] == 0x05, data.hex())
    check("abs disp32 = base+6",
          struct.unpack("<I", data[2:6])[0] == 6, data.hex())

    # ---- packer: CE01 header on the real sample -------------------------
    sample_bin = os.path.join(tmp, "sample.bin")
    sample_sym = os.path.join(tmp, "sample.sym")
    r = run([as386, os.path.join(L3, "samples", "l3hello.s"), sample_bin,
             "--base", "0x2000000", "--sym", sample_sym])
    check("assemble sample", r.returncode == 0, r.stderr)

    api = None
    for line in open(sample_sym):
        if line.startswith("api_slot "):
            api = int(line.split()[1])
    check("api_slot sym", api is not None)

    sample_ce = os.path.join(tmp, "l3hello.ce")
    r = run([packce, sample_bin, sample_ce, "0", str(api)])
    check("pack sample", r.returncode == 0, r.stderr)

    blob = open(sample_ce, "rb").read()
    img = open(sample_bin, "rb").read()
    check("header 20B + image", len(blob) == 20 + len(img), str(len(blob)))
    check("magic CE01", blob[:4] == b"CE01", blob[:4].hex())
    entry, bss, api_off, img_size = struct.unpack("<IIII", blob[4:20])
    check("entry=0", entry == 0)
    check("bss=0", bss == 0)
    check("api_off matches", api_off == api, "got %d" % api_off)
    check("image_size", img_size == len(img))
    check("image payload follows", blob[20:] == img)
    check("limits: image <= 256KiB", len(img) <= 0x40000)

    # packer rejection paths: bad api offset
    bad = os.path.join(tmp, "bad.ce")
    r = run([packce, sample_bin, bad, "0", str(len(img) + 1)])
    check("reject api+4>img", r.returncode != 0, "expected failure")

    print("\n== L3 host test: %d PASS, %d FAIL ==" % (PASS, FAIL))
    return 1 if FAIL else 0


if __name__ == "__main__":
    sys.exit(main())
