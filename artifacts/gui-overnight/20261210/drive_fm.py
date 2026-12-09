#!/usr/bin/env python3
"""UI-G2 取证 v2（2026-12-10）：挂盘启动 → 逐态全屏 screendump。

v2 修正点（对照 20261209 假绿）：
  1. 挂磁盘镜像（IDE -drive，scratch 副本 rw），旧版漏挂导致 fs_ready=0、枚举恒 0；
  2. dump 前等窗口渲染稳定，dump 在 close 之前；
  3. 每张 PNG 解析 IHDR 校验真实分辨率，禁止局部/错尺寸图冒充全屏；
  4. 串口断言 FM:open n>0 与 tour 步骤，空判不写成证据。

用法：
  python3 artifacts/gui-overnight/20261210/drive_fm.py [boot|shots|all]
串口：artifacts/gui-overnight/20261210/serial-fm.log
"""
import os, sys, time, socket, subprocess, struct, zlib, shutil, re

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../.."))
RUN = os.path.join(ROOT, "artifacts/gui-overnight/20261210")
ISO = os.environ.get("FM_ISO", os.path.join(ROOT, "kernel_v25/catos.iso"))
# 期望分辨率：1280×1024 默认；1024×768 组用 FM_DIMS=1024,768 + FM_ISO=catos-1024x768.iso
EXPECT = tuple(int(x) for x in os.environ.get("FM_DIMS", "1280,1024").split(","))
PREFIX = os.environ.get("FM_PREFIX", "shotfiles-")
DISK = os.path.join(ROOT, "kernel_v25/catos_disk.img")
#  scratch 副本必须落 /tmp（ext4）：hpvs_fs 上 QEMU 写锁 fcntl 取不到，
#  会在 "Failed to get write lock" 处立刻退出。交付盘原镜像不挂写、不改动。
SCRATCH = "/tmp/fm-20261210-scratch.img"
QEMU = "/home/user/.local/bin/qemu-system-i386"
SHARE = "/home/user/qemu-local/root/usr/share/qemu"
PORT = 4793
serial = os.environ.get("FM_SERIAL", os.path.join(RUN, "serial-fm.log"))
RESULT = os.environ.get("FM_RESULT", os.path.join(RUN, "RESULT-v2.md"))

proc = sock = None


def cmd(c, wait=0.5, quiet=True):
    sock.sendall((c + "\n").encode())
    time.sleep(wait)
    sock.setblocking(False)
    time.sleep(0.15)
    chunks = []
    try:
        while True:
            try:
                b = sock.recv(65536)
            except BlockingIOError:
                break
            if not b:
                break
            chunks.append(b)
    finally:
        sock.setblocking(True)
    return b"".join(chunks).decode("latin-1", "replace")


def sendkey(k, wait=0.15):
    cmd("sendkey " + k, wait)


def type_text(text, wait=0.1):
    special = {" ": "spc", "-": "minus", "=": "equal", ".": "dot",
               "/": "slash", "\n": "ret", "_": "shift-minus",
               ":": "shift-semicolon"}
    for ch in text:
        k = special.get(ch)
        if k is None:
            k = "shift-%s" % ch.lower() if ch.isupper() else ch
        sendkey(k, wait)


