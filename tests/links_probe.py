#!/usr/bin/env python3
"""links_probe.py - boot CatOS, stage the Links 2.30 static i386 ELF into
/bin/links.elf on a seeded test disk, then run `links -dump /TEST.HTML`.

Mirrors tests/linux_elf_probe.py (FatImage seed + qemu_driver boot).  This
probe does NOT rebuild the kernel: it boots the worktree catos.iso and a
separate seeded disk.  The Links ELF is injected by the disk writer (it is
deliberately kept out of gen_builtin's embedded blob table -- see
artifacts/links/20261224/GAP.md).

Evidence lands under artifacts/links/20261224/: screen.txt, serial.txt,
links.elf.sha256, run.log.  PASS is reported against expected dump text;
whatever actually appears (ENOSYS / panic / hang) is saved raw for the gap
report.
"""
import argparse, hashlib, os, shutil, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))
import qemu_driver, mkdisk

DEFAULT_ELF = os.path.join(REPO, "kernel_v25", "extapp", "bin", "links.elf")
TEST_HTML = b"""<html><head><title>Links Probe Page</title></head>
<body>
<h1>Links Probe Heading</h1>
<p>This is a paragraph with an entity: &amp; &lt; &gt; &quot;quoted&quot;.</p>
<p>Follow <a href="/TEST.HTML">this local link</a> for the probe page.</p>
<table border="1"><tr><th>Col A</th><th>Col B</th></tr>
<tr><td>one</td><td>two</td></tr></table>
</body></html>
"""


def prep_disk(disk_path, elf_bytes, disk_name, html_name, html_bytes):
    g = mkdisk._load_gen_builtin()
    img = mkdisk.FatImage(64)
    img.write_metadata()
    root = mkdisk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mkdisk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mkdisk.STD_DIRS}
    selected = list(g.FILES)
    for path, src in g.OPTIONAL:
        if os.path.exists(src):
            selected.append((path, src))
    for path, src in getattr(g, "PKG_FILES", []):
        selected.append((path, src))
    for path, src in selected:
        if not os.path.exists(src):
            continue
        data = open(src, "rb").read()
        top = path.strip("/").split("/")[0]
        if top not in dirs:
            dirs[top] = img.mkdir(root, top)
        first = img.write_file(data)
        img.dir_add(dirs[top], os.path.basename(path), 0x20, first, len(data))
    bdir = dirs["bin"]
    first = img.write_file(elf_bytes)
    img.dir_add(bdir, disk_name, 0x20, first, len(elf_bytes))
    first = img.write_file(html_bytes)
    img.dir_add(root, html_name, 0x20, first, len(html_bytes))
    img.finalize_fsinfo()
    with open(disk_path, "wb") as fh:
        fh.write(img.img)
    return img.verify()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, default=4811)
    ap.add_argument("--elf", default=DEFAULT_ELF)
    ap.add_argument("--disk-name", default="links.elf")
    ap.add_argument("--target", default="/TEST.HTML")
    ap.add_argument("--timeout", type=float, default=90.0)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    if not os.path.exists(args.elf):
        print("ERROR: %s missing; run tools/links/build_links.sh" % args.elf)
        return 2
    elf_bytes = open(args.elf, "rb").read()
    sha = hashlib.sha256(elf_bytes).hexdigest()
    sha_name = os.path.splitext(args.disk_name)[0] + ".sha256"
    with open(os.path.join(args.out, sha_name), "w") as fh:
        fh.write("%s  %s (%d bytes)\n" % (sha, args.disk_name, len(elf_bytes)))
    print("staged /bin/%s: %d B sha256=%s" % (args.disk_name, len(elf_bytes), sha))

    stage = tempfile.mkdtemp(prefix="catos_links_stage_")
    disk = os.path.join(stage, "disk.img")
    errs = prep_disk(disk, elf_bytes, args.disk_name, "TEST.HTML", TEST_HTML)
    print("fs verify errs=%s" % (errs or []))

    qemu = qemu_driver.find_qemu()
    proc = sock = None
    serial_path = os.path.join(args.out, "serial.txt")
    try:
        proc, sock = qemu_driver.boot(qemu, args.iso, args.port, disk=disk,
                                      serial=serial_path)
        if not qemu_driver.reach_text_shell(sock, serial_path=serial_path,
                                            timeout=120.0):
            raise RuntimeError("guest shell prompt never appeared")
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            raise RuntimeError("prompt unavailable")
        qemu_driver.clear_screen(sock)
        cmd = "/bin/%s -dump %s" % (args.disk_name, args.target)
        print("guest command: %s" % cmd)
        qemu_driver.type_text(sock, cmd, 0.02)
        qemu_driver.sendkey(sock, "ret", 1.0)
        time.sleep(args.timeout)
        txt = qemu_driver.screen_text(sock)
        open(os.path.join(args.out, "screen.txt"), "w").write(txt)
        print("--- screen tail ---")
        print(txt[-1200:])
        # Save a copy of serial if boot() did not already write it.
        if os.path.exists(serial_path):
            print("serial saved: %s (%d B)" % (serial_path,
                                             os.path.getsize(serial_path)))
        expect = "Links Probe Heading"
        ok = expect in txt
        print("RESULT:", "PASS" if ok else "FAIL (heading not on screen)")
        qemu_driver.type_text(sock, "shutdown")
        qemu_driver.sendkey(sock, "ret", 1.0)
        try:
            proc.wait(timeout=15)
        except Exception:
            qemu_driver.kill_qemu(proc)
        return 0 if ok else 1
    finally:
        if proc is not None:
            qemu_driver.kill_qemu(proc)
        shutil.rmtree(stage, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
