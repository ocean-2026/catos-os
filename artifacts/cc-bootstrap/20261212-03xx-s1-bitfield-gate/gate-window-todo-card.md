# R19 门禁窗口待办卡（一页）

> 合并自散在各轮 NOTE / `variadic-landing.md §7` / `code-reclaim-plan.md §6` / B1 窗口卡。
> 状态基线（HEAD `4e63a80`）：code 129,922/131,072（余 1,150 B）；conformance **75/5**；
> 宿主固定点 CC2==CC3 **219,262 B** md5 `c7ed5324d2e727ec10dd129a5aa9763d`；repro P1–P9 GREEN。
> 本窗（跨夜）纪律：不起 `qemu-system`、不重链内核、不 push；下列 **guest/门禁项一律 NOT RUN**，
> 留给白天门禁窗口。host-only 命令标注可今晚复核。

## 待办清单

### N-1 allocprobe guest 堆区间复测 — NOT RUN（guest）
- **卡点条件**：探针 `PROBE_HEAP_MAX` 已同步到 `0x00200000u`（2 MiB），但堆区间地址/边界
  只在静态层面对过 `paging.h:104 USER_HEAP_MAX 0x200000u`，未在 guest 内实跑探针读堆尾与越界行为。
- **一条命令**（guest 窗口起 ISO 后）：
  ```sh
  # guest 内跑 allocprobe，或宿主经 driver 挂载探针镜像；先重链带探针的内核
  ( cd kernel_v25 && sh build.sh iso )
  python3 tests/cc_bootstrap_driver.py --iso kernel_v25/catos.iso \
    --src kernel_v25/extapp/cc.c --out /tmp/allocprobe-out
  ```
- **判据**：探针报告堆上界 ≤ `0x200000` 几何；无堆越界 #PF；`vprobe fr` 跨页拷贝不 fault。
- **谁占窗口**：QEMU + vprobe 组；与 N-3/N-4 同一次重链后顺手跑。

### N-2 cc 客人态双段固定点（G5，cc2==cc3 guest） — NOT RUN（guest）
- **卡点条件**：宿主链 `verify_bootstrap.sh --host` 已绿；客人态 `cc.ce→cc2.ce→cc3.ce`
  双段在 guest 内自举尚未复核，历史挂 enum/typedef 解析旧缺陷。
- **一条命令**：
  ```sh
  python3 tests/cc_bootstrap_driver.py --iso kernel_v25/catos.iso \
    --src kernel_v25/extapp/cc.c --out /tmp/g5-fixedpoint
  # 比对 /tmp/g5-fixedpoint 下 cc2.ce / cc3.ce 大小 + md5
  ```
- **判据**：cc2 与 cc3 字节级一致（大小 + md5 + sha256 全同）；不一致用 `tools/ce_diff.py` 定位段。
- **谁占窗口**：QEMU 自举 driver；须在 N-3 strict、N-4 14 门之前先确认固定点。
- host 替代（今晚可跑，非客人态）：
  ```sh
  sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c --out /tmp/fp-host
  ```

### N-3 `check_link_layout.py --strict` 链接布局护栏 — NOT RUN（需重链 PE）
- **卡点条件**：本轮 code 池/结构体表（bitfield B1 拟加两张成员表）改动后，未重链内核 PE，
  未跑 strict；新增静态表/大数组可能把关键 syscall 表挤出用户窗口 `[0x2000000,0x2800000)`。
- **一条命令**：
  ```sh
  python3 kernel_v25/tools/check_link_layout.py \
    kernel_v25/build/kernel.pe --strict
  ```
- **判据**：RC=0 **且**日志打印 `layout OK`；`_bss_end` 不因本轮常量/表上抬越界。
  陷阱：必须带 PE 路径；只给 `--strict` 不给路径会 `nm` 报错但 exit 0 假通过。
- **谁占窗口**：构建/链接组；每次加静态表后复跑。

### N-4 全量 14 门 — NOT RUN（guest/ISO）
- **卡点条件**：跨夜窗未构建 ISO、未起 QEMU；14 门（ce/e3/vprobe/pixel/drag/dedup/kinds/
  stack 六组/link）须在完整 ISO 上跑。
- **一条命令**：
  ```sh
  OUT=artifacts/gate/R19-$(date +%Y%m%d-%H%M%S)
  sh tools/gate_all.sh --out "$OUT"
  # 分片（VM 约 10 min 自重启）：
  for s in "ce" "e3" "vprobe" "pixel" "drag dedup kinds" \
           "stack-stack stack-region stack-flip" \
           "stack-ztwo stack-window stack-menu" "link"; do
    sh tools/gate_all.sh --no-build --out "$OUT" --subset "$s" || break
  done
  sh tools/gate_all.sh --finalize --out "$OUT"
  ```
