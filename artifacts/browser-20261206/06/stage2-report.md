# 浏览器 v2 · 阶段 2 进度报告（2026-12-06 17:35 起，零 QEMU）

## 1. 做到第几步（如实）

| 步 | 迁移顺序 | 状态 |
|---|---|---|
| 1 | 常量块 → 标签结构 → 标签条 写进 `browser.c` | **完成**，`sh build.sh kernel` 通过（`OK -> build/kernel.bin`，log 580 行；browser.c 零警告，67 条 warning 全是既有 link/arena） |
| 2 | 视口接 `OVF_SCROLL`，页高由内容算、滚动条走 `sb.c` | **完成（代码级）**，三个未知量已读实；真机未验 |
| 3 | 宿主原型扩一档：三标签 + 按标签独立滚动 + 关闭 + 断言入 `proto-report.json` | **完成**，G5/G6 5/5 绿 |
| 4 | `build.sh kernel` 必须过 | **完成** |
| — | div 栈 / 半径 / PNG / 链接 / 错误页 / 状态行（原顺序 5–10） | **未开始**（本轮未碰，状态行已随窗口骨架落地两段式） |

`BR2_ENABLE` 默认 **0**：v0 路径一字未改，v2 代码编译进内核但不参与运行。

## 2. browser.c 落盘内容（+391 行，位于 `br_build_ui` 之后、离线样本页之前）

- `br2_doc_line/br2_doc_rows`：与原型 `DOCS` 同构的样本页（home 18 / docs 34 / long 78 / about 3 行）
- `br2_window_build`：整树重建（`b_remove` 后按 标签条→工具条→视口→状态行 顺序建，块序 = 布局序）
  - 根 736×528 @(24,40)、`corner_radius 16`、`DRAG_TITLE`、`padding 8`、`gap 0`
  - 标题条 24：`gui_tbar_build`（[-][□][icon7]）
  - 标签条 24：`gap 0`，`tab i` 恒在 `pad+i*112`，右侧 20px 为关闭命中区，`x >= w-20` 即关
  - 工具条 24：Back/Fwd/Reload 各 56×24 + 地址栏（`-1` 撑满，复用 v0 `br_addr_click/render`）
  - 视口 720×416：`overflow=OVF_SCROLL`、`scroll_axis=0`（auto）、`scrollbar=0`、`scroll_y` 取当前标签
  - 状态行 24：`ALN_SPACE_BETWEEN` 两段（左短语 / 右 `NN KB - NN ms`，`font_tabular`）
- 标签操作：`br2_tab_add/activate/close/nav`、五个命中回调（tab/plus/back/fwd/reload）
- 接线：`br_open_instance` 里 `if (BR2_ENABLE) br2_open_into(...) else br_navigate(...)`；池 `BR2_ENABLE ? BR2_POOL(6144) : BR_POOL(4096)`

## 3. 三个未知量（读源码实值，不猜）

| 项 | 实值 | 证据 |
|---|---|---|
| track 宽 | 6px，全档固定（无主题分支） | `sb.c:13` |
| 是否占布局宽 | 不占，浮层画在块内右缘 | `sb.c:85,147` |
| 滚轮步长 | 3 行（`tok->line_h` 优先，缺省 16 → 48px/格） | `sb.c:102-103` |
| **新发现** | `scroll_axis=2` 让 `need_y` 恒 1 → 条永远显示 → 视口用 `axis=0` | `sb.c:36-38` |

由此 `BR2_SB_RESERVE` 16→**8**、`BR2_LINE_W` 688→**696**（8 的倍数）。

## 4. 帧证据（4 组，`artifacts/browser-20261206/05/`）

| 组 | 帧 | 证明 |
|---|---|---|
| 1 三标签上限 | `05a_tabs3_t0_long` → `05b_tabs3_three_open` → `05c_tabs3_plus_blocked` | 开满 3 个后第 4 次 `+` 被挡（`G5.max3` tabs=3） |
| 2 按标签独立滚动 | `05d_tabs3_t0_scrolled` → `05e_tabs3_t1_fresh` → `05f_tabs3_t0_scroll_kept` | tab0 滚到 576（extent 1312=78 行），切 tab1 得 0，切回仍 576 |
| 3 关闭中间页 | `05g_tabs3_after_close` | 3→2、tab[1] 变 `about`、active 合法 |
| 4 内容动 chrome 不动 | `05d` vs `05a`（同状态滚/不滚逐行比对） | 视口外 `chrome_diff_rows=0`，视口内 416 行全变 |

机器可读：`05/proto-report.json` → `scenarios.v2.extra.checks`（5 项全 true）+ `extra.geometry`。

## 5. 参数表 diff（`browser-v2.md §2.4`）

见 `browser-v2.md` 新增 §2.4.1（已核实表）/§2.4.2（`BR2_*` 常量清单）；改动两行：
- 内容宽 688 → **696**（理由：`sb.c` 浮层条不占布局宽）
- 滚动条"未定" → **6px 浮层 / thumb≥16px / step 3 行**

## 6. 进阶段 2 第 3 步（div 栈之后）还缺什么

1. **真机一次肉眼验证**（需窗口，本轮零 QEMU）：`BR2_ENABLE=1` 后建窗是否落位 (24,40)、四条带是否等高、短页无条/长页有把、滚轮 48px/格。
2. **每标签独立 HTML 缓冲**：本轮标签只承载样本页行数组；要把 `br_alloc_html/br_stream_sink` 挂到 `br_tab_t`。
3. **`br_key` Enter 接管**：`BR2_ENABLE=1` 时回车仍打 v0 `br_navigate`，需分流到 `br2_nav`（否则地址栏回车会把 v2 树换成 v0 树）。
4. **`br_close_inst` 释放 `tab[i].hist`**（本轮只在新树重建与关闭时释放，实例销毁路径未接）。
5. **待测项 4 条**（§2.4.1 末）：压字、短页无条、混排步长、damage 矩形数。
