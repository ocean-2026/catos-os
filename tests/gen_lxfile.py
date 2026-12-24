#!/usr/bin/env python3
"""Minimal static i386 Linux-ABI ELF32: open/read/write/close a file."""
import struct

def build(path=b"/TEST.TXT"):
    # code layout (fixed, patch deltas after assembling)
    code = bytearray()
    # call +0; pop ebx; add ebx, data_off_delta
    code += b"\xE8\x00\x00\x00\x00"       # call next
    code += b"\x5B"                         # pop ebx  (ebx = address after call)
    code += b"\x81\xC3\x00\x00\x00\x00"     # add ebx, imm32 (patched)
    code += b"\x83\xEC\x40"                # sub esp, 64 (read buffer)
    # open(path=ebx, flags=0, mode=0)
    code += b"\x89\xD9"                     # mov ecx, ebx? no: ebx=path stays, need ecx=0
    code = code[:-2]
    code += b"\xB8\x05\x00\x00\x00"         # mov eax, 5
    code += b"\x89\xDB"                     # mov ebx, ebx (no-op)
    code += b"\x31\xC9"                     # xor ecx, ecx (flags=0)
    code += b"\x31\xD2"                     # xor edx, edx (mode=0)
    code += b"\xCD\x80"                     # int 0x80 -> fd
    code += b"\x89\xC7"                     # mov edi, eax (fd)
    # read(fd, esp, 64)
    code += b"\x89\xFB"                     # mov ebx, edi
    code += b"\x89\xE1"                     # mov ecx, esp
    code += b"\xBA\x40\x00\x00\x00"         # mov edx, 64
    code += b"\xB8\x03\x00\x00\x00"         # mov eax, 3
    code += b"\xCD\x80"                     # int 0x80 -> n
    code += b"\x89\xC6"                     # mov esi, eax (n)
    # write(1, esp, n)
    code += b"\xBB\x01\x00\x00\x00"         # mov ebx, 1
    code += b"\x89\xE1"                     # mov ecx, esp
    code += b"\x89\xF2"                     # mov edx, esi
    code += b"\xB8\x04\x00\x00\x00"         # mov eax, 4
    code += b"\xCD\x80"
    # close(fd)
    code += b"\x89\xFB"                     # mov ebx, edi
    code += b"\xB8\x06\x00\x00\x00"         # mov eax, 6
    code += b"\xCD\x80"
    # exit(0)
    code += b"\x31\xDB"                     # xor ebx, ebx
    code += b"\xB8\x01\x00\x00\x00"         # mov eax, 1
    code += b"\xCD\x80"
    data_off = len(code)
    return_addr_off = 0  # call at 0 returns to offset 5
    delta = data_off - 5
    code[8:12] = struct.pack("<I", delta)
    seg = bytes(code) + path + b"\x00"
    base = 0x08048000
    ehsize, phentsize, phnum = 52, 32, 1
    phoff = ehsize
    data_start = phoff + phentsize * phnum
    ident = b"\x7fELF" + bytes([1, 1, 1, 0]) + bytes(8)
    eh = struct.pack("<16sHHIIIIIHHHHHH", ident, 2, 3, 1,
                     base + data_start, phoff, 0, 0,
                     ehsize, phentsize, phnum, 0, 0, 0)
    ph = struct.pack("<IIIIIIII", 1, data_start, base + data_start,
                     base + data_start, len(seg), len(seg), 5, 0x1000)
    return eh + ph + seg
