#!/usr/bin/env python3
"""make_probe_disk.py -- build a scratch FAT32 disk holding the clang-built
CE probes for the v2.96 route-A guest test.

Reuses kernel_v25/build/mkdisk.py's FatImage (same on-disk layout the kernel
mounts without format). The image carries only:
  /bin/clangc.ce    (C probe, clang-14 + ld.lld)
  /bin/clangcpp.ce  (C++ probe, clang++-14 + ld.lld)

Usage:
  python3 tools/clang-eval/make_probe_disk.py [out.img]
"""
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))

spec = importlib.util.spec_from_file_location(
    "mkdisk", os.path.join(ROOT, "kernel_v25", "build", "mkdisk.py"))
mk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mk)

PROBES = ["clangc.ce", "clangcpp.ce", "ns_dt.ce"]
# install.ok marks the volume as an installed CatOS system (bootscan/boot
# branch); without it the first-boot wizard path may take over the session.
INSTALL_MARKER = ("etc", "install.ok", b"CATOS-INSTALLED\n")
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
    ROOT, "artifacts", "review", "v296-clang", "probe_disk.img")


def main():
    img = mk.FatImage(8)  # 8 MiB, plenty for two <1 KiB CE images
    img.write_metadata()

    root = mk.ROOT_CLUS
    rbuf = bytearray(img.spc * 512)
    rbuf[0:64] = mk.dots_dents(root)
    img.write_clus(root, bytes(rbuf))
    dirs = {d: img.mkdir(root, d) for d in mk.STD_DIRS}

    img._file_index = []
    etc = dirs["etc"]
    mdir, mname, mdata = INSTALL_MARKER
    mclus = img.write_file(mdata)
    img.dir_add(etc, mname, 0x20, mclus, len(mdata))
    img._file_index.append(("/%s/%s" % (mdir, mname), mclus, len(mdata)))

    for name in PROBES:
        src = os.path.join(ROOT, "kernel_v25", "extapp", "bin", name)
        data = open(src, "rb").read()
        clus = img.write_file(data)
        img.dir_add(dirs["bin"], name, 0x20, clus, len(data))
        img._file_index.append(("/bin/" + name, clus, len(data)))
        print("  /bin/%-14s %d bytes" % (name, len(data)))

    img.finalize_fsinfo()
    errs = img.verify()
    if errs:
        print("verify errors:", errs)
        sys.exit(1)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "wb") as fh:
        fh.write(img.img)
    print("OK -> %s (%d MiB, %d files)" % (OUT, 8, len(PROBES)))


if __name__ == "__main__":
    main()
