# 刀4 留档：typedef fptr 变量间接调用（SY_LVAR 指针路径）+ P9 探针

- 工作树：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap2`；**未 push**（22:00–06:00）。
- 未起 QEMU；未碰 catos-merge。宿主链：`verify_bootstrap.sh --host`、`repro.sh`、`run.py`；运行时探针走 `ce_native32 --exitval`（非 qemu-system）。

## 起止时间

| 项 | 值 |
|---|---|
| 起跑 | 2026-12-12 01:53 (+08:00) |
| 收束 | 2026-12-12 01:58 (+08:00) |

## 缺口与改动

- **缺口**：`typedef int (*fp_t)(int,int); fp_t fp; fp = add; fp(1,2);` —— typedef 别名落地为 `SY_LVAR`（`is_ptr=1`），既有调用分支只认 `SY_FUNC` / `SY_FPTR`；经变量直接调用时解析到 `gen_lvalue` 后不消费 `(args)`，报 `expected ; [punct (]`。P8 的 `(*fp)(1,2)` 括号解引用路径已通，裸变量调用未接线。
- **改动**（`cc.c` 表达式主路径，约 1593 行）：把既有 fptr 调用分支条件扩为 `(s->kind == SY_FPTR || (s->kind == SY_LVAR && s->is_ptr)) && at_op(OP_LP)`；复用同一 `push_args()` → `gen_lvalue(s,1)` → `call eax` → 清栈序列，**未新增独立函数块**。
- **P9 探针**：`tests/cc_bootstrap_repro/case-fptr-lvar-call.c`（`fp_t fp; fp=add; return fp(1,2);`）；`repro.sh` 增 P9，`ce_native32 --exitval` 退出值 **3**（与 P8 同算术）。

## 预算状态（对上一刀 bitfield）

| 指标 | 刀2 post | 本批 post-刀4 | 余量 | 增量 |
|---|---:|---:|---:|---:|
| 源码字节 | 150,193 / 172,032 | **150,383 / 172,032** | 21,649 B | +190 B |
| tokens | 30,353 / 32,500 | **30,367 / 32,500** | **2,133** | +14 |
| code / data | 130,862 / 89,316 B | **130,961 / 89,316 B** | code 余 **111 B** | +99 / 0 |
| 自举镜像 | 220,202 B | **220,301 B** | — | +99 B |

- 固定点：`CC2 == CC3`，size 220,301，md5 `b5b38501d130fc649c549464c02ed0af`，sha256 `ba592b0828b649c76afadc71e4390eda4eabf5898eb08111f6328f28de34d83a`。
- 首版写成独立第二分支时 code 131,148 B（超 OB_MAX 76 B）；合并进既有分支条件后压回 130,961 B。

## conformance / repro

- 两遍 `run.py` 结果除时间戳外逐字节一致；**75 PASS / 5 FAIL**，与刀2 逐条 diff **零翻转、零回退**（本批无新套件例，仅补运行时路径）。
- repro：`CC2` 用本批新镜像，**P1–P9 GREEN**（P3 自举字节级一致；P9 退出值 3）。

## NOT RUN / 边界

- 仅直连经槽值的间接调用；未做形参/返回类型原型校验、未做函数指针类型兼容检查。
- guest 内 QEMU 运行、内核重链、`--strict`、14 门 NOT RUN。
- 代码池余 111 B，下一刀实现类改动须先估 code 增量。

## 证据路径

- `host-fixedpoint/host-fixedpoint.txt`
- `logs/conformance-run1.md` / `conformance-run2.md`
- `probes/case-fptr-lvar-call.c` / `.ce`
