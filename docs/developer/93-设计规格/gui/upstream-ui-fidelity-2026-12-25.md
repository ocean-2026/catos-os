# Upstream 主题 UI 保真对照清单（2026-12-25）

## 0. 结论一句话

本轮把我们 `Upstream` 主题从「自造钢蓝/蓝渐变近似」改为按上游 `Nothing-Left2024/CatOS-Next`
经典档的**配色体系 + 凹凸边框 + 任务栏/开始菜单/时钟**忠实复刻；窗口几何与块树布局仍走
我们自己的实现。**未 merge / cherry-pick / 复制上游任何代码文件**，只借鉴其布局、尺寸比例、
色值与交互，全部经我们的块树 / 绘制层重新落地。

## 1. 上游来源（可核验）

| 项 | 值 |
|---|---|
| 仓库 | https://github.com/Nothing-Left2024/CatOS-Next |
| 取参考 commit | `c88222c8a168f169757159c236d18f77f532ce61`（2026-12-24 09:30:06 +0800，「ELF64 PIE 动态重定位 + glibc 启动 ABI」） |
| 本地克隆 | `/home/user/wt/_upstream_ref`（depth 1，只读研究用，未并入本仓库） |
| 关键源码 | `src/gfx.c`（调色板）、`src/cde.c`（窗口框架/标题钮/按钮/任务栏/开始菜单/时钟/壁纸/列表） |

> 上游仓库未提交任何截图文件（`find` 全仓无 png/bmp/jpg），故「上游参考」以源码常量为准；
> 派生示意 mock 见 `artifacts/review/v295-upstream/reference/upstream-spec-sheet.png`。

### 1.1 上游 32bpp 调色板（`src/gfx.c:317` `pal_rgb[16]`）

| idx | 名 | 色值 | 用途 |
|---|---|---|---|
| 0 | black | `#000000` | 文字/外框/线 |
| 1 | blue | `#1E3A8A` | 活动标题条、选中行、开始菜单右栏 |
| 2 | green | `#0B6E4F` | 旗徽/图标绿 |
| 3 | cyan | `#0E7490` | （本批未用） |
| 4 | red | `#B91C1C` | 旗徽/关闭钮 hover |
| 5 | magenta | `#7E22CE` | （本批未用） |
| 6 | brown | `#92400E` | （本批未用） |
| 7 | grey | `#9CA3AF` | 窗框/面板/任务栏/Idle 标题条/按钮面 |
| 8 | darkgrey | `#4B5563` | 3D 边框阴影/分隔线/次要文字 |
| 9 | lblue | `#60A5FA` | hover 项/空闲任务钮/标题钮 hover |
| 10 | lgreen | `#34D399` | （本批未用） |
| 11 | lcyan | `#67E8F9` | （本批未用） |
| 12 | lred | `#F87171` | （本批未用） |
| 13 | lmag | `#D8B4FE` | （本批未用） |
| 14 | yellow | `#FDE68A` | 旗徽黄 |
| 15 | white | `#FFFFFF` | 3D 边框高光/白纸/活动标题文字 |

### 1.2 上游几何常量（`src/cde.c:44-51`，逻辑 320×200、2x 缩放、4×6 逻辑字形）

| 常量 | 值 | 含义 |
|---|---|---|
| `TITLE_H` | 12 | 标题条高 |
| `MENU_H` | 10 | 菜单栏高 |
| `STATUS_H` | 10 | 状态栏高 |
| `TASKBAR_H` | 14 | 任务栏高 |
| `CAP_BTN` | 9 | 标题钮边长 |
| `LIST_ROW` | 12 | 列表行高 |
| `MENU_ITEM_H` | 10 | 菜单项高 |

## 2. 逐项差异清单

状态：**已修** = 本轮落地；**部分** = 方向对齐、残留子项见 §3；**未修** = 本轮未做，原因见 §3。

