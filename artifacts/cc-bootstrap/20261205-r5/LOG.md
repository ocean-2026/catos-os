# R5 = B1 第二次冲固定点 工作日志

- 分支: `feat/cc-bootstrap`（worktree `/home/user/work/catos-cc-boot`）；主树未动，未 push，未合 main。
- 起点 2026-12-05 ~10:00 CST；本轮时间盒 90 min。
- 前置: R4 已复核 71/44/27；探针卡 line 620；9 头 9/9；无 QEMU 残留。

## 0. 回报一行

**cc2==cc3 否 | cc2 大小/md5: MISSING（stage1 未产出） | 14 门: 已跑 10/14 GREEN，4 门 NOT RUN（ce/ztwo/window/menu） | strict RC=0 | 探针停 line 640 | 套件 73 / 46 / 27**

## 1. 改动文件清单（仅允许 cc.c / paging.h / 用例测试）

| 文件 | 改动 |
|------|------|
| `kernel_v25/extapp/cc.c` | ①本地/全局指针数组花括号初始化收字符串字面量（追加到数据段 + 指针槽存偏移/重定位）；②`SRC_MAX` 96 KiB→112 KiB；③未改堆大小 |
| `kernel_v25/include/paging.h` | T-2026-12-05-01 修法 A：`USER_STACK_TOP` 0x2200000→0x2300000；注释更新；`USER_HEAP_MAX` 保持 1 MiB |
| `tests/cc_conformance/gen_cases.py` | 新增 072 指针数组字符串花括号初始化+下标读；073 指针数组元素二次下标取字符 |
| `tests/cc_conformance/cases/` | 由 gen_cases 物化 072/073 |

未改: `paging.h` 堆大小、其它内核源码；无 push。

## 2. 步骤与耗时

### 2.1 解 line 620（指针数组字符串花括号初始化）
- 判据: 宿主探针越过 620。**达成。**
- 实现:
  - 本地路径 `gen_local_decl`：花括号元素遇 `TK_STR && ptr`，把字符串解码追加到 `g_data`，`e_data_addr(o)` 载入相对数据偏移（代码级重定位），写入栈槽 4 B；NUM/CHR 路径不变。
  - 全局路径：花括号元素遇 `TK_STR && unit==4`，追加字符串、槽内填数据偏移、登记 `g_drel` 数据到数据重定位；数组尺寸推导同时把 `TK_STR` 计入 unsized 元素数。
- 探针结果（`evidence/self-probe.txt`）:
  - 114,687 B（源 127,557 B，仍被 112 KiB 截断），24,850 tokens；
  - **已越过 line 461、line 620**；**下一失败 line 640**: `expected ; [punct ;]`。
  - line 640 构造: 语句之后混写局部声明 `char probe[4];`（C89 块首声明限制，声明/语句顺序判别不识别中段声明）。归类: **语言面（声明位置）**，非预算、非布局。

### 2.2 SRC_MAX → 112 KiB（预算算式）
堆 arena payload = `USER_HEAP_MAX(1 MiB) − sizeof(heap_hdr_t=8 B)` = **1,048,568 B**。八项工作集（i386：token_t 24 B、sym_t 76 B、stdef_t 1,952 B）:

| 工作集 | 算式 | 字节 |
|--------|------|------|
| OB_MAX 代码缓冲 | 131,072 | 131,072 |
| SRC_MAX 源缓冲 | 112 KiB | 114,688 |
| TOK_HEAP × sizeof(token_t) | 25,000 × 24 | 600,000 |
| DATA_MAX 数据缓冲 | 65,536 | 65,536 |
| SYM_MAX × sizeof(sym_t) | 1,024 × 76 | 77,824 |
| STRUCT_MAX × sizeof(stdef_t) | 16 × 1,952 | 31,232 |
| 2 × REL_MAX × sizeof(int) | 2 × 1,024 × 4 | 8,192 |
| 2 × CALLMAX × sizeof(int) | 2 × 1,024 × 4 | 8,192 |
| **合计** | | **1,036,736** |
| 余量 | 1,048,568 − 1,036,736 | **+11,832 B（11.6 KiB）** |

128 KiB 档（131,072）合计 1,053,120，超 payload 4,552 B，装不下；本轮取 112 KiB。
注意: cc.c 现 127,557 B，**仍 > 112 KiB**，源在 114,687 B 处被截断；要完整自举还需再扩源缓冲或压其它表（见 §7）。

### 2.3 T-2026-12-05-01 修法 A（抬栈）
- 改动: `paging.h` `USER_STACK_TOP` `0x2200000 → 0x2300000`；`USER_STACK_SZ` 128 KiB 不变；堆 `USER_HEAP_MAX 0x100000` 不变。
- 映射核对（脚本实算）:
  - 堆 VMA `[0x2100000, 0x2200000)`
  - 栈 VMA `[0x22e0000, 0x2300000)`
  - 守卫页 `0x22df000`；堆尾→栈底隔离带 **896 KiB**；栈顶 0x2300000 < `USER_ARENA_END 0x2400000`。
  - **overlap = False**（两段不重叠）。
- `task.c` 栈映射（3875/3890/3933/3944）全部走 `USER_STACK_TOP/USER_STACK_SZ` 宏，无硬编码旧栈址；`paging.c`、`atk_stack.c` 内为注释，不参与映射。

### 2.4 构建 + strict
- `sh build.sh iso` 成功；`kernel.bin` 1,799,920 B，`catos.iso` 12,566,528 B。
- `check_link_layout.py --strict` **RC=0**；0 个 `[link][RISK]`（仅既有 WARN）。
- ISO 载荷核对: `RESULT=MATCH`，payload sha256 `fac1aa20e5a71e4c18631b3fc3dd9503d08da92e0878f3d8715d733f4fde92ef`。

