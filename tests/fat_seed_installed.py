#!/usr/bin/env python3
"""fat_seed_installed.py -- mark a disposable CatOS/FAT32 volume as installed.

The kernel treats a volume as already installed when `/etc/install.ok` exists
(see instwiz.c `instwiz_not_installed()`).  Gate fixtures that boot a seeded
disk and then run injected CEs / read-only fsck must NOT replay the install
wizard: a wizard-first boot steps lang -> disk -> confirm and re-seeds /bin
from the kernel image, which wipes the CE injected into the disposable copy
(guest `spawn fail=-2`).  Seeding the installed marker up front puts the
session on the `installed-shell` branch: no wizard opens, injected content
survives.

The pristine seed image (`kernel_v25/catos_disk.img`) is never written here;
callers seed only their own disposable copy.  If the volume has no ETC
directory yet, one is created in the root before the marker file is written.

usage:
    python3 tests/fat_seed_installed.py <img> [marker-text]
"""
import struct
import sys

EOC = 0x0FFFFFFF


def name83(base, ext=""):
    out = bytearray(b" " * 11)
    b = base[:8].upper().encode("latin-1", "replace")
    e = ext[:3].upper().encode("latin-1", "replace")
    out[0:len(b)] = b
    out[8:8 + len(e)] = e
    return bytes(out)


