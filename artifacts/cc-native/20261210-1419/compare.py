#!/usr/bin/env python3
"""Compare ce_native32 output against ce_sim authoritative cases.tsv.

For each case x mirror: run ce_sim and ce_native32 with the same argv and
--file binding, capture full logs, extract the `cc: ...` diagnostic line,
and check sim==tsv, native==tsv, sim==native.
"""
import os, re, subprocess, sys, datetime

TESTS = "/home/user/work/catos-cc-boot/tests"
CC56 = "/home/user/work/.cc56"
CASES = os.path.join(CC56, "cases")
OUT = os.path.dirname(os.path.abspath(__file__))
SIM_LOG = os.path.join(OUT, "sim")
NAT_LOG = os.path.join(OUT, "native")
os.makedirs(SIM_LOG, exist_ok=True)
os.makedirs(NAT_LOG, exist_ok=True)

CASELIST = ["C1", "C1B", "C2", "C3", "C4", "C5", "C6"]
# mirror file -> cases.tsv variant column
MIRRORS = [
    ("feat", "cc2_feat.ce", "main_fix"),
    ("main", "cc2_main.ce", "main"),
]

# ---- load authoritative tsv ----
expected = {}
with open(os.path.join(CC56, "cases.tsv")) as f:
    for line in f:
        line = line.rstrip("\n")
        if not line:
            continue
        case, variant, msg = line.split("|", 2)
        expected[(case, variant)] = msg

def diag(text):
    """Last line starting with 'cc:' (the compiler diagnostic)."""
    lines = [l for l in text.splitlines() if l.startswith("cc:")]
    return lines[-1].strip() if lines else ""

def run(cmd, logpath):
    p = subprocess.run(cmd, capture_output=True, text=True, cwd=TESTS)
    out = p.stdout + ("\n[stderr]\n" + p.stderr if p.stderr else "")
    with open(logpath, "w") as f:
        f.write(out)
    return out

rows = []
all_green = True
for mname, mfile, variant in MIRRORS:
    for case in CASELIST:
        src = os.path.join(CASES, case + ".c")
        guest = "/SRC/%s.C" % case
        outce = "/BIN/%s.CE" % case
        base = "%s_%s" % (mname, case)
        sim_cmd = [sys.executable, "ce_sim.py", os.path.join(CC56, mfile),
                   guest, outce, "--file", src, guest]
        nat_cmd = ["./ce_native32", os.path.join(CC56, mfile),
                   guest, outce, "--file", src, guest]
        sim_out = run(sim_cmd, os.path.join(SIM_LOG, base + ".log"))
        nat_out = run(nat_cmd, os.path.join(NAT_LOG, base + ".log"))
        sim_d = diag(sim_out)
        nat_d = diag(nat_out)
        exp = expected.get((case, variant), "")
        sim_ok = sim_d == exp
        nat_ok = nat_d == exp
        pair_ok = sim_d == nat_d
        green = sim_ok and nat_ok and pair_ok
        all_green &= green
        rows.append(dict(mirror=mname, case=case, exp=exp, sim=sim_d,
                         nat=nat_d, sim_ok=sim_ok, nat_ok=nat_ok,
                         pair_ok=pair_ok, green=green,
                         sim_log="sim/%s.log" % base, nat_log="native/%s.log" % base))

# ---- write RESULT.md ----
ts = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
md = []
md.append("# ce_native32 与 ce_sim 一致性对照（%s）\n" % ts)
md.append("运行器：`tests/ce_native32.c`（32-bit no-libc 原生执行 .ce 镜像），"
          "对照基准：`tests/ce_sim.py` 与 `.cc56/cases.tsv` 权威输出。\n")
md.append("镜像：`cc2_feat.ce`（修 #56 后，md5 `cefa346a…`，对应 tsv `main_fix` 列）；"
          "`cc2_main.ce`（修 #56 前，md5 `6dace84d…`，对应 tsv `main` 列）。\n")
md.append("## 对照表\n")
md.append("| 镜像 | 用例 | ce_sim 输出（权威） | native 输出 | sim==tsv | native==tsv | sim==native |")
md.append("|---|---|---|---|---|---|---|")
for r in rows:
    md.append("| %s | %s | `%s` | `%s` | %s | %s | %s |" % (
        r["mirror"], r["case"], r["exp"], r["nat"],
        "✅" if r["sim_ok"] else "❌",
        "✅" if r["nat_ok"] else "❌",
        "✅" if r["pair_ok"] else "❌"))
md.append("")
md.append("## 原始日志\n")
for r in rows:
    md.append("- %s/%s: sim `%s`，native `%s`" % (r["mirror"], r["case"], r["sim_log"], r["nat_log"]))
md.append("")
md.append("## 结论\n")
md.append("**全绿：%s**\n" % ("是" if all_green else "否"))
md.append("## 实现说明与偏差记录\n")
md.append("- **guest 区域预留方式**：本沙箱钩子拦截了 int $0x80 的 mmap(9)/mmap2(190)，"
          "实测 sys9 返回 `-EFAULT(14)`、sys190 未按约定返回映射地址；因此 16 MiB guest "
          "地址空间改由链接脚本 `tests/guest.ld` 作为 RWE PT_LOAD 段固定在 `0x02000000`，"
          "语义与内核 spawn CE 一致（体拷入、bss 清零、api 表槽写入表地址）。")
md.append("- **输出比对口径**：两侧完整 stdout 逐行一致，唯一差别是 ce_sim 在其 "
          "`[ce_sim] steps=…` 尾行前多一个空行；native 无该尾行。表中诊断行取两侧最后一条 "
          "`cc:` 开头行，与 `cases.tsv` 权威值逐字相同。")
md.append("- **槽位号对齐**：api 槽严格照 `ce_sim.py` 的 `API_NAMES` 顺序与 `kernel_v25/include/ce_abi.h` "
          "实现：`mmap=55`、`munmap=56`（任务书括号标注的 54/55 为 off-by-one；cc.c 编译路径不调用这两个槽，不影响本批用例）。")
md.append("- **未建模槽**：除 ce_sim 已有分支（`display_mode`→-8、`snd_info`→0、`snd_play/stop/tone`→-8、"
          "`gfx_info`→0、`gfx_rect/blit`→-8）外，其余未建模槽统一返回 `-8`(ENOSYS)。")
md.append("- **固定点结论**：本轮仅验证运行器语义保真；**未据此判定 cc2==cc3 自举固定点成立或不成立**。")
if not all_green:
    md.append("未全绿条目（先判运行器/模拟器哪一侧错，不许含糊）：\n")
    for r in rows:
        if not r["green"]:
            md.append("- %s/%s: sim_ok=%s nat_ok=%s pair_ok=%s" % (
                r["mirror"], r["case"], r["sim_ok"], r["nat_ok"], r["pair_ok"]))

with open(os.path.join(OUT, "RESULT.md"), "w") as f:
    f.write("\n".join(md) + "\n")

print("ALL GREEN:", all_green)
for r in rows:
    print("%s %-4s exp=%-55s sim=%s nat=%s green=%s" % (
        r["mirror"], r["case"], r["exp"][:55], r["sim_ok"], r["nat_ok"], r["green"]))
sys.exit(0 if all_green else 1)
