#!/usr/bin/env python3
"""qemu_driver.py -- shared, PID-safe QEMU monitor driver for the probe
scripts in tests/.

Why this module exists
----------------------
The first generation of probe scripts cleaned up before booting with

    subprocess.run(["taskkill", "/F", "/IM", "qemu-system-i386.exe"])

That kills EVERY qemu-system-i386 on the machine, including guests owned
by other drivers running concurrently.  When two drivers overlap, each
one tears down the other's guest and the survivor sees its HMP monitor
socket reset (WinError 10054), which looks like a random, flaky failure
("same script, 4/7 one run and 2/7 the next").

On a shared machine the only correct cleanup is BY PID: kill exactly the
process this script started.  That is what `kill_qemu(proc)` does.

Conventions used by every driver built on this module
-----------------------------------------------------
* `boot()` returns `(proc, sock)` -- keep the proc and hand it back to
  `kill_qemu(proc)` so only our own guest dies.
* Each driver picks its OWN monitor port (never share 4444 with another
  driver running at the same time).
* The CatOS shell's screen-clear command is `clear`, NOT `cls`.  `cls`
  is an unknown command: it prints "unknown command: cls" and leaves
  the previous screen contents in place, so any assertion that greps
  the screen can match stale text from a previous command.
* The CatOS shell has NO `cat` command -- use `ls /bin` to check for the
  presence of a file.

usage:
    from qemu_driver import boot, kill_qemu, cmd, sendkey, type_text, \
        read_screen, screen_text, clear_screen
"""
import os
import re
import socket
import subprocess
import time

VGA_TEXT = 0xB8000
VGA_COLS = 80
VGA_ROWS = 25

DEFAULT_QEMU_CANDIDATES = [
    r"C:\qemu-portable\qemu-system-i386.exe",
    r"C:\Program Files\qemu\qemu-system-i386.exe",
    r"C:\Program Files\QEMU\qemu-system-i386.exe",
    "qemu-system-i386",
]


def find_qemu(explicit=None):
    """Locate the qemu-system-i386 binary.

    An explicit path is a preference, not a guarantee: VM rebuilds move the
    binary between /home/user/bin and ~/.local/bin, and returning a missing
    path made every stack gate die with FileNotFoundError instead of falling
    back to PATH. """
    if explicit and os.path.isfile(explicit):
        return explicit
    import shutil
    which = shutil.which("qemu-system-i386") or shutil.which("qemu-system-i386.exe")
    if which:
        return which
    for c in DEFAULT_QEMU_CANDIDATES:
        if os.path.isfile(c):
            return c
    return None


def kill_qemu(proc=None):
    """Stop the QEMU instance THIS script started.

    `taskkill /IM qemu-system-i386.exe` kills every QEMU on the machine,
    including the ones other drivers run concurrently.  Two unrelated
    drivers then tear each other's guest down (the survivor sees the
    monitor socket reset with WinError 10054).  Kill by PID instead.
    """
    if proc is None:
        return
    try:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=5)
    except Exception:
        pass


def _stage_image(path):
    """Copy an image to a lock-capable local dir and return the new path.

    QEMU takes an OFD write lock on every image it opens.  On hosts whose
    workspace sits on a network filesystem (e.g. hpvs_fs) that lock fails
    with 'Failed to get "write" lock' even when no other process exists,
    so images must be staged onto a local filesystem (overlay / tmp) first.
    """
    import shutil
    import atexit
    import tempfile
    if os.path.isfile(path):
        try:
            probe = open(path, "rb")
            probe.seek(0, 2)
            probe.close()
        except OSError:
            pass
    # P2: per-process staging subdir.  Parallel CatOS shards share /tmp and
    # would otherwise stage images under the same basename; QEMU's OFD write
    # lock then refuses the second guest with "Failed to get write lock".
    stage = os.path.join(tempfile.gettempdir(),
                         "catos_qemu_stage_%d" % os.getpid())
    os.makedirs(stage, exist_ok=True)
    dst = os.path.join(stage, os.path.basename(path))
    shutil.copy2(path, dst)
    atexit.register(lambda: os.path.exists(dst) and os.remove(dst))
    # v2.59: also drop the (now empty) per-process staging dir at exit.  The
    # 64 MiB image copies used to pile up in /tmp across hundreds of runs.
    atexit.register(lambda: shutil.rmtree(stage, ignore_errors=True))
    return dst


