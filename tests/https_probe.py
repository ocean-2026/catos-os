#!/usr/bin/env python3
"""https_probe.py -- H1/H2 live TLS handshake probe for CatOS kernel.

Boots the freshly built ISO under e1000+slirp, reaches the shell, issues
`curl https://example.com/`, and dumps serial + VGA screen for the H1
chain-anchor check (TLS:chain ok anchor=) and H2 body check (Example Domain).
"""
import os, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(__file__)))
from qemu_driver import (boot, kill_qemu, reach_text_shell, type_text,
                         read_screen, find_qemu)

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
OUT = os.path.join(REPO, "artifacts", "linux-elf", "20261225-https-pos")
os.makedirs(OUT, exist_ok=True)
SER = os.path.join(OUT, "serial.log")

def main():
    q = find_qemu(None)
    proc, s = boot(q, ISO, 4711,
                   extra_args=["-netdev", "user,id=n0", "-device", "e1000"],
                   serial=SER, monitor_wait=40)
    try:
        shell_ok = reach_text_shell(s, serial_path=SER, timeout=120)
        time.sleep(2)
        url = os.environ.get("HTTPS_URL", "https://example.com/")
        type_text(s, "curl %s\n" % url, 0.1)
        time.sleep(14)
        scr = read_screen(s)
        with open(os.path.join(OUT, "screen.txt"), "w") as f:
            f.write(scr)
        print("SHELL_OK=%s" % shell_ok)
        print("=== SCREEN ===")
        print(scr)
    finally:
        kill_qemu(proc)

if __name__ == "__main__":
    main()
