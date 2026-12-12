# 自举线 R19 刀1 留档：headers 057 / 058 / 060 / 065（纯宏与占位类型）

- 工作树：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap2`；基线 tip 远端 `e4f9b49`，本地领先 8 条，**本轮全部只本地 commit，未 push**（22:00–06:00 禁推窗口）。
- 未起 `qemu-system`；未碰 `/home/user/work/catos-merge` 门禁工作树；不占 QEMU。
- 工具链：gcc 11.4.0 / Python 3.12.11（与基线一致）。
- 宿主链：`sh tools/verify_bootstrap.sh --host`、`sh tests/cc_bootstrap_repro/repro.sh`、`python3 tests/cc_conformance/run.py`。

## 起止时间与用时

| 项 | 值 |
|---|---|
| 起跑 | 2026-12-12 01:35 (+08:00) |
| 收束 | 2026-12-12 01:46 (+08:00) |
| 实际用时 | 约 11 分钟（宿主层，无 QEMU） |

## 本批形态与改动位置

| 例 | 形态 | 改动 | 宿主编译结果 |
|---|---|---|---|
| 057 | `#include <float.h>` + `float f = 1.0f;` | 词法容忍 `.frac` 与 f/F 后缀；`parse_type` 认 `float`/`double`（4-B 占位） | PASS，146 B |
| 058 | `return a and b;` | 词法别名 `and` → `OP_ANDAND`（lexer 层，不依赖宏展开） | PASS，123 B |
| 060 | `alignas(8) int x = 1;` | 新增 `skip_alignas()`，局部声明与全局声明两处先吞前缀 | PASS，74 B |
| 065 | `noreturn void f(void){}` | `parse_type` 认 `noreturn`/`_Noreturn` 说明符并跳过 | PASS，74 B |

代码落点（`kernel_v25/extapp/cc.c`）：
- `iso_alias_op()` + 标识符分支转标点（仅 `and`）。
- 数字分支：容忍小数段与 f/F 后缀；**指数（e/E）未吞**。
- `is_type_kw()`：补 `noreturn`/`alignas`/`float`/`double`。
- `parse_type()`：跳过 `noreturn`；`float`/`double` 归 4-B 占位。
- `skip_alignas()`：单常量括号前缀；`gen_local_decl` 与 `parse_program` 两处调用。

头文件 `include/cc_std/float.h`：六个浮点对象（FLT_MIN/MAX/EPSILON、DBL_MIN/MAX/EPSILON）初始化器由 IEEE 指数字面量改为 `0` 占位；注释标明真值待 M1b 浮点落地回填。

## 预算状态（核对 SRC_MAX 172,032 / TOK_MAX 32,500 / OB_MAX 131,072）

| 指标 | R18 基线 | 本批 post-刀1 | 余量 | 增量 |
|---|---:|---:|---:|---:|
| 源码字节 | 147,895 / 172,032 | **149,898 / 172,032** | 22,134 B | +2,003 B |
| tokens | 30,063 / 32,500 | **30,309 / 32,500** | **2,191** | +246 |
| code / data | 129,444 / 89,214 B | **130,688 / 89,316 B** | code 余 384 B | +1,244 / +102 B |
| 自举镜像 | 218,682 B | **220,028 B** | — | +1,346 B |

- 固定点：`CC2 == CC3`，size 220,028，md5 `11a1eacbc67235e568a4baed70d774ae`，sha256 `9f7770532e36eccbf8e29d6404facebe0afef8050e370f0163405513ff647e4d`。证据 `host-fixedpoint/host-fixedpoint.txt`。
- **本轮先触顶的是代码池 OB_MAX，不是 token 池**：全量方案（11 个 iso 别名 + 指数循环 + 通用括号深度计数 alignas）自举 code 133,567 B，超 OB_MAX 2,495 B。经砍 `is_type_kw_at` 块、去指数循环、iso 别名只留 `and`、alignas 改单常量吞法后压回 130,688 B（余 384 B）。
- token 池余量 2,191，尚非瓶颈；code 池余量 384 B 是下一刀的主要约束。
- **未抬 OB_MAX / TOK_MAX**：抬属容量变更，按 B1 审计须同步复核堆余量 + `--strict` + 14 门（本窗 NOT RUN），留待拍板，未闷头抬池。

## conformance 两遍核对

- 两遍 `run.py` 结果表除第 3 行运行时间戳外**逐字节一致**（已剥离时间戳 `cmp` 通过）。
- 67 PASS / 13 FAIL → **71 PASS / 9 FAIL**。
- 逐例 diff（`logs/per-case-diff.md`）：仅 057 / 058 / 060 / 065 由 FAIL→PASS；**PASS→FAIL 回退 0 例**。
- 仍 FAIL 9 例：016/017（int64）、024–027（bitfield）、034–036（variadic）。

## repro

- `CC2` 覆盖为本批新镜像 `host-fixedpoint/host/bin/CC2.CE`（220,028 B，md5 `11a1eacb…`）后跑 `repro.sh`：**P1–P8 GREEN**（P3 自举复现字节级一致）。
- 注：若用旧钉住镜像（`7fa0e08f…`）作 CC2，P3 会因新旧镜像不同报 RED；那是引用镜像未刷新，不是运行时回退。

## NOT RUN 清单（本轮未跑，不许记成已通过）

| 项 | 卡点 | 下一窗口补法 |
|---|---|---|
| guest 内运行 / 镜像内双段自举 | 未起 QEMU，运行时值与内存布局不在编译级判据内 | 门禁窗口内 vprobe / stack 组观测 |
| 浮点真值 / FP 算术 | float/double 仅 4-B 占位，无 FPU/软浮点代码生成 | M1b 浮点落地后回测 |
| 指数字面量（`e+38` / `e-308`） | 词法未吞；float.h 常量已降 0 占位 | M1b 词法 + 数值折叠 |
| 内核重链 `kernel.pe` | 22:00–06:00 禁推 + QEMU 归主线 | 门禁窗口一条命令链 |
| `check_link_layout.py --strict` | 同上 | §2 判据：RC=0 且 `layout OK` |
| 全量 14 门 | 同上；堆几何上抬需复跑 pixel/vprobe/stack 组 | 整轮或分片 `--subset` + `--finalize` |

## 已知缺口（下一批再议，不在本轮承诺）

- iso646 其余 10 个别名（`or`/`not`/`bitand`/`bitor`/`compl`/`not_eq`/`and_eq`/`or_eq`/`xor`/`xor_eq`）未接线，受 code 池余量限制延后。
- alignas 仅吞单常量操作数；嵌套括号未支持；无真实对齐控制。
- noreturn 仅接受并跳过说明符；无调用约定标注、无可达性分析。
- float/double 占位宽度 4-B，与目标 8-B double 不符，待 M1b 校正。

## 证据路径

- `host-fixedpoint/host-fixedpoint.txt`（固定点 size/md5/sha256、源码字节/tokens/code/data）
- `logs/conformance-run1.md` / `logs/conformance-run2.md`（两遍结果表）
- `logs/per-case-diff.md`（逐例 verdict diff）
- `probes/057…/058…/060…/065…ce` + `.log`（四例宿主编译产物与诊断）
