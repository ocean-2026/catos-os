#!/usr/bin/env python3
"""sec1204_probe.py -- targeted regression for T-2026-12-03-01/02.

T-01 (scheme B'): `sudo` must authenticate against the root password record.
  route 1  root password unset  -> elevation refused (never an open door)
  route 2  wrong password       -> refused, failure counted in audit, no
                                   plaintext logged
  route 3  correct password    -> session temporarily elevated to uid 0
  leak:    the typed password must not appear on screen, in the audit
           ring, or on the serial channel.

T-02 (scheme B): /etc/grants delegation lineage.
  - a grantor can only confer bits it holds (over-reach rejected + audited)
  - cascade revocation: when A loses a bit it delegated to B, B loses it,
    and B's downstream grantees lose it recursively.

Only these two scenarios are exercised; the full 14-gate suite is run by
the maintainer after merge.

usage:
  python3 tests/sec1204_probe.py [catos.iso] [--qemu PATH] [--port N]
"""
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from qemu_driver import (boot, find_qemu, kill_qemu, screen_text, sendkey,
                         type_text, wait_for_prompt, read_screen)  # noqa: E402

REPO = os.path.dirname(HERE)
ISO = os.path.join(REPO, "kernel_v25", "catos.iso")
ART = os.path.join(REPO, "artifacts", "v283", "sec-1204")

ROOT_PW = "S3cretpw"
WRONG_PW = "wrongpass"


class Report(object):
    def __init__(self):
        self.n = 0
        self.fails = []
        self.blobs = []

    def check(self, name, cond, detail=""):
        self.n += 1
        ok = bool(cond)
        print("  %-28s %s" % (name, "PASS" if ok else "FAIL"))
        if not ok:
            self.fails.append(name)
            if detail:
                print("      " + detail[-300:].replace("\n", " "))
        self.blobs.append((name, ok, detail[-600:]))

    def save(self, path):
        with open(path, "w") as f:
            for name, ok, detail in self.blobs:
                f.write("%-28s %s\n" % (name, "PASS" if ok else "FAIL"))
                if detail:
                    f.write("    " + detail.replace("\n", " | ") + "\n")


def win_path(p):
    return os.path.abspath(p).replace("\\", "/")


def make_session(qemu, iso, port, disk, serial):
    for p in (disk, serial):
        if os.path.exists(p):
            os.remove(p)
    with open(disk, "wb") as f:
        f.truncate(64 * 1024 * 1024)
    proc, sock = boot(qemu, iso, port, disk=win_path(disk),
                      extra_args=["-smp", "1", "-cpu", "qemu32", "-vga", "vmware",
                                   "-serial", "file:" + win_path(serial)])
    return proc, sock


def settle_text(sock):
    """Boot defaults to gfx24; blind-switch to the text backend (0xB8000)."""
    time.sleep(18)
    for _ in range(4):
        type_text(sock, "text")
        sendkey(sock, "ret", 1.0)
        sendkey(sock, "y", 0.5)
        sendkey(sock, "ret", 2.0)
        if wait_for_prompt(sock, timeout=15):
            return True
    return wait_for_prompt(sock, timeout=30)


def do(sock, line, wait=1.4):
    type_text(sock, line)
    sendkey(sock, "ret", wait)


def clear(sock, wait=0.8):
    do(sock, "clear", wait)


def fresh_volume(sock, r):
    do(sock, "format", 1.2)
    sendkey(sock, "y", 0.4)
    sendkey(sock, "ret", 15.0)
    ok = wait_for_prompt(sock, timeout=60)
    r.check("volume-format", ok, "shell did not return after format")


