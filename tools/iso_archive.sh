#!/bin/sh
# iso_archive.sh —— 交付 ISO 换版归档（T-2026-12-07-05 流程化）
#
# 规则（AGENTS.md §8）：出件前必须先把**上一版**按修订号归档，再写新件；
# 归档件命名沿用同一套 `catos-vX.YY.Z.iso`，**禁止日期/时间后缀**；
# 归档位置 `artifacts/delivery/prev/`，sha256 记进 `artifacts/delivery/INDEX.md`。
# 不删用户旧文件。
#
# 用法：
#   tools/iso_archive.sh --target catos-v2.83.3.iso [--root DIR] [--dry-run]
#
# 行为：
#   1. 校验目标名符合三段式（末段 1..99），拒绝任何日期后缀；
#   2. 目标名若已存在且与待写入件不同 → 先把它归档（按修订号 + sha8 后缀区分），
#      避免"同名直接被覆盖导致旧件无法回溯"；
#   3. 其余 `catos-v*.iso` 逐件确保 prev/ 有按修订号命名的副本，缺则补；
#   4. 每件把 名字 / 字节数 / sha256 / 归档时间 写进 INDEX.md 的「归档」段（幂等：同名+同 sha 不重复写）；
#   5. --dry-run 只打印计划，RC=0；真实执行才落盘。
#
# RC：0 成功/计划可行；1 参数或命名不合规；2 归档失败。
set -u

ROOT=""
TARGET=""
DRY=0

while [ $# -gt 0 ]; do
    case "$1" in
        --target) TARGET="${2:-}"; shift 2 ;;
        --root)   ROOT="${2:-}";   shift 2 ;;
        --dry-run) DRY=1; shift ;;
        -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
        *) echo "iso_archive: 未知参数 $1" >&2; exit 1 ;;
    esac
done

if [ -z "$TARGET" ]; then
    echo "iso_archive: 必须 --target catos-vX.YY.Z.iso" >&2
    exit 1
fi

# --- 仓库根：默认取脚本所在仓库 ---
if [ -z "$ROOT" ]; then
    ROOT="$(cd "$(dirname "$0")/.." && pwd)"
fi
PREV="$ROOT/artifacts/delivery/prev"
INDEX="$ROOT/artifacts/delivery/INDEX.md"

# --- 命名合规：catos-vX.YY.Z.iso，Z=1..99，禁日期后缀 ---
base="$(basename "$TARGET")"
case "$base" in
    *.iso) : ;;
    *) echo "iso_archive: 目标必须以 .iso 结尾：$base" >&2; exit 1 ;;
    *-*-*|*20[0-9][0-9][0-9][0-9][0-9][0-9]*)
        echo "iso_archive: 禁止日期/时间后缀（AGENTS §8）：$base" >&2; exit 1 ;;
esac
ver="${base#catos-v}"; ver="${ver%.iso}"
seg="${ver##*.}"
case "$ver" in
    [0-9]*.[0-9]*.[0-9]*) : ;;
    *) echo "iso_archive: 不是三段式 catos-vX.YY.Z.iso：$base" >&2; exit 1 ;;
esac
case "$seg" in
    ''|*[!0-9]*) echo "iso_archive: 修订号不是数字：$base" >&2; exit 1 ;;
esac
if [ "$seg" -lt 1 ] || [ "$seg" -gt 99 ]; then
    echo "iso_archive: 修订号必须 1..99（满 99 进次段）：$base" >&2
    exit 1
fi

sha_of() { sha256sum "$1" | cut -d' ' -f1; }
size_of() { wc -c < "$1" | tr -d ' '; }

run() {
    if [ "$DRY" = "1" ]; then
        echo "  [dry-run] $*"
    else
        # shellcheck disable=SC2068
        "$@" || { echo "iso_archive: 执行失败：$*" >&2; exit 2; }
    fi
}

append_index() { # 名字 路径
    name="$1"; path="$2"
    sha="$(sha_of "$path")"; size="$(size_of "$path")"; stamp="$(date '+%Y-%m-%d %H:%M')"
    if [ -f "$INDEX" ] && grep -q "\`$name\`.*\`$sha\`" "$INDEX" 2>/dev/null; then
        echo "  [index] 已记录，跳过：$name"
        return 0
    fi
    if [ "$DRY" = "1" ]; then
        echo "  [dry-run] 追加 INDEX：$name $size B sha $sha"
        return 0
    fi
    mkdir -p "$(dirname "$INDEX")"
    if ! grep -q '^## 归档（prev）' "$INDEX" 2>/dev/null; then
        cat >> "$INDEX" <<'EOF'

## 归档（prev）

| 归档件 | 字节数 | sha256 | 归档时间 | 说明 |
|---|---|---|---|---|
EOF
    fi
    printf '| `%s` | %s | `%s` | %s | 换版前归档（iso_archive.sh） |\n' \
        "$name" "$size" "$sha" "$stamp" >> "$INDEX"
    echo "  [index] 已记录：$name"
}

echo "iso_archive: root=$ROOT target=$base dry=$DRY"

# --- 1. 目标同名件已在根 → 先归档（防止同名覆盖丢件）---
target_path="$ROOT/$base"
if [ -f "$target_path" ]; then
    sha="$(sha_of "$target_path")"
    old="$PREV/${base%.iso}.sha-$(printf '%s' "$sha" | cut -c1-8).iso"
    echo "iso_archive: 目标同名件已存在（sha8=$(printf '%s' "$sha" | cut -c1-8)），先归档到 $(basename "$old")"
    run mkdir -p "$PREV"
    if [ -f "$old" ]; then
        echo "  [skip] 归档副本已存在：$(basename "$old")"
    else
        run cp -p "$target_path" "$old"
    fi
    append_index "$(basename "$old")" "$old"
    if [ "$DRY" != "1" ]; then
        rm -f "$target_path" || exit 2
        echo "iso_archive: 已腾出目标名（旧件内容已归档，未被删除）"
    fi
fi

# --- 2. 其余版本逐件确保 prev/ 有按修订号命名的副本 ---
n=0
for f in "$ROOT"/catos-v*.iso; do
    [ -f "$f" ] || continue
    nm="$(basename "$f")"
    [ "$nm" = "$base" ] && continue
    dst="$PREV/$nm"
    if [ -f "$dst" ]; then
        echo "iso_archive: 已归档 $nm"
    else
        echo "iso_archive: 补归档 $nm → prev/"
        run mkdir -p "$PREV"
        run cp -p "$f" "$dst"
    fi
    append_index "$nm" "$( [ -f "$dst" ] && echo "$dst" || echo "$f" )"
    n=$((n + 1))
done
[ "$n" -eq 0 ] && echo "iso_archive: 根目录暂时没有其它版本（首次出件，prev 段留空）"

echo "iso_archive: 完成（归档 $n 件；目标名 $base 可写入）"
exit 0
