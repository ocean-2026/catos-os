# v298-batch 批次统一验收报告

- 工作树：`/home/user/wt/integration`，分支 `feat/v298-batch`，HEAD `932efb6d8bbfae9bb2f32dc07dc8d4b30f273b1c`，基线 main `620e469d`
- 验收时间：2026-12-27 14:51:29 ~ 16:12 (UTC+8)
- 红线遵守：未合 main、未 push、未 bump 版本号、未出 release ISO、未为过门禁改源码；RED/证据原样保留。
- 证据目录：`artifacts/gate/v298-batch/`（子集片）、`artifacts/gate/v298-batch/final/`（全量片）、`artifacts/gate/v298-batch/evidence-1st-parallel/`（并行缺陷证据）

## 1. fast_check 宿主四项快验 —— 4/4 GREEN

证据：`artifacts/review/v298-efficiency/fast_check/20261227-145134/`

| 项 | 退出码 | 结论 | 事实 |
|---|---|---|---|
| conformance | 0 | GREEN | 用例总数 439，PASS 439，FAIL 0 |
| bootstrap-host | 0 | GREEN | CC2==CC3 大小/md5/sha256/字节级全一致；sha256 `2672c3cf7000820a6ecc7fe9a8d3d2f3a31042c221cf86ca10d9848d416cc384` |
| tier0 | 0 | GREEN | Northstar 内部 rc=91，PASS |
| kernel-build | 0 | GREEN | `build.sh kernel` 成功；47 条既有警告，0 条新增（基线比对通过） |

汇总：`RESULT = GREEN（四项全过）`。

## 2. PARALLEL=2 并行路径验证 —— RED（调度归属缺陷，非探针失败）

### 现象（两次复现，确定性）
- 子集 `locktest kinds dedup drag`（run1）与 `drag dedup kinds`（run2, sh -x）：
  - `kinds.log` 缺失；kinds 探针 stdout（`KINDS ok n=7 miss=0` / `RESULT=PASS`）被写进 `dedup.log`；
  - `.rc-kinds` 未生成；`.rc-*` 只回收 drag/dedup/locktest；
  - stdout/SUMMARY 记成第二条 `GREEN dedup`，无 `GREEN kinds`，PARTIAL 仍误判 GREEN(本片)。
- 设备侧探针本身均通过：dedup `TB:dedup np=1 im=1 unknown=0 click_im=1 result=1`；kinds `KINDS:ok n=7 miss=0`；drag `SUMMARY 2/2 PASS`。

### 根因（trace2.log 核对）
`tools/gate_all.sh` 的 `record()` / `run()` / `run_async()` 共用全局 `name`/`secs`，脚本未用 `local`。
`drain()` 回收后台门时逐条 `record "$jname" ...`，`record` 内 `name=$1` 把全局 `name` 覆盖为当前后台门名；回收结束后 `gate_simple` 串行分支执行 `run "$name" ...`，读到被污染的全局 `name`（= 最后回收的后台门名 dedup），当前门 kinds 被记到 dedup 的日志/rcfile，kinds 自身日志与 rc 缺失。

触发条件：PARALLEL=2 且并发占满 2 后第三门在 drain 后走串行分支。PARALLEL=1（默认串行，历史口径）不触发。

### 处置
- 未修改 `gate_all.sh`（红线：不改源码过门禁）；缺陷原样上报。
- 建议修复（后续轮次，不在本验收内）：`record/run/run_async` 的 `name/secs/rc/rcfile` 改 dash `local` 局部变量，或 drain 回收后串行分支重取门名。
- 证据：`evidence-1st-parallel/ROOT-CAUSE.md`、`trace2.log`、`run2-stdout.log`、`pixel-flaky-dots.log`、串口判决备份。

## 3. 子集门（PARALLEL=1 串行口径）GREEN 清单

对子集片构建（与全量干净重建产物 sha 完全一致，见 §4）：

