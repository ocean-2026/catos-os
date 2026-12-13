#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_trace_analyze.py — pf_trace_run.py trace.log 事后分析（临时诊断，用完即摘）。

口径
----
* 符号化以对照 PE `ef90781d4548f660…`（`wt-pf-ctrl`）为准；优先读复核方清单
  `artifacts/pf/trace-symbols-ef90781d.txt`，其次证据目录 `nm-ctrl.txt`，都没有再
  现场 `nm -n`。
* 薄壳 / `.part.0`：TB 会内联，最后 TB 不能只看起始符号；要按「地址区间」归位到
  实体函数，再列该区间内所有间接跳转/调用指令地址（指令地址各自独立归位）。
* 输出三段，便于一眼判断：
    last 5 TB: <pc> <symbol+off>
    fault: eip=... cr2=... err=... cs=...
    candidates: <indirect addr> in <symbol> (reg=X, mem=...) -> 值 = ?
  候选不强行取寄存器值（拿不到）；列出该函数内所有间接点及其读的寄存器/内存槽，
  由 BSOD 的 eax/ebx/ecx/edx/esi/edi 手工对齐。

判据
----
* 闭合：某间接点的目标寄存器值 == 野 eip（0x2612xxxx）。
* 函数级：最后 TB 实体函数里有间接点但寄存器未对上；或函数内无间接调用（跳飞在
  TB 内联的间接跳转）。

用法
----
    python3 tests/pf_trace_analyze.py --out <pf-trace 证据目录>
    python3 tests/pf_trace_analyze.py --trace trace.log.gz --pe <kernel.pe> \
        --serial serial-menu.log
