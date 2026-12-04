#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""启动健康检查：纯 boot，不跑探针；确认 shell prompt、无 panic/BSOD。"""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import driver_lib as d
import qemu_driver as q

ART = os.path.join(HERE, "health")

def main():
    proc, s, serial = d.boot(ART, "health")
    try:
        time.sleep(25.0)
        txt = d.read_serial(serial)
        bad = [ln for ln in txt.splitlines() if
               any(w in ln for w in ["panic", "BSOD", "PTE", "unmapped", "GPF", "#PF", "fault"])]
        print("--- panic/fault lines:", len(bad))
        for ln in bad[:10]:
            print("  !", ln)
        prompt = any("prompt ready" in ln or "root@catos" in ln for ln in txt.splitlines())
        print("--- prompt seen:", prompt)
        d.shoot(s, ART, "health.png")
    finally:
        q.kill_qemu(proc)

if __name__ == "__main__":
    main()
