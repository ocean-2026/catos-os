#!/usr/bin/env python3
"""cc2_probe_small.py -- G5 分诊：CC2 自己编译"有 include / 无 include"两份小源。

目的：把 "0 tokens" 收窄到 preprocessor(#include 解析) 还是 tokenize 本体。
判据（屏幕）：
  stage A(/SRC/T1.C 无 include) tokens>0 且 OK        -> 预处理前的通路正常
  stage B(/SRC/T2.C 带 #include) tokens==0            -> 卡在 #include 预扫描
  stage C(/SRC/T3.C 带 #include 但头文件已在盘上)     同 B 则与"头文件缺失"无关
"""
import os
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "kernel_v25", "build"))

import cc_bootstrap_driver as drv
import mkdisk
import qemu_driver

T1 = b"int add(int a,int b){return a+b;}\nint main(void){return add(2,3);}\n"
T2 = b"#include <stdint.h>\nint main(void){uint8_t x=1;return x;}\n"
T3 = b"#define K 7\nint main(void){return K;}\n"
# T4: 最小复现——预处理器的"扫到行尾"循环
T4 = (b"static const char s[] = \"ab\\ncd\\n\";\n"
      b"int ce_main(int argc, char **argv) {\n"
      b"  catos_api_t *api = CE_API();\n"
      b"  int n = 0, i = 0, e;\n"
      b"  while (s[n]) n++;\n"
      b"  while (i < n) {\n"
      b"    e = i;\n"
      b"    while (e < n && s[e] != 0x0a) e++;\n"
      b"    api->write(\"line \"); api->print_int(e - i); api->write(\"\\n\");\n"
      b"    i = e + 1;\n"
      b"  }\n"
      b"  return 0;\n"
      b"}\n")


def build_disk(path, src):
    g = mkdisk._load_gen_builtin()
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    selected = list(g.FILES)
    for p, s in g.OPTIONAL:
        if os.path.exists(s):
            selected.append((p, s))
    for p, s in getattr(g, "PKG_FILES", []):
        selected.append((p, s))
    for p, s in selected:
        if not os.path.exists(s):
            continue
        data = open(s, "rb").read()
        parent = dirs[p.strip("/").split("/")[0]]
        img.dir_add(parent, os.path.basename(p), 0x20, img.write_file(data), len(data))
    srcdir = img.mkdir(root, "src")
    for name, data in (("CC.C", src), ("T1.C", T1), ("T2.C", T2), ("T3.C", T3), ("T4.C", T4)):
        img.dir_add(srcdir, name, 0x20, img.write_file(data), len(data))
    img.finalize_fsinfo()
    open(path, "wb").write(img.img)


def main():
    iso = sys.argv[1]
    src = sys.argv[2]
    out = sys.argv[3]
    port = int(sys.argv[4]) if len(sys.argv) > 4 else 4651
    os.makedirs(out, exist_ok=True)
    stage = tempfile.mkdtemp(prefix="catos_qemu_stage_cc2p_")
    disk = os.path.join(stage, "disk.img")
    build_disk(disk, open(src, "rb").read())

    qemu = qemu_driver.find_qemu()
    proc = sock = None
    logs = {}
    try:
        proc, sock = qemu_driver.boot(qemu, iso, port, disk=disk)
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("no prompt")

        def run(cmd, wait=20):
            qemu_driver.clear_screen(sock)
            qemu_driver.type_text(sock, cmd, 0.02)
            qemu_driver.sendkey(sock, "ret", 1.0)
            time.sleep(wait)
            return qemu_driver.screen_text(sock)

        logs["s1_cc"] = run("/bin/cc.ce /SRC/CC.C /BIN/CC2.CE", 22)
        logs["s2_t1_noinclude"] = run("/BIN/CC2.CE /SRC/T1.C /BIN/T1.CE", 15)
        logs["s2_t2_include"] = run("/BIN/CC2.CE /SRC/T2.C /BIN/T2.CE", 15)
        logs["s2_t3_define"] = run("/BIN/CC2.CE /SRC/T3.C /BIN/T3.CE", 15)
        logs["s2_t4_line_scan"] = run("/BIN/CC2.CE /SRC/T4.C /BIN/T4.CE", 15)
        logs["s2_t4_run"] = run("/BIN/T4.CE", 10)
        qemu_driver.type_text(sock, "shutdown")
        qemu_driver.sendkey(sock, "ret", 1.0)
        try:
            proc.wait(timeout=20)
        except Exception:
            qemu_driver.kill_qemu(proc)
    finally:
        for k, v in logs.items():
            open(os.path.join(out, k + ".txt"), "w").write(v)
            print("=== %s ===\n%s" % (k, v[-300:]))
        if proc is not None:
            qemu_driver.kill_qemu(proc)


if __name__ == "__main__":
    main()
