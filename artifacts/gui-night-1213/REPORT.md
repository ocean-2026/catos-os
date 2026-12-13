# GUI 观感与布局线 —— 跨夜报告（2026-12-13 21:35 → 2026-12-14 12:00）

- 工作树：`/home/user/work/gui-night-1213`，分支 `gui-night-1213`，基线 `feat/integrate-1212` HEAD `5573f900`。
- 硬口径：圆角合并未动（组件各保四角 + 子元素内/外边距防穿模）；未 push、未同步 `D:\CatOs`（禁推窗口 22:00–06:00）。
- 取证方式：串口打点 + 帧截图；回归组按「改到谁跑谁」选取。

## 总览

| 条目 | 主题 | 状态 | 代码改动 | 证据 |
|---|---|---|---|---|
| T-2026-12-12-02 | A–Z 分组字母头 14px 裁切 | 待取证 | `chrome.c` 三处节标题行高 14→16 + 字母头逐块打点探针 | `t02-menu-headers/` |
| T-2026-12-06-03 | images 视口声明式 grow | 待取证 | 复核：现树已是 column 内 `grow=1` + `min_h=120` + 状态行 `ANC_B`，未发现手算 abs 残留 | `t03-images/` |
| T-2026-12-06-04 | browser content 逐页声明 | 部分闭合 | v0 视口 `grow=1`/STRETCH 已在；v2 休眠窗补 `grow=1`/STRETCH；页内百分比按 `BR_VP_*` 常量算的半项仍留尾 | `t04-browser/` |
| T-2026-12-06-05 | settings 双层嵌套 stretch | 待取证 | 复核：body row `grow=1`+STRETCH，侧栏/视口交叉轴 STRETCH，视口 `grow=1` 吃横向余量 | `t05-settings/` |

> 状态口径：`待取证` = 代码已落/已复核，门禁与帧截图尚未跑完；`部分闭合` = 主判据已落地，明确登记留尾项；`闭合` = 判据 + 回归双绿。

## 1. T-2026-12-12-02 —— 字母头裁切

### 根因
8×16 固定字高（`textlayout.c` SLOT[0].h=16），而开始菜单三处节标题规格把行高写死 14px
（`chrome.c` `gui_menu_open`：Pinned / All apps / A–Z 字母头）。`layout.c` 叶子度量：
`req_h>0 ? req_h : 字高`，14px 块把 16px 字形下沿裁成碎片。证据原文：
`artifacts/nightfix-1212/shell-merge/evidence.md` §3。

首轮取证又抓到一个相邻缺陷：字母头 `b_text(..., g)` 传的是栈上两字节字符缓冲，
而 `b_text` 只存指针不拷贝（`decl.c:185`），循环出作用域后指针悬空，渲染回退成 `?`。
（串口打点 label 为空、帧上字母头全是 `?`，均由此来。）

### 改动
- `chrome.c`：三处节标题 `spec_panel(..., 0, 14, 0)` → `0, 16, 0`（字高 16）。
- 字母头改用持久串槽 `menu_grp_hdr[26][2]`（文件作用域静态），消除悬空指针。
- 新增只读探针 `menu_report_headers()`：遍历全部应用列直接子文本块，逐块打
  `GUI:menuhdr label=.. x=.. y=.. w=.. h=..`，末行 `GUI:menuhdr count=N`；
  命令词 `gui menu-headers`（复用 `shot_menu` 开菜单路径）。
- 未改滚动/命中逻辑：应用行仍是 `OVF_SCROLL` 列内 24px 行，搜索命中过滤路径不变。

### 判据
- 机读：每个字母头块 `h==16`（探针断言，非"大致能看"）。
- 人眼：全列表截图 + 右侧列 2× 放大帧，字母头完整可读。
- 不回归：列表可滚动、搜索命中仍按标签过滤。

### 证据路径
- 脚本：`t02-menu-headers/probe_menu_headers.py`
- 串口：`t02-menu-headers/serial-menu-headers.log`
- 帧：`t02-menu-headers/menu-full.png`、`t02-menu-headers/menu-headers-zoom.png`

### 结论
**闭合（专属探针 + 帧取证）**。
- 串口：7 个分组字母头逐块 `h=16`，`RESULT=PASS: all header blocks h=16`
  （`serial-menu-headers.log`：B/C/F/I/N/S/T，x=82，行高 16，行距 40）。
