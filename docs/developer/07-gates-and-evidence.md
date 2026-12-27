# 门禁与证据

门禁的作用不是“跑一下看看”，而是**把‘改坏了’变成一个有时间戳、有哈希、可复核的文件事实**。理解这一章，你才知道为什么不能手写日志。

## 十四道门禁

单一入口 `tools/gate_all.sh`，顺序固定：

| 门禁 | 跑什么 | 超时 |
|---|---|---|
| `ce` | `tests/ce_single_source_gate.py`：8 个共享 typedef 只能有一处定义 | 60 s |
| `e3` | `tests/e3_regress.py <iso>`：E3 回归套件 | 120 s |
| `vprobe` | `tests/vprobe_regress.py <iso>`：显示/视频探针 | 180 s |
| `pixel` | `tests/gui_pixel_regress.py <iso>`：逐像素比对 | 240 s |
| `drag` | `tests/gui_drag_probe.py`：拖拽路径 | 240 s |
| `dedup` | `tests/gui_taskbar_dedup.py <iso>`：任务栏去重 | 240 s |
| `kinds` | `tests/gui_kinds_probe.py <iso>`：kind 表一致性 | 240 s |
| `stack-stack` | `tests/gui_stack_gate.py stack --allow-skip` | 300 s |
| `stack-region` | 同上 `region` | 300 s |
| `stack-flip` | 同上 `flip` | 300 s |
| `stack-ztwo` | 同上 `ztwo` | 300 s |
| `stack-window` | 同上 `window` | 300 s |
| `stack-menu` | 同上 `menu` | 300 s |
| `link` | `kernel_v25/tools/check_link_layout.py <pe> --strict` | 90 s |

为什么 stack 要拆六组：整篇一起跑会顶到单条命令时限，拆开后每组独立硬超时（挂死变 RED，而不是把整轮拖成“没有结论”）。组内其余组是 `SKIP`（rc=2），所以加 `--allow-skip` 放行，但**仍要求本组摘要出现 GREEN**——两道都要过。

## 21 门全集与改动→门禁映射（v298-efficiency 更新）

上表为早期 14 门快照；现行全集 21 门：
`ce e3 vprobe locktest pixel drag dedup kinds stack-stack stack-region stack-flip
stack-ztwo stack-window stack-menu link playwav playedge smp netproof animcontent bootlogin`
（权威清单与超时以 `tools/gate_all.sh` 头部注释为准。）

改动面 → 应跑子集（子集一律 `--no-build --subset <names>` 复用既有 ISO，**不重复 `build.sh iso`**）：

| 改动面 | 对应门 |
|---|---|
| CE 编译器 / e3 回归 / 基础探针 | `ce e3 vprobe` |
| 内核锁 / 等待队列 / 任务栈 | `locktest` `stack-stack` `stack-region` `stack-flip` `stack-ztwo` `stack-window` `stack-menu` |
| GUI 内容 / 桌面 / 动画 / 登录 | `pixel` `drag` `dedup` `kinds` `animcontent` `bootlogin` |
| 音频（WAV 闭环 / 截断重采样） | `playwav` `playedge` |
| 多核 AP 起核 | `smp` |
| 网络 / link 布局 / notify | `link` `netproof` |

### 并行口径（保守，默认串行）

- `PARALLEL=1`（默认）：全部门禁串行，判决口径与历史完全一致。
- `PARALLEL=2`：仅无状态白名单门 `link locktest kinds dedup drag` 可后台并行；其余有状态门先 `drain` 回收后台门再串行。核数 <2 或可用内存 <640 MiB 自动回退串行。
- 并行不改任何判决口径：每门日志首行 SHA、SUMMARY 判决、`gate_logcheck` 内容校验、`--finalize` 点名核对均保持原样。逐探针只读/共享状态分类见 `artifacts/review/v298-efficiency/REPORT.md` §并行审计。

## 四种跑法

```
sh tools/gate_all.sh                      # 构建 + 全量 14 门 + 收尾断言
sh tools/gate_all.sh --no-build           # 用现有 kernel.pe 跑全量
sh tools/gate_all.sh --out artifacts/gate/20261130-1923          # 复用指定目录
sh tools/gate_all.sh --subset "ce pixel link"                    # 只跑点名的门
sh tools/gate_all.sh --finalize --out artifacts/gate/20261130-1923  # 只做收尾断言
```

- **`--subset` 产出的是 `PARTIAL`**，它**永远不构成通过结论**，也不做 14 门点名。它的用途只有两个：分片跑大套件、快速自查局部。
- **`--finalize`** 才做真正的判定：每份门禁日志都存在、首行 sha 与镜像实际被 boot 的载荷一致、没有 RED。
- 无论哪种模式，脚本都带 `trap`：没跑到 `DONE=1` 就在 SUMMARY 里写 `RESULT = ABORTED`，这种目录**不是证据**。

## 证据目录长什么样

```
artifacts/gate/20261130-1923/
  ce.log  e3.log  vprobe.log  pixel.log  drag.log  dedup.log  kinds.log
  stack-stack.log  stack-region.log  stack-flip.log
  stack-ztwo.log   stack-window.log  stack-menu.log  link.log
  build.log  sha.txt  SUMMARY.txt
```

每份 `*.log` 首行是 `sha256 = <载荷哈希>`；`SUMMARY.txt` 类似：

```
gate_all 20261130-1923
booted payload sha256 = 3ba5eb959ccf542946f76253325f0b0a439f408c1acd0481e5980b45204f2bb2
logs verified   = 14/14
RESULT = GREEN
```

十四条日志 + 一份 build.log，**EXPECT 由 GATES 列表长度推出**，不手写数字（手写会放过“e3.log 被换成别的日志”这类偷换）。build.log 不算门禁日志，单独判存在。

