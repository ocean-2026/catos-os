#!/usr/bin/env python3
"""l3_as_coverage_test.py -- cc/as.c instruction-encoding parity vs host as386.

For every assembler-supported instruction form, the same .s snippet is assembled
twice:
  * host gcc-built tools/l3/as386.c  -> reference flat image;
  * cc-built tools/l3/cc/as.ce       -> assembled under tests/ce_sim.py.

The two images must be byte-identical.  A per-case table is printed; a missing
or diverging encoding shows up as FAIL.  Instructions the host as386 itself
does not encode (inc/dec/test/imul reg,imm/...) are listed in the gap doc,
not exercised here.

Usage: python3 tests/l3_as_coverage_test.py
Exit 0 = every case byte-identical; non-zero = first/any divergence.
"""
import hashlib
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
L3 = os.path.join(ROOT, "tools", "l3")
EXTAPP = os.path.join(ROOT, "kernel_v25", "extapp")
INC = os.path.join(ROOT, "kernel_v25", "include")
CE_SIM = os.path.join(HERE, "ce_sim.py")

PASS = 0
FAIL = 0
ROWS = []


def check(name, cond, detail=""):
    global PASS, FAIL
    if cond:
        PASS += 1
        ROWS.append((name, "PASS", ""))
        print("  PASS %-34s" % name)
    else:
        FAIL += 1
        ROWS.append((name, "FAIL", detail))
        print("  FAIL %-34s %s" % (name, detail))


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def sha(b):
    return hashlib.sha256(b).hexdigest()[:16]


def ce_sim(prog, args, files, dump_dir):
    cmd = [sys.executable, CE_SIM, prog] + args
    for host, name in files:
        cmd += ["--file", host, name]
    cmd += ["--dump-dir", dump_dir]
    r = run(cmd, cwd=ROOT)
    dumped = {}
    if os.path.isdir(dump_dir):
        for fn in os.listdir(dump_dir):
            with open(os.path.join(dump_dir, fn), "rb") as f:
                dumped[fn] = f.read()
    return r.returncode, r.stdout + r.stderr, dumped


def main():
    tmp = tempfile.mkdtemp(prefix="l3ascov_")
    build = os.path.join(tmp, "build")
    os.makedirs(build)

    # 1. host bootstrap cc + cc-built assembler ----------------------------
    cc_host = os.path.join(build, "cc_host")
    r = run(["gcc", "-DCC_HOST", "-I", EXTAPP, "-I", INC,
             os.path.join(HERE, "host_shim.c"), os.path.join(EXTAPP, "cc.c"),
             "-Wl,--allow-multiple-definition", "-o", cc_host])
    check("build host cc_host", r.returncode == 0, r.stderr)
    if FAIL:
        return 1

    cc_as = os.path.join(build, "as.ce")
    r = run([cc_host, os.path.join(L3, "cc", "as.c"), cc_as])
    check("cc compile as.c", r.returncode == 0, r.stderr + r.stdout)
    if FAIL:
        return 1

    as_gcc = os.path.join(build, "as386")
    r = run(["gcc", "-O2", "-std=c99", "-o", as_gcc, os.path.join(L3, "as386.c")])
    check("gcc as386", r.returncode == 0, r.stderr)
    if FAIL:
        return 1

    # 2. coverage snippets (host-supported forms only) ---------------------
    cases = [
        ("mov r,r",            "    mov eax, ebx\n"),
        ("mov r,imm",          "    mov eax, 123456\n"),
        ("mov r,[r]",          "    mov eax, [ebx]\n"),
        ("mov [r],r",          "    mov [ebx], eax\n"),
        ("lea r,[r]",          "    lea eax, [ebx]\n"),
        ("push r",             "    push ebx\n"),
        ("pop r",              "    pop ebx\n"),
        ("add r,r",            "    add eax, ebx\n"),
        ("sub r,r",            "    sub eax, ebx\n"),
        ("and r,r",            "    and eax, ebx\n"),
        ("or r,r",             "    or eax, ebx\n"),
        ("xor r,r",            "    xor eax, eax\n"),
        ("cmp r,r",            "    cmp eax, ebx\n"),
        ("imul r,r",           "    imul eax, ebx\n"),
        ("neg r",              "    neg eax\n"),
        ("not r",              "    not eax\n"),
        ("add r,imm",          "    add esp, 4\n"),
        ("sub r,imm",          "    sub eax, 16\n"),
        ("and r,imm",          "    and eax, 255\n"),
        ("or r,imm",           "    or eax, 4\n"),
        ("xor r,imm",          "    xor eax, 0x10\n"),
        ("cmp r,imm",          "    cmp eax, 100\n"),
        ("push imm32",         "    push 42\n"),
        ("ret",                "    ret\n"),
        ("db bytes/string",    '    db 1, 2, 0x0a, "AB", 0\n'),
        ("dw imm",             "    dw 0x1234, 100\n"),
        ("dd imm",             "    dd 0x20000000\n"),
        ("jmp rel32",          "    jmp l1\nl1: ret\n"),
        ("call rel32",         "    call l2\nl2: ret\n"),
        ("je rel32",           "    je l1\nl1: ret\n"),
        ("jne rel32",          "    jne l1\nl1: ret\n"),
        ("jb rel32",           "    jb l1\nl1: ret\n"),
        ("ja rel32",           "    ja l1\nl1: ret\n"),
        ("jbe rel32",          "    jbe l1\nl1: ret\n"),
        ("jae rel32",          "    jae l1\nl1: ret\n"),
        ("jl rel32",           "    jl l1\nl1: ret\n"),
        ("jg rel32",           "    jg l1\nl1: ret\n"),
        ("jle rel32",          "    jle l1\nl1: ret\n"),
        ("jge rel32",          "    jge l1\nl1: ret\n"),
        ("js rel32",           "    js l1\nl1: ret\n"),
        ("jns rel32",          "    jns l1\nl1: ret\n"),
        ("mov r,[r+disp8]",    "    mov eax, [ebx+4]\n"),
        ("lea r,[r+disp8]",    "    lea eax, [ebx+8]\n"),
        ("call [r]",           "    call [ebx]\n"),
        ("jmp [r]",            "    jmp [ebx]\n"),
        ("mov r,[abs label]",  "    mov eax, [api_slot]\napi_slot: dd 0\n"),
        ("push label",         "    push msg\nmsg: db 0\n"),
    ]

    for name, src in cases:
        s_in = os.path.join(tmp, "in.s")
        with open(s_in, "w") as f:
            f.write(src)

        ref = os.path.join(build, "ref.bin")
        r = run([as_gcc, s_in, ref, "--base", "0"])
        if r.returncode != 0:
            check(name, False, "host as386 failed: " + r.stderr)
            continue
        ref_img = open(ref, "rb").read()

        d = os.path.join(tmp, "dump_" + str(PASS + FAIL))
        os.makedirs(d, exist_ok=True)
        rc, out, dumped = ce_sim(cc_as, ["IN.S", "OUT.BIN", "--base", "0"],
                                 [(s_in, "IN.S")], d)
        cc_img = dumped.get("OUT.BIN")
        if cc_img is None:
            check(name, False, "cc image missing rc=%s %s" % (rc, out.strip()))
            continue
        check(name, cc_img == ref_img,
              "cc=%s ref=%s" % (sha(cc_img), sha(ref_img)))

    print("\n== L3 as coverage: %d PASS, %d FAIL ==" % (PASS, FAIL))
    return 1 if FAIL else 0


if __name__ == "__main__":
    sys.exit(main())