- 帧：`menu-full.png` 全列表 + `menu-headers-zoom.png` 2× 放大，字母头字形完整、下沿不被裁。
- 说明：内置应用只落 7 个字母分组（B/C/F/I/N/S/T）；分组机制对 A–Z 全量生效，帧上出现的头全部完整可读。
- 滚动/命中：未改 `OVF_SCROLL` 列与 `menu_match` 过滤路径，仅改行高与字母串槽。
- 旁注：既有 `menu` 像素组（`MENU_CHECKS`，旧骨架矩形 8,400,180,96）在新两栏布局下红灯，
  属旧断言几何过时，非本线 diff 引入；见 §5 回归表备注。

## 2. T-2026-12-06-03 —— images 视口声明式化

### 现状复核（`images.c`）
- 根 `im_root` = COLUMN；标题条 20px；视口 `im_vp = b_free(...)`，`grow=1`、`align_cross=STRETCH`、
  `min_h=IM_VP_MIN_H(120)`；状态行 `anchor=ANC_B` + STRETCH。
- 未见旧 `b->x=152+off / b->y=72+off` 绝对几何残留；窗口落位走 `gui_set_pos`。
- 负余量语义：根被压到自然高以下时，视口按 column 收缩规则收到 `min_h=120`，状态行锚底不互踩
  （`layout.c` 负余量 grow 收缩段 + `ANC_B` 锚定）。

### 判据（门禁 `im-grow`）
- 视口 `h>=120`；视口底不越过状态行顶（gap 4px）；状态行内不出现视口主色像素（哨兵 ≤4）。

### 证据路径
- 串口/帧：`t03-images/`（`pixel-im-grow.log` / `pixel-im-grow.serial.log` / `pixel-im-grow.png`）

### 结论
**闭合（门禁 `im-grow` 1/1 PASS）**。
- 串口 `GUI:imgeom root 112,64,574,338 vp 120,96,558,278 st 120,378,558,16`：
  视口底=374、状态行顶=378（gap 4），状态行内视口主色像素=0（上限 4），不互踩。
- 负余量：视口 `min_h=120`，根被压矮时视口按 column 负余量语义收缩，状态行 `ANC_B` 锚底。
- 本线未改 images.c（现树已是声明式），门禁复核通过。

## 3. T-2026-12-06-04 —— browser content 逐页声明

### 现状
- v0 `br_build_ui`：内容视口 `view.grow=1` + STRETCH；状态行 `ANC_B` + STRETCH；
  正文行/标题/列表/引用/代码块均按自然高自算，无手算绝对坐标。
- v2 `br2_window_build`（`BR2_ENABLE=0` 休眠）：本轮补 `vp.grow=1` + `align_cross=STRETCH`，
  与 v0 同口径；页内块仍按自身自然高/分页高度自算。

### 留尾（NOT DONE，不冒充已覆盖）
- 页内百分比尺寸仍按 `BR_VP_W/BR_VP_H` 常量算（`browser.c` 旧 `req_w_pct/req_h_pct` 分支），
  分页/滚动耦合改造未做；本轮不动。

### 判据（门禁 `br-grow`）
- content-fill：视口高 = 根内容高 − 标题 20 − 工具条 22 − 状态 16 − 3 gap；
- status-bottom：状态行底边贴根内容底边（pad_y 8，容差 2px）。

### 证据路径
- 串口/帧：`t04-browser/`（`pixel-br-grow.log` / `pixel-br-grow.serial.log` / `pixel-br-grow.png`）

### 结论
**主判据闭合，留尾项登记（门禁 `br-grow` 2/2 PASS）**。
- 串口 `GUI:brgeom root 112,48,696,686 vp 120,106,680,600 st 120,710,680,16`：
  视口高=600、宽=680 符合内容填充；状态行底=726=根内容底（差 0，容差 2），贴底不互踩。
- v0 视口 `grow=1`+STRETCH 已在；v2 休眠窗本轮补 `grow=1`+STRETCH。
- **留尾（NOT DONE，不冒充覆盖）**：页内百分比尺寸仍按 `BR_VP_W/BR_VP_H` 常量算，
  分页/滚动耦合改造未做（`browser.c` 旧 `req_w_pct/req_h_pct` 分支）。

## 4. T-2026-12-06-05 —— settings 双层嵌套 stretch

### 现状复核（`settings.c`）
- 第一层：`st_root` COLUMN → `st_body` ROW，`body.grow=1` + `align_cross=XALN_STRETCH`。
- 第二层：`st_side`（侧栏 220）`align_cross=STRETCH`；`st_view`（内容视口）`grow=1` + STRETCH，
  `OVF_SCROLL`。row 交叉轴 stretch 与视口内部弹性两层同时成立；只给 root 加 grow 不生效的旧坑已不复现。
