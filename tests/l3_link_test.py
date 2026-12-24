#!/usr/bin/env python3
"""l3_link_test.py -- M4-3 host verification for the L3 multi-module linker.

Pure-host (no QEMU):
  1. gcc-compiles tools/l3/as386.c, tools/l3/ldce.c, tools/l3/packce.c;
  2. assembles the two-module hello sample into .o32 objects and links them;
  3. asserts the flat image bytes against hand-computed encodings, checks the
     symbol map offsets, packs a CE01 image and validates its header;
  4. exercises the rejection paths (undefined symbol, duplicate global);
  5. checks BSS accounting and an abs32 relocation into a BSS symbol.

Usage: python3 tests/l3_link_test.py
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
    tmp = tempfile.mkdtemp(prefix="l3link_")
    as386 = os.path.join(tmp, "as386")
    ldce = os.path.join(tmp, "ldce")
    packce = os.path.join(tmp, "packce")

    r = run(["gcc", "-O2", "-std=c99", "-o", as386, os.path.join(L3, "as386.c")])
    check("gcc as386", r.returncode == 0, r.stderr)
    r = run(["gcc", "-O2", "-std=c99", "-o", ldce, os.path.join(L3, "ldce.c")])
    check("gcc ldce", r.returncode == 0, r.stderr)
    r = run(["gcc", "-O2", "-std=c99", "-o", packce, os.path.join(L3, "packce.c")])
    check("gcc packce", r.returncode == 0, r.stderr)
    if FAIL:
        return 1

    def asm_obj(src, name):
        o = os.path.join(tmp, name + ".o32")
        if os.path.isabs(src):
            srcpath = src
        else:
            srcpath = os.path.join(L3, "samples", src)
        r = run([as386, srcpath, "--obj", o])
        if r.returncode != 0:
            raise AssertionError("as386 failed: " + r.stderr)
        return o

    main_obj = asm_obj("hello_main.s", "main")
    lib_obj = asm_obj("hello_lib.s", "lib")

    linked = os.path.join(tmp, "linked.bin")
    mapf = os.path.join(tmp, "linked.map")
    bssf = os.path.join(tmp, "bss.txt")
    r = run([ldce, linked, "--base", "0x2000000", "--map", mapf,
             "--bss", bssf, main_obj, lib_obj])
    check("link two modules", r.returncode == 0, r.stderr + r.stdout)
    if FAIL:
        return 1

    blob = open(linked, "rb").read()
    check("image size 56", len(blob) == 56, "got %d" % len(blob))

    # ---- hand-computed byte expectations --------------------------------
    # main module (base 0):
    #   0: 8B 1D <abs32 api_slot>      mov ebx,[api_slot]
    #   6: E8 <rel32 -> libfunc 16>    call libfunc
    #   b: 33 C0                       xor eax,eax
    #   d: C3                           ret
    check("mov ebx,[api_slot] opcode", blob[0] == 0x8B and blob[1] == 0x1D,
          blob[:2].hex())
    api_abs = struct.unpack("<I", blob[2:6])[0]
    check("abs32 api_slot = 0x2000034", api_abs == 0x2000034, hex(api_abs))
    check("call opcode", blob[6] == 0xE8, hex(blob[6]))
    rel = struct.unpack("<i", blob[7:11])[0]
    check("call rel32 = 5 (target 16)", rel == 5, "rel=%d" % rel)
    check("xor eax,eax", blob[11] == 0x33 and blob[12] == 0xC0,
          blob[11:13].hex())
    check("main ret", blob[13] == 0xC3, hex(blob[13]))

    # lib module (base 16):
    #  10: 68 <abs32 hello_str>   push hello_str
    #  15: FF 13                  call [ebx]
    #  17: 81 C4 04 00 00 00      add esp,4
    #  1d: C3                     ret
    check("push opcode", blob[16] == 0x68, hex(blob[16]))
    str_abs = struct.unpack("<I", blob[17:21])[0]
    check("abs32 hello_str = 0x200001e", str_abs == 0x200001e, hex(str_abs))
    check("call [ebx]", blob[21] == 0xFF and blob[22] == 0x13,
          blob[21:23].hex())
    check("add esp,4", blob[23:29] == bytes([0x81, 0xC4, 4, 0, 0, 0]),
          blob[23:29].hex())
    check("lib ret", blob[29] == 0xC3, hex(blob[29]))

    msg = b"multi-module link OK"
    check("string payload", blob[30:30 + len(msg)] == msg,
          blob[30:30 + len(msg)].hex())
    check("string NUL", blob[30 + len(msg) + 1] == 0)

    # ---- symbol map -----------------------------------------------------
    syms = {}
    for line in open(mapf):
        parts = line.split()
        if len(parts) >= 2:
            syms[parts[0]] = (int(parts[1]), int(parts[2]) if len(parts) > 2 else 0)
    check("map entry @0", syms.get("entry", (-1,))[0] == 0, str(syms))
    check("map libfunc @16", syms.get("libfunc", (-1,))[0] == 16, str(syms))
    check("map hello_str @30", syms.get("hello_str", (-1,))[0] == 30, str(syms))
    check("map api_slot @52", syms.get("api_slot", (-1,))[0] == 52, str(syms))

    bss = int(open(bssf).read().strip())
    check("bss total 0", bss == 0, "bss=%d" % bss)

    # ---- pack a CE01 image and validate the header ---------------------
    ce = os.path.join(tmp, "hello.ce")
    r = run([packce, linked, ce, "0", "52"])
    check("pack linked image", r.returncode == 0, r.stderr)
    blobce = open(ce, "rb").read()
    check("header 20B + image", len(blobce) == 20 + len(blob), str(len(blobce)))
    check("magic CE01", blobce[:4] == b"CE01")
    entry, bss_h, api_off, img_size = struct.unpack("<IIII", blobce[4:20])
    check("ce entry=0", entry == 0)
    check("ce bss=0", bss_h == 0)
    check("ce api_off=52", api_off == 52, "got %d" % api_off)
    check("ce image_size=56", img_size == 56, "got %d" % img_size)
    check("ce payload follows", blobce[20:] == blob)

    # ---- rejection: undefined symbol ------------------------------------
    undef_s = os.path.join(tmp, "undef.s")
    with open(undef_s, "w") as f:
        f.write("entry:\n    call nosuchfunc\n    ret\n")
    undef_o = os.path.join(tmp, "undef.o32")
    r = run([as386, undef_s, "--obj", undef_o])
    check("asm undef module", r.returncode == 0, r.stderr)
    r = run([ldce, os.path.join(tmp, "u.bin"), undef_o])
    check("reject undefined symbol", r.returncode != 0 and
          "undefined symbol" in (r.stderr + r.stdout),
          "rc=%d" % r.returncode)

    # ---- rejection: duplicate global ------------------------------------
    d1 = os.path.join(tmp, "d1.s")
    d2 = os.path.join(tmp, "d2.s")
    with open(d1, "w") as f:
        f.write("global foo\nfoo:\n    ret\n")
    with open(d2, "w") as f:
        f.write("global foo\nfoo:\n    ret\n")
    d1o, d2o = os.path.join(tmp, "d1.o32"), os.path.join(tmp, "d2.o32")
    run([as386, d1, "--obj", d1o])
    run([as386, d2, "--obj", d2o])
    r = run([ldce, os.path.join(tmp, "d.bin"), d1o, d2o])
    check("reject duplicate global", r.returncode != 0 and
          "duplicate global" in (r.stderr + r.stdout),
          "rc=%d" % r.returncode)

    # ---- BSS accounting + abs32 into a BSS symbol -----------------------
    bss_s = os.path.join(tmp, "bssmod.s")
    with open(bss_s, "w") as f:
        f.write("global counter\nuse:\n    mov eax, [counter]\n    ret\n"
                "counter: resb 4\n")
    bss_o = os.path.join(tmp, "bssmod.o32")
    r = run([as386, bss_s, "--obj", bss_o])
    check("asm bss module", r.returncode == 0, r.stderr)
    bss_bin = os.path.join(tmp, "bssmod.bin")
    bss_map = os.path.join(tmp, "bssmod.map")
    bss_txt = os.path.join(tmp, "bssmod.bss")
    r = run([ldce, bss_bin, "--base", "0x2000000", "--map", bss_map,
             "--bss", bss_txt, bss_o])
    check("link bss module", r.returncode == 0, r.stderr + r.stdout)
    bblob = open(bss_bin, "rb").read()
    bss_total = int(open(bss_txt).read().strip())
    check("bss total 4", bss_total == 4, "bss=%d" % bss_total)
    # counter is the only BSS symbol at bss offset 0; its abs32 target must
    # be base + image_total + bss_off.  bssmod code = mov 6 + ret 1 = 7,
    # rounded to an 8-byte blob.
    img_total = len(bblob)
    expect = 0x2000000 + img_total + 0
    got = struct.unpack("<I", bblob[2:6])[0]
    check("abs32 bss symbol = base+image+0", got == expect,
          "got 0x%x want 0x%x" % (got, expect))
    check("bss module blob 8 bytes", img_total == 8, "got %d" % img_total)

    print("\n== L3 link test: %d PASS, %d FAIL ==" % (PASS, FAIL))
    return 1 if FAIL else 0


if __name__ == "__main__":
    sys.exit(main())
