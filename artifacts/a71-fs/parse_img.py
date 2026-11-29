#!/usr/bin/env python3
"""Host-side FAT32 inspector for CatOS image."""
import struct, sys, os

IMG = sys.argv[1] if len(sys.argv) > 1 else \
    "/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/a71-fs/disk-boot1.img"
f = open(IMG, "rb")

def read_lba(lba, nsec):
    f.seek(lba * 512); return f.read(nsec * 512)

PART = 1
dbr = read_lba(PART, 1)
spc = dbr[0x0D]
rsvd = struct.unpack("<H", dbr[0x0E:0x10])[0]
nfat = dbr[0x10]
fatsz = struct.unpack("<I", dbr[0x24:0x28])[0]
data = PART + rsvd + nfat * fatsz
fat1 = PART + rsvd
print("spc=%d rsvd=%d nfat=%d fatsz=%d data_lba=%d fat1_lba=%d" %
      (spc, rsvd, nfat, fatsz, data, fat1))

def cluster_lba(c): return data + (c - 2) * spc
def fat_entry(c):
    f.seek(fat1 * 512 + c * 4)
    return struct.unpack("<I", f.read(4))[0] & 0x0FFFFFFF

LFN_SLOT = [1,3,5,7,9,14,16,18,20,22,24,28,30]
def lfn_name(parts):
    # parts: list of (seq, bytes32) in disk order (descending seq on disk)
    ucs = {}
    for b in parts:
        seq = b[0] & 0x1F
        for k, off in enumerate(LFN_SLOT):
            v = struct.unpack("<H", b[off:off+2])[0]
            if v not in (0xFFFF, 0):
                ucs[(seq-1)*13 + k] = v
    out = ""
    for k in sorted(ucs):
        out += chr(ucs[k]) if ucs[k] < 0x80 else "?"
    return out

def walk_dir(c, title, depth=0):
    blanks = "  " * depth
    print("\n%s== %s : cluster %d  FAT=0x%08X ==" % (blanks, title, c, fat_entry(c)))
    chain = []
    while c >= 2 and c < 0x0FFFFFF0:
        chain.append(c)
        n = fat_entry(c)
        if n == 0x0FFFFFFF or n < 2: break
        c = n
    lfn_parts = []
    idx = 0
    for cc in chain:
        blk = read_lba(cluster_lba(cc), spc)
        per = spc * 512 // 32
        for i in range(per):
            b = blk[i*32:(i+1)*32]
            if b[0] == 0x00:
                print("%s  [END]" % blanks); return
            if b[0] == 0xE5:
                print("%s  [%d] <DEL>" % (blanks, idx)); idx += 1; continue
            if b[11] == 0x0F:
                lfn_parts.append(b); continue
            clus = (b[20] << 16) | (b[21] << 24) | b[26] | (b[27] << 8)
            size = struct.unpack("<I", b[28:32])[0]
            short = b[0:11].decode("latin-1").strip()
            long = lfn_name(lfn_parts) if lfn_parts else ""
            print("%s  [%d] short=%-11s lfn=%-22s attr=0x%02X clus=%5d fat[clus]=0x%08X size=%d"
                  % (blanks, idx, short, long, b[11], clus, fat_entry(clus) if clus>=2 else 0, size))
            lfn_parts = []
            idx += 1

walk_dir(2, "ROOT")

# dump the clusters of interest found above
for c in sys.argv[2:]:
    walk_dir(int(c), "dir cluster %s" % c, 1)
