# B1 固定点（cc → cc2 → cc3）判据与一键跑法

零 QEMU 也能跑的部分（判据、自测、dry-run）与需要窗口的部分严格分开。

## 1. 三个判据各自是什么、命令、期望值

| 判据 | 含义 | 一条命令 | 期望（绿） |
|---|---|---|---|
| **G3** 客人态确定性 | 同一 ISO 连跑两次 stage1，两次 `cc2.ce` 必须字节相同 | `sh artifacts/cc-bootstrap/fixedpoint/run-fixedpoint.sh --mode det` | `fp_judge` 打印 `PASS: 字节级一致`，rc=0 |
| **G5** cc2 能出 cc3 | 一次启动内先 stage1 再 stage2，`/BIN/CC3.CE` 必须产出且是完整镜像 | `... --mode fixed` | 两侧 `image_size+20 == size`，rc=0 |
| **G6** 固定点 | `cc2.ce` 与 `cc3.ce` 字节相同（size 相等 + sha256 相等） | 同 G5 命令 | `PASS: 字节级一致`，rc=0 |

其实跑（需 QEMU 窗口，单次 ≤11 min）：`sh .../run-fixedpoint.sh --mode all`
只打印命令不起 QEMU：`sh .../run-fixedpoint.sh --dry-run`（**退出码 0 只代表打印成功，不代表判据通过**）。

## 2. 判读器 `fp_judge.py` 的红绿口径

| 情形 | 输出 | 退出码 |
|---|---|---|
| 产物缺失 / 不是 `CE01` | `NOT RUN: ...` | **2**（永不算 PASS/FAIL） |
| 头非法（`entry!=0`）或 `image_size+20 != size` | `FAIL bad-header/truncated-image` | 1 |
| size 相等且 sha256 相等 | `PASS: 字节级一致` | 0 |
| 有差异 | `FAIL diverge` + 首个差异 offset + 区段（`body` / `api-slot`）+ 头字段差 | 1 |

合成数据四路径已自测：一致→0、单字节差→1（定位到 offset 1039 / zone=body）、截断→1、缺文件→2。

## 3. 当前真实证据（2026-12-06 17:34–18:05 两次窗口）

| 项 | 值 | 结论 |
|---|---|---|
| stage1 落盘 | `CC2.CE` 207,349 B，sha256 `a105597432f2f48f…` | G1/G2/G4 过 |
| 两次独立 stage1 | g1 与 g5 两次运行 `cc2.ce` sha256 **完全相同**（`a1055974…`） | **G3 有正向证据**（两次不同 ISO 构建下仍一致） |
| stage2 | `0 tokens` → `page fault eip=0x02018f7f cr2=0x0`，`CC3.CE` 未产出 | **G5 红** |
| G6 | 无 cc3 | 判不了（NOT RUN），不算 FAIL |

G5 已收窄到：CC2 自带的预处理器 `pp_process` 输出 0 字节（`pp_len=0`、`out[0]=out[1]=0`），入参 `ocap/n/pcdepth/skip` 与 stage1 完全一致；`#include` 指令识别仍正常。嫌疑是 cc 生成代码的栈帧大小（CC2 体内 25 处 `sub $0x0,%esp`）。

## 4. 要关闭 #52 还缺什么（逐条可执行）

1. **先修 G5**：让 CC2 能对 67 B 源输出非零 token —— 复现命令
   `python3 tests/cc2_probe_small.py kernel_v25/catos.iso kernel_v25/extapp/cc.c /tmp/cc2mini`，
   期望 `/SRC/T1.C` 那行出现 `pp_len>0` 且 `tokens>0`（当前恒为 0）。
2. **再跑 G3**：`--mode det`，期望两次 `cc2.ce` sha256 相等。
3. **最后跑 G5+G6**：`--mode fixed`，期望 `CC3.CE` 存在且 `fp_judge` 打 `PASS`。
4. 三条都绿后，把两侧 size/md5/sha256 与 ISO payload sha 一起写进 §18.21，才能把 #52 从"不成立"改成"成立"。

## 5. 工具链版本（判据可复现的前提，必须随证据一起记）

- 宿主 C 编译器（`extapp/build_ce.sh` 走 PATH）：`gcc (Ubuntu 11.4.0-1ubuntu1~22.04.3) 11.4.0`
- Python：`3.12.11`
- QEMU：`6.2.0 (Debian 1:6.2+dfsg-2ubuntu6)`
- 三者任一变化，G3 的"两次一致"必须重测（生成器不同不构成同一固定点）。

## 6. G5 红的归因（谁报的 0 tokens）——2026-12-07 午间

**不是驱动丢 token，是客人前端自己吐 0。**

| 环节 | 位置 | 证据 |
|---|---|---|
| 打印 `0 tokens` 的 | 客人内 `kernel_v25/extapp/cc.c:3065`（`api->print_int(g_ntok); api->write(" tokens\n")`） | 屏幕原文由 guest 自己打印 |
| 驱动是否解析 token | **否**。`tests/cc_bootstrap_driver.py` 只用 `screen_text()` 抓屏，全文无 `token` 解析 | grep 结果为 0 命中 |
| 谁把它置 0 | `cc.c:283` `g_ntok = 0;`，只有 `cc.c:329-358` 的 lexer 循环会自增；循环没进 → 保持 0 | `pp_len=0`、`out[0]=out[1]=0` |
| 上游根因 | `pp_process` 末尾 `cc.c:828` `*olen=o;` 返回 o=0；循环 `cc.c:697 while (i<n)` 一次都没执行，`cc.c:823 pp_expand_line` 从未被调用 | 67 B 源也复现 |
| 崩溃 | `eip=0x02018f7f cr2=0x0` 发生在 0 token 之后的 `parse_program()`（空 token 表 → 空指针），是**次生症状** | 串口无异常帧早于 0 tokens |

**当前第一嫌疑（待窗口验证）**：`cc.c:696` 的**多声明符初始化** `int n=slen(in), i=0;` 被 cc 自己编译后，`i` 可能也拿到 `slen(in)`（n 打印正确 134462、i 若同为 134462 则循环一次不进，正好解释 o=0）。补丁已备：`006-decl-split.patch`（拆成两句，clean-to-apply，未落地）。

**已排除（本轮实测，不留半句猜测）**：栈帧分配不足的说法**不成立**——反汇编 CC2 全部 134 个函数：`sub $0x0,%esp` 且使用负偏移局部的函数 **0 个**，`frame < 所需最大局部偏移` 的函数 **0 个**。

## 7. 2026-12-07 17:4x 更新：006 已证伪，G5 收窄到 `pp_putc`

- `006-decl-split.patch`（拆 `cc.c:696` 多声明符初始化）**验证推翻**：仍 `0 tokens`，CC2 字节数与拆分前完全一致（119,171/88,154/207,349）。
- 新事实：预处理行循环**正常执行**（打点 `L i=0 e=33 / L i=34 e=66`），`i` 正确前进。
- 收窄点：`cc.c:654-658 pp_putc` 首句 `if (*o >= cap) { err_set(...); return; }` —— 若 `*o` 取到 ≥cap 的垃圾值，每次静默早退，缓冲区 0 字节、`*olen=0`、无任何提示。
- 下一刀：查 `&o`（`uint32_t` 局部）传参后在 CC2 侧的地址与取值（打印 `&o`、`*o`、`cap` 三值对比 stage1/CC2）。
