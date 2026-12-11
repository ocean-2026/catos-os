# T-2026-12-04-11 复验结论：开始菜单外部点击关闭 —— **PASS**

复验日期：2026-12-12 ｜ 分支：`feat/integrate-1212`（ui-shell-1211 重写了菜单打开/关闭/固定项与任务栏，为本轮高风险点）
原修复：commit `aa4d4a2`（桌面/任务栏/其它窗口三目标外部点击均关闭，点菜单内部不误关）。

## 复现步骤
- 探针 `gui batch-menu`：① 开菜单后点桌面空白；② 点任务栏；③ 点其它窗口（记事本）；④ 点菜单内部项。每步读菜单块 `visible` / 命中结果。

## 合并后实测（串口 `bootA-full.serial.log`）
```
BATCH:menu desktop=1 taskbar=1 window=1 inside_kept=1 result=1
```
- 点桌面 → 菜单关闭 `desktop=1`；点任务栏 → 关闭 `taskbar=1`；点其它窗口 → 关闭 `window=1`。
- 点菜单内部 → 不误关 `inside_kept=1`；综合 **result=1**。

## 判据对照
| 判据 | 本轮实测 | 结论 |
| --- | --- | --- |
| 点桌面空白关闭 | desktop=1 | ✅ |
| 点任务栏关闭 | taskbar=1 | ✅ |
| 点其它窗口关闭 | window=1 | ✅ |
| 点菜单内部不误关 | inside_kept=1 | ✅ |

## 代码路径复核
`input.c` 外部点击兜底在 `!b` 空命中分支之前执行：`if (gui_menu_is_open() && (!b || b->layer < LAYER_OVERLAY)) gui_menu_close();`，合并后留存；ui-shell-1211 的菜单重写未破坏该兜底。
