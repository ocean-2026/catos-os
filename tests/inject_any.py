#!/usr/bin/env python3
"""Inject a file into a named directory on a CatOS-formatted FAT32 volume.

Usage:
    inject_any.py <img> <src-file> <8.3-NAME> [DIR]   e.g. TEST_AB.CE [BIN]

DIR defaults to BIN; pass ETC to drop a marker file (e.g. INSTALL.OK) into
the etc directory. The same writer is reused by the ce fixture to stop the
wizard-first replay from rebuilding /bin and wiping the injected attack CEs.

P1-7 -- the FAT geometry is now READ FROM THE DISK instead of being
hard-coded.  The old version assumed RSVD=33 / SPC=8 / FAT_SZ=8192 (a 4 GiB
volume), but the kernel's fat_mkfs() picks the sectors-per-cluster and the
FAT size from the drive capacity, and it always writes RESERVED=32.  On a
64 MiB volume the kernel uses SPC=1 / FAT_SZ=1024, so the hard-coded
geometry addressed the wrong sectors and every injection corrupted the
volume or failed outright.

The BPB (BIOS Parameter Block) lives in the DBR, which the kernel writes
to LBA 1 (PART_START = 1) -- the MBR at LBA 0 points there through its
partition entry.  This script therefore:

  1. reads the MBR (LBA 0) and takes the partition's start LBA from it,
  2. reads the DBR at that LBA and takes bytes-per-sector, sectors-per-
     cluster, reserved sectors, FAT count, FAT size and root cluster from
     the BPB,
  3. derives the FAT offset and the data area offset from those values.

Everything else (directory walking, free-cluster search, chain rewriting)
is unchanged.
"""
import struct
import sys

# Build a standard 8.3 directory entry (8-char name + 3-char ext, NO dot,
# space padded).  The rules mirror the kernel's fat_name83() in src/fat.c:
# the LAST dot separates base from extension, both are upper-cased, the
# base is truncated to 8 characters and the extension to 3.
def name83_bytes(name):
    dot = name.rfind('.')
    base = name if dot < 0 else name[:dot]
    ext = '' if dot < 0 else name[dot + 1:]
    out = bytearray(b' ' * 11)
    b = base[:8].upper().encode('latin-1', 'replace')
    e = ext[:3].upper().encode('latin-1', 'replace')
    out[0:len(b)] = b
    out[8:8 + len(e)] = e
    return bytes(out)