"""
import argparse
import bisect
import gzip
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)

CTRL_DIR = "/home/user/work/wt-pf-ctrl"
CTRL_PE = os.path.join(CTRL_DIR, "kernel_v25", "build", "kernel.pe")
# 复核方预留的「地址→符号 + 间接跳转清单」（nm 同构行：addr type name）。
ART_PF = "/home/user/Doubao/chats/38460170834745090/artifacts/pf"
SYMBOLS_FILE = os.path.join(ART_PF, "trace-symbols-ef90781d.txt")

ADDR_RE = re.compile(r"\b(0x)?([0-9a-fA-F]{8})\b")
# 内核代码/数据段大致区间；trace 里的用户栈/堆地址不归位到符号。
TEXT_LO = 0x01000000
TEXT_HI = 0x01a40000
EXC_RE = re.compile(r"check_exception old: 0x[0-9a-f]+ new 0x0e|v=0e\b|new 0x0e")
# 串口寄存器出现顺序不定，按名字独立提取。
REGS = ("eip", "cr2", "err", "cs", "eax", "ebx", "ecx", "edx",
        "esi", "edi", "ebp", "esp")
CALLER_REGS = ("eax", "ebx", "ecx", "edx", "esi", "edi", "ebp")


def parse_args(argv):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", default=None, help="pf-trace 证据目录（含 trace/serial）")
    ap.add_argument("--trace", default=None, help="trace.log[.gz]（覆盖 --out 解析）")
    ap.add_argument("--pe", default=CTRL_PE, help="对照 kernel.pe（默认 %s）" % CTRL_PE)
    ap.add_argument("--serial", default=None, help="串口日志（覆盖 --out 解析）")
    ap.add_argument("--last", type=int, default=200, help="异常前保留 TB 条数（默认 200）")
    ap.add_argument("--show-last", type=int, default=5, help="打印最后 N 个 TB（默认 5）")
    return ap.parse_args(argv)


def read_text(path):
    if not path or not os.path.exists(path):
        return ""
    if path.endswith(".gz"):
        with gzip.open(path, "rt", errors="ignore") as f:
            return f.read()
    return open(path, errors="ignore").read()


def parse_nm_rows(text):
    """nm 同构行 `addr type name` → (addrs[], rows[(addr,type,name)])。"""
    rows = []
    for ln in text.splitlines():
        parts = ln.split()
        if len(parts) < 3:
            continue
        if not re.match(r"^[0-9a-fA-F]{8}$", parts[0]):
            continue
        rows.append((int(parts[0], 16), parts[1], parts[2]))
    rows.sort()
    return [r[0] for r in rows], rows


def parse_indirect_list(text):
    """复核清单 4 列 `0xaddr<TAB>sym<TAB>instr<TAB>note` → {addr: (sym, instr, note)}。"""
    indirect = {}
    for ln in text.splitlines():
        if ln.startswith("#") or not ln.strip():
            continue
        parts = ln.split()
        if len(parts) < 4:
            continue
        if not re.match(r"^(0x)?[0-9a-fA-F]{8}$", parts[0]):
            continue
        addr = int(parts[0], 16)
        indirect[addr] = (parts[1], parts[2], " ".join(parts[3:]))
    return indirect


def load_symbols(pe, out):
    """符号表取 nm（快照/现场）；间接点槽位备注合并自复核清单。

    返回 (addrs, rows, src, indirect{addr: (sym, instr, note)})。清单间接地址不
    插作符号分界，避免把 `.part.0` 实体函数区间切碎。
    """
    indirect = {}
    if os.path.exists(SYMBOLS_FILE):
        indirect = parse_indirect_list(read_text(SYMBOLS_FILE))
    nm_path = os.path.join(out or "", "nm-ctrl.txt")
    if os.path.exists(nm_path):
        addrs, rows = parse_nm_rows(read_text(nm_path))
        src = os.path.relpath(nm_path, REPO)
    else:
        o = subprocess.run(["nm", "-n", pe], capture_output=True, text=True)
        addrs, rows = parse_nm_rows(o.stdout)
        src = "nm %s" % os.path.relpath(pe, REPO)
    return addrs, rows, src, indirect


def nearest_sym(addrs, rows, pc):
    if not rows:
        return ("?", 0)
    i = bisect.bisect_right(addrs, pc) - 1
    if i < 0:
        return (rows[0][2], pc - rows[0][0])
    addr, _, name = rows[i]
    return name, pc - addr


def fmt_sym(addrs, rows, pc):
    name, off = nearest_sym(addrs, rows, pc)
    return "%s+0x%x" % (name, off) if off else name


def objdump_body(pe, sym_start, sym_end):
    """返回符号区间内的反汇编行 [(addr, text)]。"""
    out = subprocess.run(
        ["objdump", "-d", "--no-show-raw-insn", pe],
        capture_output=True, text=True)
    body = []
    for ln in out.stdout.splitlines():
        m = re.match(r"\s*([0-9a-fA-F]+):\s+(.*)$", ln)
        if not m:
            continue
        addr = int(m.group(1), 16)
        if sym_start <= addr < sym_end:
            body.append((addr, m.group(2).strip()))
    return body


def indirect_slot(txt):
    """从间接 call/jmp 指令抽 (寄存器, 内存槽)。拿不到值，仅列槽。"""
    reg = None
    m = re.search(r"\*%([a-z]+)", txt)
    if m:
        reg = m.group(1)
    mem = None
    m2 = re.search(r"\*([^\s]+)", txt)
    if m2:
        mem = m2.group(1)
    if reg is None:
        for r in CALLER_REGS:
            if r in txt:
                reg = r
                break
    return reg, mem


def extract_tb_pcs(trace_text):
    """按行提取 TB 起始 PC；返回 (lines, [(line_idx, pc)])。"""
    pcs = []
    lines = trace_text.splitlines()
    cur_pc = None
    for i, ln in enumerate(lines):
        head = ln.strip()
        if head.startswith("TB ") or head.startswith("IN:"):
            if cur_pc is not None:
                pcs.append(cur_pc)
            cur_pc = None
            m = ADDR_RE.search(ln)
            if m:
                pc = int(m.group(2), 16)
                if TEXT_LO <= pc < TEXT_HI:
                    cur_pc = (i, pc)
        elif cur_pc is None:
            m = ADDR_RE.search(ln)
            if m:
                pc = int(m.group(2), 16)
                if TEXT_LO <= pc < TEXT_HI:
                    cur_pc = (i, pc)
    if cur_pc is not None:
        pcs.append(cur_pc)
    dedup = []
    for i, pc in pcs:
        if not dedup or dedup[-1][1] != pc:
            dedup.append((i, pc))
    return lines, dedup


def main(argv):
    args = parse_args(argv)
    out = os.path.abspath(args.out) if args.out else None
    trace_path = args.trace or (os.path.join(out, "trace.log.gz") if out else None)
    if trace_path and not os.path.exists(trace_path):
        alt = trace_path[:-3] if trace_path.endswith(".gz") else trace_path + ".gz"
        if os.path.exists(alt):
            trace_path = alt
    serial_path = args.serial or (os.path.join(out, "serial-menu.log") if out else None)
    if serial_path and not os.path.exists(serial_path):
        if out:
            for fn in os.listdir(out):
                if fn.startswith("serial-") and fn.endswith(".log"):
                    serial_path = os.path.join(out, fn)
                    break

    trace = read_text(trace_path)
    serial = read_text(serial_path)

    if not trace:
        print("FAIL: 找不到 trace（--trace/--out），无法分析。")
        return 2

    lines, pcs = extract_tb_pcs(trace)

    # 异常标记所在行（trace 优先；退化为串口）
    exc_idx = None
    for i, ln in enumerate(lines):
        if EXC_RE.search(ln):
            exc_idx = i
            break
    if exc_idx is None:
        if re.search(r"vector=0000000e|PANIC", serial):
            print("# 串口检出 #PF，但 trace 内未找到 check_exception 标记；用全部 TB。")
    else:
        print("# 异常标记行 %d: %s" % (exc_idx, lines[exc_idx].strip()))

    before = [(i, pc) for i, pc in pcs if exc_idx is None or i < exc_idx]
    before = before[-args.last:]

    addrs, rows, sym_src, indirect = load_symbols(args.pe, out)
    print("# 符号表来源：%s（%d 符号，%d 间接点清单）"
          % (sym_src, len(rows), len(indirect)))

    # ---- 段 1：last N TB ----
    last = before[-args.show_last:]
    print("last %d TB:" % len(last))
    for _, pc in last:
        print("  0x%08x  %s" % (pc, fmt_sym(addrs, rows, pc)))

    # ---- 段 2：fault 现场 ----
    regs = {}
    for rg in REGS:
        mm = re.search(r"\b%s=([0-9a-f]+)" % rg, serial)
        if mm:
            regs[rg] = int(mm.group(1), 16)
    wild = regs.get("eip")
    fault_bits = []
    for rg in ("eip", "cr2", "err", "cs"):
        if rg in regs:
            fault_bits.append("%s=0x%x" % (rg, regs[rg]))
    print("fault: " + " ".join(fault_bits) if fault_bits else "fault: 串口未解析到现场")
    if wild is not None and not re.match(r"^(24|26|27)[0-9a-f]{6}$", "%08x" % wild):
        print("# WARN: eip 前缀不像 PDE9 扩展区（24/26/27 开头），复核现场。")

    # ---- 段 3：candidates（最后 TB 实体函数区间内所有间接点）----
    verdict = "未定位"
    cands = []
    if before:
        last_pc = before[-1][1]
        sym_name, off = nearest_sym(addrs, rows, last_pc)
        si = next((k for k, r in enumerate(rows) if r[2] == sym_name), None)
        if si is not None:
            start = rows[si][0]
            end = rows[si + 1][0] if si + 1 < len(rows) else start + 0x1000
            body = objdump_body(args.pe, start, end)
            indirect_re = re.compile(r"call\s+\*|jmp\s+\*|call\s+.*\(%|jmp\s+.*\(%")
            for addr, txt in body:
                if indirect_re.search(txt):
                    reg, mem = indirect_slot(txt)
                    listed = indirect.get(addr)
                    list_sym = listed[0] if listed else None
                    note = listed[2] if listed else None
                    cands.append({
                        "addr": addr, "text": txt,
                        "sym": list_sym or fmt_sym(addrs, rows, addr),
                        "reg": reg, "mem": mem, "note": note,
                    })
            print("# 最后 TB 实体：%s+0x%x（区间 0x%08x-0x%08x）"
                  % (sym_name, off, start, end))
            print("candidates: %d 个间接 call/jmp" % len(cands))
            for c in cands:
                slot = "reg=%s" % c["reg"] if c["reg"] else "reg=?"
                if c["mem"]:
                    slot += ", mem=%s" % c["mem"]
                if c["note"]:
                    slot += "  # %s" % c["note"]
                print("  0x%08x in %s (%s) -> 值 = ?" % (c["addr"], c["sym"], slot))

            if wild is not None:
                hit = None
                for c in cands:
                    if c["reg"] and regs.get(c["reg"]) == wild:
                        hit = c
                if hit:
                    verdict = "根因位置闭合"
                    print("# 闭合：0x%08x `%s` 寄存器 %s=0x%x == 野 eip 0x%x"
                          % (hit["addr"], hit["text"], hit["reg"],
                             regs[hit["reg"]], wild))
                elif cands:
                    verdict = "函数级定位（函数内有间接点，寄存器未对上野地址，需手工对齐）"
                else:
                    verdict = "函数级定位（实体函数无间接调用，跳飞在 TB 内联间接跳转）"
    print("# 判据结论：%s" % verdict)

    if out:
        with open(os.path.join(out, "analyze-summary.json"), "w", encoding="utf-8") as f:
            json.dump({"sym_source": sym_src, "wild": wild, "regs": regs,
                       "verdict": verdict,
                       "last_tb": [{"pc": "0x%08x" % pc,
                                    "sym": fmt_sym(addrs, rows, pc)}
                                   for _, pc in last],
                       "candidates": cands},
                      f, ensure_ascii=False, indent=2)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
