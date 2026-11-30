#!/usr/bin/env python3
"""证据写入路径仲裁（P5 §4.3 公共模块）。

规则：**已入库的证据文件不得被复跑覆盖**。门禁复跑时若目标路径已被 git 跟踪，
改写 `artifacts/_rerun/<时间戳>-<文件名>`；未入库的新证据照常落原位。
这样"证据帧被原地覆盖"导致的脏树与历史证据丢失都不会再发生。

用法（各门禁脚本）：
    from evid import evid_path
    png = evid_path(os.path.join(SHOT_DIR, "x.png"))
环境变量：`CATOS_UPDATE_EVIDENCE=1` 显式允许覆盖已入库证据（对应 stack 门禁的
`--update-evidence`）。
"""
import os
import subprocess
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RERUN = os.path.join(REPO, "artifacts", "_rerun")


def is_tracked(path):
    try:
        r = subprocess.run(["git", "ls-files", "--error-unmatch", path],
                           cwd=REPO, capture_output=True)
        return r.returncode == 0
    except Exception:
        return False


def evid_path(path, tag=None):
    """返回实际可写路径：已入库 → artifacts/_rerun/<ts>-<name>；否则原路径。"""
    if os.environ.get("CATOS_UPDATE_EVIDENCE") == "1":
        return path
    rel = os.path.relpath(path, REPO) if os.path.isabs(path) else path
    if not is_tracked(rel):
        return path
    os.makedirs(RERUN, exist_ok=True)
    ts = time.strftime("%Y%m%d-%H%M%S")
    base = os.path.basename(path)
    if tag:
        base = tag + "-" + base
    return os.path.join(RERUN, ts + "-" + base)
