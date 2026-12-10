#!/bin/sh
# Build the 32-bit no-libc native runner for .ce images.
# The host has no 32-bit libc/multilib headers; everything goes through
# int $0x80.  The 16 MiB guest region is reserved by guest.ld as a PT_LOAD
# segment at 0x02000000 (the sandbox blocks the mmap syscall family).
set -e
cd "$(dirname "$0")"
gcc -m32 -nostdlib -static -fno-pic -fno-stack-protector -O1 \
    -T guest.ld -Wall -Wextra -o ce_native32 ce_native32.c
echo "built: tests/ce_native32"
