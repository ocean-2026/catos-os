"""cc2_enum_probe.py -- #55 第一刀：CC2 编「3 项 enum」是否在同一位置中断。

背景：`artifacts/cc-bootstrap/20261209-054` 里 CC2.CE 自编 cc.c 在 `SRC_MAX`（enum 第 3 项）处报
`SRC_MAX [token: id 'typedef']`。cc.c 第 43 行 `enum { OB_MAX=131072, CE_LOAD_BASE=33554432, SRC_MAX=139264, ... }`。
本探针把最小用例（3 项 enum，第三项名与值同形）挂进盘里，用同一份 CC2.CE 编一次：
- 若同样在第三项处失败 ⇒ enum 体循环（`if (accept_op(OP_COMMA)) continue;`）在 CC2 里被编错；
- 若成功 ⇒ 与 enum 无关，回到「大 enum 值 33554432 / 字符串层」方向。
"""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import tests.qemu_driver as qd  # noqa: E402
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "kernel_v25", "build"))
import mkdisk  # noqa: E402

CASES = {
# C1: 非 static 函数定义（void 形参）
"C1.C": "int f(void) { return 1; }\n",
# C1b: 空形参表
"C1B.C": "int f() { return 1; }\n",
# C2: static 函数定义
"C2.C": "static int f(void) { return 1; }\n",
# C3: typedef 基本类型 + 全局变量 + 函数
"C3.C": "typedef unsigned char u8;\nu8 g;\nstatic int f(void) { return g; }\n",
# C4: 带参数函数定义
"C4.C": "static int f(int a, char **b) { return a; }\n",
# C5: 三项 enum（大值）+ static 函数
"C5.C": "enum { OB_MAX = 131072, CE_LOAD_BASE = 33554432, SRC_MAX = 139264 };\nstatic int f(void) { return SRC_MAX; }\n",
# C6: enum 后紧跟 typedef（模拟 cc.c 类型 shim 区顺序）
"C6.C": "typedef unsigned int u32;\ntypedef unsigned char u8;\ntypedef void api_t;\napi_t *p = 0;\nenum { A = 1, B = 2, C = 3 };\nstatic int f(void) { return C; }\n",
}

def build_disk(path, cc2):
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    srcdir = img.mkdir(root, "src")
    for name, text in CASES.items():
        first = img.write_file(text.encode())
        img.dir_add(srcdir, name.lower(), 0x20, first, len(text))
    if cc2 and os.path.exists(cc2):
        bindir = dirs.get("/bin") or dirs.get("bin") or img.mkdir(root, "bin")
        data = open(cc2, "rb").read()
        first = img.write_file(data)
        img.dir_add(bindir, "CC2.CE", 0x20, first, len(data))
    img.finalize_fsinfo()
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    open(path, "wb").write(img.img)
    return img.verify()

def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--cc2", default="artifacts/cc-bootstrap/20261209-054/cc2.ce")
    ap.add_argument("--port", type=int, default=4617)
    a = ap.parse_args()
    out = os.path.abspath(a.out); os.makedirs(out, exist_ok=True)
    disk = os.path.join(out, "disk.img")
    ok = build_disk(disk, os.path.abspath(a.cc2))
    print("disk ok:", ok)
    q = qd.find_qemu()
    proc, sock = qd.boot(q, os.path.abspath(a.iso), a.port, disk=disk,
                         log=os.path.join(out, "com1.log"))
    try:
        qd.wait_for_prompt(sock, timeout=90)
        qd.force_text(sock)

        def run(line, tag, settle=3.0):
            qd.type_text(sock, line)
            qd.sendkey(sock, "ret", wait=settle)
            txt = qd.read_screen(sock)
            open(os.path.join(out, "screen-%s.txt" % tag), "w").write(txt)
            return txt

        run("ls /SRC", "ls", 1.5)
        for name in CASES:
            tag = name.split(".")[0]
            # 对照组：同一份源码交给 gcc 编出来的 /BIN/CC.CE（stage1）
            a = run("/BIN/CC.CE /SRC/%s /BIN/%s.S1" % (name.lower(), tag.lower()), tag + "-s1", 2.5)
            b = run("/BIN/CC2.CE /SRC/%s /BIN/%s.C2" % (name.lower(), tag.lower()), tag + "-c2", 2.5)
            va = "OK" if ".S1" and "exit(1)" not in a.split("/SRC/")[-1] else "ERR"
            print("=== %s ===" % tag)
            print("[stage1] " + (" ".join(a.split())[-500:]))
            print("[CC2]    " + (" ".join(b.split())[-500:]))
    finally:
        try:
            sock.close()
        except Exception:
            pass
        qd.kill_qemu(proc)

if __name__ == "__main__":
    main()
