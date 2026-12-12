#!/bin/bash
ROOT=/home/user/work/catos-cc-boot
D=/home/user/work/diff; CE=$D/ce
CC_HOST=${1:-/tmp/cc_host}
RUN=$ROOT/tests/ce_native32
OUT=${2:-$D/matrix.tsv}
: > "$OUT"
for p in "$D"/probes/p*.c "$D"/probes/q*.c "$D"/probes/r*.c; do
  [ -f "$p" ] || continue
  id=$(basename "$p" .c)
  if gcc "$D/ref_main.c" "$p" -o "$D/ref_$id" 2>"$D/ref_$id.log"; then
    "$D/ref_$id"; ref=$?
  else ref=-1; fi
  if "$CC_HOST" "$p" "$CE/$id.ce" 2>"$D/cc_$id.log" && [ -s "$CE/$id.ce" ]; then
    cc_comp=ok; "$RUN" --root "$CE" --exitval "$CE/$id.ce"; cc=$?
  else cc_comp=fail; cc=-1; fi
  m=N; [ "$ref" = "$cc" ] && [ "$cc_comp" = ok ] && m=Y
  echo -e "$id\t$ref\t$cc\t$cc_comp\t$m" >> "$OUT"
done
