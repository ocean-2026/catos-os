#!/usr/bin/env python3
"""T-32 guard: preview-on must block accent swatch persistence.

Phase A: boot a fresh disk, read default accent, `preview on`, click swatch
idx 3 (#f85149). Expect ROMODE:block.
Phase B: power-cycle the same disk, read accent back; it must NOT be #f85149.
"""
import os, sys, time, subprocess, socket, re
ROOT="/home/user/work/catos-merge"; sys.path.insert(0, os.path.join(ROOT,"tests"))
import qemu_driver as q
QEMU="/home/user/.local/bin/qemu-system-i386"; DISK="/tmp/t31_guard.img"
SER_A=os.path.join(ROOT,"artifacts/t31/serial/guard-accent-set.log")
SER_B=os.path.join(ROOT,"artifacts/t31/serial/guard-accent-read.log")
PORT_A, PORT_B = 13901, 13902
TARGET="#f85149"
for f in (SER_A,SER_B):
    if os.path.exists(f): os.remove(f)

def boot(port, serial):
    cmd=[QEMU,"-m","256","-no-reboot","-net","none",
         "-drive","file=%s,format=raw,if=ide"%DISK,"-boot","order=c","-display","none",
         "-monitor","tcp:127.0.0.1:%d,server,nowait"%port,"-serial","file:"+serial]
    proc=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    for _ in range(40):
        if proc.poll() is not None: raise RuntimeError("qemu exited")
        try: return proc, socket.create_connection(("127.0.0.1",port),timeout=5)
        except OSError: time.sleep(2)
    q.kill_qemu(proc); raise RuntimeError("no monitor")

def wait_s9(serial):
    end=time.time()+30
    while time.time()<end:
        time.sleep(2)
        if os.path.exists(serial) and "S9 shell prompt ready" in open(serial,errors="replace").read(): break

def read_accent(serial):
    t=open(serial,errors="replace").read()
    m=re.search(r"file:\s*([#][0-9A-Fa-f]{6}|-)",t)
    return m.group(1) if m else None

# Phase A
proc,sock=boot(PORT_A,SER_A)
try:
    wait_s9(SER_A)
    q.type_text(sock,"accent"); q.sendkey(sock,"ret",1.0); time.sleep(1.0)
    old=read_accent(SER_A)
    q.type_text(sock,"preview on"); q.sendkey(sock,"ret",1.0); time.sleep(1.5)
    q.type_text(sock,"gui setpanel-accent 3"); q.sendkey(sock,"ret",1.0); time.sleep(6.0)
    ta=open(SER_A,errors="replace").read()
    print("phaseA old accent(file):", old)
    print("phaseA preview-on:", "ROMODE:set on" in ta)
    print("phaseA block change setting:", "ROMODE:block" in ta and "修改设置" in ta)
    print("phaseA swatch saved? (SETTINGS:accent=#f85149):", "SETTINGS:accent=#f85149" in ta)
finally:
    q.cmd(sock,"quit",0.5)
    try: proc.wait(timeout=5)
    except Exception: proc.kill()

# Phase B: power cycle
proc2,sock2=boot(PORT_B,SER_B)
try:
    wait_s9(SER_B)
    q.type_text(sock2,"accent"); q.sendkey(sock2,"ret",1.0); time.sleep(1.5)
    tb=open(SER_B,errors="replace").read()
    after=read_accent(SER_B)
    print("phaseB accent(file):", after)
    print("phaseB persisted target?", after and after.upper()==TARGET.upper())
    print("PERSIST-BLOCK OK:", (not (after and after.upper()==TARGET.upper())) and
          ("SETTINGS:accent=#f85149" not in tb))
    for l in tb.splitlines():
        if "accent" in l.lower() or "restored" in l: print("  |",l)
finally:
    q.cmd(sock2,"quit",0.5)
    try: proc2.wait(timeout=5)
    except Exception: proc2.kill()