def png_dim(png):
    d = open(png, "rb").read(33)
    if d[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    w, h = struct.unpack(">II", d[16:24])
    return w, h


def ppm_to_png(ppm, png):
    data = open(ppm, "rb").read()
    assert data[:2] == b"P6", data[:2]
    parts, pos = [], []
    pos = 2
    while len(parts) < 3:
        while pos < len(data) and data[pos:pos + 1].isspace():
            pos += 1
        if data[pos:pos + 1] == b"#":
            while pos < len(data) and data[pos] not in (10, 13):
                pos += 1
            continue
        start = pos
        while pos < len(data) and not data[pos:pos + 1].isspace():
            pos += 1
        parts.append(int(data[start:pos]))
    pos += 1
    w, h, _ = parts
    raw = data[pos:pos + w * h * 3]

    def chunk(typ, payload):
        return struct.pack(">I", len(payload)) + typ + payload + \
            struct.pack(">I", zlib.crc32(typ + payload) & 0xffffffff)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    stride = w * 3
    scan = b"".join(b"\x00" + raw[y * stride:(y + 1) * stride] for y in range(h))
    with open(png, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", ihdr))
        f.write(chunk(b"IDAT", zlib.compress(scan, 6)))
        f.write(chunk(b"IEND", b""))
    os.remove(ppm)


def dump(name, expect=EXPECT):
    ppm = os.path.join(RUN, name + ".ppm")
    png = os.path.join(RUN, name + ".png")
    if os.path.exists(ppm):
        os.remove(ppm)
    cmd("screendump " + ppm, 0.5)
    for _ in range(30):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.3)
    else:
        raise RuntimeError("no screendump " + name)
    ppm_to_png(ppm, png)
    dim = png_dim(png)
    ok = dim == expect
    print("shot", png, dim, "OK" if ok else "DIM-MISMATCH expect=%s" % (expect,))
    if not ok:
        raise RuntimeError("shot %s dim %s != %s" % (name, dim, expect))


def boot():
    global proc, sock
    # scratch 副本：tour 探针会在 /Wdemo 建目录/文件，不动交付盘镜像。
    if not os.path.exists(SCRATCH):
        shutil.copyfile(DISK, SCRATCH)
    if os.path.exists(serial):
        os.remove(serial)
    cmdline = [QEMU, "-L", SHARE, "-m", "256", "-no-reboot", "-net", "none",
               "-cdrom", ISO, "-boot", "d", "-display", "none", "-cpu", "qemu32",
               "-drive", "file=" + SCRATCH + ",format=raw,if=ide,index=0,media=disk",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
               "-serial", "file:" + serial]
    print("boot:", " ".join(cmdline))
    proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            sock = socket.create_connection(("127.0.0.1", PORT), timeout=5)
            break
        except OSError:
            time.sleep(2)
    if sock is None:
        raise RuntimeError("no monitor")
    # 就绪判据：到 shell prompt 为准。autostart 拉起的桌面会话会阻塞 shell（T-08），
    # 桌面首帧出后补 Esc 退出该桌面，回到 shell 再注入 FM 探针。
    esc_sent = 0
    for i in range(120):
        time.sleep(2)
        if not os.path.exists(serial):
            continue
        s = open(serial, "rb").read()
        if b"shell prompt ready" in s:
            print("prompt ready after", (i + 1) * 2, "s")
            return
        if not esc_sent and b"GUI:frame first=1" in s:
            sendkey("esc", 1.0)
            sendkey("esc", 0.8)
            esc_sent = 1
            print("esc injected to dismiss boot desktop")
    print("WARN readiness marker not seen")


def run_case(word, shot, settle=3.0, close=True):
    type_text("gui " + word)
    sendkey("ret", 1.0)
    time.sleep(settle)
    dump(PREFIX + shot)
    if close:
        sendkey("esc", 0.8)
        time.sleep(0.6)
        # 关窗后焦点未必回命令行：补一次回车把焦点送回 shell，避免下一条命令落空。
        sendkey("ret", 0.6)
        time.sleep(0.6)


def serial_check():
    txt = open(serial, "rb").read().decode("latin-1", "replace")
    opens = re.findall(r"FM:open idx=\d+ cwd=(\S+) view=\S+ n=(\d+)", txt)
    print("== FM:open ==")
    for cwd, n in opens:
        print("  cwd=%s n=%s" % (cwd, n))
    nvals = [int(n) for _, n in opens]
    if not nvals or all(n == 0 for n in nvals):
        print("ASSERT FAIL: 枚举仍为 0（fs 未挂载或枚举过滤 bug）")
    else:
        print("ASSERT OK: 至少一次 n>0")

    print("== ATA 扫描 ==")
    for ln in txt.splitlines():
        if re.search(r"A1[0-3]\s+\d", ln):
            print("  " + ln.strip())
    print("== 窗口几何（corner 日志） ==")
    for ln in txt.splitlines():
        if "[corner]" in ln:
            print("  " + ln.strip())
    print("== tour 步骤 ==")
    for step in ("enter", "back", "openfile", "list", "sort", "wheel"):
        if "step=" + step in txt:
            print("  tour step", step, "seen")

    rects = [ln.strip() for ln in txt.splitlines() if ln.startswith("FM:rect ")]
    navs = [ln.strip() for ln in txt.splitlines() if ln.startswith("FM:nav ")]
    posfm = [ln.strip() for ln in txt.splitlines() if "POS:fm" in ln]

    # 结构刀已落 commit（实机验证进行中，勿写成"没做"或"做完"）
    STRUCT_COMMITS = "fbf1cf7（Finder 重构结构）、4222b6f（align_cross 布局塌陷修复）、5c15741（fm2-rects 矩形探针）"

    with open(RESULT, "w") as r:
        r.write("# FM 取证数字台账 v2（2026-12-10 · %s 组）\n\n" % ("1024×768" if EXPECT == (1024, 768) else "1280×1024"))
        r.write("> 分辨率由 FM_DIMS/FM_ISO 指定；不得拿 1280 图改名冒充 1024。\n\n")
        r.write("## 结构刀落位口径\n\n")
        r.write("结构代码提交已存在：`%s`。实机验证进行中，待本批 shotfiles-* 图复核；未验证前不记为「做完」。\n\n" % STRUCT_COMMITS)
        r.write("## FM:open\n\n| cwd | n |\n|---|---|\n")
        for cwd, n in opens:
            r.write("| %s | %s |\n" % (cwd, n))
        r.write("\n## ATA 扫描\n\n```\n")
        for ln in txt.splitlines():
            if re.search(r"A1[0-3]\s+\d", ln):
                r.write(ln.strip() + "\n")
        r.write("```\n\n## corner 几何\n\n```\n")
        for ln in txt.splitlines():
            if "[corner]" in ln:
                r.write(ln.strip() + "\n")
        r.write("```\n\n## FM:rect 块几何\n\n```\n")
        for ln in rects:
            r.write(ln + "\n")
        r.write("```\n\n## POS:fm 几何行\n\n```\n")
        for ln in posfm:
            r.write(ln + "\n")
        r.write("```\n\n## FM:nav 导航\n\n```\n")
        for ln in navs:
            r.write(ln + "\n")
        r.write("```\n\n## 关键路径操作序列（可复现，对应图名）\n\n")
        r.write("1. 打开 `/`：命令 `gui files /` → FM 根目录（条目 n=%s）；全屏图 `%sroot.png`。\n" % (
            next((n for cwd, n in opens if cwd == "/"), "?"), PREFIX))
        r.write("2. 切列表视图：点列表钮；列表图 `%slist.png`（需可数 ≥2 行）。\n" % PREFIX)
        r.write("3. 切图标视图：点图标钮；图标图 `%sicon.png`（96px 网格，≥1 行单元可见）。\n" % PREFIX)
        r.write("4. 右键条目：上下文菜单见图 `%smenu.png`（菜单项可数）；属性卡见图 `%sprops.png`（Name/Type/Modified 分行、不透底）。\n" % (PREFIX, PREFIX))
    return nvals


def main():
    os.makedirs(RUN, exist_ok=True)
    boot()
    cmd("theme dark", 0.8)
    time.sleep(5)   # 等 autostart 应用（FM）与桌面收束，避免首帧拍在启动中途

    def gui(word, settle=3.0):
        type_text("gui " + word)
        sendkey("ret", 1.0)
        time.sleep(settle)

    def close_fm():
        # 关 FM 回 shell，避免下一条命令的按键落进已开的文件管理器焦点里。
        sendkey("esc", 0.8)
        time.sleep(0.6)
        sendkey("ret", 0.6)
        time.sleep(0.6)

    # ① 全屏（shotfiles-v2）：窗口居中与默认尺寸证据（D5-c）
    gui("shot-files", 3.0)
    dump(PREFIX + "shotfiles-v2")
    close_fm()

    # ② 列表视图（list-v2）
    gui("fm2-list", 3.0)
    cmd("fm2-rects", 0.6)
    dump(PREFIX + "list-v2")
    close_fm()

    # ③ 图标视图（icon-v2）：先于属性卡，避免 info_mode 浮层压图标
    gui("fm2", 2.5)
    dump(PREFIX + "icon-v2")
    close_fm()

    # ④ 属性卡（props-v2）：info 浮层盖在当前视图上
    gui("fm2-props", 2.5)
    dump(PREFIX + "props-v2")
    close_fm()

    serial_check()
    if proc and proc.poll() is None:
        proc.terminate()
        proc.wait(timeout=5)
    print("done. serial:", serial)


if __name__ == "__main__":
    main()
