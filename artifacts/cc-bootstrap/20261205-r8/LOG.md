# R8 自举线第四刀 — 工作日志

- 时间：2026-12-05（时间盒 100 min，本刀接续 R7 `69bc6aa` 执行）
- Worktree：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap`
- 产物证据目录：`artifacts/cc-bootstrap/20261205-r8/`

## 四件事结果

### 1. #PF 变量坐实 — 完成
- 见 `evidence/pf/conclusion.md`、`nm.txt`、`regs.txt`、`tlb.txt`、`serial.log`。
- **变量**：`g_pp_static`（预处理展开后备字符缓冲，声明 8,192 B）。
- **越界**：写入下标 0x6ec0 = 28,352 B，越过 8,192 B 缓冲 **3,164 B（0xc5c）** 后踩首未映射页。
- **分类**：(b) 定长静态/后备缓冲越界写；后备过小 + 追加路径 cap 被写成无界 `0xFFFFFFFF`，
  非 bss/span 计量少算。
- **修法（cc.c）**：`pp_putc` 存储前硬检查；`pp_process` 加 `ocap` 形参；include 递归传
  `sizeof(hout)` 并加拷贝上界；主流程展开/换行传 `ocap`；顶层传 `g_pp_cap`。越界即 `err_set`
  退出，不静默写穿。

### 2. 修完复现 — #PF 已消失
- 重建 ISO，`cc_bootstrap_driver.py`（端口 4619，stage `r8/stage`）：
  串口/屏幕**不再出现** `page fault cr2=0x02024000`；stage1 干净 `exit(1)`。
- 复现仍未产出 cc2/cc3：stage1 依次卡在 token 池（已扩 28,000）→ `data section full`（DATA_MAX）。

### 3. 组合 C 落地 — 完成（fixed-point 未达，阻塞在 DATA_MAX）
- `USER_HEAP_MAX 0x100000→0x140000`（1.25 MiB）、`USER_STACK_TOP 0x2300000→0x2340000`、
  `SRC_MAX 112 KiB→128 KiB`；另将 token 池 25,000→28,000（实测峰值 27,551）。
- 九项预算合计 1,256,192 B / payload 1,305,568 B，slack 49,376 B；两段 VMA overlap=False
  （堆 `[0x2100000,0x2240000)`、栈 `[0x2320000,0x2340000)`，间隙 896 KiB）。见 `evidence/budget.md`。
- `sh build.sh iso` 成功；`check_link_layout.py --strict` **RC=0**（`evidence/strict.txt`）。
- cc2/cc3 均 **MISSING**，固定点 `cc2==cc3` 本轮**未验证**（阻塞：DATA_MAX 64 KiB 发射段到顶）。

### 4. 门禁 — 14/14 GREEN
- `gate_all.sh --no-build`，14 门全 GREEN，退出码 0；见 `evidence/gate/status.md`。
- R7 遗留 `intr.c` 异常帧转储增量（仅异常路径）随 14 门真跑通过，未致红，未回退。
- T-2026-12-05-01 判据：两段 VMA 打印（budget.md）+ 14/14 GREEN，满足。

## 套件 / 探针
- conformance：**76 用例 / 49 PASS / 27 FAIL**（与 R7 持平，无新增语言面缺口）。
- 探针：宿主 `cc_self_probe.sh` 停在 **`line 822: data section full`**（`evidence/self-probe.txt`）。
  （此前 R7 卡点 640 → R7 越过；token 闸 `source too complex` 已随扩容越过。）

## 改动文件（本刀自有路径）
- `kernel_v25/extapp/cc.c`：pp 边界硬检查、ocap 链路、SRC_MAX 128 KiB、TOK 28,000、预算注释。
- `kernel_v25/include/paging.h`：堆 1.25 MiB、栈顶抬升、布局注释。
- `tests/cc_conformance/results.md`：套件重跑结果（自有）。
- `artifacts/cc-bootstrap/20261205-r8/`：本刀证据。
- **未触碰**：`artifacts/gui-p3a/dmg-evidence.txt`（非本任务产出，未 add/commit）。

## 未完成 / 阻塞
- cc2/cc3 MISSING，`cc2==cc3` 固定点未验证；下一道容量闸是 `DATA_MAX`。
- `DATA_MAX` 用量/上限本轮按 R8 约束**未扩**；失败点未打印已填字节数，留 R9 补计量。

## 下一刀（R9）
1. 在 `data section full` 两处报错点补 `g_dlen` 实测用量计数（`cc.c` 1266 / 2079），
   取真实 DATA 峰值后再定扩容幅度；扩 DATA 必须同步重算九项堆预算（现 slack 49,376 B）。
2. DATA 闸过后继续推进 stage1 完整发射 → 产出 cc2，再 stage2 产 cc3，比 md5 固定点。
3. 复测 14 门与 strict；记录新卡点（候选：符号表 SYM_MAX / 结构体 STRUCT_MAX /  rel/call 池）。
