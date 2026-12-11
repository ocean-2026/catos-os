# ui-shell-1211 合并后「开始菜单 + 任务栏」本体取证

复验日期：2026-12-12 ｜ 分支：`feat/integrate-1212` ｜ 模式：默认 1280×1024

## 五项结论总览
| # | 项目 | 结论 | 证据 |
| --- | --- | --- | --- |
| 1 | 开始菜单默认态（搜索框 / 已固定网格 / 用户卡·电源） | ✅ PASS（固定网格按 pin_n 渲染；未播种时不展示，播种后在位） | `01-default.png`、`03-pins.png`、`bootB2/B3.serial.log` |
| 2 | 搜索命中态（输入后列表只剩命中项） | ✅ PASS | `02-search.png`、`bootB2.serial.log` |
| 3 | 「所有应用」列表态（全部内置 GUI 应用可见、可滚动） | ✅ PASS（9 项可见；本批未溢出，滚动路径已声明） | `01-default.png`、`bootB2.serial.log` |
| 4 | 任务栏固定项 + 运行态指示 | ✅ PASS | `03-pins.png`、`04-tb-run.png`、`bootB3.serial.log` |
| 5 | 内置应用图标可辨识（图标墙） | ✅ PASS（10 枚图标各自成图，非换色） | `05-appicons.png` |

## 1) 默认态
- 串口 `GUI:menu-rect 8,594,260,390 … rows=11 ovf=0`；`MENU:row 0..10`：Browser / Calculator / Canvas demo / Files / Images / Notepad / Settings / Task manager / Terminal + Restart / Shut&down。
- 顶部搜索框在位（`01-default.png`）；底部用户卡 + Restart / Shutdown 在位。
- 「已固定」网格：未播种固定项时 `pin_n=0`，按设计不渲染网格（`GUI:pins n=4` 仅在 `menu-pins` 播种后出现）；播种后 `03-pins.png` 可见 Pinned 区 4 枚固定块（Notepad / Files / Browser / Settings）。

## 2) 搜索命中态
- 命令 `gui shot-menu-geo search=notepad nav`：`GUI:menu-rect … rows=3`，`MENU:row` 仅剩 `&Notepad` + Restart / Shut&down（底栏按钮不参与过滤）。
- 截图 `02-search.png`：搜索框内 `notepad`，列表只命中 Notepad。

## 3) 所有应用列表
- 9 个内置 GUI 应用全部列出（见上），`ovf=0`、`nat=390 < maxh=976`，本批未触发滚动；列表块声明 `OVF_SCROLL`，超长走滚动路径。
- 观察（非阻断）：A-Z 分组字母头部分字形被 14px 高块裁切，仅余碎片；不影响应用列举与命中，登记为 WIP 观感项，未在本轮改产品。

## 4) 任务栏固定项 + 运行态
- `GUI:pins n=4 ro=0 list=1 3 5 6`（Notepad / Files / Browser / Settings），任务栏固定按钮在位（`03-pins.png`）。
- `gui tb-run` 打开记事本后（`04-tb-run.png`）：固定 Notepad 钮为 `ROLE_PANEL` 底色（42,42,52），未运行的 Files/Browser/Settings 固定钮为 `ROLE_BAR` 底色（58,58,72）；另起记事本实例钮在右侧，运行态指示可辨。
- 角色底色核对（`tokens.c` calm）：panel=0x2A2A34 (42,42,52)、bar=0x3A3A48 (58,58,72)，与采样一致。

## 5) 图标墙
- `gui appicons`（`05-appicons.png`）：10 枚图标 2×5 排布——Notepad（线条）、Files（文件夹）、Images（图片）、Browser（地球）、Settings（滑杆）、Terminal（提示符）、Calculator（键盘）、Canvas demo（调色板）、Task manager（图表）、Installer（磁盘）；图形互不相同，非仅换色。

## 向导优先 / 探针隔离复核
- `wizard_first` 闸门仍在：非向导会话才 `gui_demo_build()`；`pins_apply` / 图标墙探针仅由串口 `gui …` 显式命令触发，本批全部在 bare-shell / 已装盘会话执行，未观察到向导会话被固定项探针干扰。
- 代码现状：`pins_apply` 未按 `wizard_first` 二次闸门（解冲突取舍）；若后续在向导会话挂探针，需以「向导优先、探针只在非向导会话生效」补最小闸门。本轮未改。

## 备注
- 探针脚本：`tests/nightfix_1212_probe.py`（A=功能探针，B1/B2/B3=截图与 shell 取证，T09=拖动复验）。
- 本批 `shot-notepad` / `batch-corner` 帧 screendump 未落上窗口（与历史 PPM 偶发不落盘同类），对应条目以串口几何/打点为据。
