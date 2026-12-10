#!/usr/bin/env python3
"""T-31 QEMU runner: boot a CatOS image under the single-instance gate,
capture COM1 serial to a file, optionally wait for a regex, then stop.

Usage:
  run_qemu.py --mode iso   --iso catos.iso --disk catos_disk.img \
              --serial out.log [--wait BOOTDEV] [--timeout 90]
  run_qemu.py --mode disk  --disk catos_disk.img --serial out.log
"""
import argparse, os, re, signal, subprocess, sys, time

QEMU = "/home/user/.local/bin/qemu-system-i386"

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", choices=["iso", "disk"], required=True)
    ap.add_argument("--iso", default="")
    ap.add_argument("--disk", default="")
    ap.add_argument("--serial", required=True)
    ap.add_argument("--wait", default="")
    ap.add_argument("--timeout", type=float, default=90.0)
    ap.add_argument("--mem", default="256")
    ap.add_argument("--extra", default="")
    ap.add_argument("--keep-running", action="store_true")
    args = ap.parse_args()

    os.makedirs(os.path.dirname(os.path.abspath(args.serial)), exist_ok=True)
    if os.path.exists(args.serial):
        os.remove(args.serial)

    cmd = [QEMU, "-m", args.mem, "-display", "none", "-monitor", "none",
           "-no-reboot", "-serial", "file:" + args.serial]
    if args.iso:
        cmd += ["-cdrom", args.iso]
    if args.disk:
        cmd += ["-drive", "file=%s,format=raw,if=ide" % args.disk]
    if args.mode == "iso":
        cmd += ["-boot", "order=d"]
    if args.extra:
        cmd += args.extra.split()

    print("+", " ".join(cmd))
    p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    deadline = time.time() + args.timeout
    hit = False
    pat = re.compile(args.wait) if args.wait else None
    last = ""
    try:
        while time.time() < deadline:
            time.sleep(0.5)
            if os.path.exists(args.serial):
                with open(args.serial, "r", errors="replace") as f:
                    txt = f.read()
                last = txt
                if pat and pat.search(txt):
                    hit = True
                    if not args.keep_running:
                        break
            if p.poll() is not None:
                break
    except KeyboardInterrupt:
        pass
    finally:
        if not args.keep_running:
            p.send_signal(signal.SIGTERM)
            try:
                p.wait(timeout=5)
            except Exception:
                p.kill()

    if pat:
        print("wait-hit:", hit)
    # echo tail of serial for the log
    tail = "\n".join(last.splitlines()[-25:])
    print("---- serial tail ----")
    print(tail)
    sys.exit(0 if (not pat or hit) else 2)

if __name__ == "__main__":
    main()
