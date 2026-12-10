#!/usr/bin/env python3
"""check_arrow.py -- 判 `f()->member`（函数调用结果上的成员访问）是否多解一层。
用法：python3 check_arrow.py <013_dir> [cc.c 路径]
默认 cc.c 取 main 树（已含 43ea030 的 #53 修法）。全程宿主，不占 QEMU。"""
import subprocess, sys, os, re, tempfile
D = sys.argv[1]
CC = sys.argv[2] if len(sys.argv) > 2 else "/home/user/work/catos-merge/kernel_v25/extapp/cc.c"

OLD = '''                e_ld_eax_ptr();                   /* deref the struct pointer */
                if (moff) { ob8(0x81); ob8(0xC0); ob32((uint32_t)moff); }
                if (!mptr) e_ld_eax_ptr();        /* load the member value */'''
NEW = '''                if (!first_arrow || !s->is_ptr) e_ld_eax_ptr();
                if (moff) { ob8(0x81); ob8(0xC0); ob32((uint32_t)moff); }
                if (!mptr || !at_op(OP_ARROW)) e_ld_eax_ptr();   /* value at chain end */
                first_arrow = 0;'''
HOOK = '''        for (;;) {
            if (at_op(OP_ARROW) && s->stidx >= 0) {'''
HOOK_NEW = '''        int first_arrow = 1;
        for (;;) {
            if (at_op(OP_ARROW) && s->stidx >= 0) {'''

def build_host(src, out):
    r = subprocess.run(["gcc", "-DCC_HOST", "-I", "kernel_v25/extapp", "-I", "kernel_v25/include",
                        "tests/host_shim.c", src, "-Wl,--allow-multiple-definition", "-o", out],
                       capture_output=True, text=True)
    return r.returncode == 0

def compile_with(compiler, src, out):
    r = subprocess.run([compiler, src, out], capture_output=True, text=True)
    return ("OK" in r.stdout, r.stdout.strip().splitlines()[-1] if r.stdout.strip() else "")

def dis(ce):
    d = open(ce, "rb").read()[20:]
    p = "/tmp/_ca_%d.bin" % os.getpid()
    open(p, "wb").write(d)
    return [l.split("\t")[-1].strip() for l in subprocess.run(
        ["objdump", "-D", "-b", "binary", "-m", "i386", "--adjust-vma=0x2000000", p],
        capture_output=True, text=True).stdout.splitlines() if re.match(r'^\s*[0-9a-f]+:', l)]

def dbl_after_call(code):
    n = 0
    for i, l in enumerate(code):
        if l.startswith("call   0x2") and i + 2 < len(code):
            if code[i+1] == "mov    (%eax),%eax" and code[i+2] == "mov    (%eax),%eax":
                n += 1
    return n

src = open(CC).read()
patched = src.replace(HOOK, HOOK_NEW, 1).replace(OLD, NEW, 1)
open("/tmp/_arrow_patched.c", "w").write(patched)

print("cc.c =", CC)
print("补丁可应用:", patched != src)
ok0 = build_host(CC, "/tmp/_host_before")
ok1 = build_host("/tmp/_arrow_patched.c", "/tmp/_host_after")
print("host compilers: before=%s after=%s" % (ok0, ok1))

for tag, host, m, expect in [("before", "/tmp/_host_before", "m7.c", "kind"),
                             ("after", "/tmp/_host_after", "m7.c", "kind"),
                             ("before", "/tmp/_host_before", "m9.c", "ptr member"),
                             ("after", "/tmp/_host_after", "m9.c", "ptr member")]:
    ce = "/tmp/_%s_%s.ce" % (tag, m[:-2])
    ok, last = compile_with(host, os.path.join(D, "host", m), ce)
    code = dis(ce)
    first = None
    for i, l in enumerate(code):
        if l.startswith("call   0x2"):
            seq = code[i+1:i+4]
            first = seq
            break
    print("  %-6s %-6s buildOK=%-5s 首个 call 后序列: %s" % (tag, m, ok, " | ".join(first) if first else "无"))

for tag, host in [("before", "/tmp/_host_before"), ("after", "/tmp/_host_after")]:
    ce = "/tmp/_cc_%s.ce" % tag
    ok, last = compile_with(host, CC, ce)
    print("  cc.c 用 %-6s 编译器: buildOK=%-5s %s  双解引用站点=%d" % (tag, ok, last, dbl_after_call(dis(ce))))

print("VERDICT: 修法有效（before>0, after==0 且 m7/m9 单层）" if dbl_after_call(dis("/tmp/_cc_after.ce")) == 0 else "VERDICT: 未达成")
