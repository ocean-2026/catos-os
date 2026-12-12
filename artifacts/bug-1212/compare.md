# BUG 对照与取证（2026-12-12）

工作树：`/home/user/work/wt-shell-1212b`（分支 `feat/shell-1212b`，基线 main `61f5410`）。
对照/取证脚本：`artifacts/bug-1212/compare.py`（两版 ISO 对照）、`artifacts/bug-1212/zorder_drag_run.py`（本地 ISO z 序取证）。

## 1. 被测件（来自 `artifacts/delivery/`）

| 版本 | payload sha256 前缀 | 说明 |
|---|---|---|
| catos-v2.83.22.iso | `23f7302f…` | feat/integrate-1212 @ 956786d，p58 指针槽修复，**pre-J7**，14/14 |
| catos-v2.83.23.iso | `6d025144…` | feat/lock-1212 收口 HEAD，**J7 mutex+waitqueue 落地**，15/15 含 locktest |

## 2. .22 / .23 设置窗对照（BUG-B 前置）

第一轮用 `gui shot-settings` 单开：两版串口均无 PANIC/#PF/#GP/EIP/CR2；但第二次 `gui shot-settings` 未真正执行（首帧 GUI 阻塞 shell，每版仅 1 行 `SETTINGS:inst=`），"关窗→再开→崩溃"路径未走到。**该轮不能作为定性依据**，J7 回归 vs 既存缺陷两分支均未证实。

> 状态：BUG-B 复现通道仍未打通（QEMU monitor 无可用鼠标注入；`gui_inject_*` 内核注入已用于 BUG-A）。在拿到崩溃前串口原文（异常号/EIP/CR2/PANIC）前，不下根因结论、不改 BUG-B 代码。

## 3. BUG-A 层级（T-2026-12-12-06）——已修

### 3.1 复现与 z 序证据
探针 `gui zorder-drag`：先开任务管理器、再开记事本（记事本已注册、active、在上层），注入按下 TM 标题栏→拖 40px→松手。

**修前（`zorder-before.txt`，`frames-before/zorder-before.png`）：**
```
ZO: tag=before idx=1 id=7 kind=1 act=0 inst=0 x=80  y=60 w=576 h=352 raised=1   # TM 未登记
ZO: tag=before idx=2 id=19 kind=1 act=1 inst=1 x=140 y=64 w=520 h=328 raised=3   # 记事本在上
```
拖后 TM `raised=1` 不变、`inst=0`、未被抬升；帧里记事本压住 TM（TM 标题/状态栏只露边）。

**修后（`zorder-after.txt`，`zorder-after.png`）：**
```
ZO: tag=after idx=1 id=19 kind=1 act=0 inst=2 x=140 y=64 w=520 h=328 raised=3
ZO: tag=after idx=2 id=7 kind=1 act=1 inst=1 x=120 y=60 w=576 h=352 raised=4   # TM 抬到最前、active
```
拖后 TM `raised=4 > 记事本 raised=3`、`act=1`；帧里 TM 压在记事本上。

### 3.2 根因
- `taskmgr.c` 开窗未 `inst_register`，实例根无 inst_id。
- `input.c` on_press 仅当 `inst_id_of_root(win->id)!=0` 才走 `gui_focus_set`；注册表侧 `registry.c:246` 才 `gui_raise_to_front(root)`。TM 根因无 inst_id ⇒ 抬升分支跳过，点击/拖动不置前。

### 3.3 修法（选项 A：补登记，与记事本/终端同构）
- `gui_int.h` 增 `INST_KIND_TM=7`（不复用现有 kind 值）。
- `registry.c` kinds 表登记 `taskmgr`（tb_kind=0，键盘钩子 `tm_key`，滚轮 0）。
- `taskmgr.c` 开窗 `inst_register`、关窗 `inst_unregister`；导出 `gui_tm_key_fn`。
- `chrome.c` 动作码/实例类型双向映射补 `ACT_TASKMGR ↔ INST_KIND_TM`。
- 测试：`gui_kinds_probe.py` `WANT_N` 6→7（`miss=0`、`n==MAX-1` 判据不变）。

**废弃方案**：曾试选项 B（on_press 对未注册窗统一 `gui_focus_raise`），会把 drag 探针的合成未注册块也抬升，破坏 drag 门禁子树/损伤面积断言；已废弃，改为按 kind 精确登记。

### 3.4 提交
- `ebb85c8` fix(gui): 任务管理器入注册表以修复点击/拖动不置前（T-2026-12-12-06）
- `f5d9d31` probe(gui): 只读 z 序转储与 TM 拖拽取证探针
- `0a86373` test(kinds): kind 计数期望 6→7

