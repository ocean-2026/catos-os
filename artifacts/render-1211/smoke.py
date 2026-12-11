#!/usr/bin/env python3
import os, sys, time, subprocess
ROOT="/home/user/work/wt-1211-render"
sys.path.insert(0, os.path.join(ROOT,"tests"))
import qemu_driver as q

iso=os.path.join(ROOT,"kernel_v25/catos.iso")
out=os.path.join(ROOT,"artifacts/render-1211/smoke")
os.makedirs(out,exist_ok=True)
serial=os.path.join(out,"serial.log")
if os.path.exists(serial): os.remove(serial)
proc,sock=q.boot(q.find_qemu("/home/user/.local/bin/qemu-system-i386"), iso, 4561,
    extra_args=["-smp","1","-cpu","qemu32","-vga","vmware","-serial","file:"+serial])
try:
    q.force_text(sock)
    print("prompt:", q.wait_for_prompt(sock,90.0))
    cmd=sys.argv[1] if len(sys.argv)>1 else "gui shot-notepad"
    q.type_text(sock,cmd); q.sendkey(sock,"ret",4.0)
    time.sleep(6.0)
    ppm=os.path.join(out,"f.ppm")
    q.cmd(sock,"screendump %s"%ppm,1.0)
    time.sleep(2.0)
    print("ppm:", os.path.exists(ppm), os.path.getsize(ppm) if os.path.exists(ppm) else 0)
    # dump renderstat
    q.type_text(sock,"gui renderstat"); q.sendkey(sock,"ret",1.0)
    time.sleep(1.0)
finally:
    q.kill_qemu(proc)
print("---serial---")
print(open(serial,errors="replace").read()[-3000:])
