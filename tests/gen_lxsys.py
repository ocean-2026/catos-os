#!/usr/bin/env python3
"""gen_lxsys.py - static i386 Linux-ABI ELF32 probe for the L3 syscall layer.

Runs inside CatOS as an ET_EXEC ELF (rebase by spawn_load_elf).  Exercises
the L3 syscall surface: brk, mmap2/munmap, open/fstat/stat/access, getcwd,
clock_gettime, gettimeofday, uname, getrandom, set_thread_area,
set_tid_address, rt_sigaction/rt_sigprocmask, ioctl, fcntl, poll, socket,
writev.  Each step writes a marker string to stdout; the harness asserts all
markers are present.

Runtime address convention: the loader rebases ET_EXEC min_vaddr 0x08048000
to USER_EXT_BASE (0x2400000), so a segment offset O lives at
REBASE + O.  The segment layout is code | data, hence a data symbol at
data-offset `off` lives at REBASE + code_len + off.
"""
import struct, sys

# Code byte 0 lives at base + p_vaddr = USER_EXT_BASE + data_start (84 = 0x54).
REBASE = 0x2400000 + 0x54

# mov reg, imm32 opcode prefixes
EAX, EBX, ECX, EDX, ESI, EDI, EBP = 0xB8, 0xBB, 0xB9, 0xBA, 0xBE, 0xBF, 0xBD


def _mvr(code, v):
    return bytes([code]) + struct.pack("<I", v & 0xFFFFFFFF)