### 2.5 系统内 cc→cc2→cc3 固定点
- 驱动: `tests/cc_bootstrap_driver.py`（一次性 QEMU，收工 kill + 删 stage）。
- stage 1 `/bin/cc.ce /SRC/CC.C /BIN/CC2.CE`:
  - 打印 `heap: code 131072 src 114688 tok 25000 data 65536 sym 1024 st 16`、`source: /SRC/CC.C` 后被内核杀:
    **`[task 1 'cc' killed: page fault at eip=0x020038f6 cr2=0x02024000]`**。
  - stage 2 `/BIN/CC2.CE ...`: guest 报 `unknown command: /BIN/CC2.CE`（cc2 不存在）。
- 比对: CC2.CE / CC3.CE 均 MISSING；**固定点不成立（否）**。

#### 崩溃判因（三类分开）
- **语言面**: 宿主侧已定位下一解析卡点 line 640（中段局部声明）；与本次 guest #PF 不直接等同。
- **预算**: 源 127,557 B > SRC_MAX 114,688，被截断；token 24,850 接近 25,000 上限。截断/接近预算可能诱发后续越界，但本次 #PF 没有给出 token/表满的诊断信息。
- **布局**: e3 门（badptr/conc）在改后布局下 **GREEN**，说明通用 guest 执行、栈/堆 VMA 基本健康；暂不支持“布局改坏通用内核”这一判断。cr2=0x02024000（image/bss 段内）、eip=0x020038f6（image 段内），缺内核 #PF 寄存器/页表 trace，**无法仅凭 guest 屏幕文本定性**。疑似方向: cc 新增字符串槽/重定位或预处理器缓冲在 guest 堆/数据段越界写；需在 QEMU 内挂 #PF 处理打印 CR2 归属 VMA、出错指令反汇编，或宿主 gdb 等价物复现。
- 离通还差（按序）:
  1. 解 line 640 中段声明（语言面）；
  2. 源缓冲再扩（128 KiB 档需配套压 token/符号表，或抬堆布局）；
  3. 定位并修 guest stage1 #PF（需 trace）；
  4. 之后才谈得上 cc2==cc3 固定点。

## 3. conformance 套件
- 总数 **73 / PASS 46 / FAIL 27**（R4 基线 71/44/27；新增 072、073 均 PASS）。
- 057/058/060/065 仍 FAIL（浮点类型 / iso646 备选 token / alignas / noreturn，语言面缺口，未在本轮边界内）。
- `check_cc_std.sh` **9/9**（gcc `-std=c89 -pedantic` 无 error）。

## 4. 证据目录
`artifacts/cc-bootstrap/20261205-r5/`
- `LOG.md`（本文件）
- `evidence/self-probe.txt`（宿主探针: 114,687 B / 24,850 tokens / line 640）
- `evidence/verify-bootstrap.log`、`evidence/stage/bootstrap-screen.txt`
- `evidence/conformance-results.md`、`evidence/cc_std.txt`
- `evidence/gate/`（e3.log、vprobe.log、link.log、sha.txt 及分片日志）

## 5. 踩的坑
1. 根 `build.sh` 是 shim，会先 `cd kernel_v25`；直接调内部 `kernel_v25/build.sh` 会因相对路径找不到 `build/apps.list` / `extapp/build_ce.sh`。构建必须走根 `sh build.sh [kernel|iso]`。
2. 前台构建易被工具超时 143 杀掉；长构建/门禁放后台 + 轮询日志。
3. `/tmp` 跨命令被清；探针临时源放仓库 `build/tmp/`，不放 `/tmp`。

## 6. 门禁（14 门）
- 已跑 10/14，全部 GREEN；4/14 未排到（NOT RUN，不报假绿）:

| 门 | 裁决 | 要点 |
|----|------|------|
| e3 | GREEN | badptr PASS / conc PASS，steps=2 ok=2 fail=0 |
| vprobe | GREEN | steps=10 ok=10 fail=0（fr cat hw str strcpy wr fw pw） |
| pixel | GREEN | 6/6 checks passed, RESULT=PASS |
| drag | GREEN | SUMMARY 2/2 PASS（deny + drag） |
| dedup | GREEN | np=1 im=1 unknown=0 click_im=1, RESULT=PASS |
| kinds | GREEN | KINDS ok n=6 miss=0, RESULT=PASS |
| stack-stack | GREEN | STACK_BUTTON=GREEN |
| stack-region | GREEN | REGION_CLOSE=GREEN |
| stack-flip | GREEN | RAISE_FLIP=GREEN |
| link | GREEN | `check_link_layout.py --strict` RC=0，0 个 RISK |
| ce | NOT RUN | 本轮未排到 |
| stack-ztwo | NOT RUN | 本轮未排到 |
| stack-window | NOT RUN | 本轮未排到 |
| stack-menu | NOT RUN | 本轮未排到 |

- 首轮六组连跑被 VM 周期重启打断（region 后包装进程退出、无 SUMMARY）；按分片策略逐组重跑，region/flip 复跑均 GREEN。
- 摘要见 `evidence/gate-summary.txt`。

## 7. 剩余问题 / 下一刀建议
- B1 固定点仍未达；B5 未 PASS（语言面 / 300 例 / 头被 cc 摄入）。
- 下一刀优先: 补 line 640 中段声明解析 → 重跑宿主探针看下一卡点；同时起一次带 #PF trace 的 guest 复现，定位 stage1 0x020038f6 / cr2 0x02024000。
- 预算: 若要装下 128K+ 源，需在抬栈修法 A 已留出的布局空间上重算堆/源/token 组合；128 KiB 源单提装不下 1 MiB 堆。