- 说明：旧 A-settings 证据里"末行 `ANC_B` 贴底"在当前 OVF_SCROLL 视口下由顶部对齐 + 标准滚动条取代；
  现行判据以 `st-grow` 的 row-grow（右栏吃剩余宽）+ cross-stretch（侧栏/视口同高）为准。

### 判据（门禁 `st-grow`）
- row-grow：`opts.w == body.w − 220 − 8`（容差 2px），且 body.h ≥ 480（确为拉高态）；
- cross-stretch：`cat.h == opts.h == body.h`（容差 2px）；
- sidebar-width：侧栏宽 220（容差 2px）。

### 证据路径
- 串口/帧：`t05-settings/`（`pixel-st-grow.log` / `pixel-st-grow.serial.log` / `pixel-st-grow.png`）

### 结论
**闭合（门禁 `st-grow` 3/3 PASS）**。
- 串口 `GUI:stgeom body 240,48,980,868 cat 240,48,220,868 opts 468,48,752,868`：
  右栏宽=752=980−220−8（row-grow 吃横向余量）；侧栏/右栏高=868=body 高（cross-stretch 两层成立）；
  侧栏宽 220。
- 本线未改 settings.c（现树双层 stretch 已满足），门禁复核通过。

## 5. 回归

| 组 | 用途 | 结果 | 日志 |
|---|---|---|---|
| pixel `im-grow` | images 视口 | **PASS** 1/1 | `regression/pixel-im-grow.log` |
| pixel `br-grow` | browser 视口 | **PASS** 2/2 | `regression/pixel-br-grow.log` |
| pixel `st-grow` | settings 双层 | **PASS** 3/3 | `regression/pixel-st-grow.log` |
| drag | 拖拽脏位/损伤 | **PASS** 2/2（deny+drag）；不变量 `damage_rects=1 area=768 b_same=1 result=1` | `regression/drag.log` |
| dedup | 任务栏去重 | **PASS** `np=1 im=1 unknown=0 click_im=1` | `regression/dedup.log` |
| kinds | kind 元数据表 | **PASS** `n=7 miss=0` | `regression/kinds.log` |
| stack-menu | 菜单层叠/选中行 | **PASS** 4/4（rows≥8、sel=0、行在屏、选中行墨色≥20） | `regression/stack-menu.log` |
| pixel `menu` | 旧骨架矩形断言 | **RED（过时断言，非本线回归）** | `regression/pixel-menu.log` |

> 本轮未改 `desc.c` / `layout.c` 的弹性与脏位语义；drag 组仍按相邻风险复跑并过不变量。
> `menu` 像素组红灯说明：`MENU_CHECKS` 断言旧骨架矩形 `(8,400,180,96)` 内前景像素 ≥100；
> 新两栏菜单（`ec6ad23`）面板已改为全高左栏，该矩形落在空白区，属断言几何未随骨架更新，
> 与本线 diff（仅字母头行高 + 字母串槽）无关。菜单实际观感以 T-02 专属帧/探针为准（闭合）。

## 6. 交付 commit 清单

- 分支：`gui-night-1213`（worktree `/home/user/work/gui-night-1213`，基线 `5573f900`）
- **tip：`b48d89234e837ab4c2fb69adabce3165d8a93845`**（其上代码提交：`70771d4e`、`8850b3d7`）

| commit | 条目 | message 判据句 |
|---|---|---|
| `8850b3d7` | T-2026-12-12-02 | 字母头行高 16 + 持久串槽，7 分组字母头完整可读、滚动/命中不回归 |
| `70771d4e` | T-2026-12-06-04 | v2 休眠视口补 grow=1/STRETCH；页内百分比常量半项留尾 |

- T-06-03 / T-06-05 代码复核无改动（现树已满足判据），不单独出 commit。
- cherry-pick 顺序：先 `8850b3d7`，后 `70771d4e`（两者文件不重叠，可独立拣）。
- 未 push、未同步 `D:\CatOs`（22:00–06:00 禁推窗口）；本地 commit 已落。

## 7. 留尾 / 未闭合项

- **T-2026-12-06-04 页内百分比常量半项**：browser 页内 `req_w_pct/req_h_pct` 仍按
  `BR_VP_W/BR_VP_H` 常量算，分页/滚动耦合改造未做（`browser.c` 旧分支），登记为后续项。
- **`menu` 旧像素断言**：`MENU_CHECKS` 矩形与新两栏布局不符，建议后续按新骨架重写断言几何；
  本轮未改断言（避免冒充基线通过）。
- 内置应用仅 7 个字母分组；A–Z 全量分组机制已在代码层覆盖，未见 26 头同屏的样本数据。
