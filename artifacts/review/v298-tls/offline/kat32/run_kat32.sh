#!/bin/sh
# Offline regression for the P-384 verify path after the v298 chain-freeze fix.
# Run from the repository root.  No libc / no multilib required for the 32-bit
# freestanding harness (it links statically with a hand-written _start and a
# local stdint stub).
set -e
ROOT=$(cd "$(dirname "$0")/../../../../.." && pwd)
KAT=$ROOT/artifacts/review/v298-tls/offline/kat32
MOD=$ROOT/kernel_v25/src/tls_p384.c
INC=$ROOT/kernel_v25/include

echo "== 1. 64-bit ASan/UBSan chain-level (real root->leaf DER) =="
gcc -std=c99 -I$INC -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
    $KAT/san_main.c $MOD -o /tmp/kat32_san -lcrypto
/tmp/kat32_san

echo "== 1b. 64-bit embedded real-chain vectors (good=1, tampered-r=0) =="
gcc -std=c99 -I$INC -O1 -g \
    $KAT/chain64_main.c $KAT/chain_vec.c $MOD -o /tmp/chain64
/tmp/chain64

echo "== 2. -m32 freestanding full KAT + real chain (statically linked) =="
gcc -m32 -nostdlib -static -ffreestanding -fno-pic -fno-stack-protector \
    -fno-stack-check -mno-red-zone -mno-sse -O2 -std=c99 \
    -I$KAT/stub -I$INC \
    $KAT/harness32_all.c $KAT/vectors_all.c $KAT/chain_vec.c $MOD $KAT/start32.s -o /tmp/kat32_32
timeout 300 /tmp/kat32_32
echo "32-bit KAT + chain: all cases match (exit 0)"

echo "== 3. module -m32 freestanding single-TU compile (warnings only) =="
gcc -m32 -ffreestanding -fno-pic -fno-stack-protector -fno-stack-check \
    -mno-red-zone -mno-sse -Wall -O2 -std=c99 -I$INC -c $MOD -o /tmp/kat32_mod.o

echo "== kat32 regression OK =="
