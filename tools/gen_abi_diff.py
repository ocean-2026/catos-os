#!/usr/bin/env python3
"""K1: official CatOS-Next 185-slot ABI vs our native catos_api_t ledger.

The official header is the source of truth for the 185 slots (API 2.25 at the
snapshot sha printed in the output).  Our header is append-only; slot numbers
are never reordered.  Every official slot gets exactly one conclusion:

    直通   same slot index, same name, same signature
    shim   capability exists (or can be wrapped) behind the compat table
    不支持 no binary-compatible path in this architecture

No "待定" is allowed: the point of K1 is to stop silent slot mismatches.

Usage:
    python3 tools/gen_abi_diff.py
    python3 tools/gen_abi_diff.py --upstream ../catos-next/include/ce.h \
        --out artifacts/abi-diff
"""
from __future__ import annotations

import argparse
import csv
import re
import subprocess
from pathlib import Path

STATUS = ("直通", "shim", "不支持")

# official name -> (native target name or None, note)
# Only L2 / genuinely wrappable slots go here.  gfx_*/cde_*/drv_* are handled
# by the group rules below and stay 不支持 (L3/L4), per 官方版兼容层.md §3/§5.
SHIM = {
    "exec": ("spawn", "spawn+wait；需补 ce_exec_nested 的调用者映像保存，非直接等价"),
    "mouse_x": ("mouse_x", "同签名，槽号 42→66，compat 表转发"),
    "mouse_y": ("mouse_y", "同签名，槽号 43→67，compat 表转发"),
    "mouse_buttons": ("mouse_buttons", "同签名，槽号 44→68，compat 表转发"),
    "append": ("file_write", "file_write(path,data,size,mode=append)；需确认 mode 语义"),
    "reboot": (None, "原生无 reboot 槽；compat 调内核 cmd_reboot/reboot_now"),
    "sock_open": (None, "内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd"),
    "sock_connect": (None, "内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd"),
    "sock_send": (None, "内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd"),
    "sock_recv": (None, "内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd"),
    "sock_close": (None, "内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd"),
    "ticks": (None, "PIT 100Hz；compat 内部读 tick，无需 native 槽"),
    "fs_rm": ("file_delete", "file_delete 只删文件；目录/递归需导出 fs_rmdir_force"),
    "fs_cp": (None, "shell 内 static fs_copy_file；需导出成内核 helper"),
    "fs_statfs": (None, "FAT 统计需导出；compat 只读"),
    "fs_pwd": (None, "fs_pwd() 已有；加一个 ABI shim 即可"),
    "sys_shell": (None, "shell 捕获路径存在；需在 compat 层包 sys_shell 语义"),
    "fs_rename": (None, "FAT rename helper 需导出；不能假装已支持"),
    "fs_ce_kind": (None, "读 CE01 头判断类型；compat 可只读实现"),
    "fd_open": ("fd_open", "官方无 flags；native 有 flags，shim 传 0"),
    "fd_close": ("fd_close", "同签名，槽号 151→91"),
    "fd_read": ("fd_read", "官方 char*+max，native void*+len；签名转换"),
    "fd_write": ("fd_write", "官方 const char*+len，native const void*+len；签名转换"),
    "fd_pipe": ("pipe_create", "官方 int out[2]；native pipe_create + pipe_* 组合"),
    "fd_kill": ("kill", "官方 pid+sig，native tid；语义需按 pid/tid 映射"),
    "poweroff": (None, "原生无 poweroff 槽；compat 调内核 acpi_poweroff"),
    "thread_create": ("thread_create", "同签名，槽号 162→86，compat 表转发"),
    "thread_join": ("thread_join", "官方 int，native void*；返回值转换"),
    "sleep_ticks": ("delay", "native delay 忙等；语义近似，非睡眠调度"),
    "stream_open": ("file_read", "官方 stream handle；native file_read(offset) 可包"),
    "stream_size": ("file_read", "用 file_read 探测/fsize；需 handle 包"),
    "stream_read": ("file_read", "顺序读需 handle+offset；底层可映射"),
    "stream_close": ("file_read", "handle 释放；compat 内部"),
}

