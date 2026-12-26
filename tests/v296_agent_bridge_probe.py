#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.96 agent-use-computer bridge 客态探针（QEMU 串口 JSON-RPC）。

流程（真实客态，经 COM1 chardev unix socket）：
  1. 启动桌面（`gui shot-settings 1 0 classic`，常驻桌面循环）
  2. ping / bridge.status
  3. screen.capture 区域 + 全屏（RLE base64 -> PNG，含 cursor）
  4. window.list（settings 窗口 rect / focused / z / kind）
  5. 真实动作 A：input.mouse drag 拖 settings 标题栏 -> window.list rect 位移 + 截图
  6. 真实动作 B：app.launch notepad -> input.key type "Hello CatOS" -> 截图 diff
     + hotkey ctrl+a -> 截图 diff（选区高亮）+ press enter -> type "line2"
  7. 真实动作 C：input.mouse click 切焦点（settings <-> notepad）+ scroll
  8. 失败边界：未知方法 -32601 / 坏参数 -32602 / 未知 app / 坐标 clamp /
     坏 JSON -32600 / bridge.disable -> -32001 / 急停热键 Ctrl+Alt+X -> 拒绝 -> enable 恢复
  9. 审计环 bridge.audit（synth 标记）+ 最终全屏截图对比

用法:
  python3 tests/v296_agent_bridge_probe.py [--iso PATH] [--out DIR]
