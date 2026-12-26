#!/bin/sh
# build.sh — 把 rust-target/src/main.rs 编成 CatOS 可加载的静态 ELF32 i386。
#
# 闭环路线（当前）：
#   stage 1  rustc --emit=obj，只取预编译 i686-unknown-linux-musl 的
#            core / alloc / compiler_builtins / panic_abort（不链接 musl libc）；
#   stage 2  host GNU ld -m elf_i386 按 rust-target/catos.ld 静态链接，
#            ET_EXEC 0x08048000，入口 _start。
#
# 之所以分两阶段：stable rustc 对 musl 目标会自动塞入 self-contained
# crt1.o/crti.o/crtbegin/crtend/crtn（引用 main / __libc_start_main），
# 与我们的 freestanding 入口冲突；改为先出 obj 再手工链接即可绕开。
#
# 用法：
#   sh rust-target/build.sh [out.elf]
set -e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:-"$ROOT/artifacts/review/v296-rust/rusthello.elf"}

export RUSTUP_HOME=${RUSTUP_HOME:-/home/user/.rustup}
export CARGO_HOME=${CARGO_HOME:-/home/user/.cargo}
RUSTC=${RUSTC:-/home/user/.cargo/bin/rustc}
TARGET=i686-unknown-linux-musl
LD=${LD:-/usr/bin/ld}

RL=$("$RUSTC" --print target-libdir --target "$TARGET")
WORK=$(mktemp -d -t catos-rust-XXXXXX)
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$(dirname "$OUT")"

echo "[1/2] rustc --emit=obj ($TARGET) + as 桩对象"
"$RUSTC" --target "$TARGET" \
    --emit=obj \
    -C panic=abort \
    -C opt-level=2 \
    -o "$WORK/main.o" \
    "$ROOT/rust-target/src/main.rs"

${AS:-as} --32 -o "$WORK/shim.o" "$ROOT/rust-target/src/shim.asm"

echo "[2/2] ld 静态链接 ELF32（gc-sections + strip 瘦身）"
# rlib 顺序：应用对象 + asm 桩 → panic_abort → core → alloc → compiler_builtins
set +e
"$LD" -m elf_i386 \
    -nostdlib -static \
    -T "$ROOT/rust-target/catos.ld" \
    -e _start \
    --gc-sections --strip-all \
    -o "$OUT" \
    "$WORK/main.o" \
    "$WORK/shim.o" \
    "$RL"/libpanic_abort-*.rlib \
    "$RL"/libcore-*.rlib \
    "$RL"/liballoc-*.rlib \
    "$RL"/libcompiler_builtins-*.rlib
LD_RC=$?
set -e
if [ "$LD_RC" -ne 0 ]; then
    echo "ld 失败（rc=$LD_RC）" >&2
    exit "$LD_RC"
fi

echo "OK -> $OUT ($(wc -c < "$OUT") bytes)"