# --------------------------------------------------------------------------
# T-02: grants lineage + cascade revocation
# --------------------------------------------------------------------------
def run_grants(qemu, iso, port, r):
    disk = os.path.join(HERE, "qemu_disk_sec1204_grants.img")
    serial = os.path.join(ART, "serial-grants.log")
    proc, sock = make_session(qemu, iso, port, disk, serial)
    captured = []
    try:
        if not settle_text(sock):
            r.check("grants-boot", False, "prompt never appeared")
            return
        fresh_volume(sock, r)

        clear(sock)
        do(sock, "useradd alice 101 101 11", 1.5)   # NET|USERADM
        t = screen_text(sock)
        captured.append("## useradd alice\n" + t)
        r.check("grant-useradd-alice", "user added" in t, t)

        clear(sock)
        do(sock, "useradd carol 103 103 0", 1.5)
        t = screen_text(sock)
        captured.append("## useradd carol\n" + t)
        r.check("grant-useradd-carol", "user added" in t, t)

        clear(sock)
        do(sock, "grants", 1.2)
        t = screen_text(sock)
        captured.append("## grants (root -> alice)\n" + t)
        r.check("grant-record-root-alice", "alice" in t and "0x11" in t.upper()
                or "11" in t, t)

        clear(sock)
        do(sock, "login alice", 1.5)
        t = screen_text(sock)
        captured.append("## login alice\n" + t)
        r.check("grant-login-alice", "alice" in t, t)

        # alice delegates NET (0x1) to carol -- subset she holds.
        clear(sock)
        do(sock, "chcaps 1 carol", 1.5)
        t = screen_text(sock)
        captured.append("## alice -> carol NET\n" + t)
        r.check("grant-alice-carol-ok", "capabilities updated" in t, t)

        clear(sock)
        do(sock, "id carol", 1.2)
        t = screen_text(sock)
        captured.append("## id carol (after grant)\n" + t)
        r.check("grant-carol-holds-net", "caps=0x1" in t, t)

        # over-reach: alice holds NET|USERADM, not KILL(0x2); NET|KILL=0x3
        # must be refused by the subset rule at the grant layer.
        clear(sock)
        do(sock, "chcaps 3 carol", 1.5)
        t = screen_text(sock)
        captured.append("## over-reach chcaps 3 carol (rejected)\n" + t)
        r.check("grant-overreach-denied",
                "cannot grant capabilities you do not hold" in t, t)

        clear(sock)
        do(sock, "grants", 1.2)
        t = screen_text(sock)
        captured.append("## grants (alice -> carol)\n" + t)
        r.check("grant-lineance-row", "alice" in t and "carol" in t, t)

        # back to root, strip alice down to zero -> cascade strips carol.
        clear(sock)
        do(sock, "login root", 1.5)
        t = screen_text(sock)
        captured.append("## login root\n" + t)

        clear(sock)
        do(sock, "chcaps 0 alice", 1.5)
        t = screen_text(sock)
        captured.append("## chcaps 0 alice (cascade trigger)\n" + t)
        r.check("grant-root-strip-alice", "capabilities updated" in t, t)

        clear(sock)
        do(sock, "id carol", 1.2)
        t = screen_text(sock)
        captured.append("## id carol (after cascade)\n" + t)
        r.check("grant-cascade-carol-drops", "caps=0x0" in t, t)

        clear(sock)
        do(sock, "grants", 1.2)
        t = screen_text(sock)
        captured.append("## grants (after cascade)\n" + t)
        r.check("grant-cascade-row-gone", "carol" not in t.split("GRANTOR")[-1]
                or "alice" not in t, t)

        clear(sock)
        do(sock, "audit 20", 1.5)
        t = screen_text(sock)
        captured.append("## audit ring\n" + t)
        r.check("grant-audit-trace",
                "revoke" in t or "grant" in t, t)

        with open(os.path.join(ART, "grants-stage.txt"), "w") as f:
            f.write("\n\n".join(captured))
    finally:
        kill_qemu(proc)


