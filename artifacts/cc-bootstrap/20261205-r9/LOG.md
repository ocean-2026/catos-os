# R9 自举线第五刀 — 工作日志

- 时间：2026-12-05 13:5x → 14:15（时间盒 100 min；接续 R8 `d2a164d`）
- Worktree：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap`
- 证据目录：`artifacts/cc-bootstrap/20261205-r9/`

## 四步结果

### 1. DATA_MAX 用量测准 — 完成
- 读码：`g_data`/`g_dlen`/`g_data_cap`（cc.c 837–839），分配点 2932，堆优先 + 8,192 B
  静态后备（与 g_pp_static 同型回退）；四处/六处上界检查 1266/2079/2585/2649/2672/2709。
- 符号级：`nm -n build/cc.exe`（`evidence/nm.txt`）对齐 `g_dlen 0x2012a60`、`g_data 0x2012a64`、
  `g_data_static 0x2012a80`、`g_data_cap 0x200e974`。
- 逐级 bracketing（宿主打点）：65,536 → 60,755 B 满；81,920 → 80,286 B @946 满；
  98,304 → 85,973 B 数据段通过；**落地 131,072（128 KiB）**。
- 结论：实测下界 **85,973 B**；旧 64 KiB 缺口（line 822 剩余 4,781 B 即满）；新值 128 KiB，
  2 的幂/页对齐，留 ~45 KiB 头空间。完整最终峰值不可达（解析先撞语言面缺口）。

### 2. 扩容 + 九项预算 / span — 完成
- 九项合计 **1,321,728 B**；`USER_HEAP_MAX 0x150000`（1.3125 MiB），payload 1,371,104 B，
  **slack 49,376 B（≥16 KiB）**；未压其他池。明细见 `evidence/budget.md`。
- `USER_STACK_TOP 0x2350000`，栈 VMA `[0x2330000,0x2350000)`，堆 VMA `[0x2100000,0x2250000)`，
  间隙 896 KiB，**overlap=False**，栈顶 < `USER_ARENA_END 0x2400000`。
- span 自洽：`g_data` 走运行时堆，静态后备尺寸未变；CE 头 `span=0x24000`，BSS 尾
  `0x2023548` < span 上界 `0x2024000`。
- TOK_HEAP 28,000 仍够：实测 27,517（宿主）/27,551（客人），扩 DATA 不影响 token 池。

### 3. 单次构建 + strict + 14 门 — 完成
- 仅一次 `sh build.sh iso`；门禁 `--no-build` 复用。跑前 `pgrep` 无他人 QEMU。
- `check_link_layout.py --strict` **RC=0**（`evidence/strict.txt`）。
- **14/14 GREEN**，gate_all 退出码 0（`evidence/gate/status.md`）。

### 4. cc→cc2→cc3 — 未成立（卡点：语言面 `/` 解析）
- driver 端口 4620，stage `r9/stage`：stage1 数据段通过（85,973/131,072 B），
  卡在 `cc: line 1912: expression expected [token: punct /]`；CC2.CE / CC3.CE 均 MISSING。
- **cc2==cc3 不成立**（产物缺失，无 md5 可比）。
- 下一卡点详见 `evidence/blocker.md`：归类语言面/表达式解析；非 DATA/token/sym/布局。

## 套件 / 探针
- conformance：**76 / 49 / 27**（与 R8 持平）。
- 探针停在 **line 1912 `expression expected [token: punct /]`**（`evidence/self-probe.txt`）。

## 改动文件（本刀自有路径）
- `kernel_v25/extapp/cc.c`：DATA_MAX 131,072；九项预算注释；报错路径补 data 用量打点（仅诊断，不改正常路径）。
- `kernel_v25/include/paging.h`：heap 0x150000、栈顶 0x2350000、布局注释。
- `tests/cc_conformance/results.md`：套件重跑结果（自有）。
- `artifacts/cc-bootstrap/20261205-r9/`：本刀证据。
- **未触碰**：`artifacts/gui-p3a/dmg-evidence.txt`（他人产出，未 add/commit）。

## 下一刀（R10）
1. 先给 token dump 加 `sp` 非空守卫（R9 临时探针因 sp NULL 宿主段错误，已回退），
   定位 `/` 究竟是含斜杠字面量/注释被切开，还是某解析入口漏递归 `gen_binary`。
2. 修该表达式解析缺口后重跑 stage1 → 产 cc2 → stage2 产 cc3，比 md5 固定点。
3. 复测 14 门 + strict；下一候选容量闸：SYM_MAX(1024) / STRUCT_MAX(16) / rel-call 池。

## 备注
- 临时 token 拼写探针已回退，最终 diff 不含调试分支；仅保留报错路径 data 用量打点。