| # | 元素 | 上游是什么样（源码出处） | 我们改前什么样 | 差距 | 本轮处理 |
|---|---|---|---|---|---|
| 1 | 活动标题条 | 平涂 blue `#1E3A8A`，白字（`cde.c:888` `paint_win_frame`，32bpp 玻璃路径外的经典档；palette idx1） | 自造钢蓝渐变 `#496F9F→#3B6295` | 色相/明度/渐变均为近似 | **已修**：`title_a=title_b=#1E3A8A`，`title_fg=#FFFFFF`（tokens.c `tok_upstream`） |
| 2 | 非活动标题条 | grey `#9CA3AF` 底、黑字（`cde.c:960-963`） | 沿用既有焦点着色 | 无上游专用 idle 标题色 | **部分**：未单独加 idle 令牌，沿用引擎既有焦点/非焦点逻辑（见 §3.2） |
| 3 | 窗框 3D 边框 | 外 `#000000` 1px 矩形；凸起上/左 `#FFFFFF`，下/右 `#4B5563`（`cde.c:406` `box_rect`） | `bevel_hi=#FFFFFF`、`bevel_lo=#4B5563`，外黑框 | 已对齐 | **已修**（无改动，复核确认一致） |
| 4 | 标题钮 | 9×9 grey 面；hover 关闭=red `#B91C1C`、最大化/最小化=lblue `#60A5FA`；字形黑（关闭 hover 白）（`cde.c:701`） | 16×16 经典方块、灰面 3D 凸起、黑字形；无 hover 变色 | 尺寸按我们 2x 栅格放大；hover 变色缺失 | **部分**：面/凹凸/字形已对齐；hover 变色未做（§3.3） |
| 5 | 普通按钮 | idle grey、hover lblue、pressed blue；黑字（按压白字）；focus 内黑框（`cde.c:417` `paint_button`） | 上游风味走 bevel 面板；hover/选中为浅蓝 `#CFE7FA` | hover/选中色相偏浅 | **部分**：`hover_bg=#60A5FA`、`sel_bg=#1E3A8A/sel_fg=#FFFFFF`；pressed/focus 内框沿用既有 |
| 6 | 任务栏底 | grey `#9CA3AF`；顶一条 `#FFFFFF` 高光，次行 `#4B5563` 阴影线（`cde.c:1965` `paint_taskbar`） | 蓝渐变 `#476DA2→#304F7C`，高光 `#A9C1E2` | 整条配色为近似 | **已修**：`bar_a=bar_b=#9CA3AF`，`bar_hi=#FFFFFF` |
| 7 | 任务钮 | 非最小化 lblue `#60A5FA`、最小化 grey；活动凹陷；黑字（`cde.c:2010-2035`） | active `#5A93D5` / idle `#3F689E` 蓝系，白字 | 底色/字色均偏离 | **已修**：`task_active=#60A5FA`、`task_idle=#9CA3AF`；上游风味钮文字改黑（chrome.c `tb_style_btn`） |
| 8 | Start 钮 | 凸起 grey 钮（宽≥40、高 12），四色 3×3 旗（red/green/blue/yellow），黑字（`cde.c:1980-1995`） | 平蓝底、白字、自造四色旗 | 底色/字色/旗色偏离 | **已修**：grey 凸起 3D、黑字；旗徽改 palette `#B91C1C/#0B6E4F/#1E3A8A/#FDE68A` |
| 9 | 时钟 | 凹陷 grey 框 46×12，24h `HH:MM`（5 字符，无秒），黑字（`cde.c:4099` `cde_time_text`、`cde.c:2040`） | `HH:MM:SS` | 多显示秒 | **已修**：上游风味只显示 `HH:MM`；Original/Fresh 仍 `HH:MM:SS`（chrome.c `clock_refresh`，按 flavor 分支） |
| 10 | 开始菜单外框 | 投影 darkgrey；外框 grey 凸起（`cde.c:1741`） | 外框 `#E8EDF4` 浅灰蓝 | 外框偏亮偏蓝 | **已修**：外框取令牌 `bar`（`#9CA3AF`） |
| 11 | 开始菜单左右栏 | 左栏白纸、右栏 blue `#1E3A8A`；竖分隔线 darkgrey（`cde.c:1755-1760`） | 右栏 `#265786` 钢蓝 | 右栏色相偏浅偏灰 | **已修**：`menu_rail_bg=#1E3A8A`，白字；分隔线取令牌 `line`（`#4B5563`） |
| 12 | 菜单项 hover/选中 | hover lblue `#60A5FA`（`cde.c:1767-1775`） | 选中 `#CFE7FA` 深字 | 选中/hover 偏浅 | **已修**：`menu_sel_bg=#60A5FA/menu_sel_fg=#000000`；列表选中 `sel_bg=#1E3A8A/白字` |
| 13 | 开始菜单搜索框 | 白底 + darkgrey 边框 + 放大镜（`cde.c:1810-1820`） | 白底 darkgrey 边 | 已对齐 | **已修**（复核一致） |
| 14 | 开始菜单关机行 | 右栏 blue 上的深色条 + 白字/电源图标（`cde.c` 右栏底部） | `#3F6CA3` 蓝条 | 条色偏浅 | **已修**：关机行 `#16306B`（blue 加深一档） |
| 15 | 壁纸 | 32bpp 纵向渐变：顶 RGB(20,49,140)`#14318C` → 底 RGB(6,16,30)`#06101E`（`cde.c:506` `paint_desktop_bg`） | 顶 `#14318C`、底 `#08142B` | 底色偏亮偏蓝 | **已修**：`desk_bot=#06101E`，top 保持 `#14318C` |
| 16 | 列表纸面 | 白纸黑边；选中行 blue 白字；**终端黑纸灰字**（`cde.c:528` `paint_list`） | 白纸；选中浅蓝 | 终端纸面未对齐 | **部分**：选中蓝/白字已修；终端黑底未改（§3.1） |
| 17 | 侧边栏/工具栏/状态栏 | grey `#9CA3AF` 系面板（上游控件灰面） | `sidebar/toolbar/status/preview_bg=#9CA3AF` | 已对齐 | **已修**（复核一致） |