def boot(qemu, iso, port, disk=None, extra_args=None, log=None,
         drive_cache=None, serial=None, monitor_wait=40, disk_only=False):
    """Start one QEMU guest and connect to its HMP monitor.

    Returns `(proc, sock)`.  The caller MUST keep `proc` and pass it to
    `kill_qemu(proc)` so that no other guest is disturbed.

    On return `boot.staged_disk` holds the staged disk image QEMU actually
    opened (None when no disk was passed); read-back MUST use that path,
    not the caller's original seed copy.
    """
    # disk_only=True：无 ISO 冷启动，只挂可引导硬盘（-boot order=c），
    # 用于 T-2026-12-10-23 硬盘安装态复核；此时 iso 形参被忽略。
    iso = None if disk_only else _stage_image(iso)
    boot.staged_disk = None
    if disk:
        disk = _stage_image(disk)
        boot.staged_disk = disk
    # 内存矩阵（T-2026-12-12-07）：用户真机是 64 MB，此前门禁一律 256 MB，
    # 低内存路径从未被覆盖。用 QEMU_MEM 覆盖，默认仍 256 保持既有门禁不变。
    mem_mb = os.environ.get("QEMU_MEM", "256")
    base = [qemu, "-m", mem_mb, "-no-reboot", "-net", "none",
            "-display", "none",
            "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port]
    if disk_only:
        cmdline = base + ["-boot", "order=c"]
    else:
        cmdline = base + ["-cdrom", iso, "-boot", "order=d"]
    if extra_args:
        cmdline += list(extra_args)
    if disk:
        drive_opt = "file=%s,format=raw,if=ide" % disk
        if drive_cache:
            drive_opt += ",cache=%s" % drive_cache
        cmdline += ["-drive", drive_opt]
    if serial:
        cmdline += ["-serial", "file:%s" % serial]
    if log:
        cmdline += ["-D", log]

    out = subprocess.DEVNULL
    err = subprocess.DEVNULL
    proc = subprocess.Popen(cmdline, stdout=out, stderr=err)
    for _ in range(monitor_wait):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, socket.create_connection(("127.0.0.1", port),
                                                   timeout=5)
        except OSError:
            time.sleep(2)
    kill_qemu(proc)
    raise RuntimeError("no monitor on port %d" % port)


def cmd(s, c, wait=0.5):
    """Send one HMP command and return everything it printed."""
    try:
        s.sendall((c + "\n").encode())
    except Exception as e:
        return "<<send failed: %s>>" % type(e).__name__
    time.sleep(wait)
    s.setblocking(False)
    time.sleep(0.15)
    chunks = []
    try:
        while True:
            try:
                b = s.recv(65536)
            except BlockingIOError:
                break
            if not b:
                break
            chunks.append(b)
    finally:
        s.setblocking(True)
    return b"".join(chunks).decode("latin-1", "replace")


def sendkey(s, key, wait=0.12):
    cmd(s, "sendkey " + key, wait)


def type_text(s, text, wait=0.12):
    special = {" ": "spc", "-": "minus", "=": "equal", ".": "dot",
               "/": "slash", "\n": "ret", "$": "shift-4",
               "_": "shift-minus", "*": "shift-8", "~": "shift-quote_t",
               "|": "shift-backslash", "!": "shift-1",
               "?": "shift-dot", ":": "shift-semicolon",
               "\\": "backslash", "@": "shift-2", "#": "shift-3",
               "%": "shift-5", "^": "shift-6", "&": "shift-7",
               "(": "shift-9", ")": "shift-0", "'": "apostrophe",
               ";": "semicolon", ",": "comma", "[": "bracket_left",
               "]": "bracket_right", "{": "shift-bracket_left",
               "}": "shift-bracket_right", "<": "shift-comma",
               ">": "shift-dot", "+": "shift-equal", "`": "quote_left"}
    for ch in text:
        k = special.get(ch)
        if k is None:
            k = "shift-%s" % ch.lower() if ch.isupper() else ch
        sendkey(s, k, wait)


def read_screen(s):
    """Read the VGA text frame buffer through the monitor's xp dump.

    The kernel's text back-end writes 0xB8000 in 80x25 cells of
    (char, attribute).  `xp /N 0xADDR` prints one line per 16 bytes,
    each line shaped

        000b8000: 0x0b200b20 0x0b5f0b20 0x0b5f0b5f 0x0b5f0b5f

    i.e. FOUR 32-bit words per line, each word holding FOUR bytes in
    LITTLE-ENDIAN order (low address first).  The monitor also echoes
    the command back into the socket, mangled ("xxpxp xp /4000 0xb8000"),
    so only lines starting with an 8-hex-digit address are memory dumps.

    A 2-hex-digit regex would capture fragments such as "0x0b" out of
    "0x0b200b20" and scramble every character -- hence the explicit
    8-digit match plus little-endian unpacking.
    """
    # 12-10: the console is not always 80x25.  After `text` on a 1280x1024
    # guest the back-end can own a wider/longer matrix, and decoding 4000
    # bytes at stride 80 turned every row into a single character.  Read a
    # fixed 16 KiB window and let _pick_geometry() choose the stride that
    # keeps printable characters aligned; 80x25 stays the default when it wins.
    nbytes = 16384
    out = cmd(s, "xp /%d 0x%x" % (nbytes, VGA_TEXT), wait=2.0)
    data = bytearray()
    for line in out.splitlines():
        line = line.strip()
        if not re.match(r"^[0-9a-fA-F]{8,16}:", line):
            continue                      # monitor echo / prompt noise
        for word in re.findall(r"0x([0-9a-fA-F]{8})", line):
            v = int(word, 16)
            # little-endian: the lowest byte is the lowest address
            data += bytes((v & 0xFF, (v >> 8) & 0xFF,
                           (v >> 16) & 0xFF, (v >> 24) & 0xFF))
    if not data:
        return ""
    cols, nrows = _pick_geometry(data)
    return _decode_text(data, cols, nrows)


_GEOM_CANDIDATES = [(80, 25), (80, 30), (80, 50), (100, 37),
                    (128, 32), (128, 40), (128, 48), (128, 64),
                    (132, 60), (160, 50)]


def _decode_text(data, cols, rows):
    out_rows = []
    for r in range(rows):
        chars = []
        base = r * cols * 2
        for c in range(cols):
            off = base + c * 2
            if off < len(data):
                chars.append(chr(data[off]) if 32 <= data[off] < 127 else " ")
        out_rows.append("".join(chars).rstrip())
    return "\n".join(out_rows)


def _pick_geometry(data):
    """Choose (cols, rows) whose stride keeps printable bytes in the char
    slots.  A wrong stride interleaves attribute bytes (0x00-0x1f) into the
    text, so the printable ratio roughly halves; the best score wins and
    80x25 is preferred on ties (legacy tests)."""
    best = (VGA_COLS, VGA_ROWS)
    best_score = -1.0
    for cols, rows in _GEOM_CANDIDATES:
        need = cols * rows * 2
        if need > len(data):
            continue
        cells = cols * rows
        printable = 0
        letters = 0
        for i in range(cells):
            b = data[i * 2]
            if 32 <= b < 127:
                printable += 1
                if (65 <= b <= 90) or (97 <= b <= 122) or (48 <= b <= 57):
                    letters += 1
        score = printable / float(cells) + 0.5 * letters / float(cells)
        if score > best_score + 1e-9:
            best_score = score
            best = (cols, rows)
        elif abs(score - best_score) <= 1e-9 and (cols, rows) == (VGA_COLS, VGA_ROWS):
            best = (cols, rows)
    return best


def screen_text(s):
    """The screen as one blob with whitespace collapsed, for substring
    assertions that must survive line wrapping."""
    return re.sub(r"\s+", " ", read_screen(s))


def clear_screen(s, wait=1.0):
    """Blank the screen.

    The CatOS shell's clear command is `clear`.  `cls` is NOT a command:
    it prints "unknown command: cls" and leaves the previous screen
    contents in place, so a later assertion can match stale text.
    """
    type_text(s, "clear")
    sendkey(s, "ret", wait)


def force_text(s, settle=16.0):
    """v2.56: the boot default is now gfx24.  Legacy text back-end drivers
    switch the console back to text with the runtime `text` command and its
    physical Y consent -- blind, because the prompt is only readable once the
    text back-end owns 0xB8000.  The first `text` keystroke can land before
    the shell is listening, so poll for the prompt and re-send the consent
    once if the switch did not take.
    """
    time.sleep(settle)
    pat = re.compile(r"catos:[^\n]*[\$#]")

    def _up():
        try:
            return bool(pat.search(read_screen(s)))
        except Exception:
            return False

    if _up():
        return
    # v2.92.2: 无盘 Live 也自动进桌面（bootanim → 自动登录 system → gfx24 桌面）。
    # GUI 期间文本后端不拥有 0xB8000，盲打 `text` 会被 GUI 吞掉。桌面（或开机
    # 动画）阶段没有浮层时 Esc → gui_request_exit → cmd_gui 返回 → 回文本 shell；
    # 所以每一轮先 Esc 一枪并等提示符，再退回既有的 text/ret/y/ret 盲打。
    for attempt in range(3):
        sendkey(s, "esc", 1.0)
        dl = time.time() + 6.0
        while time.time() < dl:
            if _up():
                return
            time.sleep(0.5)
        type_text(s, "text")
        sendkey(s, "ret", 1.0)
        sendkey(s, "y", 0.5)
        sendkey(s, "ret", 1.5)
        deadline = time.time() + 14.0
        while time.time() < deadline:
            if _up():
                return
            time.sleep(2.0)


def _boot_branch(serial_path):
    """读串口判定本次引导分支；None = 尚未写出分支标记。

    与 shell.c:8391-8407 打点同源：
      installed-shell / installed=yes  已安装盘，正常 shell/桌面，不弹向导
      wizard-first                     未安装且挂盘，开机拉安装向导
    """
    if not serial_path:
        return None
    try:
        t = open(serial_path, errors="ignore").read()
    except OSError:
        return None
    if "IB:boot-branch=installed-shell" in t or "IB:installed=yes" in t:
        return "installed"
    if "IB:boot-branch=wizard-first" in t:
        return "wizard"
    if "IB:boot-branch=bare-shell" in t:
        # v2.92.2: 无盘 Live 也会在打出 bare-shell 后 BOOT:autostart desktop 进桌面；
        # 回 "bare" 只为提前结束 wizard_wait 的 45s 空等（不触发任何取消键）。
        return "bare"
    return None


def _serial_has(serial_path, needle):
    if not serial_path:
        return False
    try:
        return needle in open(serial_path, errors="ignore").read()
    except OSError:
        return False


def reach_text_shell(s, serial_path=None, timeout=120.0, wizard_wait=45.0):
    """落到 shell 提示符；分支感知 + 串口就绪兜底。

    已安装盘（`IB:installed=yes` / `IB:boot-branch=installed-shell`）：H2 起
    正确地不弹向导，不等 `IB:ui-open`、不发 Esc/Enter。
    wizard-first 盘：仅当串口真的出现 `IB:ui-open`（向导自开）才 Esc→Enter
    取消（按键表见 instwiz.c:323-355）；向导未自开则不盲发取消键。

    gfx24 后端不镜像 0xB8000，屏上提示符要等 force_text 切文本后端才可读，
    所以 shell 就绪以「屏上提示符」或串口 `shell prompt ready` 任一为准。
    """
    branch = None
    if serial_path:
        dl = time.time() + wizard_wait
        while time.time() < dl:
            branch = _boot_branch(serial_path)
            if branch is not None:
                break
            time.sleep(0.5)
    if wait_for_prompt(s, timeout=4.0):
        return True
    if branch == "wizard":
        d2 = time.time() + 15.0
        saw_open = False
        saw_login = False
        while time.time() < d2:
            if _serial_has(serial_path, "IB:ui-open"):
                saw_open = True
                break
            if not saw_login and _serial_has(serial_path, "GUI:login ready"):
                # v2.88：wizard-first 自启进图形桌面先播开机动画 → 登录界面；
                # 需按一次 Enter（root 默认空口令直通）才会建桌面并弹向导
                # （IB:ui-open）。不补这一键会永远停在登录界面直到超时。
                saw_login = True
                sendkey(s, "ret", 0.8)
                d2 = time.time() + 15.0
            time.sleep(0.5)
        if saw_open:
            sendkey(s, "esc", 1.2)      # 弹确认框（串口留 IB:ui-confirm cancel）
            sendkey(s, "ret", 1.2)      # 确认取消 -> cancel to=shell
            sendkey(s, "ret", 1.0)      # 兜底：个别路径多一次
    dl = time.time() + timeout
    # v2.92.2: 无盘 Live 与 done 态已装盘开机自动进桌面（不再停在文本 shell）。
    # 0xB8000 提示符在 GUI 期间不可见，串口也没有 `shell prompt ready`；
    # 桌面/开机动画无浮层时 Esc → gui_request_exit → cmd_gui 返回 → 文本 shell。
    # 每隔 8 s 补一枪 Esc（最多 6 次），直到提示符/串口就绪。
    next_esc = time.time() + (8.0 if branch in ("bare", "installed") else 4.0)
    esc_left = 0 if branch == "wizard" else 6
    while time.time() < dl:
        if wait_for_prompt(s, timeout=1.0):
            return True
        if serial_path and _serial_has(serial_path, "shell prompt ready"):
            return True
        if esc_left > 0 and time.time() >= next_esc:
            sendkey(s, "esc", 0.6)
            esc_left -= 1
            next_esc = time.time() + 8.0
        time.sleep(1.0)
    return False


def wait_for_prompt(s, timeout=90.0, poll=2.0):
    """Wait until the CatOS shell prompt is on screen; return True/False.

    A fixed sleep is not enough: the kernel boots through GRUB and then
    installs the built-in apps, and a command typed before the shell is
    listening is silently dropped.  That is not a harmless race -- the
    dropped `format` command leaves the disk image completely blank, and
    the next step then fails with a confusing "no such file" instead of
    "the guest was not ready yet".

    The match is anchored on the prompt's shape ("catos" ":" <pwd> "#" or "$")
    rather than on the bare word "catos": the GRUB boot menu also names
    the CatOS entry, so a loose match returns while the kernel is still
    booting and the first real command is dropped again.
    """
    # v2.35: root prompt ends in '#', unprivileged in '$' -- accept both.
    pattern = re.compile(r"catos:[^\n]*[\$#]")
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            if pattern.search(read_screen(s)):
                return True
        except Exception:
            pass                      # monitor hiccup: keep polling
        time.sleep(poll)
    return False
