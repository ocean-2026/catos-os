#!/usr/bin/env python3
"""check_guard.py -- 判 pp_putc 守卫的解引用层数：1=坏(漏解引用,CC2 G5)，2=好。
泄漏发生在【编译器自身】：所以必须用「修过的编译器」去编「原样的 cc.c」才算验证。
用法：python3 check_guard.py <012_dir>    （在仓库根，需 gcc 可用）"""
import subprocess, sys, os, re
D = sys.argv[1]
HIT = ("            g_star_no_load = 1;\n"
       "            g_ti++;                          /* consume '*' */\n"
       "            gen_unary();                     /* eax = target address */")
CFLAGS = ["-DCC_HOST", "-I", "kernel_v25/extapp", "-I", "kernel_v25/include",
          "tests/host_shim.c", "-Wl,--allow-multiple-definition"]

def deref(ce):
    d = open(ce, "rb").read()[20:]
    va = 0x2000000 + d.find(b"preprocess buffer full")
    dis = [l.split("\t")[-1].strip() for l in subprocess.run(
        ["objdump", "-D", "-b", "binary", "-m", "i386", "--adjust-vma=0x2000000", ce],
        capture_output=True, text=True).stdout.splitlines() if re.match(r'^\s*[0-9a-f]+:', l)]
    for i, l in enumerate(dis):
        if l.startswith("mov    $0x%x" % va):
            n = 0
            for x in dis[max(0, i - 12):i + 1]:
                if x == "mov    (%eax),%eax": n += 1
                elif x == "push   %eax" and n: return n
            return n
    return None

src = open("kernel_v25/extapp/cc.c").read()
fixed_src = src.replace(HIT, HIT + "\n            g_star_no_load = 0;   /* FIX */")
open("/tmp/_c_fixed_for_host.c", "w").write(fixed_src)

def build_host(srcpath, out):
    r = subprocess.run(["gcc", "-DCC_HOST", "-I", "kernel_v25/extapp", "-I", "kernel_v25/include",
                        "tests/host_shim.c", srcpath,
                        "-Wl,--allow-multiple-definition", "-o", out],
                       capture_output=True, text=True)
    return r.returncode == 0

def compile_with(compiler, srcpath, out):
    r = subprocess.run([compiler, srcpath, out], capture_output=True, text=True)
    return "OK" in r.stdout

rows = []
ok1 = build_host("kernel_v25/extapp/cc.c", "/tmp/_cc_buggy")
ok2 = build_host("/tmp/_c_fixed_for_host.c", "/tmp/_cc_fixed")
print("host compilers: buggy=%s fixed=%s" % (ok1, ok2))
for tag, compiler in [("buggy compiler", "/tmp/_cc_buggy"), ("fixed compiler", "/tmp/_cc_fixed")]:
    ce = "/tmp/_out_%s.ce" % tag.split()[0]
    ok = compile_with(compiler, "kernel_v25/extapp/cc.c", ce)
    n = deref(ce)
    rows.append((tag, ok, n))
    print("%-15s buildOK=%-5s guard_deref=%s  %s" % (tag, ok, n,
          "坏(漏解引用=CC2 G5)" if n == 1 else ("好" if n == 2 else "未知")))

print("最小用例（用 buggy 编译器编）：")
for m in ["m4.c", "m5.c", "m6.c"]:
    ce = "/tmp/_%s.ce" % m[:-2]
    compile_with("/tmp/_cc_buggy", os.path.join(D, "host", m), ce)
    print("   %s -> %s 处 cmp 前置解引用" % (m, "见 host/guard-base.asm"))

print("VERDICT:", "REPRODUCED+FIX VERIFIED" if rows[0][2] == 1 and rows[1][2] == 2 else "NOT REPRODUCED")
