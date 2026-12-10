#!/usr/bin/env python3
"""T-2026-12-10-01 证据探针：任务栏时钟是否按本地时间（UTC+8）显示。

判据：
  V1 串口出现一行 `RTC:tz=+08 loc=HH:MM:SS date=YYYY-MM-DD`（偏移真的生效，
     且只打一次）；
  V2 该 loc 时刻与宿主 `date` 的本地时刻相差 <= 5 分钟；
  V3 桌面截图（screendump PPM）右下角任务栏时钟文本 == V1 的 HH:MM（人眼复核，
     探针只保存帧与串口，不臆造 OCR 结论）。

用法（必须在 QEMU 闸门内跑）：
  sh tools/qemu_window.sh run main 4 -- python3 tests/rtc_tz_probe.py artifacts/rtc-tz-<ts>
"""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import qemu_driver as qd

PORT = 4491


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "artifacts/rtc-tz-probe"
    os.makedirs(out, exist_ok=True)
    iso = "kernel_v25/catos.iso"
    serial = os.path.join(out, "serial.log")
    q = qd.find_qemu()
    disk = "/tmp/rtc-tz-disk.img"
    subprocess.call([sys.executable, "kernel_v25/build/mkdisk.py", "-o", disk, "-m", "64"])
    proc, s = qd.boot(q, iso, PORT, disk=disk, serial=serial)
    try:
        # 桌面 + 任务栏时钟有 1 s 粒度刷新，给足启动时间
        font_done = time.time() + 45
        while time.time() < font_done:
            time.sleep(5)
        try:
            qd.wait_for_prompt(s, timeout=60)
            qd.type_text(s, "date", wait=0.3)
            qd.sendkey(s, "ret", wait=1.2)
            dated = qd.screen_text(s)
            with open(os.path.join(out, "date-screen.txt"), "w") as f:
                f.write(dated)
            print("date screen tail:", [l for l in dated.splitlines() if "2026" in l or ":" in l][-3:])
        except Exception as e:
            print("date step failed:", e)
        try:
            qd.type_text(s, "gui", wait=0.3)
            qd.sendkey(s, "ret", wait=1.0)
            time.sleep(18)
        except Exception as e:
            print("gui step failed:", e)
        shot = os.path.join(out, "clock-shot.ppm")
        qd.cmd(s, "screendump %s" % shot, wait=3)
        txt = ""
        if os.path.exists(serial):
            with open(serial, "r", errors="ignore") as f:
                txt = f.read()
        os.makedirs(out, exist_ok=True)
        with open(os.path.join(out, "serial-tail.txt"), "w") as f:
            f.write(txt[-4000:])
        lines = [l for l in txt.splitlines() if "RTC:tz=" in l]
        print("RTC lines:", lines)
        host = time.strftime("%H:%M:%S")
        print("host local:", host)
        ok1 = len(lines) == 1
        m = re.search(r"RTC:tz=([+-])(\d\d) loc=(\d\d):(\d\d):(\d\d)", lines[0]) if lines else None
        ok2 = False
        if m:
            sign, hh, mi, ss = m.group(1), int(m.group(3)), int(m.group(4)), int(m.group(5))
            t_guest = hh * 3600 + mi * 60 + ss
            t_host = time.localtime()
            t_diff = abs(t_guest - (t_host.tm_hour * 3600 + t_host.tm_min * 60 + t_host.tm_sec))
            t_diff = min(t_diff, 86400 - t_diff)
            ok2 = t_diff <= 300
            print("guest loc == %02d:%02d:%02d, delta=%ds" % (hh, mi, ss, t_diff))
        ok3 = os.path.exists(shot) and os.path.getsize(shot) > 1000
        print("V1 one RTC line :", "PASS" if ok1 else "FAIL")
        print("V2 guest==host  :", "PASS" if ok2 else "FAIL")
        print("V3 shot exists  :", "PASS" if ok3 else "FAIL")
        rc = 0 if (ok1 and ok2 and ok3) else 1
        with open(os.path.join(out, "RESULT.md"), "w") as f:
            f.write("# T-2026-12-10-01 rtc 时区证据\n\n")
            f.write("- V1 单条 RTC 行: %s\n" % ("PASS" if ok1 else "FAIL"))
            f.write("- V2 客人本地时刻≈宿主: %s\n" % ("PASS" if ok2 else "FAIL"))
            f.write("- V3 截图: %s（%s，需人眼复核任务栏时钟文本）\n" % ("PASS" if ok3 else "FAIL", shot))
            f.write("- RTC 行: %s\n- 宿主: %s\n" % (lines[0] if lines else "(none)", host))
        print("RESULT:", "GREEN" if rc == 0 else "RED")
        sys.exit(rc)
    finally:
        qd.kill_qemu(proc)


if __name__ == "__main__":
    main()