def _geometry(img):
    with open(img, "rb") as f:
        mbr = f.read(512)
    if mbr[510] != 0x55 or mbr[511] != 0xAA:
        raise RuntimeError("no MBR signature at LBA 0")
    part_start = int.from_bytes(mbr[446 + 8:446 + 12], "little")
    with open(img, "rb") as f:
        f.seek(part_start * 512)
        dbr = f.read(512)
    if dbr[510] != 0x55 or dbr[511] != 0xAA:
        raise RuntimeError("no DBR signature at LBA %d" % part_start)
    bps = int.from_bytes(dbr[0x0B:0x0D], "little")
    spc = dbr[0x0D]
    rsvd = int.from_bytes(dbr[0x0E:0x10], "little")
    nfats = dbr[0x10]
    fatsz = int.from_bytes(dbr[0x24:0x28], "little")
    root_clus = int.from_bytes(dbr[0x2C:0x30], "little")
    fat_off = (part_start + rsvd) * bps
    data_off = (part_start + rsvd + nfats * fatsz) * bps
    return dict(part_start=part_start, bps=bps, spc=spc, rsvd=rsvd,
                nfats=nfats, fatsz=fatsz, root_clus=root_clus,
                fat_off=fat_off, data_off=data_off,
                total_cl=fatsz * bps // 4)


def _read(img, off, n):
    with open(img, "rb") as f:
        f.seek(off)
        return f.read(n)


def _write(img, off, data):
    with open(img, "r+b") as f:
        f.seek(off)
        f.write(data)


def _fat_get(g, img, c):
    return struct.unpack("<I", _read(img, g["fat_off"] + c * 4, 4))[0] & 0x0FFFFFFF


def _fat_set(g, img, c, val):
    val &= 0x0FFFFFFF
    ent = struct.unpack("<I", _read(img, g["fat_off"] + c * 4, 4))[0] & 0xF0000000
    for mirror in range(g["nfats"]):
        off = g["fat_off"] + mirror * g["fatsz"] * g["bps"] + c * 4
        _write(img, off, struct.pack("<I", ent | val))


def _clus_off(g, c):
    return g["data_off"] + (c - 2) * g["spc"] * g["bps"]


def _alloc_cluster(g, img):
    for c in range(3, g["total_cl"]):
        if _fat_get(g, img, c) == 0:
            _fat_set(g, img, c, EOC)
            return c
    raise RuntimeError("no free cluster in seed image")


def _free_slot_in(g, img, cl):
    """Return abs file offset of a free (0x00 / 0xE5) dirent in a dir chain."""
    seen, cur = set(), cl
    while 2 <= cur < 0x0FFFFFF8 and cur not in seen:
        seen.add(cur)
        buf = _read(img, _clus_off(g, cur), g["spc"] * g["bps"])
        for i in range(0, len(buf), 32):
            if buf[i] in (0x00, 0xE5):
                return _clus_off(g, cur) + i
        cur = _fat_get(g, img, cur)
    return None


def _dir_entries(g, img, cl):
    """Yield (abs_off, attr, cluster, size, raw) for non-free entries."""
    seen, c = set(), cl
    while 2 <= c < 0x0FFFFFF8 and c not in seen:
        seen.add(c)
        buf = _read(img, _clus_off(g, c), g["spc"] * g["bps"])
        for i in range(0, len(buf), 32):
            e = buf[i:i + 32]
            if e[0] == 0x00:
                return
            if e[0] == 0xE5 or e[11] == 0x0F:
                continue
            clus = (int.from_bytes(e[20:22], "little") << 16) | \
                int.from_bytes(e[26:28], "little")
            size = int.from_bytes(e[28:32], "little")
            yield _clus_off(g, c) + i, e[11], clus, size, e
        c = _fat_get(g, img, c)


def _find_etc(g, img):
    for _off, attr, clus, _sz, e in _dir_entries(g, img, g["root_clus"]):
        if attr == 0x10 and e[0:8].decode("latin-1").strip().upper() == "ETC":
            return clus
    return None


def already_installed(g, img):
    etc = _find_etc(g, img)
    if etc is None:
        return False
    for _o, _a, _c, _s, ee in _dir_entries(g, img, etc):
        if ee[0:11] == name83("install", "ok"):
            return True
    return False


def _ensure_etc(g, img):
    """Return ETC dir cluster, creating a minimal one in root if absent."""
    etc = _find_etc(g, img)
    if etc is not None:
        return etc
    etc = _alloc_cluster(g, img)
    # empty directory cluster (zeroed)
    _write(img, _clus_off(g, etc), b"\x00" * g["spc"] * g["bps"])
    slot = _free_slot_in(g, img, g["root_clus"])
    if slot is None:
        raise RuntimeError("root directory full; cannot add ETC")
    ent = bytearray(32)
    ent[0:11] = name83("etc")
    ent[11] = 0x10  # directory
    ent[20:22] = struct.pack("<H", (etc >> 16) & 0xFFFF)
    ent[26:28] = struct.pack("<H", etc & 0xFFFF)
    _write(img, slot, bytes(ent))
    return etc


def seed_textboot(img):
    """v2.91: drop /etc/TEXTBOOT diagnostic marker so an installed fixture disk
    stays on the text-shell boot branch (normal installed disks auto-start the
    desktop).  Idempotent."""
    g = _geometry(img)
    etc_clus = _ensure_etc(g, img)
    for _o, _a, _c, _s, ee in _dir_entries(g, img, etc_clus):
        if ee[0:11] == name83("textboot"):
            return False
    slot = _free_slot_in(g, img, etc_clus)
    if slot is None:
        raise RuntimeError("etc directory full")
    new_clus = _alloc_cluster(g, img)
    body = b"1\n"
    _write(img, _clus_off(g, new_clus), body.ljust(g["spc"] * g["bps"], b"\x00"))
    ent = bytearray(32)
    ent[0:11] = name83("textboot")
    ent[11] = 0x20
    ent[20:22] = struct.pack("<H", (new_clus >> 16) & 0xFFFF)
    ent[26:28] = struct.pack("<H", new_clus & 0xFFFF)
    ent[28:32] = struct.pack("<I", len(body))
    _write(img, slot, bytes(ent))
    return True


def seed_install_ok(img, marker=b"installed\n"):
    """Write /etc/install.ok into `img` in place. Idempotent.
    Also seeds /etc/TEXTBOOT (gate/diagnostic fixture marker -> text shell)."""
    g = _geometry(img)
    etc_clus = _ensure_etc(g, img)
    added = False
    if not already_installed(g, img):
        slot = _free_slot_in(g, img, etc_clus)
        if slot is None:
            raise RuntimeError("etc directory full")
        new_clus = _alloc_cluster(g, img)
        chunk = marker.ljust(g["spc"] * g["bps"], b"\x00")
        _write(img, _clus_off(g, new_clus), chunk)
        ent = bytearray(32)
        ent[0:11] = name83("install", "ok")
        ent[11] = 0x20
        ent[20:22] = struct.pack("<H", (new_clus >> 16) & 0xFFFF)
        ent[26:28] = struct.pack("<H", new_clus & 0xFFFF)
        ent[28:32] = struct.pack("<I", len(marker))
        _write(img, slot, bytes(ent))
        added = True
    seed_textboot(img)
    return added


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    marker = sys.argv[2].encode("latin-1") if len(sys.argv) > 2 else b"installed\n"
    added = seed_install_ok(sys.argv[1], marker)
    print("install.ok %s" % ("seeded" if added else "already present"))