### 3.5 kinds 门禁断言数值改动说明（上报口径）
`0a86373` 动了 kinds 门的数值判据，**属合法的 schema 同步，不是迁就红灯**：
- 语义判据两条不变：`miss=0`（每个合法 kind 都在 `k_inst_kinds[]` 登记）、`n == INST_KIND_MAX - 1`（表项数与 kind 空间一致）。
- 变的只是硬编码常量：新增 `INST_KIND_TM=7` 后 `INST_KIND_MAX` 由 7 变 8，`MAX-1` 由 6 变 7，探针期望 `WANT_N` 必须随之 6→7，否则会把合法新 kind 误判为多出一项。
- 判据行改动前后：
  - 改动前（旧 build，6 kind）：`KINDS ok n=6 miss=0 (want n=6)`
  - 改动后（本 build，7 kind）：`KINDS ok n=7 miss=0 (want n=7)`
- `miss` 仍必须为 0；若漏填新 kind 表项，门禁照样红（designated initializer 漏项编译不报错，由本门兜底）。

## 4. BUG-B 设置崩溃（T-2026-12-12-07）——未复现，未修

三个怀疑面（按序排除，待崩溃串口）：
1. **surface 分配失败回退**：`render_surf.c` 表面池 `SURF_MAX=12` / `SURF_BUDGET_BYTES=1.8MB`；`surf_acquire()` 失败计数 `c_alloc_fail` 并降级 legacy 直画；`RENDER:` 行带 `alloc_ok/alloc_fail/surf_win/deg_win/occl_win`。
2. **全屏重绘 clip 被写成整屏**：核对 `paint_clip_push_rect` 入参与成对 pop（`paint.c`）、`compose.c` damage 与 clip 交集；背景缓存 `bgcache` 恢复是否越出窗口帧。
3. **J7 等待点持锁**：J7 原语目前只挂键盘等待（`task.c:822`）与管道满睡眠（`task.c:1502/1511`），未见直接挂渲染路径；若串口显示崩溃在渲染期，降权此项，重点查 ①②。

### 4.1 本轮复现尝试与卡点（诚实记录）
- 已在内核侧加只读探针 `gui repro-settings [rounds]`（`chrome.c`）：open→等两帧→close→reopen 循环，每步打 `RPS:open/close/reopen k=…`、`RENDER:` 计数、`gui zorder` 摘要；崩溃时打异常号/EIP/CR2/CR3/栈顶。不改排序与窗口逻辑，属临时调试命令，收口后保留只读或删除由后续决定。
- **卡点**：该探针只在本地重建内核内；交付的 `.22`/`.23` ISO 为预编译载荷，不含此命令，无法在其上跑。本地两次前台跑探针，命令未送达 shell——串口停在 `IB:desktop-up` + `GUI:frame n=…`，无 RPS/RENDER/ZO 行。同一份构建上 `kinds`/`locktest` 门禁经 `force_text` 路径 GREEN，证明控制台通路可用，差异在驱动时序竞态（桌面自动起 GUI 占住帧缓冲，`text` 后端切换未生效），非内核缺陷。
- **尚未覆盖的操作序列**（3 轮 open/close/reopen，未真正执行到）；**还缺的条件**：用户复现时的分辨率（1024×768 / 1280×1024）、窗口叠加顺序、点开始菜单/设置的实际坐标，以及是否伴随其他窗口（记事本/终端/任务管理器）同时存在。
- 若后续把命令送达：先跑 3 轮，不崩则加到 10 轮；仍不崩即定性"在本构建+本脚本序列下未复现"，并按上表 ①②③ 顺序核 surface/clip/锁等待栈。

