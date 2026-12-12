# 自举线 R19 刀2 留档：bitfield 024–027（struct 位域声明占位）

- 工作树：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap2`；**本轮只本地 commit，未 push**（22:00–06:00 禁推窗口）。
- 未起 QEMU；未碰 `/home/user/work/catos-merge`。宿主链：`verify_bootstrap.sh --host`、`repro.sh`、`run.py`。
- 工具链：gcc 11.4.0 / Python 3.12.11。

## 起止时间与用时

| 项 | 值 |
|---|---|
| 起跑 | 2026-12-12 01:47 (+08:00) |
| 收束 | 2026-12-12 01:52 (+08:00) |
| 实际用时 | 约 5 分钟（宿主层，无 QEMU） |

## 本批形态与改动位置

| 例 | 形态 | 改动 | 宿主编译结果 |
|---|---|---|---|
| 024 | `struct s { int a:3; int b:4; };` | 成员名后吞可选 `: NUM` 宽度 | PASS，56 B |
| 025 | `struct s { int a:3; ... } v; return v.a;` | 同上；成员按普通槽登记 | PASS，59 B |
| 026 | `v.a = 1; return v.a;` | 同上；`.member` 存取沿用既有路径 | PASS，78 B |
| 027 | `int a:3; char c;` 位域与普通成员混合 | 同上 | PASS，56 B |

代码落点（`kernel_v25/extapp/cc.c` `parse_struct_def`）：
- 主声明分支：数组维度解析后，`accept_op(OP_COLON)` 且下一个为 `TK_NUM` 则跳过宽度。
- 逗号多声明分支：同样吞 `: NUM`。
- **占位语义**：宽度被跳过，槽位仍按成员完整宽度（int 4 B / char 1 B）落位；真实位域打包（位偏移、掩码、跨单元分配）未实现，归 M1b。

## 预算状态（对上一刀 headers）

| 指标 | 刀1 post | 本批 post-刀2 | 余量 | 增量 |
|---|---:|---:|---:|---:|
| 源码字节 | 149,898 / 172,032 | **150,193 / 172,032** | 21,839 B | +295 B |
| tokens | 30,309 / 32,500 | **30,353 / 32,500** | **2,147** | +44 |
| code / data | 130,688 / 89,316 B | **130,862 / 89,316 B** | code 余 **210 B** | +174 / 0 |
| 自举镜像 | 220,028 B | **220,202 B** | — | +174 B |

- 固定点：`CC2 == CC3`，size 220,202，md5 `ced306dacd87a8d586d3e56dbbc505ed`，sha256 `ecc8b7cf3db08970a1eaca96b1f2e714bc75ef8f9af811f64af706a44c1f53af`。
- code 池余量降到 **210 B**，是下一刀主要约束；token 余 2,147，仍非瓶颈。未抬 OB_MAX/TOK_MAX。

## conformance 两遍核对

- 两遍 `run.py` 结果表除第 3 行时间戳外逐字节一致（剥离时间戳 `cmp` 通过）。
- 71 PASS / 9 FAIL → **75 PASS / 5 FAIL**。
- 逐例 diff（`logs/per-case-diff.md`）：仅 024/025/026/027 FAIL→PASS；**PASS→FAIL 回退 0 例**。
- 仍 FAIL 5 例：016/017（int64）、034/035/036（variadic）。

## repro

- `CC2` 覆盖为本批新镜像 `host-fixedpoint/host/bin/CC2.CE`（220,202 B，md5 `ced306da…`）后 `repro.sh`：**P1–P8 GREEN**（P3 自举字节级一致）。

## NOT RUN 清单（本轮未跑，不许记成已通过）

| 项 | 卡点 | 说明 |
|---|---|---|
| 位域真实打包 / 位掩码存取 | 仅解析跳过宽度；`v.a` 按整槽存取，未做 `& ((1<<n)-1)` 掩码 | M1b 位域落地后回测 |
| 位域运行时值 | 编译级判据，未起 QEMU | 门禁窗口内观测 |
| guest 内运行、内核重链、`--strict`、14 门 | 22:00–06:00 禁推 + QEMU 归主线 | 门禁窗口补跑 |

## 证据路径

- `host-fixedpoint/host-fixedpoint.txt`
- `logs/conformance-run1.md` / `conformance-run2.md` / `per-case-diff.md`
- `probes/024…/025…/026…/027….ce` + `.log`
