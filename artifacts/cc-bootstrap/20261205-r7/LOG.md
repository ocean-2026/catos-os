# R7 固定点第四刀（12:10 后续午间轮）LOG

- 工作树：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap`，基线 R6 `d3dd7b4`
- 环境起手：0 个 qemu-system，无 `/tmp/catos_qemu_stage_*`；收工复核无残留

## 四件事进度

### ① 左值穿透括号 —— 已真支持，探针越过 640
- 在 `gen_postfix` 括号分支（cast 检测之后、通用 `gen_expr()` 之前）加聚焦分支：识别 `(*id)`，内层为左值标识符时 `gen_load(s,0)` 取**指针值（=被指地址）**放入 EAX，不再把括号解引用当右值加载；外层按后续 token 走既有路径：
  - `++/--`：`do_incdec`；
  - `=` / `+=` 等复合：复用既有 deref 赋值/复合代码gen；
  - 裸 `(*id)` 作右值：解引用加载。
- 未改动整体赋值表达式入口（避免 R6 的 lookahead 深度错位）。
- 判据：`bash tests/cc_self_probe.sh` **越过原 640**；下一处失败 `line 819: data section full`（数据段容量项，非解析缺口）。
- conformance 新增 3 例并真 PASS：`074-paren-deref-inc`、`075-paren-deref-assign`、`076-paren-deref-compound`（`(*p)++` / `(*p)=v` / `(*p)+=v`）。套件 73/46/27 → **76/49/27**。

### ② #PF 变量级定位 —— 定位到指令/寄存器/地址算式；变量名与 a/b 未坐实
- 起一次性 QEMU（4617 独立端口/stage）复现；为拿到故障任务寄存器，先在 `intr.c` `ser_exc_log` 补全 pushal 帧串口转储（eax/ecx/edx/ebx/ebp/esi/edi/esp），重建内核+ISO 后复现。
- 权威故障帧（serial，ring3 cs=0x1b）：`eip=0x020068b5 cr2=0x02024000 eax=0x6ec0 edi=0x201d140 esi=0x2120010 ebx=0x7019 ecx=0x7b edx=0x4b ebp=0x22ffddc`。
- 故障指令 `movb $0xa,(%edi,%eax,1)`：`cr2 = 0x201d140 + 0x6ec0 = 0x2024000`。目的基址在 image **bss** 段（bss 偏移 0xe954）；基址到 bss 尾可用 0x6264（25,188 B），下标 0x6ec0（28,352 B）**越出 bss 尾 0xc5c（3,164 B）**，踩到映射 span 末页 0x2024000。
- 二分倾向：**bss 静态/后备缓冲越界写**（按旧小源尺寸声明，追加缺边界检查）；但具体全局变量、以及“bss 计量不足 (a) / 定长越界 (b)”未 100% 区分——cc.ce 无符号表，宿主 `.bss` 顺序与 CE 排布已有错位，不能据此定名。
- 已排除：堆越界、栈故障、PDE 损坏、空野指针。证据 `evidence/pf/{serial.log,regs.txt,tlb.txt,screen.txt,layout.md}`。
- 下一步：CE 产物补最小符号/调试映射；定位 0x68b5 调用链（表基址 0x2015e40 成对项、计数 0x2015e20、helper 0x3640）。

### ③ 128 KiB 组合 C —— 算完，未落地
- 八项表与堆/栈 VMA 见 `evidence/budget.md`：128 KiB 档合计 1,053,120 B；1.25 MiB payload 1,305,568 B，余量 252,448 B；堆 `[0x2100000,0x2240000)`、栈 `[0x2320000,0x2340000)`，**overlap=False**，隔离带 896 KiB。
- 按规程“先修越界再谈扩源”：#PF 越界站点尚未坐实修复，本刀**不落地**组合 C，未改 paging.h / SRC_MAX。
- 本轮重建内核后 `check_link_layout.py --strict` **RC=0**（arena-window static 为既有告警，非失败）。

### ④ 补 4 门 / 销 T-01 —— 未开始
- 沿用 R5：10/14 GREEN；`ce / stack-ztwo / stack-window / stack-menu` 4 门 NOT RUN（`evidence/gate/status.md`）。T-01 未销项，待组合 C 落地后按新布局重跑 VMA + 14/14。

## 改动文件清单（本刀本人产出）
- `kernel_v25/extapp/cc.c`：括号解引用左值穿透分支（+66，无调试残留）。
- `kernel_v25/src/intr.c`：异常帧补全通用寄存器串口面包屑（+5/−1）。
- `tests/cc_conformance/gen_cases.py`：新增 074/075/076 三例。
- `tests/cc_conformance/results.md`：套件重跑结果 76/49/27。
- `tests/cc_conformance/cases/07{4,5,6}-*.c`：物化用例。
- `tests/cc_pf_capture.py`：一次性 #PF monitor/串口抓取驱动（调试工具，可复用）。
- `artifacts/cc-bootstrap/20261205-r7/`：本 LOG + evidence。
- 未触碰 `artifacts/gui-p3a/dmg-evidence.txt`。

## 每步耗时（墙钟估算）
- ① 左值穿透 + 3 例落地：约 35 min
- ② #PF 动态抓取 + 反汇编/地址算式：约 40 min
- ③ 预算/VMA 测算 + strict 链接复核：约 10 min
- ④ 状态归档：约 5 min

## 下一刀（R8）建议
1. 坐实 #PF 越界变量：补 CE 符号映射或顺 0x68b5 调用链定位缓冲；判 (a)/(b)，补边界检查或修正 bss 计量，复现证明不再 #PF。
2. 越界修复后落地组合 C（paging.h 两行 + cc.c SRC_MAX 两处），`build.sh iso` + `--strict` RC=0，重核两段 VMA。
3. 分片补 4 门凑 14/14，按新布局销 T-2026-12-05-01。
4. 跟踪探针下一卡点 `line 819 data section full`（DATA_MAX 容量，随预算一并评估）。
