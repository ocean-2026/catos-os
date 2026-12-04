# T-2026-12-04-11 开始菜单外部点击关闭 — 证据

日期：2026-12-04　工作树：`catos-gui-chrome`（分支 `fix/gui-chrome-1204`，基线 `9c43ea8`）
探针：`tests/gui_batch_1204.py menu`（端口 4732，`-vga vmware -cpu qemu32 -smp 1`）
内核探针：`gui batch-menu`（`kernel_v25/src/gui/chrome.c`）

## 根因

`kernel_v25/src/gui/input.c` `on_press()` 原先先做 `if (!b) return;` 早退，
菜单模态关闭判断在其后。`gui_modal_inert()` 把菜单下层（桌面/任务栏/其它窗口）
全部置 inert，`hit_test()` 命中为空（`b=0`），于是这次点击在早退处被吞掉，
模态关闭判断永远走不到——点桌面空白、任务栏、其它窗口都关不掉菜单。

## 修复

把菜单模态判断挪到 `!b` 早退之前：

```c
block *b = hit_test(x, y);
if (gui_menu_is_open() && (!b || b->layer < LAYER_OVERLAY)) {
    gui_menu_close();
    return;
}
if (!b) return;
```

`!b` 覆盖桌面空白 / 任务栏 / 下层窗口（inert 后命中为空）；`b->layer < LAYER_OVERLAY`
兜底未被 inert 的下层 chrome/work 块。点菜单内部（`LAYER_OVERLAY`）不进入该分支，
不会被外部关闭路径误关。

## 实测（1024×768，注入 press/release 走真实 `on_press/on_release`）

串口 `BATCH:menu` 打点：

| 目标 | 期望 | 实测 |
|---|---|---|
| A 桌面空白（右上 964,100） | 关闭 | `desktop=1` |
| B 任务栏中段（512,752） | 关闭 | `taskbar=1` |
| C 其它窗口（记事本主体中心） | 关闭 | `window=1` |
| D 菜单内部按下（不松开） | 保持打开 | `inside_kept=1` |

汇总：`result=1`（四项全过）。

串口原文：见 `batch-menu.serial.log` 中 `BATCH:menu desktop=1 taskbar=1 window=1 inside_kept=1 result=1`。

## 边界

- 未改 ABI、未改版本号（仍 2.83）。
- 改动局部化在 `input.c` 一处判断顺序 + `chrome.c` 取证探针；与并行 input/resize 工作树
  不共享新增符号。
- 未跑全量 14 门；合并后由主代理统一跑。
