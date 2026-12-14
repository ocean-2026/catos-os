#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_trace_run.py — 探针关对照 ISO 的指令级追踪取证（临时诊断，用完即摘）。

背景
----
PF:NODE/TXT/SP 探针构 4 窗 0 崩，但探针关 + 毒化关对照 `4827551e`（PE
`ef90781d…` / ISO `52ad9eea…`）menu1 崩同型 #PF `2612510c`——探针改变布局/时序
掩蔽了 heisenbug。本脚本在**不插桩**的对照 ISO 上用 QEMU 自带 `-d exec,int,in_asm`
抓"跳飞前最后执行的 TB"，配合 `pf_trace_analyze.py` 定位根因槽位。

纪律
----
* 必须走 `tools/qemu_window.sh` flock 闸门（单实例），禁止裸跑、禁止 kill 他人 qemu。
* trace 目标是探针关对照 ISO；不要用探针版 `kernel_v25/catos.iso`。
* 跑完 trace.log 及时 gzip 存证、删原文件，避免撑爆磁盘（`--keep-trace` 可保留明文）。

用法（闸门内）
--------------
    sh tools/qemu_window.sh run pf-trace 12 -- \
        python3 tests/pf_trace_run.py --group menu --out artifacts/gate/pf-trace-<ts>

    # 排查日志过大时：退成 -d int,in_asm（不记每条 TB 执行）
    ... --no-filter

    # 只打印将执行的参数/命令，不起 QEMU（自测 --help 用）
    ... --dry-run