| 门 | 结论 | 判决要点 |
|---|---|---|
| ce | GREEN | fsck 11/11 PASS；单源/交叉/坏链/回灌全 PASS |
| e3 | GREEN | steps=2 ok=2 fail=0 |
| vprobe | GREEN | steps=10 ok=10 fail=0 |
| locktest | GREEN | mutex/reentry/wq-one/wq-all/isr 5 行全 PASS |
| pixel | GREEN | 10 组全 PASS（dark dots dots-hc dots-term tbar-keys dlg corner st-grow im-grow br-grow），0 FAIL |
| drag | GREEN | SUMMARY 2/2 PASS（deny + drag） |
| dedup | GREEN | np=1 im=1 unknown=0 click_im=1，RESULT=PASS |
| kinds | GREEN | KINDS ok n=7 miss=0，RESULT=PASS |
| stack-stack | GREEN | STACK_BUTTON=GREEN，余组 SKIP |
| stack-region | GREEN | REGION_CLOSE=GREEN |
| stack-flip | GREEN | RAISE_FLIP=GREEN |
| stack-ztwo | GREEN | ZORDER_TERM=GREEN |
| stack-window | GREEN | WINDOW_INK=GREEN |
| stack-menu | GREEN | MENU_SEL_ROW=GREEN |
| link | GREEN | 布局 OK：syscall-path 表在 arena 窗口之下 |
| netproof | GREEN | nic=True host-req=True，NET-GATE PASS |
| animcontent | GREEN | SUMMARY 11/11 PASS |
| bootlogin | GREEN | SUMMARY 7/7 PASS |

## 4. 全量干净重建与载荷 sha256

全量片 `artifacts/gate/v298-batch/final/`，入口先清暖树对象再 `build.sh iso`，重建可复现（`--no-insert-timestamp`，两次构建 sha 一致）：

| 载荷 | sha256 |
|---|---|
| `kernel_v25/build/kernel.bin` | `f00f974c7909c5185b5ed9b0330daa021fb57fa6991b57489c5519ccf1e3d3a9` |
| `kernel_v25/build/kernel.pe` | `3fce6fadddebf35cd3d6605fdec0840863698b271fe96f80304195c8ac160ff3` |
| `kernel_v25/catos.iso` | `6309c79b982b9bcd61a68d766773b6c6eca7efbce254b2b50d474177edc6f3cc` |

- ISO 内嵌 blob 核验：`verify_iso_payload.py` → `ISO_BLOB_SHA256=f00f974c...`，OFFSET=10725376，SIZE=3249468，`RESULT=MATCH`（ISO 内 blob 与 build/kernel.bin 逐字节一致）。
- 全量片 19 份门禁日志首行 SHA 均与上述载荷一致（仅 selftest 日志无 SHA 行，属预期）。

## 5. 全量门结果 —— 未闭环（20/21，RED:missing:pixel）

finalize 正式核对（`--finalize`，不重跑门）：

```
logs verified   = 20/21
log content     = pixel:log-missing
install-boot    = NOT_RUN
RESULT = RED: missing:pixel missing-log(20/21)
```

- **pixel**：全量干净重建片未执行（预算耗尽）。子集片 pixel 10/10 PASS，且两次构建产物 sha 相同；但全量片缺 pixel.log，按口径不得计 21/21。
- **install-boot**：NOT_RUN（单独判 GREEN/RED/NOT_RUN，不计入 21 门）。
- 全量片已 GREEN 的 19 门：ce e3 vprobe locktest drag dedup kinds stack-stack stack-region stack-flip stack-ztwo stack-window stack-menu link playwav playedge smp netproof animcontent bootlogin。
- 补充：playedge 日志 `OK=2 FAIL=1` 为该门设计内的截断/重采样判红路径用例，整体 PLAYEDGE PASS；非缺陷。

## 6. 工作树状态

`git status` DIRTY 4 项，均为门禁/快验再生产物，非源码改动：
- `artifacts/play-wav/capture.wav`
- `artifacts/review/v296-cc-northstar/tier0/out/tier0.ce`
- `tests/cc_conformance/results.md`
- `artifacts/net-proof-1214/GATES.md`

未提交、未推送。

## 7. 遗留问题 / 待办

1. **[必办] 全量片补跑 pixel**：在同一干净重建产物上跑 pixel 十组（可 PIXEL_GROUPS 分片 + 断点续跑），落 `final/pixel.log` 后 `--finalize` 复核 21/21。
2. **[必办] install-boot 单门**：`sh tools/gate_install_boot.sh --no-build --out artifacts/gate/v298-batch/final/install-boot`，判 GREEN/RED。
3. **[bug] PARALLEL=2 调度归属缺陷**（见 §2）：`record/run/run_async` 变量改局部；修复前并行口径不可用于验收结论。
4. **[观察] dots 组偶发漏采样**：首轮 dots 标题栏三点命中 0（sentinel 坐标 -1073741824），同片复跑即 PASS；无 GUI 渲染源码改动，疑似捕获时机 flake，后续观察是否复发。
5. 上游 `Nothing-Left2024/CatOS-Next` 远端变化本轮未拉取核对（预算受限）。
