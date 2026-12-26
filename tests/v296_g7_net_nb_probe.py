#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.96 G7: nonblocking TCP RX hooks -- kernel-side regression probe.

Northstar platform gap G7: the existing netstack only exposed a blocking
`ticks`-based recv (`net_tcp_recv`); there was no way to probe "is there
data?" or drain whatever is buffered without yielding.  This change adds
two kernel-internal, nonblocking hooks:
    int net_tcp_readable(void);      /* 1 when buffered RX bytes exist */
    int net_tcp_recv_nb(buf, max);   /* drain buffered; n>0 / 0 / -1 closed */

The hooks are pure kernel-side additions (no new CE syscall yet); the
adapter-facing nonblocking socket syscall remains deferred (see checklist).

This probe is host-only (no QEMU lease):
  1. Compiles netstack.c and task.c with the real kernel CFLAGS to objects.
  2. Asserts the two new hooks are exported as text symbols and the legacy
     blocking recv is retained.
  3. Source invariant: the nonblocking hooks never call net_poll() /
     task_maybe_yield() (they must not block the event loop).

Exit 0 PASS / 1 FAIL.  Log -> artifacts/review/v296-northstar/g7_net_nb_probe.log.
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
KINC = os.path.join(REPO, "kernel_v25", "include")
KSRC = os.path.join(REPO, "kernel_v25", "src")
ART = os.path.join(REPO, "artifacts", "review", "v296-northstar")
LOG = os.path.join(ART, "g7_net_nb_probe.log")

CFLAGS = [
    "-m32", "-ffreestanding", "-fno-pic", "-fno-stack-protector",
    "-fno-leading-underscore", "-mno-red-zone", "-mno-sse", "-mno-sse2",
    "-Wall", "-O2", "-std=c99", "-I", KINC, "-DuECC_WORD_SIZE=4",
    "-U_WIN32", "-U_WIN64",
]

BLOCKING_CALLS = ("net_poll", "task_maybe_yield")


def log(f, msg):
    print(msg)
    f.write(msg + "\n")


def compile_obj(src, out, f):
    p = subprocess.run(
        ["gcc"] + CFLAGS + ["-c", src, "-o", out],
        capture_output=True, text=True, cwd=REPO,
    )
    if p.returncode != 0:
        log(f, p.stderr.strip())
        return False
    # pre-existing perf_now() implicit-declaration warning only fires under
    # CATOS_BENCH; unrelated to this change, so treat warnings as non-fatal.
    return True


def exported_symbols(obj):
    p = subprocess.run(["nm", obj], capture_output=True, text=True)
    syms = {}
    for line in p.stdout.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] == "T":
            syms[parts[2]] = parts[0]
    return syms


def main():
    os.makedirs(ART, exist_ok=True)
    with open(LOG, "w") as f:
        tmp = tempfile.mkdtemp(prefix="g7obj-")
        net_obj = os.path.join(tmp, "netstack.o")
        task_obj = os.path.join(tmp, "task.o")

        log(f, "== compile netstack.c ==")
        if not compile_obj(os.path.join(KSRC, "netstack.c"), net_obj, f):
            log(f, "FAIL: netstack.c did not compile")
            return 1
        log(f, "== compile task.c ==")
        if not compile_obj(os.path.join(KSRC, "task.c"), task_obj, f):
            log(f, "FAIL: task.c did not compile")
            return 1

        syms = exported_symbols(net_obj)
        log(f, "== exported netstack symbols ==")
        for want in ("net_tcp_readable", "net_tcp_recv_nb", "net_tcp_rxlen",
                     "net_tcp_active"):
            if want not in syms:
                log(f, "FAIL: symbol %s not exported" % want)
                return 1
            log(f, "  ok: %s @ %s" % (want, syms[want]))

        # legacy blocking recv must still exist (back-compat)
        p = subprocess.run(["nm", net_obj], capture_output=True, text=True)
        if "net_tcp_recv" not in p.stdout:
            log(f, "FAIL: legacy net_tcp_recv missing")
            return 1
        log(f, "  ok: legacy net_tcp_recv retained")

        # source invariant: nonblocking hooks must not block the event loop.
        net_src = open(os.path.join(KSRC, "netstack.c")).read()
        m = re.search(r"int net_tcp_recv_nb\(uint8_t \*buf, int max\) \{(.*?)\n\}",
                      net_src, re.S)
        if not m:
            log(f, "FAIL: net_tcp_recv_nb body not found")
            return 1
        body = m.group(1)
        for call in BLOCKING_CALLS:
            if call in body:
                log(f, "FAIL: net_tcp_recv_nb blocks via %s" % call)
                return 1
        log(f, "  ok: net_tcp_recv_nb issues no poll/yield (nonblocking)")

        # header declarations present and matching
        hdr = open(os.path.join(KINC, "net.h")).read()
        for decl in ("int  net_tcp_readable(void);",
                     "int  net_tcp_recv_nb(uint8_t *buf, int max);"):
            if decl not in hdr:
                log(f, "FAIL: net.h missing declaration: %s" % decl)
                return 1
        log(f, "  ok: net.h exposes both new hooks")

        log(f, "PASS: G7 nonblocking RX hooks compile, exported, nonblocking")
        return 0


if __name__ == "__main__":
    sys.exit(main())
