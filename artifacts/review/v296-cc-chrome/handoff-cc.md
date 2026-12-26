# v2.96 cc-chrome 交接说明

- 交接日期：2026-12-26
- 分支：`exp/cc-chrome`，基线 `15678ed7`（v2.95.0），本批提交为该分支 HEAD（见 `git log`），独立 worktree `/home/user/wt/cc-chrome`，未 push main
- 未触碰：`/home/user/wt/integ`（父代理 v2.96 agent bridge 独占）；未 push 任何 main 分支
- 北极星口径：**本轮没有、也不宣称 cc 已能编译 Chrome/Chromium**；只交付差距评估 + 重排路线 + 最小可运行证据

## 1. 本轮完成项

1. 调研 cc 源码现状：`kernel_v25/extapp/cc.c`（5103 行）、`cc_self.c`、`include/cc_std/` 头、`tests/cc_conformance/` 套件、`tests/ce_sim.py`、`tests/host_shim.c`。
2. 差距评估与重排路线：`gap-report.md`（目标范围二选一、逐维差距表、P1/P2/P3 阶段验收样例、远期最小改造清单、未完成项）。
3. 最小可运行证据：宿主 cc 编译并在 ce_sim 跑通 P1 样例 `probe_p1.c`（rc=89，产物 14 B）。
4. 新定位/复核三个 cc 缺口并留 scratch 探针：G-PP-1 条件分支宏污染、G-VA-1 变参槽错位、G-FP-1 数组元素 fptr 调用。
5. 更新项目记录：`CatOS-内核问题清单.md`、`history.md`、`experience.md` 各追加 v2.96 条目。

## 2. 证据与产物路径（本分支交付物）

| 路径 | 说明 |
|---|---|
| `artifacts/review/v296-cc-chrome/gap-report.md` | 差距评估 + 路线（主报告） |
| `artifacts/review/v296-cc-chrome/handoff-cc.md` | 本交接 |
| `artifacts/review/v296-cc-chrome/scripts/run_probe.sh` | 可复现脚本（建宿主 cc → 编译 → ce_sim 跑样例） |
| `artifacts/review/v296-cc-chrome/probe/src/probe_p1.c` | P1 验收样例 A 源码 |
| `artifacts/review/v296-cc-chrome/probe/stage/INPUT.DAT` | staged 输入（4 B，`seed`） |
| `artifacts/review/v296-cc-chrome/probe/out/compile.log` | 编译日志（code/data/镜像字节） |
| `artifacts/review/v296-cc-chrome/probe/out/sim.log` | 模拟器日志（steps/rc） |
| `artifacts/review/v296-cc-chrome/probe/out/probe_p1.ce` | 编译镜像（8 437 B） |
| `artifacts/review/v296-cc-chrome/probe/out/RESULT.DAT` | 样例写出产物（14 B，`sum=62 best=27`） |
| `artifacts/review/v296-cc-chrome/probe/scratch/` | G-PP-1 / G-VA-1 对照探针与日志 |
| `artifacts/review/v296-cc-chrome/baseline/results.md` | 401/401 conformance 快照 |
| `artifacts/review/v296-cc-chrome/baseline/selfparse.log` | 宿主自解析日志 |

## 3. 实测复现

```sh
cd /home/user/wt/cc-chrome
sh artifacts/review/v296-cc-chrome/scripts/run_probe.sh
# 期望末尾：VERDICT PASS: probe_p1 rc=89, RESULT.DAT=14 bytes

# 基线套件（可选，全量 401 例）
python3 tests/cc_conformance/run.py
# 宿主自解析
sh tests/cc_self_probe.sh
```

环境：gcc (Ubuntu 11.4.0-1ubuntu1~22.04.5) 11.4.0，Python 3.12.11，宿主 x86_64；**全程未起 QEMU**。

## 4. 本轮实测结果摘要

- conformance：401 例，PASS 401 / FAIL 0（98 例带返回值断言，经 ce_sim 校验）。
- 宿主自解析 `cc.c`：`probe_rc=0`，完整解析通过。
- P1 样例：源码 3 010 B / 2 275 tokens；code 8 211 B / data 202 B / 镜像 8 437 B；ce_sim `steps=5759`，**rc=89**；控制台 `probe_p1: sum=62 best=27`；`RESULT.DAT` 14 B。

## 5. 待办与阻塞点（移交下一轮）

### P1 待落地
- **P1-B 标准头最小映射**：补 `string.h/stdlib.h/stdio.h` 占位，映射到 api 表 + `cc_rt.h`；新增 `probe_std.c` 过滤器样例（拼接/分配/输出）。
- **修 G-PP-1**：`cc.c` `pp_process()` 的 `#define/#undef` 分支加 `pp_cond_skip()` 门控；过门复跑探针 `probe_if5.c`（期望 rc=1）。
- **修 G-VA-1**：先在 ce_sim 打 va 槽位快照，对齐调用侧 `push_args` 与 callee `va_arg` 指针/int 步进；补 `%ld/%p/%f` 与精度宽度到 `rt_vsnprintf`。

### P2（见 gap-report §6）
- G-FP-1 数组元素 fptr 调用；64 位定宽 ABI；动态分配遍历释放；诊断带列号/warning；基础优化；const 强制。

### P3（远期）
- C++ 子集：结构体+函数指针表、名字空间前缀、模板宏克隆；末复核自研后端 vs 接入成熟后端。

### 明确未完成 / 阻塞
- 未在客态 QEMU 复验；两阶段 cc2≡cc3 固定点本轮未重跑（仅引用 v295 记录）。
- 未改编译器/内核/打包脚本；无 build.sh 集成改动待父代理接入。
- 64 位用户态、多 TU 链接、libc/libc++、GN/Ninja 对接均为远期前置，本轮未启动。

## 6. 提交边界与工作树注意事项

- 本 commit **只收录**：`artifacts/review/v296-cc-chrome/` 下的本批交付物，以及 `CatOS-内核问题清单.md`、`history.md`、`experience.md` 的追加条目。
- **不收录**（工作树内属于其他并行任务 / 外部材料，已在 `git status` 核对后排除）：
  - `kernel_v25/extapp/cc.c` 的一份并行 cast 解析补丁（非本批改动，未还原、未提交）；
  - `tests/cc_conformance/results.md` 的时间戳 regeneration；
  - `artifacts/review/_northstar_src/`（外部克隆的参考浏览器源码，含嵌套 `.git`）；
  - `artifacts/review/v296-cc-northstar/`（并行 subagent 的独立交付目录）。
- 接手者若要在本分支继续改 `cc.c`，先 `git diff kernel_v25/extapp/cc.c` 确认基线，别把他人补丁一并带上。

## 7. QEMU 约束（客态复验时遵守）

- 租约：`sh tools/qemu_lease.sh acquire <owner> <min>`，结束 `sh tools/qemu_lease.sh release <owner>`。
- QEMU：`export PATH=/home/user/bin:$PATH`，二进制 `/home/user/qemu-root/usr/bin/qemu-system-i386`。
