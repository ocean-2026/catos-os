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

## 4. BUG-B 设置崩溃（T-2026-12-12-07）——未复现，未修

三个怀疑面（按序排除，待崩溃串口）：
1. **surface 分配失败回退**：`render_surf.c` 表面池 `SURF_MAX=12` / `SURF_BUDGET_BYTES=1.8MB`；`surf_acquire()` 失败计数 `c_alloc_fail` 并降级 legacy 直画；`RENDER:` 行带 `alloc_ok/alloc_fail/surf_win/deg_win/occl_win`。
2. **全屏重绘 clip 被写成整屏**：核对 `paint_clip_push_rect` 入参与成对 pop（`paint.c`）、`compose.c` damage 与 clip 交集；背景缓存 `bgcache` 恢复是否越出窗口帧。
3. **J7 等待点持锁**：J7 原语目前只挂键盘等待（`task.c:822`）与管道满睡眠（`task.c:1502/1511`），未见直接挂渲染路径；若串口显示崩溃在渲染期，降权此项，重点查 ①②。

## 5. 本轮 NOT DONE（明确标注）

- BUG-B 崩溃串口原文（异常号/EIP/CR2/PANIC）：**NOT DONE**（未复现）。
- BUG-B 修复 commit：**NOT DONE**。
- 全量 15 门收口：**进行中**；已绿：link / drag / kinds / dedup / stack-flip / stack-ztwo / stack-window；pixel 与其余 stack 组、ce/e3/vprobe/locktest 待复跑。
- 菜单 Win10 改版（左栏/字母分组/滚动列表）：**NOT DONE**，冻结中；半成品两笔已 revert（`7386d6d`/`ff2dce9`），树回到 Part1 清理后状态。