L3_NOTE = "L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译"
L4_NOTE = "L4：用户态驱动/MMIO/DMA 能力模型不开放"


def parse_struct(path: Path, marker: str) -> list[tuple[str, str]]:
    text = path.read_text(encoding="utf-8")
    start = text.index(marker)
    end = text.index("} catos_api_t;", start)
    body = text[start:end]
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    body = re.sub(r"//.*", "", body)
    body = body[body.index("{") + 1:]
    out: list[tuple[str, str]] = []
    for decl in (p.strip() for p in body.split(";") if p.strip()):
        decl = " ".join(decl.split())
        m = re.search(r"\(\s*\*\s*([A-Za-z_]\w*)\s*\)", decl)
        if not m:
            raise SystemExit("unparsed declaration: %r" % decl)
        out.append((m.group(1), decl))
    return out


def norm(sig: str) -> str:
    return re.sub(r"\s+", "", sig)


def unsupported_note(name: str) -> str:
    if name.startswith(("gfx_", "cde_")):
        return L3_NOTE
    if name.startswith(("drv_", "pci_", "mmio_", "dma_", "virt_to_phys")):
        return L4_NOTE
    if name == "fork":
        return "无 COW fork；spawn 不是 fork，不能等价"
    if name in ("fd_dup2", "fd_signal"):
        return "native 无 dup2/signal handler 语义"
    if name in ("mouse_dx", "mouse_dy", "mouse_left_clicked", "mouse_wheel", "mouse_set_speed"):
        return "native 无鼠标增量/点击边沿/滚轮/速度 ABI"
    if name == "random":
        return "native 无 random 槽；不伪造伪随机语义"
    if name == "gfx_rect" and name in SHIM:
        return L3_NOTE
    return "native 无对应能力；K3 前不假装可调用"


def git_short(path: Path) -> str:
    try:
        return subprocess.check_output(["git", "-C", str(path), "rev-parse", "--short", "HEAD"],
                                       text=True, stderr=subprocess.DEVNULL).strip()
    except Exception:
        return "unknown"


