#!/usr/bin/env python3
"""l3_selfhost_test.py -- M4-4 host/ce_sim verification of the L3 self-host toolchain.

Closes the self-host loop on the host (no QEMU):
  1. build the host bootstrap cc from kernel_v25/extapp/cc.c (cc_host);
  2. cc_host compiles tools/l3/cc/as.c and tools/l3/cc/packce.c to .ce images;
  3. a gcc-built as386 + packce produce the reference l3hello image/CE;
  4. the cc-built as.ce assembles the same .s under tests/ce_sim.py and its
     raw image is compared byte-for-byte with the gcc image;
  5. the cc-built packce.ce wraps that image and the resulting CE is compared
     byte-for-byte with the gcc-chain CE;
  6. that CE is run under ce_sim.py and the three banner lines + rc=0 are
     asserted.

The .o32 multi-module linker (tools/l3/ldce.c) is a host-only tool this round;
its self-host port is deferred (see docs/developer/93-设计规格/kernel/
L3自宿主-cc缺口清单-2026-12-24.md).

Usage: python3 tests/l3_selfhost_test.py
Exit 0 = all assertions PASS; non-zero = first failure.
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


def check(name, cond, detail=""):
    global PASS, FAIL
    if cond:
        PASS += 1
        print("  PASS %-42s" % name)
    else:
        FAIL += 1
        print("  FAIL %-42s %s" % (name, detail))


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def sha(b):
    return hashlib.sha256(b).hexdigest()


def ce_sim(prog, args, files, dump_dir):
    """Run one CE image under ce_sim.py; return (rc, stdout, dumped files dict)."""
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
    tmp = tempfile.mkdtemp(prefix="l3selfhost_")
    build = os.path.join(tmp, "build")
    os.makedirs(build)

    # 1. host bootstrap cc -------------------------------------------------
    cc_host = os.path.join(build, "cc_host")
    r = run(["gcc", "-DCC_HOST", "-I", EXTAPP, "-I", INC,
             os.path.join(HERE, "host_shim.c"), os.path.join(EXTAPP, "cc.c"),
             "-Wl,--allow-multiple-definition", "-o", cc_host])
    check("build host cc_host", r.returncode == 0, r.stderr)
    if FAIL:
        return 1

    # 2. cc compiles the subset as.ce / packce.ce --------------------------
    cc_as = os.path.join(build, "as.ce")
    cc_pack = os.path.join(build, "packce.ce")
    r = run([cc_host, os.path.join(L3, "cc", "as.c"), cc_as])
    check("cc compile as.c", r.returncode == 0, r.stderr + r.stdout)
    r = run([cc_host, os.path.join(L3, "cc", "packce.c"), cc_pack])
    check("cc compile packce.c", r.returncode == 0, r.stderr + r.stdout)
    if FAIL:
        return 1
    check("as.ce produced", os.path.exists(cc_as))
    check("packce.ce produced", os.path.exists(cc_pack))

    # 3. gcc reference chain ------------------------------------------------
    as_gcc = os.path.join(build, "as386_gcc")
    pack_gcc = os.path.join(build, "packce_gcc")
    run(["gcc", "-O2", "-std=c99", "-o", as_gcc, os.path.join(L3, "as386.c")])
    run(["gcc", "-O2", "-std=c99", "-o", pack_gcc, os.path.join(L3, "packce.c")])

    gcc_bin = os.path.join(build, "hello_gcc.bin")
    gcc_sym = os.path.join(build, "hello.sym")
    r = run([as_gcc, os.path.join(L3, "samples", "l3hello.s"), gcc_bin,
             "--base", "0x2000000", "--sym", gcc_sym])
    check("gcc assemble l3hello.s", r.returncode == 0, r.stderr)

    api = None
    for line in open(gcc_sym):
        parts = line.split()
        if parts and parts[0] == "api_slot":
            api = parts[1]
    check("api_slot resolved", api is not None)

    gcc_ce = os.path.join(build, "hello_gcc.ce")
    r = run([pack_gcc, gcc_bin, gcc_ce, "0", api])
    check("gcc pack reference CE", r.returncode == 0, r.stderr)

    gcc_img = open(gcc_bin, "rb").read()
    gcc_ce_img = open(gcc_ce, "rb").read()

    # 4. cc-built as.ce assembles under ce_sim -----------------------------
    d1 = os.path.join(tmp, "dump1")
    os.makedirs(d1)
    rc, out, dumped = ce_sim(
        cc_as, ["IN.S", "OUT.BIN"],
        [(os.path.join(L3, "samples", "l3hello.s"), "IN.S")], d1)
    check("cc as.ce runs under sim", rc == 0, out)
    cc_img = dumped.get("OUT.BIN")
    check("cc image dumped", cc_img is not None)
    if cc_img is not None:
        check("cc image byte-identical to gcc", cc_img == gcc_img,
              "sha %s vs %s" % (sha(cc_img), sha(gcc_img)))

    # 5. cc-built packce.ce wraps the cc image -----------------------------
    d2 = os.path.join(tmp, "dump2")
    os.makedirs(d2)
    rc, out, dumped = ce_sim(
        cc_pack, ["OUT.BIN", "FINAL.CE", "0", api],
        [(os.path.join(d1, "OUT.BIN"), "OUT.BIN")], d2)
    check("cc packce.ce runs under sim", rc == 0, out)
    cc_final = dumped.get("FINAL.CE")
    check("cc final CE dumped", cc_final is not None)
    if cc_final is not None:
        check("cc CE byte-identical to gcc chain", cc_final == gcc_ce_img,
              "sha %s vs %s" % (sha(cc_final), sha(gcc_ce_img)))

    # 6. run the produced CE, assert banner + exit code -------------------
    if cc_final is not None:
        d3 = os.path.join(tmp, "dump3")
        os.makedirs(d3)
        rc, out, _ = ce_sim(
            os.path.join(d2, "FINAL.CE"), [], [], d3)
        check("final CE rc=0", rc == 0, out)
        check("banner line 1", "L3 bootstrap prototype OK" in out, out)
        check("banner line 2", "as386 + packce produced this CE01" in out, out)
        check("banner line 3", "loaded by CatOS task_spawn_ce" in out, out)

    print("\n== L3 self-host test: %d PASS, %d FAIL ==" % (PASS, FAIL))
    return 1 if FAIL else 0


if __name__ == "__main__":
    sys.exit(main())
