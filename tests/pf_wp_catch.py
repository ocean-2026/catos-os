#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_wp_catch.py — GDB-RSP 写保护点抓 #PF 野值的**写入者**（临时诊断，用完即摘）。

背景
----
trace 取证（pf-trace 两窗）已钉死：跳飞由 `_cpu_switch_to`（0x100025d）`ret`
从换入任务协作帧弹出保存 eip=0x2612xxxx，不是寄存器间接槽。被写坏的是 tid0
shell 自己的 boot 主栈（`[0x11d78a0,0x11db8a0)`）上的协作帧返回槽。本工具不
插桩、不重编：用 QEMU 自带 gdbstub（`-s`）在那几个返回槽上下**写 watchpoint**。

两种判读（命中与否都是决定性结果）
----------------------------------
* **命中**：PC 就是写者。PC 落在 `_cpu_switch_to`/`_schedule_to` → 保存协作帧
  按错偏移写；落在 `gui_frame`/`sh_paint`/`txt_*`/`memset`/`memcpy` 一类 → 栈被
  越界/批量写。
* **全程零命中**：槽不是本次运行被"写"进去的，而是**栈上遗留陈旧值被当成返回
  地址弹出**——帧模型/ksp 偏移错位，恢复时 esp 指到含旧 ISR 帧（里面有用户 eip）
  的位置。脚本据此打印 `NO-HIT => stale-slot-hypothesis`。

行为
----
* 串口 `GUI:frame` 计数到 `--min-frames`（默认 60）之后再下点，避免早期栈复用命中
  无关写；下点时刻与帧数写进日志。
* 命中后记录 `PC/slot/val/第几次命中`，自动重下点继续跑，最多记 `--max-hits`（默认
  8）次；崩溃（串口 PANIC）或超时即停。
* 尽力留证 `prev/next ksp`：从 nm 取 `_cur_task/_tasks/_idle_task_v` 地址，读
  ksp@0x2c / kstack_top@0x28 / resume_frame@0x30 / tid@0x00。

纪律
----
* 必须走 `tools/qemu_window.sh` flock 闸门（单实例），禁止裸跑、禁止 kill 他人 qemu。
* 目标是探针关对照 ISO（52ad9eea）/ PE（ef90781d），不要用探针版。
* 命中/停住后尽快读 PC + 槽值 + 符号，清点断开杀 qemu，避免卡死。
* 本脚本只准备 + 自测；放窗口后再实跑。

用法（闸门内，实跑）
--------------------
    sh tools/qemu_window.sh run pf-wp 12 -- \
        python3 tests/pf_wp_catch.py --group menu --out artifacts/gate/pf-wp-<ts>

自测（不起 QEMU）
------------------
    python3 tests/pf_wp_catch.py --dry-run