def main() -> int:
    here = Path(__file__).resolve()
    repo = here.parents[1]
    ap = argparse.ArgumentParser()
    ap.add_argument("--upstream", default=str(repo.parent / "catos-next" / "include" / "ce.h"))
    ap.add_argument("--ours", default=str(repo / "kernel_v25" / "include" / "ce_abi.h"))
    ap.add_argument("--out", default=str(repo / "artifacts" / "abi-diff"))
    args = ap.parse_args()

    up_path, our_path, out_dir = Path(args.upstream), Path(args.ours), Path(args.out)
    official = parse_struct(up_path, "typedef struct catos_api {")
    native = parse_struct(our_path, "typedef struct catos_api {")
    native_by_name = {name: (i, sig) for i, (name, sig) in enumerate(native)}

    rows = []
    for i, (oname, osig) in enumerate(official):
        if i < 33 and i < len(native) and native[i][0] == oname and norm(native[i][1]) == norm(osig):
            rows.append(dict(slot=i, name=oname, osig=osig, target_slot=i,
                             target_name=oname, tsig=native[i][1], status="直通",
                             note="槽 0..32 逐位一致，无需 shim"))
            continue
        if oname in SHIM:
            tname, note = SHIM[oname]
            if tname and tname in native_by_name:
                tslot, tsig = native_by_name[tname]
                rows.append(dict(slot=i, name=oname, osig=osig, target_slot=tslot,
                                 target_name=tname, tsig=tsig, status="shim", note=note))
            else:
                rows.append(dict(slot=i, name=oname, osig=osig, target_slot="",
                                 target_name=tname or "", tsig="", status="shim", note=note))
            continue
        rows.append(dict(slot=i, name=oname, osig=osig, target_slot="",
                         target_name="", tsig="", status="不支持",
                         note=unsupported_note(oname)))

    out_dir.mkdir(parents=True, exist_ok=True)
    csv_path = out_dir / "abi-diff.csv"
    with csv_path.open("w", newline="", encoding="utf-8-sig") as f:
        w = csv.DictWriter(f, fieldnames=["slot", "name", "osig", "target_slot",
                                          "target_name", "tsig", "status", "note"],
                           lineterminator="\n")
        w.writeheader()
        w.writerows(rows)

    counts = {s: sum(1 for r in rows if r["status"] == s) for s in STATUS}
    md = []
    md.append("# 官方 185 槽差异台账（K1，2026-12-02）\n")
    md.append("> 机器可读源：`artifacts/abi-diff/abi-diff.csv`；由 `tools/gen_abi_diff.py` 生成，"
              "改表请改脚本/头文件后重跑，不手改 CSV。\n")
    md.append(f"- 官方快照：`{up_path}` @ `{git_short(up_path.parent)}`，API 2.25，{len(official)} 槽")
    md.append(f"- 本项目：`{our_path}` @ `{git_short(repo)}`，native {len(native)} 槽（0..{len(native)-1}）")
    md.append(f"- 结论：**直通 {counts['直通']} / shim {counts['shim']} / 不支持 {counts['不支持']}**，"
              "共 185 行，无“待定”。\n")
    md.append("## 判定规则\n")
    md.append("- **直通**：同一槽号、同名、同签名；官方程序只用到这些槽时可原样跑。")
    md.append("- **shim**：能力存在或可由 compat 表包装，但槽号/签名/语义不完全一致；K3 必须显式转调，未实现一律 `-ENOSYS`。")
    md.append("- **不支持**：当前架构下没有二进制兼容路径；图形走 L3 重新编译，用户态驱动走 L4 能力模型。\n")
    md.append("## shim 清单（K3 的输入）\n")
    md.append("| 官方槽 | 官方函数 | native 槽 | native 函数 | 说明 |")
    md.append("|---:|---|---:|---|---|")
    for r in rows:
        if r["status"] == "shim":
            md.append(f"| {r['slot']} | `{r['name']}` | {r['target_slot'] or '—'} | "
                      f"`{r['target_name'] or '—'}` | {r['note']} |")
    md.append("\n## 不支持分组\n")
    l3 = sum(1 for r in rows if r["status"] == "不支持" and r["note"] == L3_NOTE)
    l4 = sum(1 for r in rows if r["status"] == "不支持" and r["note"] == L4_NOTE)
    other = counts["不支持"] - l3 - l4
    md.append("| 分组 | 槽数 | 理由 |")
    md.append("|---|---:|---|")
    md.append(f"| 官方 CDE/gfx | {l3} | L3：320×200 内核 CDE 与块化 GUI 语义不可平移；按 `blk_*` 重编译 |")
    md.append(f"| 用户态驱动 | {l4} | L4：`drv_*`/PCI/MMIO/DMA 不向 ring3 开放 |")
    md.append(f"| 进程/信号/鼠标扩展等 | {other} | 无 COW fork / dup2 / signal handler / 鼠标增量滚轮等 ABI |")
    md.append("\n## 完整 185 行\n")
    md.append("| 槽 | 官方函数 | 状态 | native 槽 | native 函数 | 说明 |")
    md.append("|---:|---|---|---:|---|---|")
    for r in rows:
        md.append(f"| {r['slot']} | `{r['name']}` | **{r['status']}** | {r['target_slot'] or '—'} | "
                  f"`{r['target_name'] or '—'}` | {r['note']} |")
    (out_dir / "abi-diff.md").write_text("\n".join(md) + "\n", encoding="utf-8")

    errors = []
    if len(rows) != 185:
        errors.append(f"expected 185 rows, got {len(rows)}")
    for r in rows:
        if r["status"] not in STATUS:
            errors.append(f"slot {r['slot']}: bad status {r['status']}")
        if not r["note"]:
            errors.append(f"slot {r['slot']}: empty note")
    if errors:
        print("K1 FAIL: " + "; ".join(errors))
        return 1
    print(f"K1 OK: 185 rows; 直通={counts['直通']} shim={counts['shim']} 不支持={counts['不支持']}")
    print(csv_path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
