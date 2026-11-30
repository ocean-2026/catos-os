import os,sys,time
sys.path.insert(0,os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),'tests'))
from qemu_driver import find_qemu,boot,kill_qemu,force_text,wait_for_prompt,type_text,sendkey
iso='kernel_v25/catos.iso'
art=os.path.dirname(os.path.abspath(__file__))
for mode,port in (("gui mw tbbr",4551),("gui mw brclose",4552)):
    log=os.path.join(art,'serial-%s.log'%mode.split()[-1])
    if os.path.exists(log): os.remove(log)
    p,s=boot(find_qemu(),iso,port,disk=None,extra_args=["-smp","1","-cpu","qemu32","-vga","vmware","-serial","file:"+log])
    try:
        force_text(s); wait_for_prompt(s,timeout=90.0); type_text(s,mode); sendkey(s,"ret",1.0); time.sleep(5.0)
    finally:
        kill_qemu(p)
    txt=open(log,'rb').read().decode('utf-8','replace')
    for ln in txt.splitlines():
        if ln.startswith('TB:') or ln.startswith('MW:brclose'): print(ln)