# --------------------------------------------------------------------------
# T-01: sudo root-password elevation
# --------------------------------------------------------------------------
def run_sudo(qemu, iso, port, r):
    disk = os.path.join(HERE, "qemu_disk_sec1204_sudo.img")
    serial = os.path.join(ART, "serial-sudo.log")
    proc, sock = make_session(qemu, iso, port, disk, serial)
    captured = []
    try:
        if not settle_text(sock):
            r.check("sudo-boot", False, "prompt never appeared")
            return
        fresh_volume(sock, r)

        # route 1: root record has no password -> refuse as non-root user.
        clear(sock)
        do(sock, "login user", 1.5)
        t = screen_text(sock)
        captured.append("## login user\n" + t)
        r.check("sudo-login-user", "user" in t, t)

        clear(sock)
        do(sock, "sudo whoami", 1.5)
        t = screen_text(sock)
        captured.append("## route1 sudo (root pw unset)\n" + t)
        r.check("sudo-route1-refused",
                "root password not set" in t, t)

        clear(sock)
        do(sock, "whoami", 1.0)
        t = screen_text(sock)
        captured.append("## whoami after route1\n" + t)
        r.check("sudo-route1-still-user", "user" in t, t)

        # back to root (open account at this point), set a root password.
        do(sock, "login root", 1.5)
        clear(sock)
        do(sock, "passwd root", 1.2)
        type_text(sock, ROOT_PW); sendkey(sock, "ret", 0.8)
        type_text(sock, ROOT_PW); sendkey(sock, "ret", 1.2)
        t = screen_text(sock)
        captured.append("## set root password\n" + t)
        r.check("sudo-root-pw-set", "password set" in t, t)

        do(sock, "login user", 1.5)

        # route 2: wrong password -> refused, session unchanged, counted.
        clear(sock)
        do(sock, "sudo whoami", 1.2)
        type_text(sock, WRONG_PW); sendkey(sock, "ret", 1.5)
        t = screen_text(sock)
        captured.append("## route2 wrong password\n" + t)
        r.check("sudo-route2-refused", "incorrect password" in t, t)

        clear(sock)
        do(sock, "whoami", 1.0)
        t = screen_text(sock)
        captured.append("## whoami after route2\n" + t)
        r.check("sudo-route2-still-user", "user" in t, t)

        clear(sock)
        do(sock, "audit 20", 1.5)
        t = screen_text(sock)
        captured.append("## audit after wrong password\n" + t)
        r.check("sudo-route2-counted", "auth-fail" in t, t)

        # route 3: correct password -> elevated for the wrapped command.
        clear(sock)
        do(sock, "sudo whoami", 1.2)
        type_text(sock, ROOT_PW); sendkey(sock, "ret", 1.5)
        t = screen_text(sock)
        captured.append("## route3 correct password\n" + t)
        r.check("sudo-route3-root", "root" in t, t)

        clear(sock)
        do(sock, "whoami", 1.0)
        t = screen_text(sock)
        captured.append("## whoami after sudo restored\n" + t)
        r.check("sudo-route3-restored-user", "user" in t, t)

        # leak check: password strings must appear nowhere observable.
        blob = "\n".join(captured)
        if os.path.exists(serial):
            blob += "\n" + open(serial, errors="replace").read()
        r.check("sudo-no-plaintext-screen", ROOT_PW not in blob,
                "root password leaked to screen/audit/serial")
        r.check("sudo-no-wrongpw-leak", WRONG_PW not in blob,
                "wrong password leaked to screen/audit/serial")

        with open(os.path.join(ART, "sudo-stage.txt"), "w") as f:
            f.write(blob)
    finally:
        kill_qemu(proc)


def main():
    args = sys.argv[1:]
    iso = ISO
    if args and not args[0].startswith("--"):
        iso = args.pop(0)
    qemu = find_qemu(None)
    if not qemu:
        print("QEMU FAIL: qemu-system-i386 not found")
        return 2
    port = 4743
    if "--port" in args:
        port = int(args[args.index("--port") + 1])

    os.makedirs(ART, exist_ok=True)
    r = Report()
    print("== T-02 grants lineage ==")
    run_grants(qemu, iso, port, r)
    print("== T-01 sudo password ==")
    run_sudo(qemu, iso, port + 1, r)

    r.save(os.path.join(ART, "probe-results.txt"))
    print("\nsec1204_probe: %d/%d PASS" % (r.n - len(r.fails), r.n))
    if r.fails:
        print("FAILED: " + ", ".join(r.fails))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
