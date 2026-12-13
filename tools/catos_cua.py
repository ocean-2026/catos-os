#!/usr/bin/env python3
"""catos_cua.py -- CLI CUA host driver.

把 `gui open/click/key/dump/shot/...` 这些内核命令行键鼠注入命令，从 host 侧
按「一行一条」的脚本发进 CatOS，并把内核回的 `CUA:` 机读行解析成 dict。

规格：docs/developer/93-设计规格/gui/cli-cua.md

两个后端，同一套命令：
  --serial /dev/pts/N     QEMU `-serial pty` 直连文本控制台（无网回归）
  --ssh host[:port]       现有 sshd（USERAUTH 直接 SUCCESS，无需口令）

用法：
  # 单条
  python3 tools/catos_cua.py --serial /dev/pts/7 open term
  # 脚本（stdin），一行一条；`wait 800` 本地等 800 ms；# 开头是注释
  python3 tools/catos_cua.py --serial /dev/pts/7 script - <<'EOF'
  open term
  wait 800
  type echo hello
  key enter
  wait 400
  dump windows
  EOF
  # SSH
  python3 tools/catos_cua.py --ssh 127.0.0.1:2222 dump windows

返回码：0 = 全部命令 CUA:ok；1 = 任一命令失败或超时。
本文件只负责「连接 / 发一行 / 等 CUA: 行 / 解析」，图像比对不在这里
（见 tests/gui_pixel_assert.py、tests/gui_pixel_regress.py）。
"""
from __future__ import annotations

import argparse
import os
import re
import select
import subprocess
import sys
import termios
import time
import tty

CUA_PREFIX = "CUA:"
OK_RE = re.compile(r"^CUA:ok\b")
ERR_RE = re.compile(r"^CUA:err\b")


# ---------------------------------------------------------------- 连接后端


class SerialLink:
    """QEMU -serial pty 直连：裸串口，无回显抑制。"""

    kind = "serial"

    def __init__(self, path: str, baud: int = 115200):
        self.path = path
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        try:
            tty.setraw(self.fd)
        except termios.error:
            pass
        self.baud = baud

    def send_line(self, line: str) -> None:
        os.write(self.fd, (line + "\r").encode("utf-8", "replace"))

    def read_until(self, marker: str, timeout: float) -> str:
        buf = ""
        deadline = time.time() + timeout
        while time.time() < deadline:
            r, _, _ = select.select([self.fd], [], [], 0.2)
            if not r:
                continue
            try:
                chunk = os.read(self.fd, 4096).decode("utf-8", "replace")
            except BlockingIOError:
                continue
            if not chunk:
                continue
            buf += chunk
            if marker in buf:
                break
        return buf

    def close(self) -> None:
        try:
            os.close(self.fd)
        except OSError:
            pass


class SshLink:
    """现有 sshd：每条命令一次 exec 通道（无状态，最稳）。"""

    kind = "ssh"

    def __init__(self, host: str, port: int = 22, user: str = "user",
                 timeout: float = 20.0):
        self.host, self.port, self.user = host, port, user
        self.timeout = timeout

    def _ssh_opts(self):
        return [
            "ssh", "-p", str(self.port),
            "-o", "StrictHostKeyChecking=no",
            "-o", "UserKnownHostsFile=/dev/null",
            "-o", "PreferredAuthentications=none,keyboard-interactive,password",
            "-o", "NumberOfPasswordPrompts=0",
            "-o", "KexAlgorithms=curve25519-sha256",
            "-o", "HostKeyAlgorithms=ssh-ed25519",
            "-o", "Ciphers=aes128-ctr",
            "-o", "MACs=hmac-sha2-256",
            "-o", "ConnectTimeout=10",
            "-o", "LogLevel=ERROR",
            f"{self.user}@{self.host}",
        ]

    def run_line(self, line: str) -> str:
        cmd = self._ssh_opts() + [line]
        try:
            p = subprocess.run(cmd, capture_output=True, text=True,
                               timeout=self.timeout)
        except subprocess.TimeoutExpired:
            return f"{CUA_PREFIX}err cmd=transport rc=9 (ssh timeout)\n"
        return (p.stdout or "") + (p.stderr or "")

    def close(self) -> None:
        pass


# ---------------------------------------------------------------- 解析


def parse(text: str) -> list[dict]:
    """把一段输出里的 CUA: 行解析成 dict 列表；非 CUA 行丢弃。"""
    out = []
    for raw in text.replace("\r\n", "\n").replace("\r", "\n").split("\n"):
        raw = raw.strip()
        if not raw.startswith(CUA_PREFIX):
            continue
        body = raw[len(CUA_PREFIX):]
        first, _, rest = body.partition(" ")
        rec = {"status": first}
        for kv in rest.split():
            k, sep, v = kv.partition("=")
            if sep:
                rec[k] = v
            elif kv:
                rec.setdefault("_extra", []).append(kv)
        out.append(rec)
    return out