- **判据**：`SUMMARY.txt` 同时含 `logs verified = 14/14`、`log content = OK`、`RESULT = GREEN`；
  `source HEAD`=本轮提交、`work tree = CLEAN`。PARTIAL/ABORTED/NOT RUN 不算通过。
- **谁占窗口**：门禁组整轮；先提交代码再跑，避免 DIRTY 记录。

### N-5 034–036 va_arg 真实栈取参 — NOT RUN（guest 运行时）
- **卡点条件**：落地包（slim/兜底）只做省略号形参 + `va_list` 不透明指针 + 内置占位返回 0；
  未实现 `va_arg` 按真实栈帧偏移取参。占位结果在 guest 运行时不代表正确变参值。
- **一条命令**（变参用例进 conformance / guest 跑）：
  ```sh
  python3 tests/cc_conformance/run.py   # 宿主层；035/036 仍占位不翻绿
  # guest：变参探针经 ISO 实跑，核对实参个数/顺序/取值
  ```
- **判据**：`va_arg` 取出值与调用点实参逐一相符；跨类型/变长参数表不串槽；失败须显式报错不静默。
- **谁占窗口**：cc 代码组 + guest 运行时；依赖 variadic 包先落地并过 N-2/N-4。

### N-6 int64 运算（S2：64 位加减/乘除/比较/传参返回/回读） — NOT RUN
- **卡点条件**：S1 存储/截断原型 scratch 实测下界 +661 B（见 `int64-s1-measure.md`）；
  64 位算术、`edx:eax` 返回、8 B 栈偏移全表、guest 大整数回读均未做。
- **一条命令**（S1 落地并固定点后）：
  ```sh
  python3 tests/cc_conformance/run.py   # 016/017 翻绿且无回退
  # guest：大整数加减乘除/取模/比较/往返回读探针
  ```
- **判据**：64 位结果 guest 回读正确；未实现前 binop 对 `sz==8` 仍显式红，不静默错码；
  S2 前置：S1 固定点 + 14 门绿。
- **谁占窗口**：cc 代码组；量级估计 +510–760 B code（见 S1 卡 §4）。

### N-7 浮点真值 — NOT RUN
- **卡点条件**：浮点字面量仅占位吞后缀；无 FP 运算/真值比较，conformance 浮点例未纳入。
- **一条命令**：`python3 tests/cc_conformance/run.py`（当前不含浮点真值断言）。
- **判据**：浮点表达式编译后 guest 回读与期望值容差内一致；至少覆盖加/减/乘/比较/字面量。
- **谁占窗口**：cc 代码组（独立刀，不挡 int64/bitfield）。

### N-8 位域掩码（M1b 真实位打包） — NOT RUN
- **卡点条件**：024–027 仅声明占位；位偏移累加/掩码读写/跨字对齐未接线。
  scratch 账单：code 约 550–700 B、data 约 +1.5 KiB（见 `bitfield-m1b-measure.md`）。
- **一条命令**：
  ```sh
  python3 tests/cc_conformance/run.py   # 位域用例补入后核对读/写往返
  ```
- **判据**：同字段读写往返一致；相邻字段不串位；跨字字段对齐正确；不破坏现有 024–027。
- **谁占窗口**：cc 代码组；建议按 B1→B2→B3/B4 分步，每步单独测 Δcode。

## 今晚已绿的 host-only 基线（留档，非 NOT RUN）

```sh
# conformance 两遍逐字节一致 + 计数
python3 tests/cc_conformance/run.py >/dev/null 2>&1 && cp tests/cc_conformance/results.md /tmp/cf1.md
python3 tests/cc_conformance/run.py >/dev/null 2>&1 && cp tests/cc_conformance/results.md /tmp/cf2.md
awk 'NR>3' /tmp/cf1.md | cmp - <(awk 'NR>3' /tmp/cf2.md) && echo byte-identical
grep -oE "实际 PASS: \*\*[0-9]+\*\*；实际 FAIL: \*\*[0-9]+\*\*" /tmp/cf2.md
# 宿主固定点
sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c --out /tmp/fp-host
# repro P1–P9
CC2=/tmp/fp-host/host/bin/CC2.CE sh tests/cc_bootstrap_repro/repro.sh
```
基线读数：75/5；固定点 219,262 B `c7ed5324…`；repro GREEN（P9=3）。
