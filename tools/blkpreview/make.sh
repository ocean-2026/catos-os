#!/bin/sh
# make.sh -- 一条命令跑完：校验全部样例规格 + 生成全部离线 HTML 预览。
# 用法: sh tools/blkpreview/make.sh
set -e

DIR=$(cd "$(dirname "$0")" && pwd)
cd "$DIR"

echo "==> 校验规格 (check_spec.py specs/*.json)"
python3 check_spec.py specs/*.json

echo "==> 生成 HTML 预览到 out/"
mkdir -p out
for spec in specs/*.json; do
  name=$(basename "$spec" .json)
  python3 blkpreview.py "$spec" -o "out/${name}.html"
done

echo "==> 完成。产物在 $DIR/out/"
