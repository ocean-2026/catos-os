# v298-batch 批次验收 · 第二轮收口报告（并行修复 + 补齐门禁）

- 工作树：`/home/user/wt/integration`，分支 `feat/v298-batch`，HEAD `932efb6d8bbfae9bb2f32dc07dc8d4b30f273b1c`
- 时间：2026-12-27 16:46:06 ~ 17:06 (UTC+8)
- 红线遵守：未合 main、未 push、未 bump 版本、未出 release ISO、未改内核源码（src/include/extapp 零 diff）；唯一代码改动为本轮指定的 `tools/gate_all.sh` 调度变量私有化。

## 1. 并行归属 bug 修复

### 改动（`tools/gate_all.sh`，纯变量改名，逻辑/口径不变）
五个函数的门名/秒数/rc/rcfile 改为函数内私有唯一名，`FAILS/RUNNING/JOBS/OUT/CONC` 保持全局：

| 函数 | 旧全局 | 新私有 |
|---|---|---|
| `record` | `name` `rc` | `rec_name` `rec_rc` |
| `run` | `name` `secs` | `run_name` `run_secs` |
| `run_async` | `name` `secs` `rcfile` | `async_name` `async_secs` `async_rcfile` |
| `drain` | `jname` `jrc` `jrc_v` | `dr_jname` `dr_jrc` `dr_jrcv` |
| `gate_simple` | `name` `secs` | `gs_name` `gs_secs` |

未改动：首行 sha 盖章、SUMMARY 判决、logcheck 内容校验、finalize 口径、白名单集合、资源回退、串行默认行为。`git diff --stat`：1 文件，+27/-25，全部为标识符重命名。

### 语法
- `sh -n tools/gate_all.sh` → OK
- `dash -n tools/gate_all.sh` → OK

## 2. PARALLEL=2 白名单路径重验（`artifacts/gate/v298-batch/parfix/`，新 OUT）

命令：`PARALLEL=2 sh tools/gate_all.sh --no-build --subset "locktest kinds dedup drag" --out artifacts/gate/v298-batch/parfix/`

| 门 | 日志归属 | 设备侧判决 | rc 文件 |
|---|---|---|---|
| locktest | `locktest.log` ✓ | 5 行 LK 全 PASS，RESULT=PASS | `.rc-locktest=0` |
| drag | `drag.log` ✓ | SUMMARY 2/2 PASS（deny + drag） | `.rc-drag=0` |
| dedup | `dedup.log` ✓ | `np=1 im=1 unknown=0 click_im=1`，RESULT=PASS | `.rc-dedup=0` |
| kinds | `kinds.log` ✓ | `KINDS ok n=7 miss=0`，RESULT=PASS | 串行门，无 rc 文件（设计如此） |

- stdout 恰好 4 条 GREEN：`locktest / drag / dedup / kinds`，无重复、无串门。
- 4 份日志首行 SHA 一致（`f00f974c…1e3d3a9`）；无 `RESULT=FAIL`/`RED`。
- 说明：`.rc-*` 仅后台并行门产生；kinds 在并发占满后走串行分支，由 `run` 直接 record，不生成 rc 文件（与脚本设计一致，非漏回收）。
- 修复前后对照：首轮（evidence-1st-parallel/）`kinds.log` 缺失、kinds 输出串入 `dedup.log`、无 `.rc-kinds`、stdout 两条 GREEN dedup；本轮四类问题全部消失。

## 3. 全量门禁（PARALLEL=1 串行）—— 21/21 GREEN + install-boot GREEN

### 补齐 pixel（`final/`，同一份 15:46 产物，`--no-build`）
十组全 PASS，0 FAIL：dark / dots / dots-hc / dots-term / tbar-keys / dlg / corner / st-grow / im-grow / br-grow。

### finalize 正式核对
```
logs verified   = 21/21
log content     = OK
pixel groups    = all groups PASS
install-boot    = GREEN（单独判，不计入 21/21）
RESULT = GREEN
```

21 门判决：ce PASS；e3 2/2；vprobe 10/10；locktest PASS；pixel 10 组 PASS；drag 2/2；dedup PASS；kinds PASS；stack-stack/region/flip/ztwo/window/menu 各本组 GREEN；link layout OK；playwav PASS；playedge PASS；smp PASS；netproof PASS；animcontent 11/11；bootlogin 7/7。

### install-boot（`final/install-boot/`）—— GREEN
- stepA：install-stage1/stage2/kernel ok，install-ok；
- stepB：单盘启动 `disk-stage1` magic=0x43415431，desktop-up vbe24；
- stepC：重启后设置持久化 `accent=#f85149`，desktop-up；
- `RESULT = GREEN`，`install-boot = GREEN`。
- 注：`final/SUMMARY.txt` 的 `install-boot = NOT_RUN` 是 finalize 快照（install-boot 为本轮单独补跑，未走 gate_all fullset 内嵌路径）；以 `final/install-boot/install-boot.log` 的 `install-boot = GREEN` 为准。

## 4. 载荷 sha256（干净重建口径，与上轮逐项比对，可复现）

| 载荷 | sha256 | 上轮 | 比对 |
|---|---|---|---|
| `kernel_v25/build/kernel.bin` | `f00f974c7909c5185b5ed9b0330daa021fb57fa6991b57489c5519ccf1e3d3a9` | `f00f974c…1e3d3a9` | 一致 ✓ |
| `kernel_v25/build/kernel.pe` | `3fce6fadddebf35cd3d6605fdec0840863698b271fe96f80304195c8ac160ff3` | `3fce6fad…60ff3` | 一致 ✓ |
| `kernel_v25/catos.iso` | `6309c79b982b9bcd61a68d766773b6c6eca7efbce254b2b50d474177edc6f3cc` | `6309c79b…0b13` | 一致 ✓ |

- ISO 内嵌 blob 核验：`ISO_BLOB_SHA256=f00f974c…1e3d3a9`，OFFSET=10725376，SIZE=3249468，**RESULT=MATCH**（== `build/kernel.bin`）。
- fast_check 复跑后再量，sha 仍一致（构建可复现，无时间戳插入）。

## 5. fast_check 复跑 —— 4/4 GREEN

证据：`artifacts/review/v298-efficiency/fast_check/20261227-170205/`

| 项 | 结论 | 事实 |
|---|---|---|
| conformance | GREEN | 439/439 PASS，FAIL=0 |
| bootstrap-host | GREEN | CC2==CC3 字节一致 |
| tier0 | GREEN | rc=91 PASS |
| kernel-build | GREEN | 0 新增警告，编译 clean |

## 6. 工作树与遗留观察

- DIRTY 6 项：4 项门禁再生产物（capture.wav / tier0.ce / results.md / GATES.md）+ `tools/gate_all.sh`（本轮修复）+ 未跟踪 `artifacts/review/v298-batch/`；无内核源码改动，未提交未推送。
- 观察项：上轮 dots 组首轮偶发漏采样（命中 0，复跑即过）；本轮 pixel 三轮全部一次通过，未复发，继续观察。
- 本轮未拉取上游 `Nothing-Left2024/CatOS-Next` 远端变化（预算内未安排）。
- 建议后续：`tools/gate_all.sh` 修复随批次正常提交；并行白名单口径在本轮修复后可用于验收结论。
