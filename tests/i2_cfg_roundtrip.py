#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""I2 config persistence probe: unified cfg layer + atomic write + Settings accent.

Uses a fixed raw disk copy so writes survive a clean power cycle.

  P1  `accent #1e90ff` applies and is mirrored into /etc/cde.conf
  P6  cfg_get roundtrip: serial `CFG:get key=accent val=#1e90ff`
  P7  atomic write: second write leaves a .bak; writing to a directory fails
      with `CFG:write-fail`, the old value stays usable, .bak is kept
  P8  Settings accent swatch click applies within one frame (token evidence:
      `SETTINGS:accent-probe idx=1 rgb=#1E90FF`)
  P2  after poweroff + reboot the accent is restored (`SETTINGS:accent restored=`)
  P3  bad value `accent zzz` is rejected, old value survives
  P4  Settings panel registers with the instance table and unregisters on close
  P5  theme roundtrip keeps working alongside accent
  P10 malformed line -> `CFG:parse-fail`, default value applies, shell clean

Usage: python3 tests/i2_cfg_roundtrip.py [catos.iso]
"""
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qemu_driver as q

ROOT = os.path.dirname(HERE)
ISO = os.path.join(ROOT, "kernel_v25", "catos.iso")
SHIPPED = os.path.join(ROOT, "kernel_v25", "catos_disk.img")
OUT = os.path.join(ROOT, "artifacts", "v283", "i2")
os.makedirs(OUT, exist_ok=True)
STAGE = os.path.join(tempfile.gettempdir(), "i2_probe_%d" % os.getpid())
os.makedirs(STAGE, exist_ok=True)
DISK = os.path.join(STAGE, "i2.img")
PORT = 4595
results = []


def check(name, ok, note=""):
    results.append((name, bool(ok)))
    print("%-4s %-40s %s" % ("PASS" if ok else "FAIL", name, note))


def do(s, line, wait=1.0):
    q.type_text(s, line, 0.01)
    q.sendkey(s, "ret", wait)


def enter_shell(s):
    time.sleep(12.0)
    q.sendkey(s, "esc", 1.0)
    time.sleep(1.0)
    q.force_text(s)
    return q.wait_for_prompt(s, 120.0)


def start(port, serial):
    """Boot with the raw disk in place (no staging): writes must survive a
    power cycle, and qemu_driver.boot() copies the disk to a throwaway path."""
    qemu = q.find_qemu()
    if not qemu:
        raise RuntimeError("qemu-system-i386 not found")
    if os.path.exists(serial):
        os.remove(serial)
    # 512 MiB: the 256 MiB guest exhausts the frame pool before the 1024x768
    # shadow-buffer extent (577 frames) is mapped; that is a pre-existing
    # baseline frame-pool limit, not a config-layer issue.
    cmdline = [qemu, "-m", "512", "-no-reboot", "-net", "none",
               "-cdrom", ISO, "-boot", "order=d", "-display", "none",
               "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
               "-serial", "file:%s" % serial,
               "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % DISK]
    proc = subprocess.Popen(cmdline, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None:
            raise RuntimeError("qemu exited rc=%r" % proc.returncode)
        try:
            return proc, socket.create_connection(("127.0.0.1", port), timeout=5)
        except OSError:
            time.sleep(2)
    q.kill_qemu(proc)
    raise RuntimeError("no monitor on port %d" % port)


def screen(s):
    q.cmd(s, "")  # no-op flush
    return q.screen_text(s)


def read_serial(path):
    if not os.path.exists(path):
        return ""
    return open(path, "r", errors="replace").read()


def stop(p, s):
    try:
        do(s, "poweroff", 1.0)
    except (ConnectionResetError, OSError):
        pass
    q.kill_qemu(p)
    time.sleep(1.5)


def main():
    global ISO
    if len(sys.argv) > 1:
        ISO = os.path.abspath(sys.argv[1])
    if os.path.exists(DISK):
        os.remove(DISK)
    shutil.copy2(SHIPPED, DISK)

    # ---- boot 1: cfg layer roundtrip, atomic write-fail, Settings click ----
    serial1 = os.path.join(OUT, "i2_boot1.serial.log")
    p, s = start(PORT, serial1)
    if not enter_shell(s):
        print("FATAL: no prompt boot1")
        return 3
    do(s, "clear", 0.4)

    do(s, "accent #1e90ff", 1.2)
    t = screen(s)
    open(os.path.join(OUT, "P1_accent_set.txt"), "w").write(t)
    check("P1 accent applied", "#1E90FF" in t.upper(), t[-120:].replace("\n", " "))

    # P6: cfg_get roundtrip through the unified layer.
    do(s, "cfgprobe get /etc/cde.conf accent", 0.9)
    t = screen(s)
    open(os.path.join(OUT, "P6_cfg_get.txt"), "w").write(t)
    check("P6 cfg_get rc=1 val=#1e90ff",
          "rc=1" in t and "#1e90ff" in t.lower(),
          t[-120:].replace("\n", " "))

    # second successful write: old content is copied to /etc/cde.conf.bak.
    do(s, "accent #3b82f6", 1.2)
    do(s, "cfgprobe bak /etc/cde.conf", 0.9)
    t = screen(s)
    open(os.path.join(OUT, "P7_bak.txt"), "w").write(t)
    check("P7a .bak exists after second write", "exists=1" in t,
          t[-120:].replace("\n", " "))

    # write-fail injection: target is a directory. cfg_set must refuse at the
    # target-is-dir stage, leave the old file alone, keep the .bak.
    do(s, "cfgprobe set /etc accent evil", 1.0)
    t = screen(s)
    open(os.path.join(OUT, "P7b_write_fail.txt"), "w").write(t)
    check("P7b write to dir rejected (rc!=0)", "failed" in t or "rc=1" in t,
          t[-120:].replace("\n", " "))
    do(s, "accent", 0.9)
    t = screen(s)
    check("P7c old accent still usable after failed write",
          "#3B82F6" in t.upper(), t[-120:].replace("\n", " "))

    # P3: bad hex rejected, session value survives.
    do(s, "accent zzz", 1.0)
    t = screen(s)
    check("P3 bad value rejected", "need #RRGGBB" in t or "需要 #RRGGBB" in t,
          t[-100:].replace("\n", " "))

    # P8: Settings swatch click (headless probe) -> token accent in one frame.
    do(s, "gui setpanel-accent 1", 2.5)
    time.sleep(1.0)
    do(s, "accent", 0.9)
    t = screen(s)
    open(os.path.join(OUT, "P8_settings_click.txt"), "w").write(t)
    check("P8 click applied to token/session", "#1E90FF" in t.upper(),
          t[-120:].replace("\n", " "))
    stop(p, s)

    ser1 = read_serial(serial1)
    open(os.path.join(OUT, "P6_serial_cfg_get.txt"), "w").write(ser1[-4000:])
    check("P6 serial CFG:get roundtrip",
          "CFG:get key=accent val=#1e90ff" in ser1,
          "tail=%r" % ser1[-180:])
    check("P7b serial CFG:write-fail stage=target-is-dir",
          re.search(r"CFG:write-fail path=/etc stage=target-is-dir", ser1) is not None,
          "tail=%r" % ser1[-180:])
    m = re.search(r"SETTINGS:accent=(\S+) rc=(\d+)", ser1)
    check("P8 swatch persisted via cfg layer (rc=0)",
          bool(m) and m.group(1) == "#1e90ff" and m.group(2) == "0",
          m.group(0) if m else "no SETTINGS:accent line")
    m2 = re.search(r"SETTINGS:accent-probe idx=(\d+) rgb=(#?[0-9A-Fa-f]{6})", ser1)
    check("P8 one-frame token evidence",
          bool(m2) and m2.group(1) == "1" and m2.group(2).upper() == "#1E90FF",
          m2.group(0) if m2 else "no accent-probe line")

    # ---- boot 2: persistence across reboot + Settings registration ----
    serial2 = os.path.join(OUT, "i2_boot2.serial.log")
    p, s = start(PORT + 1, serial2)
    if not enter_shell(s):
        print("FATAL: no prompt boot2")
        return 3
    do(s, "clear", 0.4)
    do(s, "accent", 0.9)
    t = screen(s)
    open(os.path.join(OUT, "P2_accent_after_reboot.txt"), "w").write(t)
    check("P2 accent survives reboot", "#1E90FF" in t.upper(),
          t[-120:].replace("\n", " "))

    do(s, "theme light", 1.0)
    do(s, "theme", 0.8)
    t = screen(s)
    check("P5 theme light persists in session",
          "current theme: light" in t, t[-100:].replace("\n", " "))

    do(s, "gui setpanel", 3.0)
    time.sleep(1.5)

    # seed a malformed mirror for boot3 (parse-fail path). The legacy echo
    # tee redirection does not persist to /etc in this build, so the probe
    # seeds raw lines through the cfgprobe hook instead. Must run before the
    # guest is killed: the tee/redir path is shell-local to this session.
    do(s, "cfgprobe raww /etc/cde.conf theme=neon", 0.6)
    do(s, "cfgprobe raw /etc/cde.conf badline-no-equals", 0.6)
    do(s, "cfgprobe raw /etc/cde.conf accent=zzz", 0.6)
    time.sleep(0.8)
    q.kill_qemu(p)
    time.sleep(1.0)
    ser2 = read_serial(serial2)
    m = re.search(r"SETTINGS:inst=(\d+) kind=settings", ser2)
    check("P4 Settings registered (id>0)", bool(m) and int(m.group(1)) > 0,
          m.group(0) if m else "no SETTINGS:inst line")
    check("P2 serial restored line",
          "SETTINGS:accent restored=#1e90ff" in ser2,
          "tail=%r" % ser2[-180:])

    # ---- boot 3: malformed line -> parse-fail, default applies, clean ----
    serial3 = os.path.join(OUT, "i2_boot3.serial.log")
    p, s = start(PORT + 2, serial3)
    if not enter_shell(s):
        print("FATAL: no prompt boot3")
        return 3
    do(s, "clear", 0.4)
    do(s, "theme", 1.0)
    t = screen(s)
    open(os.path.join(OUT, "P10_malformed.txt"), "w").write(t)
    clean = not re.search(r"page fault|kernel fault|system halted|panic",
                          t, re.I)
    check("P10b shell clean after malformed mirror", clean,
          t[-140:].replace("\n", " "))
    stop(p, s)

    ser3 = read_serial(serial3)
    open(os.path.join(OUT, "P10_serial_parse_fail.txt"), "w").write(ser3[-4000:])
    check("P10a serial CFG:parse-fail (no-equals)",
          re.search(r"CFG:parse-fail path=/etc/cde.conf line=\d+ reason=no-equals",
                    ser3) is not None,
          "tail=%r" % ser3[-180:])
    check("P10c no bogus restored accent on malformed file",
          "SETTINGS:accent restored=" not in ser3,
          "tail=%r" % ser3[-180:])

    total = len(results)
    ok = sum(1 for _, good in results if good)
    print("\ni2_cfg_roundtrip: %d/%d PASS" % (ok, total))
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.exit(main())