输出：<out>/serial.log、cap-*.png、report.md（逐项 PASS/FAIL）
"""
import argparse
import base64
import json
import os
import socket
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import qemu_driver as qd  # noqa: E402
from PIL import Image  # noqa: E402

LEASE_SH = os.path.join(REPO, "tools", "qemu_lease.sh")
OWNER = "v296-agent"
PORT = int(os.environ.get("V296_PORT", "4861"))


class Ser:
    """串口 chardev unix-socket 对端：收所有行，匹配 @@RPC 响应。"""

    def __init__(self, path, log_path):
        self.path = path
        self.sock = None
        self.lock = threading.Lock()
        self.cond = threading.Condition(self.lock)
        self.buf = bytearray()
        self.lines = []
        self.resp = {}
        self.raw_lines = []
        self.f = open(log_path, "wb")
        self.stop = False
        dl = time.time() + 30
        while time.time() < dl:
            if os.path.exists(path):
                try:
                    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                    s.connect(path)
                    s.settimeout(0.5)
                    self.sock = s
                    break
                except OSError:
                    pass
            time.sleep(0.2)
        if not self.sock:
            raise RuntimeError("serial chardev socket not connectable: " + path)
        threading.Thread(target=self._reader, daemon=True).start()

    def _reader(self):
        while not self.stop:
            try:
                b = self.sock.recv(65536)
            except socket.timeout:
                continue
            except OSError:
                break
            if not b:
                break
            self.f.write(b)
            self.f.flush()
            with self.cond:
                self.buf += b
                while True:
                    i = self.buf.find(b"\n")
                    if i < 0:
                        break
                    ln = bytes(self.buf[:i]).decode("utf-8", "replace").rstrip("\r")
                    del self.buf[: i + 1]
                    self.lines.append(ln)
                    self.raw_lines.append(ln)
                    if ln.startswith("@@RPC "):
                        try:
                            obj = json.loads(ln[6:])
                            self.resp[obj.get("id")] = obj
                        except Exception as e:  # noqa: BLE001
                            self.resp.setdefault("_bad", []).append((str(e), ln[:200]))
                self.cond.notify_all()

    def text(self):
        with self.lock:
            return "\n".join(self.lines[-4000:])

    def wait_sub(self, sub, timeout=60.0):
        dl = time.time() + timeout
        while time.time() < dl:
            with self.lock:
                if sub in "\n".join(self.lines[-8000:]):
                    return True
            time.sleep(0.2)
        return False

    def rpc(self, rid, method, params=None, timeout=30.0):
        req = {"id": rid, "method": method}
        if params is not None:
            req["params"] = params
        line = json.dumps(req, separators=(",", ":"), ensure_ascii=True)
        self.sock.sendall(line.encode() + b"\n")
        dl = time.time() + timeout
        with self.cond:
            while rid not in self.resp:
                left = dl - time.time()
                if left <= 0:
                    return None
                self.cond.wait(left)
            return self.resp.pop(rid)

    def send_raw(self, raw):
        self.sock.sendall(raw.encode() + b"\n")


def decode_capture(res):
    w, h = res["width"], res["height"]
    raw = base64.b64decode(res["data"])
    out = bytearray()
    i = 0
    n = len(raw)
    while i < n:
        cnt = raw[i]
        r, g, b = raw[i + 1], raw[i + 2], raw[i + 3]
        out += bytes((r, g, b)) * cnt
        i += 4
    if len(out) != w * h * 3:
        raise ValueError("rle decoded %d != %d" % (len(out), w * h * 3))
    return Image.frombytes("RGB", (w, h), bytes(out))


def diff_count(a, b):
    """同尺寸 RGB 图差异像素数（抽样步长 1）。"""
    if a.size != b.size:
        return -1
    pa, pb = a.tobytes(), b.tobytes()
    n = 0
    for i in range(0, len(pa), 3):
        if pa[i:i + 3] != pb[i:i + 3]:
            n += 1
    return n


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", default=os.path.join(REPO, "kernel_v25", "catos.iso"))
    ap.add_argument("--out", default=os.path.join(REPO, "artifacts", "review", "v296-agent"))
    args = ap.parse_args()
    ISO, OUT = args.iso, args.out
    os.makedirs(OUT, exist_ok=True)
    SER_SOCK = os.path.join(OUT, "ser.sock")
    SER_LOG = os.path.join(OUT, "serial.log")
    for p in (SER_SOCK, SER_LOG):
        if os.path.exists(p):
            os.remove(p)

    checks = []

    def check(name, ok, detail=""):
        checks.append((name, bool(ok), str(detail)))
        print("%s %s %s" % ("PASS" if ok else "FAIL", name, detail), flush=True)
        return ok

    subprocess.run(["sh", LEASE_SH, "acquire", OWNER, "15"], check=True)
    proc = None
    ser = None
    try:
        extra = ["-cpu", "qemu32", "-smp", "1", "-vga", "vmware",
                 "-chardev", "socket,id=ser0,path=%s,server=on,wait=off" % SER_SOCK,
                 "-serial", "chardev:ser0"]
        proc, sock = qd.boot(qd.find_qemu(), ISO, PORT, disk=None,
                             extra_args=extra, monitor_wait=40)
        ser = Ser(SER_SOCK, SER_LOG)

        # 1. 落到文本 shell 并打开常驻桌面 + settings
        qd.force_text(sock, settle=8)
        if not check("shell prompt", qd.wait_for_prompt(sock, timeout=90.0)):
            raise RuntimeError("no shell prompt")
        qd.type_text(sock, "gui shot-settings 1 0 classic", wait=0.05)
        qd.sendkey(sock, "ret", wait=0.3)
        up = ser.wait_sub("IB:desktop-up", 40.0)
        time.sleep(10.0)
        check("desktop up", up, "IB:desktop-up=%s" % up)

        # 2. ping / status
        r = ser.rpc(1, "ping")
        ok = bool(r and r.get("result", {}).get("pong") == 1)
        check("ping", ok, str(r))
        ver = r["result"].get("version") if ok else None
        import re as _re
        check("version >= 2.96.0", bool(ver and _re.match(r"^2\.(9[6-9]|[1-9]\d)\.\d+$", ver)), str(ver))
        r = ser.rpc(2, "bridge.status")
        check("bridge.status enabled=1", bool(r and r["result"]["enabled"] == 1), str(r))

        # 3. window.list
        r = ser.rpc(3, "window.list")
        wl = (r or {}).get("result") or {}
        wins = wl.get("windows", [])
        swin = None
        for w in wins:
            if w.get("kind") == "settings":
                swin = w
        check("window.list has settings", swin is not None and swin["w"] > 50 and swin["h"] > 50,
              json.dumps(wl)[:400])
        if not swin:
            raise RuntimeError("settings window not listed")
        sx, sy, sw_, sh_ = swin["x"], swin["y"], swin["w"], swin["h"]
        scrw, scrh = wl["screen"]["w"], wl["screen"]["h"]
        check("screen size sane", scrw >= 640 and scrh >= 480, "%dx%d" % (scrw, scrh))
        open(os.path.join(OUT, "window-list-initial.json"), "w").write(json.dumps(wl, indent=1))

        # 4. screen.capture 区域
        t0 = time.time()
        r = ser.rpc(4, "screen.capture", {"x": sx, "y": sy, "w": sw_, "h": sh_}, timeout=60.0)
        ok = bool(r and "result" in r)
        if ok:
            cap = r["result"]
            img = decode_capture(cap)
            img.save(os.path.join(OUT, "cap-settings-region.png"))
            cur = cap.get("cursor", {})
            colors = len(set(img.resize((64, 64)).getdata()))
            check("screen.capture region", cap["width"] == sw_ and cap["height"] == sh_ and colors > 4,
                  "%dx%d rle=%dB %.2fs colors=%d" % (cap["width"], cap["height"], cap["rle_bytes"],
                                                    time.time() - t0, colors))
            check("capture cursor info", "x" in cur and "y" in cur and "shape" in cur and "name" in cur,
                  json.dumps(cur))
        else:
            check("screen.capture region", False, str(r))
            img = None

        # 5. screen.capture 全屏
        t0 = time.time()
        r = ser.rpc(5, "screen.capture", None, timeout=120.0)
        full_before = None
        if r and "result" in r:
            cap = r["result"]
            full_before = decode_capture(cap)
            full_before.save(os.path.join(OUT, "cap-full-before.png"))
            check("screen.capture full", cap["width"] == scrw and cap["height"] == scrh,
                  "%dx%d rle=%dB %.2fs" % (cap["width"], cap["height"], cap["rle_bytes"], time.time() - t0))
        else:
            check("screen.capture full", False, str(r))

        # 6. 真实动作 A：拖设置窗标题栏
        r = ser.rpc(6, "input.mouse", {"action": "drag", "x": sx + 60, "y": sy + 12,
                                       "to_x": sx + 160, "to_y": sy + 62})
        check("input.mouse drag accepted", bool(r and r.get("result", {}).get("ok")), str(r))
        ser.rpc(7, "wait", {"ms": 400})
        r = ser.rpc(8, "window.list")
        wl2 = (r or {}).get("result") or {}
        swin2 = next((w for w in wl2.get("windows", []) if w.get("kind") == "settings"), None)
        dx = (swin2["x"] - sx) if swin2 else 999
        dy = (swin2["y"] - sy) if swin2 else 999
        check("drag moved settings window", swin2 is not None and abs(dx - 100) <= 12 and abs(dy - 50) <= 12,
              "dx=%d dy=%d rect=%s" % (dx, dy, swin2))
        if swin2:
            sx, sy = swin2["x"], swin2["y"]
        r = ser.rpc(9, "screen.capture", {"x": sx, "y": sy, "w": sw_, "h": sh_}, timeout=60.0)
        if r and "result" in r:
            img_after_drag = decode_capture(r["result"])
            img_after_drag.save(os.path.join(OUT, "cap-settings-after-drag.png"))
            check("capture after drag", True, "%dx%d" % img_after_drag.size)

        # 7. 真实动作 B：app.launch notepad + 键盘输入
        r = ser.rpc(10, "app.launch", {"name": "notepad"})
        check("app.launch notepad", bool(r and r.get("result", {}).get("ok")), str(r))
        ser.rpc(11, "wait", {"ms": 600})
        r = ser.rpc(12, "window.list")
        wl3 = (r or {}).get("result") or {}
        nwin = next((w for w in wl3.get("windows", []) if w.get("kind") == "notepad"), None)
        focused = wl3.get("focused")
        check("notepad opened + focused", nwin is not None and focused == nwin["id"] and len(wl3.get("windows", [])) >= 2,
              "focused=%s nwin=%s count=%d" % (focused, nwin, len(wl3.get("windows", []))))
        open(os.path.join(OUT, "window-list-notepad.json"), "w").write(json.dumps(wl3, indent=1))
        if not nwin:
            raise RuntimeError("notepad window not listed")
        nx, ny, nw_, nh_ = nwin["x"], nwin["y"], nwin["w"], nwin["h"]

        def cap_area(x, y, w, h, name):
            rr = ser.rpc(0x100 + len(checks), "screen.capture", {"x": x, "y": y, "w": w, "h": h}, timeout=60.0)
            if not rr or "result" not in rr:
                return None
            im = decode_capture(rr["result"])
            if name:
                im.save(os.path.join(OUT, name))
            return im

        nb = cap_area(nx, ny, nw_, nh_, "cap-notepad-before.png")
        r = ser.rpc(20, "input.key", {"action": "type", "text": "Hello CatOS"})
        check("input.key type accepted", bool(r and r.get("result", {}).get("ok")), str(r))
        ser.rpc(21, "wait", {"ms": 400})
        na = cap_area(nx, ny, nw_, nh_, "cap-notepad-after-type.png")
        d1 = diff_count(nb, na) if (nb and na) else -1
        check("typing changed notepad pixels", d1 > 30, "diff=%d" % d1)

        r = ser.rpc(22, "input.key", {"action": "hotkey", "mods": "ctrl", "key": "a"})
        check("input.key hotkey accepted", bool(r and r.get("result", {}).get("ok")), str(r))
        ser.rpc(23, "wait", {"ms": 300})
        ns = cap_area(nx, ny, nw_, nh_, "cap-notepad-after-ctrl-a.png")
        d2 = diff_count(na, ns) if (na and ns) else -1
        check("ctrl+a changed notepad pixels (selection)", d2 > 20, "diff=%d" % d2)

        r = ser.rpc(24, "input.key", {"action": "press", "key": "enter"})
        check("input.key press enter", bool(r and r.get("result", {}).get("ok")), str(r))
        r = ser.rpc(25, "input.key", {"action": "type", "text": "line2"})
        ser.rpc(26, "wait", {"ms": 400})
        nl = cap_area(nx, ny, nw_, nh_, "cap-notepad-after-line2.png")
        d3 = diff_count(ns, nl) if (ns and nl) else -1
        check("enter+type line2 changed pixels", d3 > 20, "diff=%d" % d3)

        # 8. 真实动作 C：鼠标点击切焦点
        cx_s, cy_s = sx + 24, sy + float(sh_) * 0.5
        cx_s, cy_s = int(cx_s), int(cy_s)
        # 避免点在 notepad 覆盖区域
        def inside(x, y, r):
            return r and r["x"] <= x < r["x"] + r["w"] and r["y"] <= y < r["y"] + r["h"]
        if inside(cx_s, cy_s, nwin):
            cx_s = sx + 8
            cy_s = sy + float(sh_) * 0.75
            cy_s = int(cy_s)
        r = ser.rpc(30, "input.mouse", {"action": "click", "x": cx_s, "y": cy_s})
        check("input.mouse click accepted", bool(r and r.get("result", {}).get("ok")), str(r))
        ser.rpc(31, "wait", {"ms": 400})
        r = ser.rpc(32, "window.list")
        wl4 = (r or {}).get("result") or {}
        sw4 = next((w for w in wl4.get("windows", []) if w.get("kind") == "settings"), None)
        check("click focused settings (hit-test + z-order)",
              sw4 is not None and wl4.get("focused") == sw4["id"],
              "focused=%s settings=%s click=(%d,%d)" % (wl4.get("focused"), sw4 and sw4["id"], cx_s, cy_s))
        # 点 notepad 里未被 settings 覆盖的左侧区域（settings 已因上一点击抬到前面）
        ncx, ncy = nx + 40, ny + nh_ - 24
        r = ser.rpc(33, "input.mouse", {"action": "click", "x": ncx, "y": ncy})
        ser.rpc(34, "wait", {"ms": 400})
        r = ser.rpc(35, "window.list")
        wl5 = (r or {}).get("result") or {}
        check("click focused notepad again", wl5.get("focused") == nwin["id"],
              "focused=%s notepad=%s click=(%d,%d)" % (wl5.get("focused"), nwin["id"], ncx, ncy))
        r = ser.rpc(36, "input.mouse", {"action": "scroll", "x": nx + nw_ // 2, "y": ny + nh_ // 2, "dz": 2})
        check("input.mouse scroll accepted", bool(r and r.get("result", {}).get("ok")), str(r))
        open(os.path.join(OUT, "window-list-final.json"), "w").write(json.dumps(wl5, indent=1))

        # 9. 失败边界
        r = ser.rpc(40, "system.exec", {"cmd": "ls"})
        check("unknown method -> -32601", bool(r and r.get("error", {}).get("code") == -32601), str(r))
        r = ser.rpc(41, "input.mouse", {"action": "teleport", "x": 1, "y": 1})
        check("bad mouse action -> -32602", bool(r and r.get("error", {}).get("code") == -32602), str(r))
        r = ser.rpc(42, "app.launch", {"name": "evil"})
        check("unknown app -> error", bool(r and "error" in r), str(r))
        r = ser.rpc(43, "input.mouse", {"action": "move", "x": 99999, "y": -50})
        res43 = (r or {}).get("result") or {}
        check("coords clamped to screen", res43.get("x") == scrw - 1 and res43.get("y") == 0, str(res43))
        r = ser.rpc(44, "input.key", {"action": "press", "key": "nosuchkey"})
        check("unknown key -> -32602", bool(r and r.get("error", {}).get("code") == -32602), str(r))

        # malformed JSON line
        ser.send_raw("{not json")
        dl = time.time() + 5
        bad = None
        while time.time() < dl:
            with ser.cond:
                for k, v in list(ser.resp.items()):
                    if k == 0:
                        bad = v
                        ser.resp.pop(0)
                        break
            if bad:
                break
            time.sleep(0.1)
        check("malformed JSON -> -32600", bool(bad and bad.get("error", {}).get("code") == -32600), str(bad))

        # bridge.disable / enable
        r = ser.rpc(50, "bridge.disable")
        check("bridge.disable", bool(r and r.get("result", {}).get("enabled") == 0), str(r))
        r = ser.rpc(51, "input.mouse", {"action": "move", "x": 10, "y": 10})
        check("disabled -> -32001", bool(r and r.get("error", {}).get("code") == -32001), str(r))
        r = ser.rpc(52, "ping")
        check("ping still served while disabled", bool(r and r.get("result", {}).get("pong") == 1), str(r))
        r = ser.rpc(53, "bridge.enable")
        check("bridge.enable", bool(r and r.get("result", {}).get("enabled") == 1), str(r))
        r = ser.rpc(54, "input.mouse", {"action": "move", "x": 30, "y": 30})
        check("re-enabled move ok", bool(r and r.get("result", {}).get("ok")), str(r))

        # 急停热键 Ctrl+Alt+X
        r = ser.rpc(60, "input.key", {"action": "hotkey", "mods": "ctrl+alt", "key": "x"})
        ser.rpc(61, "wait", {"ms": 300})
        est = "AGENTD:estop by=hotkey" in ser.text()
        r2 = ser.rpc(62, "bridge.status")
        check("estop hotkey Ctrl+Alt+X", est and bool(r2 and r2["result"]["enabled"] == 0),
              "serial=%s status=%s" % (est, r2))
        r = ser.rpc(63, "input.key", {"action": "type", "text": "abc"})
        check("estop blocks input.key -> -32001", bool(r and r.get("error", {}).get("code") == -32001), str(r))
        r = ser.rpc(64, "bridge.enable")
        check("bridge.enable after estop", bool(r and r.get("result", {}).get("enabled") == 1), str(r))

        # 审计环
        r = ser.rpc(70, "bridge.audit")
        ents = ((r or {}).get("result") or {}).get("entries", [])
        synth_ok = any(e.get("method") == "input.mouse" and e.get("synth") == 1 for e in ents) and \
                   any(e.get("method") == "input.key" and e.get("synth") == 1 for e in ents)
        den_ok = any(e.get("method") == "input.mouse" and e.get("ok") == 0 for e in ents)
        check("audit ring has synth-tagged entries", synth_ok and den_ok,
              "n=%d %s" % (len(ents), ents[-6:]))
        open(os.path.join(OUT, "audit.json"), "w").write(json.dumps(r, indent=1))

        # wait
        t0 = time.time()
        r = ser.rpc(71, "wait", {"ms": 500})
        el = time.time() - t0
        check("wait 500ms", bool(r and r.get("result", {}).get("waited_ms") == 500) and el >= 0.4,
              "%.2fs" % el)

        # 10. 最终截图对照
        r = ser.rpc(80, "screen.capture", None, timeout=120.0)
        if r and "result" in r:
            full_after = decode_capture(r["result"])
            full_after.save(os.path.join(OUT, "cap-full-after.png"))
            d = diff_count(full_before, full_after) if full_before else -1
            check("full screen changed after actions", d > 500, "diff=%d" % d)
        else:
            check("full screen changed after actions", False, str(r))
        ppm = os.path.join(OUT, "qemu-final.ppm")
        qd.cmd(sock, "screendump " + ppm, 1.5)
        try:
            Image.open(ppm).convert("RGB").save(os.path.join(OUT, "qemu-screendump-final.png"))
            os.remove(ppm)
            print("SHOT qemu-screendump-final.png", flush=True)
        except Exception as e:  # noqa: BLE001
            print("screendump convert failed:", e, flush=True)

        txt = ser.text()
        full = open(SER_LOG, "rb").read().decode("utf-8", "replace")   # 整份串口日志，不用滚动窗口
        syn_m = full.count("SYNTH:mouse")
        syn_k = full.count("SYNTH:key")
        check("serial SYNTH:mouse markers", syn_m >= 5, "n=%d" % syn_m)
        check("serial SYNTH:key markers", syn_k >= 10, "n=%d" % syn_k)
        bad = [ln for ln in full.splitlines()
               if ("bsod" in ln.lower() or "page fault" in ln.lower() or "panic" in ln.lower()
                   or "triple fault" in ln.lower() or ln.lower().startswith("#pf"))]
        check("no crash/fault markers", not bad, str(bad[:3]))
        bad_resp = ser.resp.get("_bad", [])
        check("all @@RPC lines parsed as JSON", not bad_resp, str(bad_resp[:3]))
    except Exception as e:  # noqa: BLE001
        check("probe completed", False, "EXC %r" % (e,))
    finally:
        try:
            if ser:
                ser.stop = True
                ser.f.close()
        except Exception:
            pass
        try:
            if proc:
                qd.kill_qemu(proc)
        except Exception:
            pass
        subprocess.run(["sh", LEASE_SH, "release", OWNER])

    passed = sum(1 for c in checks if c[1])
    total = len(checks)
    with open(os.path.join(OUT, "report.md"), "w") as f:
        f.write("# v2.96 agent bridge probe report\n\n")
        f.write("- ISO: `%s`\n- time: %s\n- result: **%d/%d PASS**\n\n" % (ISO, time.strftime("%Y-%m-%d %H:%M:%S"), passed, total))
        f.write("| # | check | result | detail |\n|---|---|---|---|\n")
        for i, (n, ok, d) in enumerate(checks, 1):
            f.write("| %d | %s | %s | %s |\n" % (i, n, "PASS" if ok else "FAIL", d.replace("|", "/")[:240]))
    print("== SUMMARY %d/%d PASS ==" % (passed, total), flush=True)
    return 0 if passed == total else 1


if __name__ == "__main__":
    sys.exit(main())