class _Vol:
    """FAT32 geometry + read/write helpers bound to one image file."""

    def __init__(self, img):
        self.img = img
        mbr = self._r(0, 512)
        if mbr[510] != 0x55 or mbr[511] != 0xAA:
            raise RuntimeError('no MBR signature at LBA 0 (not a partitioned image?)')
        PE = 446
        if mbr[PE + 4] == 0:
            raise RuntimeError('no partition entry in the MBR')
        self.part_start = int.from_bytes(mbr[PE + 8:PE + 12], 'little')
        if self.part_start == 0:
            raise RuntimeError('partition entry has start LBA 0')

        dbr = self._r(self.part_start * 512, 512)
        if dbr[510] != 0x55 or dbr[511] != 0xAA:
            raise RuntimeError('no DBR signature at LBA %d (volume not formatted?)'
                               % self.part_start)
        self.bps = int.from_bytes(dbr[0x0B:0x0D], 'little')
        self.spc = dbr[0x0D]
        self.rsvd = int.from_bytes(dbr[0x0E:0x10], 'little')
        self.nfats = dbr[0x10]
        self.fatsz = int.from_bytes(dbr[0x24:0x28], 'little')
        self.root_clus = int.from_bytes(dbr[0x2C:0x30], 'little')
        total32 = int.from_bytes(dbr[0x20:0x24], 'little')
        if self.bps == 0 or self.spc == 0 or self.rsvd == 0 or \
                self.nfats == 0 or self.fatsz == 0:
            raise RuntimeError('implausible BPB in DBR')
        self.fat_off = (self.part_start + self.rsvd) * self.bps
        self.data_off = (self.part_start + self.rsvd +
                         self.nfats * self.fatsz) * self.bps
        self.total_cl = self.fatsz * self.bps // 4
        if total32:
            self.total_cl = min(self.total_cl, total32 // self.spc)

    def _r(self, off, n):
        with open(self.img, 'rb') as f:
            f.seek(off)
            return f.read(n)

    def _w(self, off, data):
        with open(self.img, 'r+b') as f:
            f.seek(off)
            f.write(data)

    def fat_get(self, cl):
        return struct.unpack('<I', self._r(self.fat_off + cl * 4, 4))[0] & 0x0FFFFFFF

    def fat_set(self, cl, val):
        val &= 0x0FFFFFFF
        ent = struct.unpack('<I', self._r(self.fat_off + cl * 4, 4))[0] & 0xF0000000
        self._w(self.fat_off + cl * 4, struct.pack('<I', ent | val))
        # the second FAT copy starts right after the first one
        self._w(self.fat_off + self.fatsz * self.bps + cl * 4,
                struct.pack('<I', ent | val))

    def cluster_off(self, cl):
        return self.data_off + (cl - 2) * self.spc * self.bps

    def chain(self, cl):
        out, seen = [], set()
        while 2 <= cl < 0x0FFFFFF8 and cl not in seen:
            seen.add(cl)
            out.append(cl)
            cl = self.fat_get(cl)
        return out

    def read_chain(self, cl):
        return b''.join(self._r(self.cluster_off(c), self.spc * self.bps)
                        for c in self.chain(cl))

    def free_run(self, n):
        free, cl = [], 2
        while cl < self.total_cl and len(free) < n:
            if self.fat_get(cl) == 0:
                free.append(cl)
            cl += 1
        if len(free) < n:
            raise RuntimeError('not enough free clusters: need %d got %d' % (n, len(free)))
        return free

    def find_dir_entries(self, cl, name_bytes):
        out = []
        for c in self.chain(cl):
            buf = self._r(self.cluster_off(c), self.spc * self.bps)
            for i in range(0, self.spc * self.bps, 32):
                e = buf[i:i + 32]
                if e[0] == 0:
                    return out
                if e[0] == 0xE5 or e[11] == 0x0F:
                    continue
                if e[0:11] == name_bytes:
                    out.append((self.cluster_off(c) + i, e[11],
                                (int.from_bytes(e[20:22], 'little') << 16) |
                                int.from_bytes(e[26:28], 'little'),
                                int.from_bytes(e[28:32], 'little')))
        return out


def inject_file(img, data, name83, dir_name='BIN'):
    """Write `data` as `name83` into directory `dir_name` (8.3 base) on `img`.

    Returns the first cluster of the written chain.  Existing entry is
    overwritten; missing entry gets a fresh free cluster.
    """
    vol = _Vol(img)
    name_bytes = name83_bytes(name83)
    dir_bytes = name83_bytes(dir_name)
    need = (len(data) + vol.spc * vol.bps - 1) // (vol.spc * vol.bps)

    dir_entries = vol.find_dir_entries(vol.root_clus, dir_bytes)
    if not dir_entries:
        raise RuntimeError('%s dir not found (disk not formatted?)' % dir_name)
    _, _, dir_cl, _ = dir_entries[0]

    ots = vol.find_dir_entries(dir_cl, name_bytes)
    if not ots:
        free_slot = None
        for c in vol.chain(dir_cl):
            buf = vol._r(vol.cluster_off(c), vol.spc * vol.bps)
            for i in range(0, vol.spc * vol.bps, 32):
                if buf[i] == 0 or buf[i] == 0xE5:
                    free_slot = vol.cluster_off(c) + i
                    break
            if free_slot:
                break
        if not free_slot:
            raise RuntimeError('no free dir slot in /%s' % dir_name)
        nr = vol.free_run(need)
        for i, c in enumerate(nr):
            vol._w(vol.cluster_off(c),
                   data[i * vol.spc * vol.bps:(i + 1) * vol.spc * vol.bps]
                   .ljust(vol.spc * vol.bps, b'\x00'))
            vol.fat_set(c, 0x0FFFFFFF if i == need - 1 else nr[i + 1])
        ent = bytearray(32)
        ent[0:11] = name_bytes
        ent[11] = 0x20
        ent[12:14] = struct.pack('<H', 0x5241)
        ent[14:16] = struct.pack('<H', 0x8B21)
        ent[16:18] = struct.pack('<H', 0x0000)
        ent[20:22] = struct.pack('<H', (nr[0] >> 16) & 0xFFFF)
        ent[22:24] = struct.pack('<H', 0x0000)
        ent[26:28] = struct.pack('<H', nr[0] & 0xFFFF)
        ent[28:32] = struct.pack('<I', len(data))
        vol._w(free_slot, bytes(ent))
        new_start = nr[0]
    else:
        ot_off, _, ot_cl, _ = ots[0]
        old_chain = vol.chain(ot_cl)
        if len(old_chain) >= need:
            for i in range(need):
                chunk = data[i * vol.spc * vol.bps:(i + 1) * vol.spc * vol.bps]
                vol._w(vol.cluster_off(old_chain[i]), chunk.ljust(vol.spc * vol.bps, b'\x00'))
            if len(old_chain) > need:
                for c in old_chain[need:]:
                    vol.fat_set(c, 0)
                vol.fat_set(old_chain[need - 1], 0x0FFFFFFF)
            new_start = old_chain[0]
        else:
            nr = vol.free_run(need)
            for i, c in enumerate(nr):
                vol._w(vol.cluster_off(c),
                       data[i * vol.spc * vol.bps:(i + 1) * vol.spc * vol.bps]
                       .ljust(vol.spc * vol.bps, b'\x00'))
                vol.fat_set(c, 0x0FFFFFFF if i == need - 1 else nr[i + 1])
            for c in old_chain:
                vol.fat_set(c, 0)
            new_start = nr[0]
        e = bytearray(vol._r(ot_off, 32))
        e[20:22] = struct.pack('<H', (new_start >> 16) & 0xFFFF)
        e[26:28] = struct.pack('<H', new_start & 0xFFFF)
        e[28:32] = struct.pack('<I', len(data))
        vol._w(ot_off, bytes(e))

    rb = vol.read_chain(new_start)[:len(data)]
    if rb != data:
        raise RuntimeError('inject verify: readback mismatch')
    return new_start


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        sys.exit(2)
    img, src, name83 = sys.argv[1], sys.argv[2], sys.argv[3]
    dir_name = sys.argv[4] if len(sys.argv) > 4 else 'BIN'
    data = open(src, 'rb').read()
    print('%s: %d bytes -> /%s' % (name83, len(data), dir_name))
    inject_file(img, data, name83, dir_name)
    print('inject ok')


if __name__ == '__main__':
    main()