"""
import argparse
import gzip
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (boot, find_qemu, force_text, kill_qemu,  # noqa: E402
                        wait_for_prompt, type_text, sendkey)  # noqa: E402

# 探针关 + 毒化关对照树（4827551e，detached，未提交）
CTRL_DIR = "/home/user/work/wt-pf-ctrl"
CTRL_ISO = os.path.join(CTRL_DIR, "kernel_v25", "catos.iso")
CTRL_PE = os.path.join(CTRL_DIR, "kernel_v25", "build", "kernel.pe")
CTRL_ISO_SHA = "52ad9eea"          # 短 sha，防误拿探针版 ISO
CTRL_PE_SHA = "ef90781d"           # 对照 PE 短 sha（全前缀 ef90781d4548f660）

# 内核代码段区间（-dfilter 用）：[0x1000000, _bss_end)，分析侧以 PE 符号为准。
TEXT_LO = 0x1000000
TEXT_RANGE = "0x1000000+0x900000"

# 崩溃串口标记（与 bsod.c / 既有门禁对齐）
PANIC_RE = re.compile(r"vector=0000000e|PANIC|eip=2612|check_exception")


def parse_args(argv):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--iso", default=CTRL_ISO,
                    help="追踪目标 ISO（默认探针关对照 %s）" % CTRL_ISO)
    ap.add_argument("--pe", default=CTRL_PE,
                    help="对照 kernel.pe（分析侧符号归位用，默认 %s）" % CTRL_PE)
    ap.add_argument("--out", default=None,
                    help="证据目录（默认 artifacts/gate/pf-trace-<时间戳>/）")
    ap.add_argument("--group", choices=["menu", "window"], default="menu",
                    help="复现路径：menu=开始菜单行守卫（原稳定复现点）；"
                         "window=产品路径 Alt+T→Enter 开终端")
    ap.add_argument("--port", type=int, default=4710, help="HMP monitor 端口（默认 4710）")
    ap.add_argument("--settle", type=float, default=6.0,
                    help="进桌面/命令后留帧秒数（默认 6.0）")
    ap.add_argument("--timeout", type=float, default=120.0,
                    help="等待崩溃超时秒数（默认 120）")
    ap.add_argument("--no-filter", action="store_true",
                    help="退成 -d int,in_asm（不记每条 TB 执行），日志过大时用")
    ap.add_argument("--keep-trace", action="store_true",
                    help="保留 trace.log 明文（默认跑完 gzip 后删原文件）")
    ap.add_argument("--dry-run", action="store_true",
                    help="只打印参数与命令，不起 QEMU")
    return ap.parse_args(argv)


def default_out():
    return os.path.join(REPO, "artifacts", "gate",
                        "pf-trace-" + time.strftime("%Y%m%d-%H%M"))

TRACE_MAX_BYTES = 500 * 1024 * 1024   # 明文超 500MB 中途停，改 -d int,in_asm 重跑


def parse_field(serial, name):
    m = re.search(r"\b%s=([0-9a-f]+)" % name, serial)
    return int(m.group(1), 16) if m else None


def read_text(path):
    if not path or not os.path.exists(path):
        return ""
    return open(path, errors="ignore").read()


def sha12(path):
    if not os.path.isfile(path):
        return None
    h = subprocess.run(["sha256sum", path], capture_output=True, text=True)
    return h.stdout.split()[0][:8] if h.returncode == 0 else None


def build_extra_args(serial, trace, no_filter):
    args = ["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
            "-serial", "file:" + serial]
    if no_filter:
        args += ["-d", "int,in_asm"]
    else:
        args += ["-d", "exec,int,in_asm", "-dfilter", TEXT_RANGE]
    # -D 写 trace（boot() 的 log 参数不再重复传 -D）
    args += ["-D", trace]
    return args


def drive_menu(sock, settle):
    """复刻 run_menu：进 shell → `gui shot-menu-geo` → 下移一选。"""
    force_text(sock, settle=10.0)
    if not wait_for_prompt(sock, timeout=90.0):
        return False
    type_text(sock, "gui shot-menu-geo")
    sendkey(sock, "ret", 1.0)
    time.sleep(settle)
    sendkey(sock, "down", 0.6)
    time.sleep(1.0)
    return True


def drive_window(sock, settle):
    """复刻 run_window：普通 gui 进桌面 → Alt+T → Enter。"""
    force_text(sock, settle=10.0)
    if not wait_for_prompt(sock, timeout=90.0):
        return False
    type_text(sock, "gui")
    sendkey(sock, "ret", 1.0)
    time.sleep(8.0)
    sendkey(sock, "alt-t", 0.6)
    sendkey(sock, "ret", 0.8)
    time.sleep(2.0)
    return True


def serial_hit(serial):
    if not os.path.exists(serial):
        return False
    try:
        txt = open(serial, errors="ignore").read()
    except OSError:
        return False
    return bool(PANIC_RE.search(txt))


def main(argv):
    args = parse_args(argv)
    out = os.path.abspath(args.out or default_out())
    os.makedirs(out, exist_ok=True)
    serial = os.path.join(out, "serial-%s.log" % args.group)
    # 明文 trace 落 /tmp（避免超盘），跑完 gzip 进证据目录并删明文。
    trace = os.path.join(tempfile.gettempdir(),
                         "pf-trace-%d.log" % os.getpid())

    iso_sha = sha12(args.iso)
    pe_sha = sha12(args.pe)
    print("# PF trace runner（探针关对照 ISO 指令级追踪）")
    print("# 证据目录：%s" % out)
    print("# ISO=%s sha=%s" % (args.iso, iso_sha))
    print("# PE =%s sha=%s" % (args.pe, pe_sha))
    print("# group=%s  filter=%s  timeout=%.0fs"
          % (args.group, "off" if args.no_filter else "on", args.timeout))

    if os.path.abspath(args.iso) == os.path.join(REPO, "kernel_v25", "catos.iso"):
        print("# WARN: 目标是主树探针版 ISO；trace 应对照探针关构建。", file=sys.stderr)
    if iso_sha and iso_sha != CTRL_ISO_SHA:
        print("# WARN: ISO 短 sha=%s 与对照 %s 不符，请确认不是探针版。"
              % (iso_sha, CTRL_ISO_SHA), file=sys.stderr)

    extra = build_extra_args(serial, trace, args.no_filter)
    print("# QEMU extra_args: %s" % " ".join(extra))

    # PE 快照：对照 PE 拷进证据目录 + nm -n 留档，跑完对照 sha。
    pe_copy = os.path.join(out, "kernel.pe.ctrl")
    nm_copy = os.path.join(out, "nm-ctrl.txt")
    if not args.dry_run:
        shutil.copy2(args.pe, pe_copy)
        with open(nm_copy, "w", encoding="utf-8") as f:
            subprocess.run(["nm", "-n", args.pe], stdout=f, check=True)
        pe_copy_sha = sha12(pe_copy)
        print("# PE 快照：%s  nm：%s  sha=%s"
              % (os.path.relpath(pe_copy, REPO), os.path.relpath(nm_copy, REPO),
                 pe_copy_sha))
        if pe_copy_sha and pe_copy_sha != CTRL_PE_SHA:
            print("# WARN: PE 短 sha=%s 与对照 %s 不符。" % (pe_copy_sha, CTRL_PE_SHA),
                  file=sys.stderr)

    if args.dry_run:
        print("# dry-run：不起 QEMU。")
        return 0

    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 3
    print("# qemu=%s" % qemu)

    proc, sock = boot(qemu, args.iso, args.port, extra_args=extra)
    crashed = False
    oversize = False
    try:
        driver = drive_menu if args.group == "menu" else drive_window
        if not driver(sock, args.settle):
            print("ERROR: 未到 shell 提示符")
            return 2
        deadline = time.time() + args.timeout
        while time.time() < deadline:
            if serial_hit(serial):
                crashed = True
                break
            if os.path.exists(trace) and os.path.getsize(trace) > TRACE_MAX_BYTES:
                oversize = True
                break
            time.sleep(1.0)
    finally:
        kill_qemu(proc)
        time.sleep(1.0)

    # 存证：trace 明文 gzip 进证据目录，删明文（除非 --keep-trace）。
    trace_lines = 0
    trace_gz_bytes = 0
    trace_gz = None
    if os.path.exists(trace):
        with open(trace, "rb") as fi:
            trace_lines = sum(1 for _ in fi)
        if args.keep_trace:
            trace_gz = trace
            trace_gz_bytes = os.path.getsize(trace)
        else:
            trace_gz = os.path.join(out, "trace.log.gz")
            with open(trace, "rb") as fi, gzip.open(trace_gz, "wb") as fo:
                shutil.copyfileobj(fi, fo)
            trace_gz_bytes = os.path.getsize(trace_gz)
            os.remove(trace)

    serial_txt = read_text(serial)
    eip = parse_field(serial_txt, "eip")
    esp = parse_field(serial_txt, "esp")

    summary = {
        "group": args.group, "iso": args.iso, "iso_sha": iso_sha,
        "pe": args.pe, "pe_sha": pe_sha,
        "pe_copy": pe_copy if os.path.exists(pe_copy) else None,
        "nm_copy": nm_copy if os.path.exists(nm_copy) else None,
        "crashed": crashed, "oversize": oversize,
        "eip": ("0x%x" % eip) if eip is not None else None,
        "esp": ("0x%x" % esp) if esp is not None else None,
        "trace_lines": trace_lines, "trace_gz_bytes": trace_gz_bytes,
        "trace": trace_gz, "serial": serial,
        "filter": "off" if args.no_filter else "on",
    }
    with open(os.path.join(out, "run-summary.json"), "w", encoding="utf-8") as f:
        json.dump(summary, f, ensure_ascii=False, indent=2)

    print("# 本窗：crashed=%s eip=%s esp=%s trace_lines=%d gzip=%d 字节"
          % (crashed, summary["eip"], summary["esp"], trace_lines, trace_gz_bytes))
    if oversize:
        print("# WARN: trace 超 500MB 中途停；同窗用 --no-filter(-d int,in_asm) 重跑。")
        return 4
    if crashed:
        print("# 结果：本窗抓到 #PF，trace 已存证 → 跑 pf_trace_analyze.py")
        return 0
    print("# 结果：本窗未崩（heisenbug，约 50% 命中）；trace 已存证，可复跑。")
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
