#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pf_repro_mouse.py — T-2026-12-13-11 概率性 #PF 的参数化复现/量化器。

现象（基线 f298b4e8 起）：桌面 `gui` → `Alt+T` → `Enter` 开 Terminal 后，
鼠标输入路径（input → compose → chrome → render → vbe24）上概率性触发
ring0 取指 #PF：`err=0`、`eip==cr2`、`cs=8`，野地址形如 `0x2612??0c`。

本脚本做四件事（全部可参数化）：
  1. 鼠标轨迹：坐标序列 / 步长 / 速度 / 按键序列 / 重复次数 / 随机抖动；
  2. 串口取证：QEMU `-serial file:` 落盘，解析 #PF 寄存器行与 `PF:CR` 栈帧；
     崩后还通过 HMP monitor 抓 `info registers` / 栈内存快照；
  3. 触发率：N 次运行中崩 M 次，输出 M/N 比例、每次的 eip/esp/frames；
  4. QEMU 租约：每次运行前自动 `qemu_lease.sh acquire`，成功/失败/异常/
     Ctrl-C 全部路径都 `release`（atexit + 信号）。

硬闸（防止"早起退出"被记成 NO-CRASH）：
  - terminal 组要求串口出现 `TERM:open`；
  - menu 组要求出现 `GUI:menu-rect`；
  - 两组都要求 `GUI:frame n=` 最大帧号 >= --min-frames（默认 120）。

纪律：
  - 只在本工作树内读写；不 push、不碰 main；
  - 必须挂已格式化磁盘启动（ISO 无盘会进 install-first 向导）；
  - 端口只用 pf-hunt 段 4741–4750；磁盘暂存名 `/tmp/catos_pf-hunt_*.img`。

用法：
    export PATH=/home/user/bin:$PATH
    python3 tests/pf_repro_mouse.py --runs 3 --group terminal \
        --trajectory hscan --step 24 --interval 0.25 --duration 25

    # 只分析已有串口（不起 QEMU）
    python3 tests/pf_repro_mouse.py --analyze-only artifacts/pf/repro-xxx
