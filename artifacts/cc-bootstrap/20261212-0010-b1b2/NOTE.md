# 自举线 R18 批次留档：B1 核账 + B2 宿主固定点 + B3 函数指针声明符

- 工作树：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap2`，起手 tip `d2b3413`
- 时间锁：2026-12-12 00:0x 处于 22:00–06:00 禁推窗口，**本轮未 push**；本地领先远端三条 `6e24d3b` / `ed17132` / `d2b3413` 未动，等 06:00 后统一处理
- 未起 `qemu-system`（主线占用 QEMU 做像素复验）；未碰 `/home/user/work/catos-merge` 门禁工作树
- 工具链：gcc 11.4.0 / Python 3.12.11（与基线一致）

## 起止时间与用时

| 项 | 值 |
|---|---|
| 起跑 | 2026-12-12 00:04:26 (+08:00) |
| 收束 | 2026-12-12 00:17:41 (+08:00) |
| 实际用时 | 约 13 分钟（宿主层，无 QEMU） |

## 三条结论

### B1：1 MiB 不可行，保留 2 MiB（不改回）

本轮口头口径是“堆提到 1 MiB”，树里已按 2 MiB 落地。证据判定见 `b1-heap-feasibility.md`，要点：

| 口径 | 工作集合计 | 可用 payload | 差额 |
|---|---:|---:|---:|
| 1 MiB（容量口径，扣预留 5,152 B） | 1,528,096 B | 1,043,424 B | **缺 484,672 B（473.3 KiB）** |
| 1 MiB（零预留宽松下界） | 1,528,096 B | 1,048,576 B | 仍缺 479,520 B |
| 实测用量下界（post-B3，未计 sym/struct/rel/call） | 1,235,960 B | 1,048,576 B | 超 187,384 B |
| **现状 2 MiB** | 1,528,096 B | 2,092,000 B | 余 563,904 B（550.7 KiB） |

1 MiB 地址几何不相交（堆尾 `0x2200000`、栈底 `0x2330000`、gap 1.1875 MiB），卡死的是容量池不是 VMA 布局。**常量不动**：`paging.h:104 USER_HEAP_MAX 0x200000u`。

### B2：宿主 shim 固定点一条命令链落地，两轮均 PASS

命令（不起 QEMU、不读 ISO）：

```sh
sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c --out <dir>
```

- stage0：host gcc 编 cc.c 出 `cc_host`；stage1：`cc_host` 编新源码 → CC2.CE（旧编译器 → NEW2）；stage2：`ce_native32` 跑 CC2 再编同一份源码 → CC3.CE（NEW2 → NEW3）。
- 判据：size + md5 + sha256 + 字节级全一致；退出码 0 = 固定点成立，1 = 不一致/产物缺失，2 = 环境缺工具。
- 证据落盘：`host-fixedpoint.txt`（时间戳、gcc/python 版本、源码字节/tokens/code/data、两侧 size/md5/sha、对照基线）；不一致时 `ce_diff.py` 给首个差异偏移 + header/api-slot/code/data 区段（本轮合成单字节差自测：offset 30、zone code+10）。
- 基线复现（pre-B3）：**`7fa0e08f00041f60d869ba71499a8009` / 217,350 B**，对上 20261211-2128-union 轮。
- post-B3：**`93a926994f08c6adecc6433ccb4cb3e0` / 218,682 B**，CC2==CC3 仍成立，自举不退化。
- **客人态 QEMU 双段链（cc→cc2→cc3 跑在镜像里）NOT RUN**，不在本轮判据内。

### B3：函数指针声明符 029 / 031 / 032 转 PASS，无回退

| 例 | 形态 | 改动位置 | 结果 |
|---|---|---|---|
| 029 | `(*fp)(1,2)` 括号解引用间接调用 | `gen_postfix`：SY_FPTR 且外层 `(` → 取槽值 `call eax`，不开所指解引用 | PASS，136 B |
| 031 | `typedef int (*fp_t)(int,int);` | `parse_typedef` 增 fptr 声明符分支，别名登记 4 B 指针 | PASS，56 B |
| 032 | `int (*fps[2])(int,int);` | `parse_fptr_local` 接受可选 `[N]`，登记数组维度 | PASS，56 B |

- 全量 80 例两遍：**67 PASS / 13 FAIL**；逐条 diff 仅 029/031/032 翻转，无 PASS 回退（`logs/conformance-before-64-16.md` vs `conformance-after-run1/2-67-13.md`）。
- repro 增 P8：`fp = add; return (*fp)(1,2);`，`ce_native32` 退出值 **3**；P1–P8 GREEN。

## 预算状态（核对 172,032 / 32,500）

| 指标 | 基线（pre-B3） | 本轮 post-B3 | 余量 | 增量 |
|---|---:|---:|---:|---:|
| 源码字节 | 145,981 / 172,032 | **147,895 / 172,032** | 24,137 B | +1,914 B |
| tokens | 29,789 / 32,500 | **30,063 / 32,500** | 2,437 | +274 |
| code / data | 128,223 / 89,103 B | 129,444 / 89,214 B | — | +1,221 / +111 |
| 镜像 | 217,350 B | 218,682 B | — | +1,332 B |

- 动手前预估约 285 token（按上批 7.5 token/行 × ~38 行），实测 +274；未超 1,500 拆批阈值，**单批落地，未拆批**。
- 剩余 13 FAIL：016/017（long long）、024–027（bitfield）、034–036（变参）、057/058/060/065（headers 类型占位），均为既有红，本轮未动。

## NOT RUN 清单（本轮未跑，不许记成已通过）

| 项 | 卡在哪 | 下一窗口补法 |
|---|---|---|
| 内核重链 `kernel.pe` | 22:00–06:00 禁推 + QEMU 归主线 | 见 `b1-next-window-card.md` 一条命令链 |
| `check_link_layout.py --strict` | 同上 | 同卡 §2 判据：RC=0 且 `layout OK`，必须带 pe 路径 |
| 全量 14 门 | 同上；堆 VMA 上抬后需复跑 pixel/vprobe/stack 组 | 同卡 §2/§3（整轮或分片 `--subset` + `--finalize`） |
| guest 内 2 MiB 堆 VMA 映射 + 栈 guard 命中 | 未起 QEMU | 门禁窗口内 vprobe / stack 组观测 |
| cc.ce 客人态自举双段（cc2==cc3 镜像内链） | G5 仍挂 enum/typedef 解析层旧缺陷 | B1 只负责“装得下”，不负责“编得对” |
| `allocprobe.c:29-30` `PROBE_HEAP_MAX` 512 KiB 注释债 | 探针当前只 alloc 64 B / 8 KiB，不误判 | 下轮门禁前同步 `0x200000` 并复测堆窗口地址区间 |

## 已知缺口（下一批再议，不在本轮承诺）

- typedef 别名 fptr 落成变量后，再经该变量间接调用未接线（SY_LVAR 路径无间接调用）；本轮 031 只到声明级 PASS。
- fptr 数组仅声明通过，元素下标取值 / 经元素调用未练。
- 029 用例槽位未初始化，属编译级判定；真值由 P8 探针（初始化后调用）覆盖。

## 交付物索引

| 路径 | 内容 |
|---|---|
| `b1-heap-feasibility.md` | 1 MiB 核账算术 + 结论 + 几何复核 + 注释债 |
| `b1-next-window-card.md` | 下一窗口一条命令链（build → strict → payload → 14 门）+ 判据 + 分片兜底 |
| `b2-host/host-fixedpoint.txt` | pre-B3 宿主固定点证据（基线 `7fa0e08f…`） |
| `b2-host-post/host-fixedpoint.txt` | post-B3 宿主固定点证据（`93a92699…`） |
| `b2-host*/host/bin/CC2.CE` / `CC3.CE` | 两侧镜像留档（字节一致） |
| `logs/conformance-before-64-16.md` | 上批基线结果 |
| `logs/conformance-after-run1/2-67-13.md` | 本轮两遍全量结果 |
| `probes/case-fptr-deref-call.c` | P8 探针源码 |
| `tools/verify_bootstrap.sh` | `--host` 宿主链模式（本轮新增） |
| `tests/cc_bootstrap_repro/repro.sh` | P8 接入，RESULT GREEN P1–P8 |

## 需要拍板的项

1. **1 MiB vs 2 MiB**：证据倾向保留 2 MiB（1 MiB 缺 484,672 B 容量）。若仍要求 1 MiB，必须先砍容量池（token 32,500 / 双源 172,032 / data 131,072），且会撞实测用量下界——请在门禁窗口前确认口径。
2. **typedef fptr 变量调用** 是否列入下一批：当前仅声明级通过；若要 `fp_t fp; fp = add; return fp(1,2);` 跑通，需在 SY_LVAR 表达式路径补间接调用分支，预估 +1 小批 token。
