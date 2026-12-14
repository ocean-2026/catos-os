#!/bin/sh
# cc vs gcc 差分探针（host-only，不起 QEMU，不改 cc.c）。
# 每个探针：cc_host 编出 .ce -> ce_native32 取 rc；gcc 编原生二进制取 rc。
# rc=42 为探针自身判对；其余为错误码。COMPILE_FAIL 表示该侧未编过。
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
TMP=$(mktemp -d)

gcc -DCC_HOST -I "$ROOT/kernel_v25/extapp" -I "$ROOT/kernel_v25/include" \
    "$ROOT/tests/host_shim.c" "$ROOT/kernel_v25/extapp/cc.c" \
    -Wl,--allow-multiple-definition -o "$TMP/cc_host" 2>"$TMP/build.log" || {
    echo "RED: cc_host build failed"; tail -5 "$TMP/build.log"; exit 2; }

cat > "$TMP/bs.c" <<'EOF'
int ce_main(int argc, char **argv);
int main(int argc, char **argv) { return ce_main(argc, argv); }
EOF

echo "probe                          cc_rc   gcc_rc  match"
echo "------------------------------ ------- ------- -----"
for f in "$HERE"/d*.c; do
    n=$(basename "$f" .c)
    if "$TMP/cc_host" "$f" "$TMP/$n.ce" >"$TMP/$n.log" 2>&1 && [ -s "$TMP/$n.ce" ]; then
        "$ROOT/tests/ce_native32" --root "$TMP" --exitval "$TMP/$n.ce" 2>/dev/null
        cc_rc=$?
    else
        cc_rc=FAIL
    fi
    gcc -O0 "$f" "$TMP/bs.c" -o "$TMP/$n.g" 2>"$TMP/$n.glog"
    if [ -x "$TMP/$n.g" ]; then
        "$TMP/$n.g" >/dev/null 2>&1; g_rc=$?
    else
        g_rc=FAIL
    fi
    if [ "$cc_rc" = "$g_rc" ]; then m=yes; else m=NO; fi
    printf "%-30s %-7s %-7s %s\n" "$n" "$cc_rc" "$g_rc" "$m"
done
