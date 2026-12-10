#!/bin/sh
# preview_mode_host_test.sh -- T-32 判定契约 + 写盘闸门的宿主侧单测。
# 不启 QEMU；纯逻辑分类器编译即测，写闸门做源码定点审计（防漏点）。
# 用法：sh tests/preview_mode_host_test.sh
# RC：0 全过；1 有用例或审计失败。
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/.." && pwd)
K="$REPO/kernel_v25"
OUT=${TMPDIR:-/tmp}/catos_preview_host_test.$$

CC=${CC:-cc}
$CC -std=c99 -Wall -Wextra -Werror -DCATOS_HOST_TEST \
    -I "$K/include" \
    "$K/src/boot_mode.c" "$HERE/preview_mode_host_test.c" -o "$OUT" || {
    echo "BUILD FAILED"; exit 1;
}
"$OUT"; rc=$?
rm -f "$OUT"

echo
echo "== 写闸门源码审计 =="
python3 - "$K" <<'PY'
import re, sys
k = sys.argv[1]
fs = open(k + "/src/fs.c").read()
ata = open(k + "/src/ata.c").read()
fat = open(k + "/src/fat.c").read()
fail = 0

# 每个公开写入口的函数体里必须有 fs_ro_gate()
entries = ["int fs_format(void)", "static int create_path(", "int fs_save(",
           "int fs_write_text(", "int fs_write_raw(",
           "int fs_write_raw_mode(", "static int fs_rmdir_impl(", "int fs_delete(const char"]
for sig in entries:
    i = fs.find(sig)
    if i < 0:
        print("MISSING FUNCTION", sig); fail = 1; continue
    body = fs[i:i + 900]
    if "fs_ro_gate()" not in body.split("\n}\n")[0]:
        print("NO GATE", sig); fail = 1
# 块写单点 + mkfs 兜底
if "boot_mode_is_preview()" not in ata.split("int ata_write(")[1][:800]:
    print("NO GATE ata_write"); fail = 1
if "boot_mode_is_preview()" not in fat.split("int fat_mkfs(void)")[1][:400]:
    print("NO GATE fat_mkfs"); fail = 1

# 引导期播种预览态入口跳过（builtin / pkg 各一处）
bi = open(k + "/src/builtin_apps.c").read()
for sig, tag in [("void ce_install_builtins(void)", "builtin"),
                 ("void ce_install_pkg_repo(void)", "pkg")]:
    i = bi.find(sig)
    if i < 0:
        print("MISSING FUNCTION", sig); fail = 1; continue
    body = bi[i:i + 600].split("\n}\n")[0]
    if "boot_mode_is_preview()" not in body or "PREVIEW:seed-skip" not in body:
        print("NO SEED SKIP", tag); fail = 1

if not fail:
    print("PASS gates: %d fs entries + ata_write + fat_mkfs + seed-skip(builtin/pkg)" % len(entries))
sys.exit(fail)
PY
arc=$?
[ $rc -eq 0 ] && [ $arc -eq 0 ] || exit 1
exit 0
