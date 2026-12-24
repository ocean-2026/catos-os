#!/usr/bin/env python3
"""gen_lxhello.py - emit a minimal static i386 Linux-ABI ELF32 fixture.

ET_EXEC/EM_386 at 0x08048000, one PT_LOAD, position-independent code:
write(1, "HELLO_LINUX_ABI_ELF\\n", len) then exit(0) via int 0x80.
The CatOS loader rebases ET_EXEC min_vaddr to USER_EXT_BASE and switches
the task to the Linux i386 syscall ABI.
"""
import os, sys

def build():
    msg = b"HELLO_LINUX_ABI_ELF\n"
    code = bytes([
        0xE8,0x00,0x00,0x00,0x00, 0x59, 0x83,0xC1,0x00,
        0xB8,0x04,0x00,0x00,0x00, 0xBB,0x01,0x00,0x00,0x00,
        0xBA,len(msg),0x00,0x00,0x00, 0xCD,0x80,
        0xB8,0x01,0x00,0x00,0x00, 0x31,0xDB, 0xCD,0x80,
    ])
    delta = len(code) - 6
    code = code[:8] + bytes([delta]) + code[9:]
    seg = code + msg
    base = 0x08048000
    import struct
    ehsize, phentsize, phnum = 52, 32, 1
    phoff = ehsize
    data_off = phoff + phentsize * phnum
    ident = b"\x7fELF" + bytes([1, 1, 1, 0]) + bytes(8)
    eh = struct.pack("<16sHHIIIIIHHHHHH", ident, 2, 3, 1,
                     base + data_off, phoff, 0, 0,
                     ehsize, phentsize, phnum, 0, 0, 0)
    ph = struct.pack("<IIIIIIII", 1, data_off, base + data_off,
                     base + data_off, len(seg), len(seg), 5, 0x1000)
    return eh + ph + seg

if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "hello_linux.elf"
    data = build()
    open(out, "wb").write(data)
    print("OK -> %s (%d bytes)" % (out, len(data)))
