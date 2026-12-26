#!/bin/sh
# Rebuild vectors and run the host P-384 KAT harness.
set -e
cd "$(dirname "$0")"

PY="${PY:-python3}"
CC="${CC:-gcc}"

echo "== generating vectors =="
$PY gen_vectors.py

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
echo "== compiling host harness (64-bit) =="
$CC -O2 -std=c99 -Wall -Wextra -I"$ROOT"/kernel_v25/include \
    kat_main.c "$ROOT"/kernel_v25/src/tls_p384.c -lcrypto -o kat_main

echo "== running KAT =="
./kat_main vectors/vectors.bin vectors/root.der vectors/leaf.der
