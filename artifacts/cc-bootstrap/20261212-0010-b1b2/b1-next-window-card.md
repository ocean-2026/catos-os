# B1 下一窗口待办卡：内核重链 + `--strict` + 全量 14 门（一条命令链）

> 状态：**NOT RUN**（2026-12-12 00:0x 轮，22:00–06:00 禁推窗口 + QEMU 归主线像素复验，本轮未起 `qemu-system`、未重链内核、未跑门禁）。
> 适用窗口：06:00 解禁后、主线不在跑门禁的独占 QEMU 时段；工作树 `/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap2`。
> 本地领先远端的三条提交（`6e24d3b` / `ed17132` / `d2b3413`）本轮不动，由用户 06:00 后统一处理；本卡只跑验证，不 push。

## 1. 一条命令链（构建 → strict → 载荷校验 → 全量 14 门）

```sh
cd /home/user/work/catos-cc-boot && \
( cd kernel_v25 && sh build.sh iso ) \
  > artifacts/cc-bootstrap/20261212-0010-b1b2/logs/b1-build.log 2>&1 && \
python3 kernel_v25/tools/check_link_layout.py \
  kernel_v25/build/kernel.pe --strict \
  | tee artifacts/cc-bootstrap/20261212-0010-b1b2/logs/b1-strict.log && \
python3 tools/verify_iso_payload.py \
  kernel_v25/catos.iso kernel_v25/build/kernel.bin \
  | tee artifacts/cc-bootstrap/20261212-0010-b1b2/logs/b1-payload.log && \
sh tools/gate_all.sh \
  --out "artifacts/gate/B1-$(date +%Y%m%d-%H%M%S)"
```

## 2. 判据（逐条核对，缺一条不算通过）

| 步 | 通过判据 | 假红 / 假通过陷阱 |
|---|---|---|
| 构建 | `build.sh iso` RC=0；`build/kernel.pe`、`build/kernel.bin`、`catos.iso` 产出 | 暖树残留 0 字节 `extapp/build/*.o` / 旧 exe 会让 `ce_main` 偏移错；手跑前先清两个 `extapp/build/` 残留（仓库根与 `kernel_v25/extapp/` 各一处） |
| 布局 strict | RC=0 **且**日志打印 `layout OK`；`_bss_end` 不应因本常量变化上抬（九项工作集全走堆，无静态数组变大） | **必须带 pe 路径**；只给 `--strict` 不给路径会 `nm` 报错但脚本 exit 0 假通过（§34 已踩） |
| 载荷 | `verify_iso_payload.py` 输出 MATCH / RC=0 | blob 传 `kernel.bin`（不是 `kernel.pe`） |
| 14 门 | `SUMMARY.txt` 同时有 `logs verified = 14/14`、`log content = OK`、`RESULT = GREEN`；`source HEAD` = 本轮提交；`work tree = CLEAN` | PARTIAL / ABORTED / NOT RUN 一律不算通过；先提交常量再跑门禁，避免 DIRTY 记录 |

## 3. 分片兜底（VM 约 10 分钟自重启，整轮跑不完时）

按 `20261211-heap1m/RUNBOOK.md` §4 分片，日志写同一 `--out` 目录，最后 `--finalize` 统一断言：

```sh
OUT=artifacts/gate/B1-$(date +%Y%m%d-%H%M%S)
for s in "ce" "e3" "vprobe" "pixel" "drag dedup kinds" \
         "stack-stack stack-region stack-flip" \
         "stack-ztwo stack-window stack-menu" "link"; do
  sh tools/gate_all.sh --no-build --out "$OUT" --subset "$s" || break
done
sh tools/gate_all.sh --finalize --out "$OUT"
```

## 4. 本轮堆几何关注点

- 堆 VMA 上抬到 2 MiB（堆尾 `0x2300000`，栈底 `0x2330000`，gap 192 KiB）：vprobe 的 `fr` 跨页拷贝最吃堆，重点看；pixel 门理论上不受用户堆大小影响，红了先怀疑暖树 / 布局，不要先归因堆。
- 若 vprobe / ce 出现 `STACK OVERFLOW` 或 `brk` 越界新红：先看是否有用例把堆吃到顶到 `0x2300000`；2 MiB 已是这条线的几何上限（`0x220000` 时 gap 只剩 64 KiB，不可取）。
- G5（cc2==cc3 客人态）仍挂在 enum/typedef 解析层旧缺陷上，**B1 只负责“装得下”，不负责“编得对”**；G5 红就如实记红，不回滚 2 MiB。

## 5. 本卡关闭后要回写的证据

- `artifacts/gate/B1-<ts>/`：`SUMMARY.txt`、`sha.txt`、14 份门禁日志、`b1-build.log`、`b1-strict.log`、`b1-payload.log`；
- 待办总表 §18.1 B1 行 + §18.5 起跑记录回填本轮 RC / payload sha / 门禁结果；
- 注释债：`allocprobe.c:29-30` `PROBE_HEAP_MAX` 同步到 `0x200000` 后随探针复测堆窗口地址区间。