"""
import argparse
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (boot, find_qemu, force_text, kill_qemu,  # noqa: E402
                        wait_for_prompt, type_text, sendkey)  # noqa: E402
import pf_trace_analyze as ana  # noqa: E402

# 探针关 + 毒化关对照树（4827551e，detached，未提交）
CTRL_DIR = "/home/user/work/wt-pf-ctrl"
CTRL_ISO = os.path.join(CTRL_DIR, "kernel_v25", "catos.iso")
CTRL_PE = os.path.join(CTRL_DIR, "kernel_v25", "build", "kernel.pe")
CTRL_ISO_SHA = "52ad9eea"
CTRL_PE_SHA = "ef90781d"

# 窗2 现场 SP=0010:011daa38；覆盖前后各一格（i386 硬件最多 4 个 watchpoint）。
DEFAULT_WATCH = [0x011daa2c, 0x011daa30, 0x011daa34, 0x011daa38]

# task_t 字段偏移（见 task.h:64-134；ksp@0x2c 与现场 SP9=_tasks+0x2c 吻合）
OFF_TID = 0x00
OFF_STATE = 0x04
OFF_RING0 = 0x14
OFF_KSTACK_TOP = 0x28
OFF_KSP = 0x2c
OFF_RESUME_FRAME = 0x30
OFF_SPACE_DIR = 0x34
OFF_SPACE_PT = 0x38
# shell 主栈区间（trace 取证）。
BOOT_STACK_LO = 0x011d78a0
BOOT_STACK_HI = 0x011db8a0

PANIC_RE = re.compile(r"vector=0000000e|PANIC|eip=2612|check_exception")
FRAME_RE = re.compile(r"GUI:frame")


def parse_args(argv):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--iso", default=CTRL_ISO)
    ap.add_argument("--pe", default=CTRL_PE)
    ap.add_argument("--out", default=None, help="证据目录（默认 artifacts/gate/pf-wp-<ts>/）")
    ap.add_argument("--group", choices=["menu", "window"], default="menu")
    ap.add_argument("--port", type=int, default=4720, help="HMP monitor 端口（默认 4720）")
    ap.add_argument("--gdb-port", type=int, default=1234, help="gdbstub 端口（默认 1234）")
    ap.add_argument("--timeout", type=float, default=180.0,
                    help="下点后等待命中/崩溃超时秒数（默认 180）")
    ap.add_argument("--settle", type=float, default=6.0, help="进桌面/命令后留帧秒数")
    ap.add_argument("--min-frames", type=int, default=5,
                    help="串口 GUI:frame 计数达到该值后再下点（默认 5，刚过开机栈复用；"
                         "早期无害写由值判据记 benign 过滤）")
    ap.add_argument("--max-hits", type=int, default=40,
                    help="最多记录的非重复命中次数（默认 40；重复 benign 自动跳过不计）")
    ap.add_argument("--watch", default=None,
                    help="逗号分隔的 watchpoint 地址（hex，默认覆盖窗2 SP 前后各一格）")
    ap.add_argument("--dry-run", action="store_true",
                    help="只打印 watchpoint 地址/命令行/超时策略，不起 QEMU")
    return ap.parse_args(argv)


def default_out():
    return os.path.join(REPO, "artifacts", "gate",
                        "pf-wp-" + time.strftime("%Y%m%d-%H%M"))


def sha12(path):
    if not os.path.isfile(path):
        return None
    h = subprocess.run(["sha256sum", path], capture_output=True, text=True)
    return h.stdout.split()[0][:8] if h.returncode == 0 else None


def parse_watch(spec):
    if not spec:
        return list(DEFAULT_WATCH)
    out = []
    for tok in spec.split(","):
        tok = tok.strip()
        if tok:
            out.append(int(tok, 16))
    return out


def read_text(path):
    if not path or not os.path.exists(path):
        return ""
    try:
        return open(path, errors="ignore").read()
    except OSError:
        return ""


def frame_count(serial):
    if not os.path.exists(serial):
        return 0
    try:
        return len(FRAME_RE.findall(open(serial, errors="ignore").read()))
    except OSError:
        return 0


def serial_panic(serial):
    if not os.path.exists(serial):
        return False
    try:
        return bool(PANIC_RE.search(open(serial, errors="ignore").read()))
    except OSError:
        return False


# --------------------------------------------------------------------------
# 极简 GDB Remote Serial Protocol 客户端（纯 Python，不依赖 gdb）
# --------------------------------------------------------------------------
class RspError(Exception):
    pass


class Rsp:
    """只实现本场景需要的子集：握手 / 写 watchpoint / 继续 / 读寄存器 / 读内存。"""

    def __init__(self, host, port, timeout=10.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(timeout)

    @staticmethod
    def _cksum(payload: str) -> str:
        return "%02x" % (sum(payload.encode()) & 0xff)

    def _read_packet(self, timeout=None):
        old = self.sock.gettimeout()
        if timeout is not None:
            self.sock.settimeout(timeout)
        try:
            while True:
                ch = self.sock.recv(1)
                if not ch:
                    raise RspError("gdbstub 连接关闭")
                if ch in (b"+", b"-"):
                    continue
                if ch == b"$":
                    break
            body = b""
            while True:
                b = self.sock.recv(1)
                if not b:
                    raise RspError("gdbstub 包截断")
                if b == b"#":
                    self.sock.recv(2)
                    break
                body += b
            return body.decode("latin-1", "replace")
        finally:
            if timeout is not None:
                self.sock.settimeout(old)

    def _send(self, payload: str):
        self.sock.sendall(("$%s#%s" % (payload, self._cksum(payload))).encode())

    def _packet(self, payload: str) -> str:
        self._send(payload)
        return self._read_packet()

    def drain(self, timeout=0.3):
        """排空连接上残留的包（握手后可能滞留初始停住/特征包）。"""
        try:
            while True:
                self._read_packet(timeout=timeout)
        except (socket.timeout, RspError):
            pass

    def handshake(self):
        rep = self._packet("qSupported:xml-target-features+")
        self.drain()
        return rep

    def set_write_watch(self, addr, size=4):
        # Z2 = write watchpoint；回包必须是 OK。若串到特征包/错误包，重试一次。
        for _ in range(2):
            rep = self._packet("Z2,%08x,%d" % (addr, size))
            if rep == "OK":
                return rep
            self.drain()
        return rep

    def clear_watch(self, addr, size=4):
        return self._packet("z2,%08x,%d" % (addr, size))

    def cont(self):
        # 继续执行：优先 vCont 全线程续跑；停止包由 wait_stop 异步读取。
        self._send("vCont;c")

    @staticmethod
    def _hex_words(raw):
        try:
            bs = bytes.fromhex(raw)
        except ValueError:
            return []
        return [int.from_bytes(bs[i:i + 4], "little")
                for i in range(0, len(bs) - 3, 4)]

    def read_regs(self):
        regs = self._hex_words(self._packet("g"))
        eip = regs[8] if len(regs) > 8 else None
        return regs, eip

    def read_mem(self, addr, size=4):
        raw = self._packet("m%08x,%d" % (addr, size))
        try:
            return int.from_bytes(bytes.fromhex(raw)[:size], "little")
        except ValueError:
            return None

    def read_words(self, addr, n):
        return [self.read_mem(addr + 4 * i, 4) for i in range(n)]

    def read_block(self, addr, length):
        """读一段内存，返回小端 int 字列表；读不到的字记 None。"""
        raw = self._packet("m%08x,%d" % (addr, length))
        try:
            bs = bytes.fromhex(raw)
        except ValueError:
            return [None] * (length // 4)
        return [int.from_bytes(bs[i:i + 4], "little")
                for i in range(0, len(bs) - 3, 4)]

    def wait_stop(self, deadline):
        """阻塞到停住（T/S 包）或超时。返回 (reply, watch_hit_addr)。"""
        while time.time() < deadline:
            try:
                body = self._read_packet(timeout=1.0)
            except socket.timeout:
                continue
            except RspError:
                return None, None
            if body[:1] in ("T", "S"):
                m = re.search(r"watch[=:]([0-9a-f]+)", body)
                hit = int(m.group(1), 16) if m else None
                return body, hit
        return None, None

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


REG_NAMES = ["eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
             "eip", "eflags", "cs", "ss", "ds", "es", "fs", "gs"]


def drive_menu_pre(sock, settle):
    """只到桌面/菜单展开，不按触发键（down 留到下点之后）。"""
    force_text(sock, settle=10.0)
    if not wait_for_prompt(sock, timeout=90.0):
        return False
    type_text(sock, "gui shot-menu-geo")
    sendkey(sock, "ret", 1.0)
    time.sleep(settle)
    return True


def drive_menu_trigger(sock):
    sendkey(sock, "down", 0.6)
    time.sleep(1.0)


def drive_window_pre(sock, settle):
    force_text(sock, settle=10.0)
    if not wait_for_prompt(sock, timeout=90.0):
        return False
    type_text(sock, "gui")
    sendkey(sock, "ret", 1.0)
    time.sleep(8.0)
    return True


def drive_window_trigger(sock):
    sendkey(sock, "alt-t", 0.6)
    sendkey(sock, "ret", 0.8)
    time.sleep(2.0)


# USER_EXT 区间（paging.h:119-120）；野值签名 0x2612??0c（PDE152，低字节 0x0c）。
# 命中写进任一形态才算候选野指；正常 call/push 写栈槽的值记 benign。
USER_EXT_LO = 0x2400000
USER_EXT_HI = 0x2800000
WILD_PREFIX = 0x26120000
WILD_LO_MASK = 0xff
WILD_LO_BYTE = 0x0c


def is_wild(v):
    if v is None:
        return False
    if USER_EXT_LO <= v < USER_EXT_HI:
        return True
    return (v & 0xffff0000) == WILD_PREFIX and (v & WILD_LO_MASK) == WILD_LO_BYTE


def ksp_snapshot(rsp, name_to_addr):
    """尽力读 cur_task / tasks[0] / idle 的 ksp 字段；读不到就记 null。"""
    snap = {}
    if not name_to_addr:
        return {"note": "无符号表"}

    def read_task(label, task_addr):
        if not task_addr:
            snap[label] = None
            return
        try:
            tid = rsp.read_mem(task_addr + OFF_TID, 4)
            ring0 = rsp.read_mem(task_addr + OFF_RING0, 4)
            kt = rsp.read_mem(task_addr + OFF_KSTACK_TOP, 4)
            ksp = rsp.read_mem(task_addr + OFF_KSP, 4)
            rf = rsp.read_mem(task_addr + OFF_RESUME_FRAME, 4)
            sdir = rsp.read_mem(task_addr + OFF_SPACE_DIR, 4)
            snap[label] = {
                "task": "0x%08x" % task_addr,
                "tid": tid,
                "ring0": ring0,
                "kstack_top": ("0x%08x" % kt) if kt is not None else None,
                "ksp": ("0x%08x" % ksp) if ksp is not None else None,
                "resume_frame": rf,
                "space_dir": ("0x%08x" % sdir) if sdir is not None else None,
            }
        except (RspError, OSError) as e:
            snap[label] = {"error": str(e)}

    cur_ptr = name_to_addr.get("_cur_task")
    tasks_arr = name_to_addr.get("_tasks")
    idle = name_to_addr.get("_idle_task_v")
    try:
        cur_addr = rsp.read_mem(cur_ptr, 4) if cur_ptr else None
        read_task("cur_task", cur_addr)
        read_task("tasks[0]", tasks_arr)
        read_task("idle", idle)
    except (RspError, OSError) as e:
        snap["read_error"] = str(e)
    return snap


# 崩溃现场栈窗口（野槽 0x011daa34 前后）。
CRASH_STACK_LO = 0x011da9f0
CRASH_STACK_HI = 0x011daa60
WILD_SLOT = 0x011daa34


def stack_dump(rsp):
    words = {}
    for a in range(CRASH_STACK_LO, CRASH_STACK_HI + 4, 4):
        words["0x%08x" % a] = rsp.read_mem(a, 4)
    return words


def ebp_chain(rsp, regs, addrs, rows):
    chain = []
    ebp = regs[5] if len(regs) > 5 else None
    seen = set()
    for lvl in range(8):
        if ebp is None or ebp in seen or not (0x011d7000 <= ebp <= 0x011dc000):
            break
        seen.add(ebp)
        ret = rsp.read_mem(ebp + 4, 4)
        nxt = rsp.read_mem(ebp, 4)
        chain.append({
            "lvl": lvl,
            "ebp": "0x%08x" % ebp,
            "ret": ("0x%08x" % ret) if ret is not None else None,
            "ret_sym": ana.fmt_sym(addrs, rows, ret) if ret is not None else "?",
            "saved_ebp": ("0x%08x" % nxt) if nxt is not None else None,
        })
        ebp = nxt
    return chain


def scan_residual(rsp):
    """扫主栈残留 USER_EXT / 0x2612?? 字（不等崩溃，随时可做）。"""
    hits = []
    chunk = 256
    a = BOOT_STACK_LO
    while a < BOOT_STACK_HI:
        length = min(chunk, BOOT_STACK_HI - a)
        words = rsp.read_block(a, length)
        for i, v in enumerate(words):
            if v is None:
                continue
            in_ext = USER_EXT_LO <= v < USER_EXT_HI
            sig = (v & 0xffff0000) == WILD_PREFIX
            if in_ext or sig:
                hits.append({
                    "addr": "0x%08x" % (a + 4 * i),
                    "val": "0x%08x" % v,
                    "wild_sig": sig and (v & 0xff) == WILD_LO_BYTE,
                })
        a += chunk
    return hits


def crash_dump(rsp, name_to_addr, regs, addrs, rows):
    esp = regs[4] if len(regs) > 4 else None
    d = {"stack": stack_dump(rsp), "ksp": ksp_snapshot(rsp, name_to_addr),
         "ebp_chain": ebp_chain(rsp, regs, addrs, rows),
         "residual": scan_residual(rsp)}
    if esp is not None:
        d["esp"] = "0x%08x" % esp
        # rtc_read 局部带 [esp0-0x7c, esp0-0x10)；esp0≈0x11daa94 → [aa18,aa84)。
        d["esp_in_rtc_frame"] = 0x011daa18 <= esp <= 0x011daa84
    cur = d["ksp"].get("cur_task") or {}
    kspv = cur.get("ksp")
    if kspv and isinstance(kspv, str):
        kv = int(kspv, 16)
        d["ksp_plus10"] = "0x%08x" % (kv + 0x10)
        d["wild_slot_is_ksp10"] = (kv + 0x10) == WILD_SLOT
    return d


def main(argv):
    args = parse_args(argv)
    out = os.path.abspath(args.out or default_out())
    watches = parse_watch(args.watch)
    serial = os.path.join(out, "serial-%s.log" % args.group)

    iso_sha = sha12(args.iso)
    pe_sha = sha12(args.pe)
    print("# PF watchpoint 取证（GDB-RSP 写保护点）")
    print("# 证据目录：%s" % out)
    print("# ISO=%s sha=%s" % (args.iso, iso_sha))
    print("# PE =%s sha=%s" % (args.pe, pe_sha))
    print("# group=%s  gdb-port=%d  timeout=%.0fs  min-frames=%d  max-hits=%d"
          % (args.group, args.gdb_port, args.timeout, args.min_frames, args.max_hits))
    print("# watchpoints:")
    for a in watches:
        print("   Z2,0x%08x,4  (写观察)" % a)

    if iso_sha and iso_sha != CTRL_ISO_SHA:
        print("# WARN: ISO 短 sha=%s 与对照 %s 不符。" % (iso_sha, CTRL_ISO_SHA),
              file=sys.stderr)

    extra = ["-s", "-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
             "-serial", "file:" + serial]
    print("# QEMU extra_args: %s" % " ".join(extra))

    if args.dry_run:
        print("# RSP 握手包：qSupported:xml-target-features+")
        for a in watches:
            print("# 下点包：Z2,%08x,4" % a)
        print("# 继续包：c；命中后 g(读寄存器) / m(读内存)；重下点 z2→Z2")
        print("# 停住/崩溃后读 ksp@0x2c / kstack_top@0x28 / resume_frame@0x30")
        print("# dry-run：不起 QEMU。")
        return 0

    os.makedirs(out, exist_ok=True)
    pe_copy = os.path.join(out, "kernel.pe.ctrl")
    nm_copy = os.path.join(out, "nm-ctrl.txt")
    shutil.copy2(args.pe, pe_copy)
    with open(nm_copy, "w", encoding="utf-8") as f:
        subprocess.run(["nm", "-n", args.pe], stdout=f, check=True)
    if sha12(pe_copy) != CTRL_PE_SHA:
        print("# WARN: PE 短 sha 与对照 %s 不符。" % CTRL_PE_SHA, file=sys.stderr)

    addrs, rows, src, _ind = ana.load_symbols(args.pe, out)
    name_to_addr = {name: addr for addr, _, name in rows}

    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    if not qemu:
        print("FAIL: qemu-system-i386 not found")
        return 3
    print("# qemu=%s" % qemu)

    proc, sock = boot(qemu, args.iso, args.port, extra_args=extra)
    rsp = None
    hits = []
    final = {"crashed": False, "hits": hits, "ksp": None, "armed": None}
    try:
        trig = drive_menu_trigger if args.group == "menu" else drive_window_trigger

        # 等 shell 就绪标记（不依赖被全屏菜单遮住的提示符正则）。
        ready_dl = time.time() + 30.0
        while time.time() < ready_dl:
            if "shell prompt ready" in read_text(serial) or serial_panic(serial):
                break
            time.sleep(0.5)
        # 开菜单/进桌面：画帧循环由这条命令触发，必须在帧同步之前发出。
        if args.group == "menu":
            type_text(sock, "gui shot-menu-geo")
            sendkey(sock, "ret", 1.0)
        else:
            type_text(sock, "gui")
            sendkey(sock, "ret", 1.0)
        time.sleep(args.settle)

        # 帧计数同步：等 GUI:frame 到阈值再下点；提前崩则记录，下点窗口/帧数写进日志。
        sync_deadline = time.time() + 30.0
        frames = 0
        while time.time() < sync_deadline:
            frames = frame_count(serial)
            if serial_panic(serial) or frames >= args.min_frames:
                break
            time.sleep(0.5)
        print("# 下点前 GUI:frame=%d（阈值 %d）panic=%s"
              % (frames, args.min_frames, serial_panic(serial)))

        rsp = Rsp("127.0.0.1", args.gdb_port, timeout=10.0)
        rsp.handshake()
        baseline = {"0x%08x" % a: rsp.read_mem(a, 4) for a in watches}
        arm_replies = {}
        for a in watches:
            reply = rsp.set_write_watch(a, 4)
            arm_replies["0x%08x" % a] = reply
            print("# 下点 0x%08x -> %s" % (a, reply or "OK"))
        final["armed"] = {"ts": time.strftime("%Y-%m-%d %H:%M:%S"),
                          "gui_frames": frames,
                          "replies": arm_replies,
                          "baseline": baseline,
                          "watchpoints": ["0x%08x" % a for a in watches]}

        rsp.cont()
        # 观察点挂上之后，再发触发键（menu=down / window=alt-t+ret）。
        trig(sock)
        stop_deadline = time.time() + args.timeout
        seen_benign = set()
        final["benign_skipped"] = 0

        def dump():
            with open(os.path.join(out, "wp-hit.json"), "w",
                      encoding="utf-8") as f:
                json.dump(final, f, ensure_ascii=False, indent=2)

        def serial_eip():
            txt = read_text(serial)
            m = re.search(r"\beip=([0-9a-f]+)", txt)
            return int(m.group(1), 16) if m else None

        regs = []
        while len(hits) < args.max_hits and time.time() < stop_deadline:
            body, watch_addr = rsp.wait_stop(min(time.time() + 2.0, stop_deadline))
            if body is None:
                if serial_panic(serial):
                    final["crashed"] = True
                    eip = serial_eip()
                    hits.append({
                        "n": len(hits) + 1, "ts": time.strftime("%Y-%m-%d %H:%M:%S"),
                        "pc": ("0x%08x" % eip) if eip is not None else None,
                        "pc_symbol": ana.fmt_sym(addrs, rows, eip) if eip else "?",
                        "hit_slot": None, "hit_value": None, "role": "trap",
                        "slot_values": {}, "ksp": None, "regs": {},
                        "stop_reply": "serial-panic (stub 未停住)",
                    })
                    dump()
                continue
            if serial_panic(serial):
                final["crashed"] = True
            try:
                regs, eip = rsp.read_regs()
                slot_vals = {"0x%08x" % a: rsp.read_mem(a, 4) for a in watches}
            except (RspError, OSError):
                regs, eip, slot_vals = [], serial_eip(), {}
            pc_sym = ana.fmt_sym(addrs, rows, eip) if eip is not None else "?"
            hit_slot = ("0x%08x" % watch_addr) if watch_addr else None
            hit_val = slot_vals.get(hit_slot)
            # 停止包不带 watch 地址时，用基线差值兜底定位被写槽。
            if hit_slot is None:
                changed = [k for k, v in slot_vals.items()
                           if v is not None and baseline.get(k) is not None
                           and v != baseline.get(k)]
                if changed:
                    hit_slot = changed[0]
                    hit_val = slot_vals.get(hit_slot)
            if hit_slot is None:
                role = "trap"
            elif is_wild(hit_val):
                role = "CANDIDATE-WRITER"
            else:
                role = "benign"
            # 重复的 benign（同 PC/槽/值，即 paint 自身帧反复写）不占记录、不重复快照。
            if role == "benign":
                bkey = (eip, hit_slot, hit_val)
                if bkey in seen_benign:
                    final["benign_skipped"] += 1
                    for a in watches:
                        try:
                            rsp.clear_watch(a, 4)
                            rsp.set_write_watch(a, 4)
                        except (RspError, OSError):
                            pass
                    rsp.cont()
                    continue
                seen_benign.add(bkey)
            try:
                ksp = ksp_snapshot(rsp, name_to_addr)
            except (RspError, OSError):
                ksp = {"note": "ksp 读取失败"}
            rec = {
                "n": len(hits) + 1,
                "ts": time.strftime("%Y-%m-%d %H:%M:%S"),
                "pc": ("0x%08x" % eip) if eip is not None else None,
                "pc_symbol": pc_sym,
                "hit_slot": hit_slot,
                "hit_value": ("0x%08x" % hit_val) if hit_val is not None else None,
                "role": role,
                "slot_values": slot_vals,
                "ksp": ksp,
                "regs": {REG_NAMES[i]: ("0x%08x" % regs[i])
                         for i in range(min(len(regs), len(REG_NAMES)))},
                "stop_reply": body,
            }
            if role == "CANDIDATE-WRITER":
                try:
                    rec["stack"] = stack_dump(rsp)
                except (RspError, OSError):
                    rec["stack"] = None
            hits.append(rec)
            dump()
            print("# 命中 #%d [%s] PC=%s %s slot=%s val=%s"
                  % (rec["n"], role, rec["pc"], pc_sym, hit_slot,
                     rec["hit_value"]))

            if final["crashed"] or len(hits) >= args.max_hits:
                break
            # 重下点继续（watchpoint 通常保持武装；防御性清后重设）。
            for a in watches:
                try:
                    rsp.clear_watch(a, 4)
                    rsp.set_write_watch(a, 4)
                except (RspError, OSError):
                    pass
            rsp.cont()

        # 停住后尽力留证 ksp + 崩溃整段栈 dump + ebp 链。
        if rsp is not None:
            try:
                final["ksp"] = ksp_snapshot(rsp, name_to_addr)
            except (RspError, OSError):
                final["ksp"] = {"note": "ksp 读取失败"}
            try:
                final["residual"] = scan_residual(rsp)
            except (RspError, OSError) as e:
                final["residual"] = {"error": str(e)}
            if final["crashed"]:
                try:
                    final["crash_dump"] = crash_dump(
                        rsp, name_to_addr, regs, addrs, rows)
                except (RspError, OSError) as e:
                    final["crash_dump"] = {"error": str(e)}
        dump()

        if not hits:
            print("NO-HIT => stale-slot-hypothesis")
            print("# 槽在本运行内未被写；陈旧值被当返回地址弹出，指向帧模型/ksp 偏移错位。")
            return 1
        cands = [h for h in hits if h["role"] == "CANDIDATE-WRITER"]
        print("# 共记录 %d 次命中；CANDIDATE-WRITER=%d；崩溃=%s。见 wp-hit.json"
              % (len(hits), len(cands), final["crashed"]))
        for c in cands:
            print("# 候选写者：#%d PC=%s %s slot=%s val=%s"
                  % (c["n"], c["pc"], c["pc_symbol"], c["hit_slot"], c["hit_value"]))
        return 0
    finally:
        if rsp is not None:
            try:
                for a in watches:
                    rsp.clear_watch(a, 4)
            except RspError:
                pass
            rsp.close()
        kill_qemu(proc)
        time.sleep(1.0)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
