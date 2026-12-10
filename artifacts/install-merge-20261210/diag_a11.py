import os,sys,time,shutil,subprocess
REPO="/home/user/work/catos-merge"
sys.path.insert(0,REPO+"/tests")
import crash_attack as CA
from qemu_driver import boot, find_qemu, kill_qemu, wait_for_prompt, read_screen, type_text, sendkey, force_text
CA.prepare_disk({"ce":"ATKPIPE.CE"})
q=find_qemu()
serial=REPO+"/artifacts/install-merge-20261210/diag-a11.serial"
if os.path.exists(serial): os.remove(serial)
p,s=boot(q, CA.ISO, 4599, disk=CA.DISK_RUN, serial=serial)
try:
    force_text(s, settle=4.0)
    ok=wait_for_prompt(s, timeout=60)
    print("PROMPT_OK",ok)
    scr=read_screen(s)
    print("SCREEN>>>", repr(scr[:300]))
    txt=open(serial,errors='replace').read() if os.path.exists(serial) else ""
    print("SERIAL lines:", len(txt.splitlines()))
    print("\n".join(txt.splitlines()[-15:]))
finally:
    kill_qemu(p)