def last_status(recs: list[dict]) -> int:
    """取最后一条 CUA: 行的成败：ok=0 / err=rc。"""
    if not recs:
        return 1
    for r in reversed(recs):
        if r["status"] == "ok":
            return 0
        if r["status"] == "err":
            try:
                return int(r.get("rc", 1))
            except ValueError:
                return 1
    return 1


# ---------------------------------------------------------------- 驱动


class Cua:
    def __init__(self, link, timeout: float = 8.0, echo: bool = True):
        self.link = link
        self.timeout = timeout
        self.echo = echo

    def cmd(self, line: str, timeout: float | None = None) -> tuple[list[dict], str]:
        """发一条 `gui ...` 命令，等到 CUA: 行；返回 (解析结果, 原始输出)。

        串口后端一次调用只等到第一条 CUA: 行；`dump` 会先吐 CUA:win 多行，
        所以再补一段短读把余下的 CUA: 行收干净。
        """
        t = self.timeout if timeout is None else timeout
        full = f"gui {line}" if not line.startswith("gui ") else line
        if self.echo:
            print(f">>> {full}", file=sys.stderr)
        if isinstance(self.link, SshLink):
            text = self.link.run_line(full)
        else:
            text = self.link.read_until(CUA_PREFIX, 0.3)   # 先清掉残留
            self.link.send_line(full)
            text = self.link.read_until("CUA:ok", t)
            if "CUA:err" in text and "CUA:ok" not in text:
                pass
            else:
                text += self.link.read_until("\n", 0.4)
        recs = parse(text)
        if self.echo and recs:
            for r in recs:
                print("    " + " ".join(f"{k}={v}" for k, v in r.items()
                                        if k != "status"), file=sys.stderr,
                      flush=True)
        return recs, text


def run_script(cua: Cua, lines: list[str]) -> int:
    worst = 0
    for raw in lines:
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("wait "):
            try:
                ms = int(line.split()[1])
            except (IndexError, ValueError):
                print(f"bad wait: {line}", file=sys.stderr)
                worst = max(worst, 1)
                continue
            time.sleep(ms / 1000.0)
            continue
        if line.startswith("sleep "):
            time.sleep(float(line.split()[1]))
            continue
        verb = line.split()[0]
        if verb not in ("open", "close", "click", "rclick", "move", "drag",
                        "wheel", "key", "type", "dump", "hit", "shot",
                        "status", "quit", "help"):
            print(f"skip unknown verb: {line}", file=sys.stderr)
            worst = max(worst, 1)
            continue
        # open 会阻塞（引导桌面后进服务循环），脚本里要放到后台/末尾
        recs, text = cua.cmd(line)
        rc = last_status(recs)
        # stdout 是机读通道：成功/失败都原样吐 CUA: 回包（门禁与回归靠它取证）；
        # stderr 只放人读的注解，--quiet 关的是 stderr 回显，不影响 stdout。
        if text:
            sys.stdout.write(text if text.endswith("\n") else text + "\n")
            sys.stdout.flush()
        if rc:
            print(f"FAILED ({rc}): {line}", file=sys.stderr)
        worst = max(worst, rc)
    return worst


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="CatOS CLI CUA host driver")
    ap.add_argument("--serial", metavar="PTY", help="QEMU -serial pty 设备")
    ap.add_argument("--ssh", metavar="HOST[:PORT]", help="sshd 目标")
    ap.add_argument("--user", default="user", help="ssh 用户名（默认 user）")
    ap.add_argument("--timeout", type=float, default=8.0,
                    help="单条命令等待秒数（默认 8）")
    ap.add_argument("--quiet", action="store_true", help="不回显每条命令")
    ap.add_argument("cmd", nargs=argparse.REMAINDER,
                    help="`script -` 或一条注入命令（open/click/dump/...）")
    args = ap.parse_args(argv)

    if bool(args.serial) == bool(args.ssh):
        ap.error("需要且只需要 --serial 或 --ssh 之一")

    if args.serial:
        link = SerialLink(args.serial)
    else:
        host, _, port = args.ssh.partition(":")
        link = SshLink(host, int(port or 22), args.user, args.timeout)

    cua = Cua(link, timeout=args.timeout, echo=not args.quiet)
    try:
        cmd = [c for c in args.cmd if c != "--"]
        if not cmd:
            ap.print_help()
            return 2
        if cmd[0] == "script":
            src = cmd[1] if len(cmd) > 1 else "-"
            lines = sys.stdin.read().splitlines() if src == "-" else \
                open(src, encoding="utf-8").read().splitlines()
            return run_script(cua, lines)
        return run_script(cua, [" ".join(cmd)])
    finally:
        link.close()


if __name__ == "__main__":
    sys.exit(main())