## 3. 未完成项 / 残留差距与原因

1. **终端纸面（未修）**：上游终端为黑底灰字（`cde.c:528` `term` 分支 `paper=black, ink=grey`），我们终端正文仍是白纸黑字。终端正文块底色由应用/既有纸面链路决定，本轮未触动共享 app 代码，避免波及 Original/Fresh；列为后续单独项。
2. **非活动标题条（部分）**：上游 idle 窗口 grey 底黑字；我们的焦点/非焦点标题着色沿用引擎既有路径，未为上游风味单独增加 idle 标题令牌。当前截图中所见窗口均为活动窗，影响有限。
3. **标题钮 hover 变色（未修）**：上游关闭钮 hover 变红、最大化/最小化 hover 变 lblue；我们的标题钮 hover 反馈沿用既有通用路径，未加上游专用 hover 色。
4. **几何尺寸未逐像素照搬（有意保留）**：上游逻辑分辨率 320×200、2x 缩放（标题 12 / 任务栏 14 / 钮 9 / 行高 12）；我们画布 1280×1024、UI 栅格与字密度不同，标题钮/条高/按钮尺寸按我们的块树栅格取值，不照搬上游逻辑 px。
5. **32bpp Aero 玻璃 / 圆角 / 投影（未修）**：上游 32bpp 路径有半透明窗框、圆角、顶部 sheen 与棋盘投影；我们上游风味 `flat_geom=1` 直角、无玻璃半透明，未复刻该视觉效果（属另一套渲染能力，不在本轮令牌/样式范围内）。
6. **菜单/状态栏细节**：上游菜单栏 grey 底 + darkgrey 底线；状态栏 grey。我们状态栏走 `status_bg` 令牌（已=grey），菜单栏细节沿用既有。

## 4. 改动文件（仅上游风味路径）

| 文件 | 改动 |
|---|---|
| `kernel_v25/src/gui/tokens.c` | `tok_upstream` 令牌取值对齐上游 palette；Original(`tok_dark/tok_light/tok_hc`) 与 Fresh(`tok_fresh`) 块未改 |
| `kernel_v25/src/gui/chrome.c` | 上游风味分支：任务钮字色、时钟 `HH:MM`、Start 钮灰面凸起/黑字、旗徽 palette 四色、开始菜单外框/分隔线/关机行色；`tb_style_btn` 对非上游风味早返回，不影响其他主题 |

未改：`titlebar.c`（经典方块钮本就令牌驱动）、`paint.c`、`layout.c`、任何 extapp/共享应用代码。

## 5. 证据与对照截图

目录：`artifacts/review/v295-upstream/`

- `before/`：改动前基线 iso（HEAD `2f966835`）截图
  - `upstream-desktop.png` / `upstream-menu.png` / `upstream-settings-p.png` / `upstream-notepad.png` / `upstream-files.png` / `upstream-term.png`
  - `classic-desktop.png` / `fresh-desktop.png`（回归基线）
- `after/`：本轮改动后新 iso 截图（同名）
- `reference/upstream-spec-sheet.png`：按上游源码常量生成的配色 + 几何 + 控件示意 mock（非上游实机截图）

### 5.1 回归核对

- Original（classic）/ Fresh 桌面 after 截图与 before 目视一致：深色桌面/深任务栏、薄荷壁纸图案/薄荷任务栏均未变；时钟仍 `HH:MM:SS`。
- 全部 after 串口日志扫描 `PANIC / TRIPLE / CRASH / GUARD-CLOBBER / BAD-BE / [exc] / triple fault`：**0 命中**。
- 既有自包含探针 `tests/skin_292_probe.py` 跑通 8 个场景（desktop/menu/settings/notepad/files/term × upstream + classic/fresh desktop），均 `bad=-`。
- 注：`tests/gui_probe.py` 依赖的 `gui_parse.py` 模块不在本工作树（属另一探针基建目录），本轮无法在本环境运行；GUI 冒烟以上述 skin 探针 8 场景为准。

## 6. 构建

- 命令：`cd kernel_v25 && sh build.sh iso`（退出码 0）
- 产物：`kernel_v25/catos.iso`（13,957,120 字节）
- 构建日志：`artifacts/after-build.log`；基线日志：`artifacts/baseline-build.log`