## 三根箭头

“最终 ISO 是否被门禁验证过”必须能从文件推出来，而不是靠人记：

```
① kernel.pe --objcopy--> kernel.bin      （gate_all 用 objcopy + cmp 断言）
② kernel.bin --append--> catos.iso 内载荷 （verify_iso_payload.py 断言）
③ ISO 内载荷 sha == bin sha              （同一脚本输出 MATCH）
```

任何一根断掉，出现的就是“假绿”：门禁跑的是等价构建，交付的 ISO 却是另一次产物。

## 必须守的四条纪律

1. **禁止手写 stamp / 伪造 SUMMARY。** 目录名是时间戳，日志由脚本产生。历史上出现过手写 stamp 被识破，三个目录被改名 `-aborted`。
2. **中断的目录必须改名 `-aborted`。** `RESULT = ABORTED` 的目录不能当证据引用。
3. **PARTIAL 不能写成“全绿”。** 汇报要么给 `logs verified = 14/14`，要么明确说“只跑了 N 门，PARTIAL”。
4. **重拍帧要作废旧的。** payload 变了，旧帧就不再代表这个版本；不删就改名 `-stale`，别混进索引。

## 什么时候该跑什么

| 场景 | 建议 |
|---|---|
| 改一行文案/颜色 | `--no-build` 跑 `pixel` + `link` 自查，收尾再全量 |
| 动布局/合成/层叠 | 全量（尤其 `stack-*` 六组 + `pixel`） |
| 动构建/链接脚本 | 带构建全量 + `--finalize` |
| 交付前 | 带构建跑分片，最后 `--finalize` 收口，核 `verify_iso_payload` |

## 门禁不是测试覆盖率

它只证明**这十四条不变量没被破**。新功能要有新断言时，正确做法是加进对应门禁脚本，而不是“写进文档让后人记得查”。门禁预算与预支记录见 `docs/developer/93-设计规格/gui-contracts/P5-门禁预算-预支记录.md`。

## 分片跑 14 门与 `--finalize` 的正确姿势（2026-12-10 收束踩坑）

VM 约 10 分钟会自重启，单窗口跑不完 14 门，必须拆两片。两片都用 `--no-build`，
但**最后 `--finalize` 会因为“目录里没有 build.log”判 `missing:build` 而整体 RED** ——
这不是门禁红，是构建产物缺失的独立判据（`gate_all.sh` 里 build 单独判，不混进日志计数）。

正确做法：两片跑完后，在同一个 `--out` 目录补一份**同载荷**的构建日志，再 finalize：

```sh
(cd kernel_v25 && sh build.sh iso) > artifacts/gate/<TS>/build.log 2>&1
python3 tools/verify_iso_payload.py kernel_v25/catos.iso kernel_v25/build/kernel.bin   # 确认 RESULT=MATCH
sh tools/gate_all.sh --no-build --finalize --out artifacts/gate/<TS>
```

补日志前先确认构建可复现：重跑 `build.sh iso` 产出的 `kernel.bin` sha256 必须与
`sha.txt` 首行一致，否则说明两次构建不等价，此时补日志等于给门禁换载荷，必须重跑门禁而不是补日志。

判据速记：`logs verified = 14/14`、`log content = OK`、`pixel groups = all groups PASS`、
`RESULT = GREEN`；任一 `stack-*` 缺失会先在 logs verified 里少 1，不会只体现在 SUMMARY。


## 假绿的三种形态（2026-12-13 补第三例）

1. **只认最后一段**：分组跑者中间 FAIL、最后 PASS，整体判绿（2026-12-09 pixel）。
2. **只看文件在不在 + 首行 sha**：证明"跑过"，不证明"跑绿"。
3. **只认 `RESULT=FAIL` 与 `RED` 起始行**：`stack` 组失败时日志只写
   `== SUMMARY: ... WINDOW_INK=ERROR ...`，两个条件都不命中 → `--finalize` 报 15/15，
   而该组探针根本没跑成（2026-12-13 stack-window / stack-menu）。

现在的口径（`tools/gate_logcheck.py`）：

- 非分组日志出现 `RESULT=FAIL`、`RED` 起始行、`SUMMARY` 内 `=ERROR`/`=FAIL`、
  或 `# SKIP 组视为未验证：rc=2` 任一条 → 判红；
- 自测 `tests/gate_logcheck_selftest.py` 必须 5/5（第 5 例就是本次真实日志片段）；
- `ERROR` 与 `RED` 同等对待：**ERROR 是"没验"，不能当"通过"，也不能当"红断言"记录**。

## 门禁依赖的常驻探针（2026-12-13 用户拍板，定论）

**结论：`allocprobe` / `heaptest` / `hw.ce` 三个探针常驻 `apps.list` 白名单，任何"白名单瘦身"不得移出。**

- 原因：`heap` / `alloc` 类门禁是**从 `/bin` 用 `spawn` 拉起探针**再判输出；探针不在白名单里，`spawn` 会 `fail=-2`，门禁表现为"探针红"而实际是白名单缺项——这与 §假绿第二形态同类（把环境缺失误读成断言失败）。
- 历史事故：一轮瘦身把 `allocprobe`/`heaptest` 移出白名单，导致 `allocprobe 4/4 PASS` 变成红，排查成本落在"以为池子出问题"上（真实原因是 harness）。
- 口径：**"门禁依赖探针常驻"是设计约束，不是临时妥协**。新增会拉探针的门禁时，必须同步确认对应探针在白名单；白名单变更要连带跑受影响的组。
- 另：`-serial file=` 必须写 `file:`（冒号），写 `=` 会静默不落盘（同一轮 harness bug）。