class Probe:
    def __init__(self):
        self.code = bytearray()
        self.data = bytearray()
        self.off = {}
        self.bytes = {}
        self.patch = []   # (code_pos, symbol) immediate32 relocations

    def buf(self, name, n):
        o = len(self.data)
        self.data += b"\x00" * n
        self.off[name] = o
        return o

    def str(self, name, s):
        o = len(self.data)
        self.data += s
        self.off[name] = o
        self.bytes[name] = s
        return o

    # ---- bytecode emitters ---------------------------------------------
    def mov(self, reg, v):
        self.code += _mvr(reg, v)

    def _set_args(self, b, c, d, s, di, bp):
        for reg, v in ((EBX, b), (ECX, c), (EDX, d), (ESI, s),
                        (EDI, di), (EBP, bp)):
            if v is None:
                continue
            if isinstance(v, str):
                pos = len(self.code)
                self.mov(reg, 0)
                self.patch.append((pos + 1, v))   # patch the imm32 after opcode
            else:
                self.mov(reg, v)

    def sys(self, nr, b=0, c=0, d=0, s=0, di=0, bp=0):
        self.mov(EAX, nr)
        self._set_args(b, c, d, s, di, bp)
        self.code += b"\xCD\x80"

    def sys_keep_bx(self, nr, c=0, d=0, s=0):
        """int 0x80 without touching ebx (caller already loaded it)."""
        self.mov(EAX, nr)
        self.mov(ECX, c)
        self.mov(EDX, d)
        self.mov(ESI, s)
        self.code += b"\xCD\x80"

    def store_eax(self, name):
        # mov [mem], eax  (A3 imm32)
        pos = len(self.code)
        self.code += b"\xA3" + struct.pack("<I", 0)
        self.patch.append((pos + 1, name))

    def load_ebx_mem(self, name):
        # mov ebx, [mem]  (8B 1D imm32) — imm32 at offset 2
        pos = len(self.code)
        self.code += b"\x8B\x1D" + struct.pack("<I", 0)
        self.patch.append((pos + 2, name))

    def write_msg(self, name):
        self.sys(4, 1, name, len(self.bytes[name]))

    def build(self):
        p = self
        p.str("start", b"LXSYS_START\n")
        p.str("ttxt", b"/TEST.TXT\x00")
        p.str("mmap", b"MMAP2_OK\n")
        p.str("munmap", b"MUNMAP_OK\n")
        p.str("open", b"OPEN_OK\n")
        p.str("fstat", b"FSTAT_OK\n")
        p.str("stat", b"STAT_OK\n")
        p.str("access", b"ACCESS_OK\n")
        p.str("getcwd", b"GETCWD_OK\n")
        p.str("cgt", b"CGT_OK\n")
        p.str("gtod", b"GTOD_OK\n")
        p.str("uname", b"UNAME_OK\n")
        p.str("rand", b"GETRAND_OK\n")
        p.str("setta", b"SETTA_OK\n")
        p.str("settid", b"SETTID_OK\n")
        p.str("rtsig", b"RTSIG_OK\n")
        p.str("rtsigm", b"RTSIGMASK_OK\n")
        p.str("ioctl", b"IOCTL_OK\n")
        p.str("fcntl", b"FCNTL_OK\n")
        p.str("poll", b"POLL_OK\n")
        p.str("sock", b"SOCKET_OK\n")
        p.str("writev", b"WRITEV_OK\n")

        # scratch buffers
        p.buf("statbuf", 64)
        p.buf("cwdbuf", 128)
        p.buf("tsbuf", 8)
        p.buf("tvbuf", 8)
        p.buf("utsbuf", 390)
        p.buf("rndbuf", 8)
        p.buf("descbuf", 16)
        p.buf("tidbuf", 4)
        p.buf("iov", 16)
        p.buf("mmapaddr", 4)
        # sockaddr_in: AF_INET(2), port htons(80)=0x5000, 127.0.0.1
        p.data += bytes([0x02, 0x00, 0x50, 0x00, 0x7F, 0x00, 0x00, 0x01]) + \
                   bytes(8)
        p.off["sa"] = p.off["mmapaddr"] + 4
        p.str("iov_a", b"IO")
        p.str("iov_b", b"V")

        # ---- code ------------------------------------------------------
        p.write_msg("start")

        # brk(0) -> ignore
        p.sys(45, 0)

        # mmap2(0, 4096, PROT_READ|WRITE=3, MAP_PRIVATE|ANON=0x22, -1, 0)
        p.sys(192, 0, 4096, 3, 0x22, 0, 0)
        p.store_eax("mmapaddr")
        p.write_msg("mmap")

        # munmap(mmapaddr, 4096): keep the loaded address in ebx
        p.load_ebx_mem("mmapaddr")
        p.sys_keep_bx(91, c=4096)
        p.write_msg("munmap")

        # open("/TEST.TXT", O_RDONLY, 0)  -> fd 3
        p.sys(5, "ttxt", 0, 0)
        p.write_msg("open")

        # fstat(3, statbuf)
        p.sys(108, 3, "statbuf")
        p.write_msg("fstat")

        # stat("/TEST.TXT", statbuf)
        p.sys(106, "ttxt", "statbuf")
        p.write_msg("stat")

        # access("/TEST.TXT", R_OK=0)
        p.sys(33, "ttxt", 0)
        p.write_msg("access")

        # getcwd(cwdbuf, 128)
        p.sys(183, "cwdbuf", 128)
        p.write_msg("getcwd")

        # clock_gettime(CLOCK_REALTIME=0, tsbuf)
        p.sys(265, 0, "tsbuf")
        p.write_msg("cgt")

        # gettimeofday(tvbuf, 0)
        p.sys(78, "tvbuf")
        p.write_msg("gtod")

        # uname(utsbuf)
        p.sys(122, "utsbuf")
        p.write_msg("uname")

        # getrandom(rndbuf, 8, 0)
        p.sys(355, "rndbuf", 8, 0)
        p.write_msg("rand")

        # set_thread_area(descbuf)
        p.sys(243, "descbuf")
        p.write_msg("setta")

        # set_tid_address(tidbuf)
        p.sys(258, "tidbuf")
        p.write_msg("settid")

        # rt_sigaction(2, 0, 0, 8)
        p.sys(174, 2, 0, 0, 8)
        p.write_msg("rtsig")

        # rt_sigprocmask(0, 0, 0, 8)
        p.sys(175, 0, 0, 0, 8)
        p.write_msg("rtsigm")

        # ioctl(3, 0, 0)  (expect -ENOTTY)
        p.sys(54, 3, 0, 0)
        p.write_msg("ioctl")

        # fcntl(3, 0, 0)
        p.sys(55, 3, 0, 0)
        p.write_msg("fcntl")

        # poll(0, 0, 0)
        p.sys(168, 0, 0, 0)
        p.write_msg("poll")

        # socket(AF_INET=2, SOCK_STREAM=1, 0) -> fd 3; connect(3, sa, 16)
        p.sys(359, 2, 1, 0)
        p.sys(362, 3, "sa", 16)
        p.write_msg("sock")

        # writev(1, iov, 2): iov[0]={iov_a,2}, iov[1]={iov_b,1}
        p.sys(146, 1, "iov", 2)
        p.write_msg("writev")

        # exit(0)
        p.sys(1, 0)

        # patch relocations
        clen = len(p.code)
        for pos, sym in p.patch:
            va = REBASE + clen + p.off[sym]
            p.code[pos:pos + 4] = struct.pack("<I", va)

        # iov base pointers (final clen known)
        ia = REBASE + clen + p.off["iov_a"]
        ib = REBASE + clen + p.off["iov_b"]
        iov = p.off["iov"]
        p.data[iov:iov + 16] = struct.pack("<IIII", ia, 2, ib, 1)

        seg = bytes(p.code) + bytes(p.data)
        return pack_elf(seg)


def pack_elf(seg):
    base = 0x08048000
    ehsize, phentsize, phnum = 52, 32, 1
    phoff = ehsize
    data_start = phoff + phentsize * phnum
    ident = b"\x7fELF" + bytes([1, 1, 1, 0]) + bytes(8)
    eh = struct.pack("<16sHHIIIIIHHHHHH", ident, 2, 3, 1,
                     base + data_start, phoff, 0, 0,
                     ehsize, phentsize, phnum, 0, 0, 0)
    ph = struct.pack("<IIIIIIII", 1, data_start, base + data_start,
                     base + data_start, len(seg), len(seg), 7, 0x1000)
    return eh + ph + seg


def build():
    return Probe().build()


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "lxsys.elf"
    elf = build()
    open(out, "wb").write(elf)
    print("OK -> %s (%d bytes)" % (out, len(elf)))
