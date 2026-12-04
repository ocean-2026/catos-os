# T-2026-12-04-10 关闭按钮重设计 — 证据

日期：2026-12-04　工作树：`catos-gui-chrome`（分支 `fix/gui-chrome-1204`，基线 `9c43ea8`）
探针：`tests/gui_batch_1204.py close <idle|hover|pressed>`（端口 4732，`-vga vmware`，1024×768 VBE24）
内核探针：`gui batch-close <state>`（`kernel_v25/src/gui/chrome.c`）

## 现状（修复前基线，`close_base` / `zoom-close-base.png`）

- 标题栏钮组是一行 `BLK_ROW`，声明 `bg=NO_FILL_COLOR`，但容器铺底条件把
  `NO_FILL_COLOR` 当成可填充色，在蓝标题条上再铺一块近白方块（即报障的纯色方块）。
- 关闭钮只有 ASCII 小写 `x` 字形，无 hover/pressed 反馈态。

## 修复

1. **NO_FILL 按透明处理**（`paint.c`）：新增 `declared_bg()`，`BLK_TEXT` /
   `BLK_ROW/COLUMN/STACK/FREE/ROOT` / `BLK_POPOVER` 铺底条件把 `NO_FILL_COLOR`
   算作未声明底色，不再铺近白方块。
2. **清晰 × 字形**（`titlebar.c`）：关闭钮改用内置关闭图标（icon 7，X 对角叉），
   不再用 ASCII `x`；最小化 / 全屏钮保持原字形。
3. **hover / pressed 软底**（`paint.c` `BLK_BUTTON` 分支）：`NO_FILL` 按钮在
   hover / pressed 时走 `body_fill` 同一套圆角 / 裁剪口径补软底——hover 取
   `panel`，pressed 取更深的 `bg`；半径由既有角解析给出，不在按钮处硬编码。

## 既有关闭探针复核（W3，`gui tbar`）

修复前后同一断言：`bg=FFFFFE`（NO_FILL_COLOR）、`noborder=1`、`nofill=1`，改后仍绿。

## 三态实测（1024×768，内部角点像素 `px`）

| 状态 | 背景采样 | 令牌 | 截图 |
|---|---|---|---|
| idle | `4C8DFF`（标题条蓝透出，无底） | — | `close_idle.png` / `zoom-close-idle.png` |
| hover | `2A2A34` | panel | `close_hover.png` / `zoom-close-hover.png` |
| pressed | `1E1E26` | bg（更深） | `close_pressed.png` / `zoom-close-pressed.png` |

按钮几何：`rect 634,72,18,16`，高跟随标题栏 `bar_h`，组内边距 `gap=2`，
`icon=7 nofill=1 noborder=1`。

## 已知边界（不硬凑）

- 圆角：软底复用 `body_fill` 既有角解析口径。当前默认 **App custom** 主题
  （`gui_style_calm=0`）下整窗/控件本就走直角路径，故三态软底在本主题呈直角；
  切到 Calm 主题后随 `body_fill` 的 calm 圆角蒙版一起收口，未在按钮处另写半径。
- 未改 ABI、未改版本号（仍 2.83）；改动局部化在 `titlebar.c` / `paint.c` /
  `chrome.c` 探针。
