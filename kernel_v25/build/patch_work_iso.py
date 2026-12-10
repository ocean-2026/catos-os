import os
import sys
import struct
B = 2048
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = os.path.dirname(ROOT)
SRC = os.path.join(ROOT, 'build', 'catos_work.iso')
KERNEL = os.path.join(ROOT, 'build', 'kernel.bin')
# T-32: 允许把对照构建（CATOS_ISO_MODE=full）写到单独文件，不覆盖交付 ISO。
OUT = os.environ.get('CATOS_ISO_OUT') or os.path.join(ROOT, 'catos.iso')

# #99 guard: this script only PATCHES the prebuilt kernel.bin into the
# GRUB template -- it never compiles anything.  Running it directly after
# editing src/ silently produces an ISO with OLD code, which is exactly
# how the #96 PERM_EXEC tests "passed" against a kernel that did not
# contain the check at all (build/task.o was an hour older than task.c).
# Refuse to package a stale kernel unless the caller says --force.
def assert_kernel_fresh():
    kmt = os.path.getmtime(KERNEL)
    newer = []
    for sub in ('src', 'include'):
        d = os.path.join(ROOT, sub)
        for fn in os.listdir(d):
            if fn.endswith(('.c', '.h', '.inc')):
                p = os.path.join(d, fn)
                if os.path.getmtime(p) > kmt + 1:
                    newer.append(os.path.relpath(p, ROOT))
    if not newer or '--force' in sys.argv:
        return
    print('ERROR: build/kernel.bin is OLDER than %d source file(s):' % len(newer))
    for p in sorted(newer)[:10]:
        print('   ', p)
    if len(newer) > 10:
        print('    ... and %d more' % (len(newer) - 10))
    print('Run `sh build.sh iso` (full rebuild) first.  Only pass --force')
    print('if you deliberately want to package the stale kernel.')
    raise SystemExit(2)

assert_kernel_fresh()

w = open(SRC, 'rb').read()
kernel = open(KERNEL, 'rb').read()

# v2.83 GPL delivery: the bootloader is GPLv3, so every ISO must carry the
# notice, the licence text and a concrete source offer at the ISO root.
# Missing/empty files fail the build instead of silently shipping a disc
# without the required notices.
NOTICE_FILES = [
    (b'GRUB-GPLv3-NOTICE.TXT;1',
     os.path.join(REPO, 'legal', 'GRUB-GPLv3-NOTICE.txt')),
    (b'GRUB-SOURCE-OFFER.TXT;1',
     os.path.join(REPO, 'legal', 'GRUB-SOURCE-OFFER.txt')),
    (b'GPL-3.0.TXT;1',
     os.path.join(REPO, 'legal', 'GPL-3.0.txt')),
]
extra = []
for name, path in NOTICE_FILES:
    if not os.path.isfile(path):
        raise SystemExit('missing required legal file: %s' % path)
    data = open(path, 'rb').read()
    if not data:
        raise SystemExit('empty legal file: %s' % path)
    extra.append((name, data))

# v2.46: the embedded GRUB config waited `timeout=5` at the menu before
# booting the default entry -- ~5 s of dead menu countdown on every boot.
# Boot straight into CatOS.  The pattern is asserted unique so a GRUB
# image upgrade that changes the config layout fails loudly here instead
# of silently keeping the old delay.
# --- T-32 预览模式：给内嵌 grub.cfg 的内核行注入 catos.mode= ---
# ISO 只作安装介质：GRUB 显式传 catos.mode=preview，内核据此进全局只读预览态；
# 不依赖 BIOS 给光盘的盘号（0x9F/0xE0 在真机/虚拟机间并不统一）。
# 磁盘安装态由安装线 loader 传 catos.mode=full。
# 注意（上游 a97096b 坑）：kernel.bin 自身含 "catos.mode=" 字面量，不能全盘
# 搜索判断“已打”；这里按 ISO9660 目录树精确定位 /boot/grub/grub.cfg 再改。
ISO_MODE = os.environ.get("CATOS_ISO_MODE", "preview").strip().lower()