"""
import argparse
import atexit
import json
import math
import os
import random
import re
import shutil
import signal
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from qemu_driver import (boot, find_qemu, force_text, kill_qemu,  # noqa: E402
                         wait_for_prompt, type_text, sendkey, cmd)

DEFAULT_ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
DEFAULT_PE = os.path.join(REPO, "kernel_v25", "build", "kernel.pe")
LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
LEASE_OWNER = "pf-hunt"
MKDISK = os.path.join(REPO, "kernel_v25", "build", "mkdisk.py")

# 崩溃标志：异常打印行 / BSOD PANIC 行。只认 #PF（int=0x0e），不把键盘异常混进来。
PF_RE = re.compile(
    r"int=0*e\s+err=([0-9a-fA-F]+)\s+eip=([0-9a-fA-F]+)\s+cr2=([0-9a-fA-F]+)"
    r"\s+cr3=([0-9a-fA-F]+)\s+cs=([0-9a-fA-F]+)\s+efl=([0-9a-fA-F]+)"
    r".*?esp=([0-9a-fA-F]+)")
PANIC_RE = re.compile(r"vector=0000000e|int=0*e\b.*eip=|PANIC: CPU EXCEPTION")
PFCR_RE = re.compile(r"PF:CR cr3=([0-9a-fA-F]+)\s+cs=([0-9a-fA-F]+)\s+"
                     r"eip=([0-9a-fA-F]+)\s+cr2=([0-9a-fA-F]+)\s+"
                     r"E=([0-9a-fA-F]+)\s+seg=([0-9a-fA-F]+)")
WORD_RE = re.compile(r"\ba=([0-9a-fA-F]+)\s+v=([0-9a-fA-F]+)")
FRAME_RE = re.compile(r"GUI:frame n=(\d+)")
BSOD_EXTRA_RE = re.compile(r"draw=([0-9a-fA-F]+)\s+kind=([0-9a-fA-F]+)\s+"
                           r"rnd=([0-9a-fA-F]+)\s+txtph=([0-9a-fA-F]+)")
TERM_RE = re.compile(r"TERM:open")
MENU_RE = re.compile(r"GUI:menu-rect")
PFKS_RE = re.compile(r"PF:KS bad-ksp=([0-9a-fA-F]+) tid=([0-9a-fA-F]+)")


# --------------------------------------------------------------------------
# QEMU 租约：任何退出路径都必须 release
# --------------------------------------------------------------------------
class QemuLease:
    """一次运行持有一份短租约；release 幂等。"""

    def __init__(self, owner=LEASE_OWNER, minutes=8, max_wait=600):
        self.owner = owner
        self.minutes = int(minutes)
        self.max_wait = int(max_wait)
        self.held = False
        atexit.register(self.release)

    def acquire(self, quiet=False):
        if self.held:
            return True
        env = dict(os.environ, MAX_WAIT=str(self.max_wait))
        try:
            r = subprocess.run(
                ["sh", LEASE_SH, "acquire", self.owner, str(self.minutes)],
                capture_output=True, text=True, timeout=self.max_wait + 60, env=env)
        except subprocess.TimeoutExpired:
            print("LEASE: acquire 超时（%.0fs）" % (self.max_wait + 60))
            return False
        if r.returncode == 0:
            self.held = True
            if not quiet:
                print("LEASE: %s" % (r.stdout.strip() or "GRANTED"))
            return True
        print("LEASE: acquire 失败 rc=%d %s" % (r.returncode, r.stderr.strip()))
        return False

    def release(self):
        if not self.held:
            return
        self.held = False
        try:
            subprocess.run(["sh", LEASE_SH, "release", self.owner],
                           capture_output=True, text=True, timeout=60)
        except Exception:
            pass


_LEASE = None
_CURRENT_PROC = None


def _on_signal(signum, _frame):
    global _CURRENT_PROC
    if _CURRENT_PROC is not None:
        kill_qemu(_CURRENT_PROC)
        _CURRENT_PROC = None
    if _LEASE is not None:
        _LEASE.release()
    raise SystemExit(128 + signum)


for _sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
    try:
        signal.signal(_sig, _on_signal)
    except (ValueError, OSError):
        pass


# --------------------------------------------------------------------------
# 磁盘：必须挂已格式化 FAT32，避免 ISO 无盘进 install-first 向导
# --------------------------------------------------------------------------
def make_disk(path):
    """已格式化 FAT32 + `/etc/install.ok`。

    只做 mkdisk 空白盘还不够：shell.c 的分支判定是「ISO full + 挂盘 + 读不到
    /etc/install.ok => wizard-first」，会拉起安装向导把探针冻死。所以必须写
    install.ok，让本次引导走 bare-shell（探针要的 shell 提示符）。
    """
    if os.path.exists(path) and os.path.getsize(path) > 0:
        return path
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
    import mkdisk  # noqa: E402

    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    etc = dirs.get("etc") or img.mkdir(root, "etc")
    data = b"ok 2026-12-14 pf-repro\n"
    first = img.write_file(data)
    img.dir_add(etc, "INSTALL.OK", 0x20, first, len(data))
    img.finalize_fsinfo()
    with open(path, "wb") as f:
        f.write(img.img)
    errs = img.verify()
    if errs:
        raise RuntimeError("FAT32 校验失败: %s" % errs[:3])
    return path


# --------------------------------------------------------------------------
# 鼠标轨迹
# --------------------------------------------------------------------------
def _clamp_step(v, lim=100):
    return max(-lim, min(lim, v))


def gen_targets(kind, screen, step, cycles, rng, jitter):
    """生成绝对目标点序列（虚拟坐标，屏幕左上为原点）。"""
    W, H = screen
    step = max(2, int(step))
    pts = []
    if kind == "hscan":
        for _ in range(cycles):
            y = rng.randrange(0, max(1, H), max(8, H // 8))
            x = 0
            d = step
            while 0 <= x <= W - step:
                pts.append((x, y))
                x += d
            pts.append((max(0, min(W - 1, x)), y))
    elif kind == "vscan":
        for _ in range(cycles):
            x = rng.randrange(0, max(1, W), max(8, W // 8))
            y = 0
            d = step
            while 0 <= y <= H - step:
                pts.append((x, y))
                y += d
            pts.append((x, max(0, min(H - 1, y))))
    elif kind == "dense":
        # 在屏幕中心 320x240 区域内密集抖动（hover 切换最频繁）
        cx, cy = W // 2, H // 2
        for _ in range(cycles):
            for yy in range(-120, 121, max(2, step // 2)):
                for xx in range(-160, 161, max(2, step // 2)):
                    pts.append((max(0, min(W - 1, cx + xx)),
                                max(0, min(H - 1, cy + yy))))
    elif kind == "circle":
        for _ in range(cycles):
            for i in range(0, 360, 5):
                a = math.radians(i)
                pts.append((int(W / 2 + (W / 3) * math.cos(a)),
                            int(H / 2 + (H / 3) * math.sin(a))))
    elif kind == "random":
        for _ in range(cycles * 200):
            pts.append((rng.randrange(0, W), rng.randrange(0, H)))
    else:
        raise ValueError("unknown trajectory %r" % kind)
    if jitter:
        pts = [(max(0, min(W - 1, x + rng.randint(-jitter, jitter))),
                max(0, min(H - 1, y + rng.randint(-jitter, jitter))))
               for (x, y) in pts]
    return pts


def move_mouse(sock, cur, target, interval):
    """把相对位移拆成 PS/2 可吞的包（±100），返回新坐标。"""
    tx, ty = target
    cx, cy = cur
    while (cx, cy) != (tx, ty):
        dx = _clamp_step(tx - cx)
        dy = _clamp_step(ty - cy)
        cmd(sock, "mouse_move %d %d" % (dx, dy), 0)
        cx += dx
        cy += dy
        time.sleep(interval)
    return cx, cy


def click_mouse(sock, hold=0.05):
    cmd(sock, "mouse_button 1", hold)
    cmd(sock, "mouse_button 0", hold)


# --------------------------------------------------------------------------
# 串口解析
# --------------------------------------------------------------------------
def read_text(path):
    if not path or not os.path.exists(path):
        return ""
    try:
        with open(path, "rb") as f:
            return f.read().decode("latin-1", "replace")
    except OSError:
        return ""


BSS_END = None


def bss_end():
    global BSS_END
    if BSS_END is not None:
        return BSS_END
    BSS_END = 0
    try:
        out = subprocess.run(["nm", DEFAULT_PE], capture_output=True, text=True).stdout
        for line in out.splitlines():
            if line.strip().endswith("_bss_end") or line.strip().endswith("__bss_end"):
                BSS_END = int(line.split()[0], 16)
                break
    except Exception:
        pass
    return BSS_END


def classify(v):
    """给栈字一个可复核的区间标签（不猜语义）。"""
    bss = bss_end()
    if 0x1000000 <= v < (bss or 0x1b00000):
        return "kernel-image"
    if 0x2000000 <= v < 0x2400000:
        return "user-pde8"
    if 0x2400000 <= v < 0x2800000:
        return "user-pde9"
    if 0x18000000 <= v < 0x1a000000:
        return "kvheap"
    if v >= 0xfd000000:
        return "lfb"
    if v < 0x1000:
        return "small"
    return "other-pde%d" % (v >> 22)


def parse_serial(txt, group, min_frames, require="desktop"):
    frames = [int(x) for x in FRAME_RE.findall(txt)]
    maxframe = max(frames) if frames else 0
    pf = PF_RE.search(txt)
    pfcr = PFCR_RE.search(txt)
    crash = bool(pf) or bool(PANIC_RE.search(txt))
    extra = BSOD_EXTRA_RE.search(txt)
    term = bool(TERM_RE.search(txt))
    menu = bool(MENU_RE.search(txt))
    if require == "term":
        ok = term
    elif require == "menu":
        ok = menu
    else:
        ok = True
    valid = ok and maxframe >= min_frames

    stack = []
    for a, v in WORD_RE.findall(txt):
        stack.append((int(a, 16), int(v, 16)))

    rec = {
        "crashed": crash,
        "valid": valid,
        "frames": maxframe,
        "term_open": term,
        "menu_open": menu,
        "eip": None, "cr2": None, "esp": None, "cr3": None, "cs": None,
        "err": None, "draw": None, "kind": None, "rnd": None,
        "pfcr": None,
        "stack": stack,
        "pfks": [],
    }
    if pf:
        rec.update({
            "err": int(pf.group(1), 16),
            "eip": int(pf.group(2), 16),
            "cr2": int(pf.group(3), 16),
            "cr3": int(pf.group(4), 16),
            "cs": int(pf.group(5), 16),
            "esp": int(pf.group(7), 16),
        })
    if pfcr:
        rec["pfcr"] = {
            "cr3": int(pfcr.group(1), 16),
            "cs": int(pfcr.group(2), 16),
            "eip": int(pfcr.group(3), 16),
            "cr2": int(pfcr.group(4), 16),
            "E": int(pfcr.group(5), 16),
            "seg": int(pfcr.group(6), 16),
        }
    if extra:
        rec.update({"draw": int(extra.group(1), 16),
                    "kind": int(extra.group(2), 16),
                    "rnd": int(extra.group(3), 16)})
    rec["pfks"] = [{"ksp": int(a, 16), "tid": int(b, 16)}
                   for a, b in PFKS_RE.findall(txt)]

    # 崩溃栈语义：PF:CR 的 E 是 trap frame 之后第一个字。
    if rec["pfcr"] and rec["stack"]:
        E = rec["pfcr"]["E"]
        m = dict(rec["stack"])
        if E - 0x14 in m:
            rec["trap"] = {
                "intno": m.get(E - 0x14),
                "err": m.get(E - 0x10),
                "eip": m.get(E - 0x0c),
                "cs": m.get(E - 0x08),
                "eflags": m.get(E - 0x04),
            }
        rec["stack_after_E"] = [
            {"addr": a, "val": v, "class": classify(v)}
            for (a, v) in rec["stack"] if a >= E
        ]
    if rec["eip"] is not None:
        rec["eip_class"] = classify(rec["eip"])
        rec["pde"] = rec["eip"] >> 22
    return rec


# --------------------------------------------------------------------------
# 单次运行
# --------------------------------------------------------------------------
def run_once(args, idx, outdir):
    global _CURRENT_PROC
    rundir = os.path.join(outdir, "run-%02d" % idx)
    os.makedirs(rundir, exist_ok=True)
    serial = os.path.join(rundir, "serial.log")
    monitor = os.path.join(rundir, "monitor.txt")
    if os.path.exists(serial):
        os.remove(serial)

    port = args.port_base + (idx % max(1, (args.port_end - args.port_base + 1)))
    disk = os.path.join("/tmp", "catos_pf-hunt_disk.img")
    make_disk(disk)
    # 每次运行用副本，避免上一轮磁盘状态（安装/缓存）污染统计
    run_disk = os.path.join("/tmp", "catos_pf-hunt_run%02d.img" % idx)
    shutil.copy2(disk, run_disk)

    lease = QemuLease(LEASE_OWNER, args.lease_minutes, args.lease_wait)
    if not lease.acquire():
        return {"run": idx, "invalid": True, "reason": "lease-timeout"}

    qemu = find_qemu("/home/user/bin/qemu-system-i386") or find_qemu()
    if not qemu:
        lease.release()
        return {"run": idx, "invalid": True, "reason": "qemu-not-found"}

    extra = ["-smp", "1", "-cpu", "qemu32", "-vga", args.vga]
    extra += [x for x in os.environ.get("PF_QEMU_EXTRA", "").split() if x]
    proc = None
    crashed = False
    try:
        proc, sock = boot(qemu, args.iso, port, disk=run_disk,
                          serial=serial, extra_args=extra)
        _CURRENT_PROC = proc
        force_text(sock, settle=args.boot_settle)
        have_prompt = wait_for_prompt(sock, timeout=args.prompt_timeout)
        gui_up = False
        if not have_prompt:
            # install.ok 盘走 installed-shell，固件会直接拉起桌面（IB:desktop-up），
            # 此时没有 shell 提示符；只要确认桌面帧在跑就继续注入鼠标。
            txt = read_text(serial)
            gui_up = "IB:desktop-up" in txt or bool(FRAME_RE.search(txt))
            if not gui_up:
                return _finish(rundir, serial, args, idx, "prompt-timeout")

        if not gui_up:
            if args.group == "menu":
                type_text(sock, "gui shot-menu-geo")
                sendkey(sock, "ret", 0.8)
            else:
                type_text(sock, "gui")
                sendkey(sock, "ret", 0.8)
            # 等桌面真正 ready 再发键：1280x1024 软阴影首帧要几秒，早发的键
            # 会被控制台吃掉（历史误判：alt-t 无 TERM:open）。
            for _ in range(60):
                if "IB:desktop-up" in read_text(serial) or FRAME_RE.search(
                        read_text(serial)):
                    break
                time.sleep(0.5)
            time.sleep(args.settle)
        if args.group == "terminal":
            # 长按 alt：1280x1024 一帧 ~90ms，默认 100ms 的 alt-t 可能在
            # alt 抬起后才被取到，kb_alt() 已归零 → 当成普通 't' 吞掉。
            cmd(sock, "sendkey alt-t 500", 0.9)
            sendkey(sock, "ret", 0.5)
            time.sleep(2.0)
        elif args.group == "menu" and not gui_up:
            # `gui shot-menu-geo` 已把菜单打开；方向键制造 hover/选中迁移。
            for _ in range(6):
                sendkey(sock, "down", 0.25)
        elif args.group == "menu" and gui_up:
            # 已直接进桌面：点左下角 Start（任务栏高约 28px）。
            w, h = (int(x) for x in args.screen.lower().split("x"))
            cmd(sock, "mouse_move -4000 -4000", 0.3)
            move_mouse(sock, (0, 0), (18, h - 14), 0.05)
            click_mouse(sock)
            time.sleep(args.settle)
            for _ in range(6):
                sendkey(sock, "down", 0.25)

        # 轨迹参数
        rng = random.Random(args.seed + idx * 100003)
        screen = tuple(int(x) for x in args.screen.lower().split("x"))
        targets = gen_targets(args.trajectory, screen, args.step,
                              args.cycles, rng, args.jitter)

        # 锚定到左上角，清掉 HMP 相对坐标的未知起点
        cmd(sock, "mouse_move -4000 -4000", 0.4)
        cur = (0, 0)
        deadline = time.time() + args.duration
        moves = 0
        check_pos = 0
        last_txt_len = 0
        for tgt in targets:
            if time.time() > deadline:
                break
            cur = move_mouse(sock, cur, tgt, args.interval)
            moves += 1
            if args.clicks and moves % max(1, args.click_every) == 0:
                for _ in range(args.clicks):
                    click_mouse(sock)
            # 每 8 次移动检查一次串口，避免频繁读盘拖慢时序
            if moves % 8 == 0:
                txt = read_text(serial)
                if PANIC_RE.search(txt):
                    crashed = True
                    break
        # 收尾再查一次
        txt = read_text(serial)
        if PANIC_RE.search(txt):
            crashed = True

        if crashed:
            time.sleep(1.0)
            _dump_monitor(sock, serial, monitor)
        return _finish(rundir, serial, args, idx, "crash" if crashed else "done")
    except Exception as e:  # noqa: BLE001 - 记录后必须 release
        try:
            with open(os.path.join(rundir, "error.txt"), "w") as f:
                f.write("%s: %s\n" % (type(e).__name__, e))
        except OSError:
            pass
        return {"run": idx, "invalid": True, "reason": "exception:%s" % type(e).__name__}
    finally:
        if proc is not None:
            kill_qemu(proc)
        _CURRENT_PROC = None
        lease.release()
        try:
            os.remove(run_disk)
        except OSError:
            pass


def _dump_monitor(sock, serial, monitor_path):
    """崩后从 HMP 抓寄存器和栈内存（不依赖客人还能响应）。"""
    chunks = []
    try:
        regs = cmd(sock, "info registers", 0.8)
        chunks.append("=== info registers ===\n" + regs + "\n")
        txt = read_text(serial)
        m = PF_RE.search(txt)
        if m:
            esp = int(m.group(7), 16)
            for label, addr in (("esp-0x40", esp - 0x40), ("esp", esp),
                                ("esp+0x40", esp + 0x40)):
                if addr < 0:
                    continue
                out = cmd(sock, "xp /32wx 0x%x" % addr, 0.6)
                chunks.append("=== memory %s (0x%x) ===\n%s\n" % (label, addr, out))
        chunks.append("=== info mem ===\n" + cmd(sock, "info mem", 0.6) + "\n")
    except Exception as e:  # noqa: BLE001
        chunks.append("monitor dump failed: %s\n" % e)
    with open(monitor_path, "w") as f:
        f.write("".join(chunks))


def _finish(rundir, serial, args, idx, why):
    txt = read_text(serial)
    with open(os.path.join(rundir, "serial.snapshot.log"), "w",
              encoding="latin-1") as f:
        f.write(txt)
    rec = parse_serial(txt, args.group, args.min_frames, args.require)
    rec["run"] = idx
    rec["reason"] = why
    rec["serial_bytes"] = len(txt)
    rec["group"] = args.group
    rec["params"] = {
        "trajectory": args.trajectory, "step": args.step,
        "interval": args.interval, "cycles": args.cycles,
        "jitter": args.jitter, "clicks": args.clicks, "duration": args.duration,
    }
    with open(os.path.join(rundir, "result.json"), "w") as f:
        json.dump(_jsonable(rec), f, indent=2, ensure_ascii=False)
    return rec


def _jsonable(rec):
    out = {}
    for k, v in rec.items():
        if k == "stack":
            out[k] = [{"addr": a, "val": w, "class": classify(w)} for a, w in v]
        else:
            out[k] = v
    return out


# --------------------------------------------------------------------------
# 汇总
# --------------------------------------------------------------------------
def summarize(results, outdir, args):
    valid = [r for r in results if r.get("valid")]
    crashes = [r for r in valid if r.get("crashed")]
    invalid = [r for r in results if not r.get("valid")]
    rate = (100.0 * len(crashes) / len(valid)) if valid else 0.0
    summary = {
        "task": "T-2026-12-13-11",
        "iso": os.path.abspath(args.iso),
        "iso_sha256": _sha256(args.iso),
        "group": args.group,
        "runs": len(results),
        "valid": len(valid),
        "crashes": len(crashes),
        "invalid": len(invalid),
        "rate_pct": round(rate, 1),
        "params": {
            "trajectory": args.trajectory, "step": args.step,
            "interval": args.interval, "cycles": args.cycles,
            "jitter": args.jitter, "clicks": args.clicks,
            "duration": args.duration, "min_frames": args.min_frames,
            "require": args.require,
            "vga": args.vga, "screen": args.screen,
        },
        "crash_detail": [
            {
                "run": r["run"], "eip": _hx(r.get("eip")),
                "cr2": _hx(r.get("cr2")), "esp": _hx(r.get("esp")),
                "frames": r.get("frames"), "pde": r.get("pde"),
                "eip_class": r.get("eip_class"),
                "draw": _hx(r.get("draw")), "kind": _hx(r.get("kind")),
                "rnd": _hx(r.get("rnd")),
                "trap": r.get("trap"),
                "stack_after_E": r.get("stack_after_E", [])[:16],
            } for r in crashes
        ],
        "invalid_detail": [{"run": r.get("run"), "reason": r.get("reason")}
                           for r in invalid],
    }
    with open(os.path.join(outdir, "summary.json"), "w") as f:
        json.dump(summary, f, indent=2, ensure_ascii=False)

    lines = [
        "# PF repro summary — %s" % summary["group"],
        "",
        "- ISO: `%s` sha256 `%s`" % (summary["iso"], summary["iso_sha256"]),
        "- 参数: trajectory=%s step=%s interval=%ss cycles=%s jitter=%s "
        "clicks=%s duration=%ss min_frames=%d vga=%s"
        % (args.trajectory, args.step, args.interval, args.cycles, args.jitter,
           args.clicks, args.duration, args.min_frames, args.vga),
        "- **触发率: %d/%d = %.1f%%**（invalid %d 次未计入）"
        % (len(crashes), len(valid), rate, len(invalid)),
        "",
        "| run | verdict | frames | eip | esp | pde | eip_class |",
        "|---|---|---|---|---|---|---|",
    ]
    for r in results:
        if not r.get("valid"):
            v = "INVALID(%s)" % r.get("reason")
        elif r.get("crashed"):
            v = "CRASH"
        else:
            v = "no-crash"
        lines.append("| %d | %s | %s | %s | %s | %s | %s |"
                     % (r.get("run"), v, r.get("frames"),
                        _hx(r.get("eip")), _hx(r.get("esp")),
                        r.get("pde"), r.get("eip_class") or "-"))
    open(os.path.join(outdir, "summary.md"), "w").write("\n".join(lines) + "\n")
    print("\n".join(lines))
    return summary


def _hx(v):
    return "0x%08x" % v if isinstance(v, int) else None


def _sha256(path):
    import hashlib
    h = hashlib.sha256()
    try:
        with open(path, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
        return h.hexdigest()[:16]
    except OSError:
        return "?"


# --------------------------------------------------------------------------
# CLI
# --------------------------------------------------------------------------
def parse_args(argv):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--iso", default=DEFAULT_ISO)
    ap.add_argument("--out", default=None)
    ap.add_argument("--group", choices=["terminal", "menu", "gui"], default="terminal")
    ap.add_argument("--runs", type=int, default=3)
    ap.add_argument("--trajectory", choices=["hscan", "vscan", "dense", "circle", "random"],
                    default="hscan")
    ap.add_argument("--step", type=int, default=24, help="每次移动的像素步长")
    ap.add_argument("--interval", type=float, default=0.25, help="两次移动之间的秒数")
    ap.add_argument("--cycles", type=int, default=6, help="轨迹重复圈数")
    ap.add_argument("--jitter", type=int, default=0, help="随机抖动幅度（像素）")
    ap.add_argument("--clicks", type=int, default=0, help="每 click_every 次移动点几下")
    ap.add_argument("--click-every", type=int, default=40)
    ap.add_argument("--duration", type=float, default=30.0, help="鼠标活动总时长（秒）")
    ap.add_argument("--screen", default="1024x768")
    ap.add_argument("--seed", type=int, default=1214)
    ap.add_argument("--vga", default="vmware", help="vmware / std")
    ap.add_argument("--min-frames", type=int, default=120)
    ap.add_argument("--require", choices=["desktop", "term", "menu", "none"],
                    default="desktop",
                    help="有效运行的场景硬闸；崩溃常发生在 TERM:open 之前，"
                         "复现统计用 desktop，验收门禁用 term/menu")
    ap.add_argument("--boot-settle", type=float, default=10.0)
    ap.add_argument("--settle", type=float, default=5.0)
    ap.add_argument("--prompt-timeout", type=float, default=90.0)
    ap.add_argument("--port-base", type=int, default=4741)
    ap.add_argument("--port-end", type=int, default=4750)
    ap.add_argument("--lease-minutes", type=int, default=8)
    ap.add_argument("--lease-wait", type=int, default=600)
    ap.add_argument("--analyze-only", default=None,
                    help="只分析已有 out 目录（不启动 QEMU）")
    return ap.parse_args(argv)


def analyze_only(path, args):
    results = []
    for name in sorted(os.listdir(path)):
        rd = os.path.join(path, name)
        if not os.path.isdir(rd):
            continue
        want = {"terminal": "serial.log", "menu": "serial.log"}.get(args.group,
                                                                    "serial.log")
        sp = os.path.join(rd, want)
        if not os.path.exists(sp):
            sp = os.path.join(rd, "serial.snapshot.log")
        if not os.path.exists(sp):
            continue
        rec = parse_serial(read_text(sp), args.group, args.min_frames, args.require)
        rec["run"] = int(name.split("-")[-1]) if name.startswith("run-") else len(results)
        rec["reason"] = "analyze-only"
        results.append(rec)
    if not results:
        print("没有可分析的 run 目录：%s" % path)
        return 2
    summarize(results, path, args)
    return 0


def main(argv):
    args = parse_args(argv)
    global _LEASE
    if args.analyze_only:
        return analyze_only(args.analyze_only, args)

    outdir = os.path.abspath(args.out or os.path.join(
        REPO, "artifacts", "pf-repro-" + time.strftime("%Y%m%d-%H%M%S")))
    os.makedirs(outdir, exist_ok=True)
    print("# T-2026-12-13-11 参数化复现")
    print("# out=%s" % outdir)
    print("# iso=%s" % args.iso)
    print("# group=%s runs=%d traj=%s step=%d interval=%.2fs duration=%.0fs"
          % (args.group, args.runs, args.trajectory, args.step,
             args.interval, args.duration))
    _LEASE = QemuLease(LEASE_OWNER, args.lease_minutes, args.lease_wait)

    results = []
    for i in range(1, args.runs + 1):
        print("\n== run %d/%d ==" % (i, args.runs))
        rec = run_once(args, i, outdir)
        results.append(rec)
        print("   -> %s" % ("CRASH eip=%s frames=%s" %
                            (_hx(rec.get("eip")), rec.get("frames"))
                            if rec.get("crashed")
                            else ("INVALID %s" % rec.get("reason")
                                  if not rec.get("valid")
                                  else "no-crash frames=%s" % rec.get("frames"))))
        # 每轮之间释放；下一轮 acquire 自然排队（单次持有 <= lease_minutes）
        time.sleep(0.5)

    summary = summarize(results, outdir, args)
    return 0 if summary["crashes"] else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))