### 4.2 编译期自测入口（绕开 shell 竞态）实测结果（HEAD = .23 线）
- 新增宏保护自测段 `#ifdef SETTINGS_REPRO`（默认不编译，正式构建不纳入）：桌面 autostart 后，idle 帧里 `rps_frame_tick` 自动驱动 设置窗 开→等 3 帧→关→等 3 帧→再开，循环 `SETTINGS_REPRO_ROUNDS` 轮；每步打 `RPS:r=… step=… z=… render=surf/deg/af` + `RENDER:` 行；异常分发补打 `cr3=`。构建开关 `REPRO=1 REPRO_ROUNDS=n GUI_AUTOSTART=1 GFX_MODE=1280x1024`。
- **HEAD 10 轮结果（`serial-23.txt`）**：`RPS:done rounds=10`，**无崩溃**——串口无 `[intr] exc`/`PANIC`/`#PF`/`#GP`/`#UD`，无 eip/cr2/cr3 异常行。
- **关键计数（1280×1024，每步一致）**：`alloc_ok=0`、`surf_win=0`、`deg_win=1`，`alloc_fail` 累计爬到 159。即设置窗每帧都走 legacy 降级直画，surface 分配在该分辨率下 100% 失败（怀疑面 ① 已命中现象：1280×1024 单窗帧缓冲 ≈3.93MB 超 1.8MB 表面预算），但**未触发崩溃**。
- **未完成**：基线 `.22`（d7e30ec 预-J7）同款宏构建未跑成（预算耗尽，临时 worktree 已拆除，未污染 `feat/shell-1212b`）；`.22` 矩阵格仍待补。
- **仍缺用户条件**：复现分辨率、窗口叠加顺序、开始菜单/设置点击坐标、是否先开过别的窗。本脚本序列（纯设置窗独开/关/重开）未崩，不能排除"多窗叠加 + 特定坐标"路径。

### 4.3 H4 实测（2026-12-12 晚，1280×1024，真实序列：先开记事本 → 开始菜单点设置，3 轮开关）

**降级 clip 改动（只动降级路径，surface 路径未改）**：`compose.c` legacy 二遍在 damage 口之上再交窗口根矩形（`paint_clip_push_window/pop_window`，`paint.c` 新增裁剪栈），避免子块越出本窗溢到邻窗；`paint_begin_frame` 复位裁剪栈。

**三版对照（RPS 3 轮 × open/close/reopen，串口无 PANIC/#PF/#GP/#UD/EIP/CR2/CR3）**：

| 版本 | alloc_ok | alloc_fail（首→末） | surf_win | deg_win | 崩溃 | 备注 |
|------|---------|----------------------|----------|---------|------|------|
| `.22` d7e30ec（预-J7，旧 1.8MB 池） | 0 | 34→67 | 0 | 1 | 无 | 整屏面 3.93MiB 被旧池 budget 拒绝，全降级直画 |
| `.23`/HEAD 修前（旧 1.8MB 池） | 0 | 34→71 | 0 | 1 | 无 | 同上，10 轮累计 alloc_fail 159 |
| HEAD 修后（8MB 池 + 单面 4MB 上限 + 窗口 clip） | 1 | 0 | 1 | 0 | 无 | 整屏根面 3.93MiB 入池（3.93/8.00MB），无越界 |

**定性（是否 J7 引入）**：surface 分配失败在预-J7 的 `.22` 上**同样 100% 复现**（alloc_ok=0、全降级、alloc_fail 累计 67），与 J7 收口无关——**不是 J7 引入**，是既存的 1.8MB 表面预算装不下整屏离屏面（3.93MiB）的预算缺陷。J7 原语等待点未挂渲染路径，怀疑面 ③ 维持降权。

**仍未拿到**：用户口径的崩溃串口原文（异常号/EIP/CR2/PANIC）；本脚本序列（记事本 + 菜单进设置，3 轮）三版均未崩，不能排除"多窗叠加 + 特定坐标"路径。

**证据**：`artifacts/install-1212/serial/serial-h4-real.log`（HEAD 真实序列）、`serial/serial-22.txt`（.22 基线）、`frames/h4-settings.png`；测量脚本 `artifacts/install-1212/h4_measure.py`、`h4_measure22.py`。

## 5. 本轮 NOT DONE（明确标注）

- BUG-B 崩溃串口原文（异常号/EIP/CR2/PANIC）：**NOT DONE**（未复现）。
- BUG-B 修复 commit：**NOT DONE**。
- 全量 15 门收口：**未 finalize，不算过**。已 GREEN：link / drag / kinds / dedup / stack-stack / stack-region / stack-flip / stack-ztwo / stack-window / stack-menu / locktest（11，locktest 四条 LK PASS）；INCOMPLETE：pixel（dark 组 PASS，dots 组被工具 5 分钟上限 143 中断，余组未跑）；未跑完：ce / e3（e3 被 143 中断）/ vprobe。缺 `build.log` 与 `SUMMARY.txt`，尚无 `logs verified=15/15` 与 `RESULT=GREEN` 尾行。
- 菜单 Win10 改版（左栏/字母分组/滚动列表）：**NOT DONE**，冻结中；半成品两笔已 revert（`7386d6d`/`ff2dce9`），树回到 Part1 清理后状态。