def _iso_records(lba, size, data):
    data = data[lba * B:(lba + (size + B - 1) // B) * B]
    off = 0
    while off < len(data):
        ln = data[off]
        if ln == 0:
            nxt = (off // B + 1) * B
            if nxt >= len(data) or data[nxt] == 0:
                break
            off = nxt
            continue
        rec = data[off:off + ln]
        nl = rec[32]
        yield (rec[33:33 + nl], struct.unpack_from("<I", rec, 2)[0],
               struct.unpack_from("<I", rec, 10)[0], rec[25], lba * B + off)
        off += ln

def _iso_find(path, data):
    """返回 (记录绝对偏移, extent LBA, size)；path 形如 '/BOOT/GRUB/GRUB.CFG'。"""
    pvd = data[B * 16:B * 17]
    lba = struct.unpack_from("<I", pvd, 156 + 2)[0]
    size = struct.unpack_from("<I", pvd, 156 + 10)[0]
    rec_off = None
    for part in [x for x in path.split("/") if x]:
        found = None
        for name, elba, esize, flags, roff in _iso_records(lba, size, data):
            nm = name.decode("latin-1").split(";")[0].upper()
            if nm == part.upper():
                found = (roff, elba, esize, flags)
                break
        if not found:
            raise SystemExit("iso: path not found: " + path)
        rec_off, lba, size, flags = found
    return rec_off, lba, size

def inject_boot_mode(mode, data):
    rec_off, lba, size = _iso_find("/BOOT/GRUB/GRUB.CFG", data)
    cur = data[lba * B:lba * B + size]
    token = ("catos.mode=%s" % mode).encode("ascii")
    if b"catos.mode=" in cur:
        if token in cur:
            print("grub.cfg already carries %s" % token.decode())
            return data
        raise SystemExit("grub.cfg already has a different catos.mode=; inspect template")
    line = b"multiboot /kernel.bin"
    if cur.count(line) != 1:
        raise SystemExit("grub.cfg: 'multiboot /kernel.bin' appears %d times"
                         % cur.count(line))
    new = cur.replace(line, line + b" " + token)
    if len(new) > B:
        raise SystemExit("grub.cfg grew past one sector (%d > %d)" % (len(new), B))
    out = bytearray(data)
    out[lba * B:lba * B + len(new)] = new
    struct.pack_into("<I", out, rec_off + 10, len(new))
    struct.pack_into(">I", out, rec_off + 14, len(new))
    print("grub.cfg patched: %s (size %d -> %d, rec@%d)"
          % (token.decode(), size, len(new), rec_off))
    return bytes(out)

if ISO_MODE not in ("", "none"):
    if ISO_MODE not in ("preview", "full"):
        raise SystemExit("CATOS_ISO_MODE must be preview|full|none")
    w = inject_boot_mode(ISO_MODE, w)

_old = b"set timeout=5"
_new = b"set timeout=0"
if w.count(_old) == 1:
    w = w.replace(_old, _new)
elif w.count(_new) == 0:
    raise SystemExit("embedded grub.cfg: neither 'timeout=5' nor "
                     "'timeout=0' pattern found; inspect the template")
kernel_lba = len(w) // B            # append after current volume
layout = [(b'kernel.bin;1', kernel)] + extra
cur = kernel_lba
for name, data in layout:
    secs = (len(data) + B - 1) // B
    print('%s %d bytes, %d sectors, will be at LBA %d'
          % (name.decode('ascii'), len(data), secs, cur))
    cur += secs
newvol = cur

# 1. patch PVD volume space
pvd = bytearray(w[B*16:B*17])
struct.pack_into('<I', pvd, 80, newvol)
struct.pack_into('>I', pvd, 84, newvol)

# 2. rebuild root dir @19: parse existing records, append kernel.bin
rd = bytearray(w[B*19:B*20])
def parse_records(data):
    recs = []
    off = 0
    while off < B:
        l = data[off]
        if l == 0:
            break
        recs.append(bytes(data[off:off+l]))
        off += l
    return recs

recs = parse_records(rd)
print('root dir records: %d' % len(recs))
for r in recs:
    nl = r[32]
    print('  len=%d lba=%d size=%d flags=%d name=%r' % (r[0], struct.unpack_from('<I', r, 2)[0], struct.unpack_from('<I', r, 10)[0], r[25], r[33:33+nl]))

def dir_record(lba, size, flags, name):
    nb = name if isinstance(name, bytes) else name.encode('ascii')
    rec = bytearray([33 + len(nb), 0])
    rec += struct.pack('<I', lba) + struct.pack('>I', lba)
    rec += struct.pack('<I', size) + struct.pack('>I', size)
    rec += bytes([2026-1900, 10, 14, 0, 0, 0, 0])
    rec += bytes([flags, 0, 0])
    rec += struct.pack('<H', 1) + struct.pack('>H', 1)
    rec += bytes([len(nb)]) + nb
    if len(rec) % 2 == 1:
        rec += b'\x00'
        rec[0] += 1
    return bytes(rec)

cur = kernel_lba
for name, data in layout:
    recs.append(dir_record(cur, len(data), 0, name))
    cur += (len(data) + B - 1) // B

new_rd = bytearray()
for r in recs:
    new_rd += r
if len(new_rd) > B:
    raise SystemExit('root dir overflow')
new_rd += bytes(B - len(new_rd))

# 3. assemble
out = bytearray(w)
out[B*16:B*17] = pvd
out[B*19:B*20] = new_rd
for name, data in layout:
    out += data
    out += bytes((-(len(data))) % B)
assert len(out) == newvol * B, 'len %d vs %d' % (len(out), newvol*B)

# Verify that every required record really made it into the root directory.
# This catches root-directory overflow and name/typo regressions at build
# time rather than at licence-audit time.
written = {}
off = 0
while off < B:
    l = new_rd[off]
    if l == 0:
        break
    nl = new_rd[off + 32]
    nm = bytes(new_rd[off + 33:off + 33 + nl])
    written[nm] = struct.unpack_from('<I', new_rd, off + 10)[0]
    off += l
for name, data in layout:
    if written.get(name) != len(data):
        raise SystemExit('root dir missing/incorrect %r (got %r, want %d)'
                         % (name, written.get(name), len(data)))

open(OUT, 'wb').write(bytes(out))
print('OK -> %s (%d bytes)' % (OUT, len(out)))
