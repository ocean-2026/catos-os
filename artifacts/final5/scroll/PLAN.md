# 批次 B · 终端 / 记事本滚动 方案（只读勘察落纸，00:00 后才编译）

基线 HEAD：以起手时为准（批次 A 会再推，不回退他人改动）。

## 现状盘点（已读源码）

### 终端 `src/gui/term.c`
- 模型：`ring[T_RING=200]` 行环、`ring_tail/ring_n`；`hist[T_HIST=32]`；单行编辑 `line/len/pos`；已有字段 `view_top`（**当前未参与渲染**，0=跟随末尾的旧语义）。
- 可见：`T_ROWS=24`，`show_limit=T_ROWS-1=23` 输出行 + 1 输入行；`t_render` 现在固定取末尾 `used` 行，输入行紧跟最后输出。
- 按键 `t_key`：Enter/Backspace/Left/Right/Home/End/Up/Down(历史)；**无 PgUp/PgDn、无滚轮、无 Ctrl+Home/End**。
- 状态行 `t_update_status`：`Terminal num/used   cwd`，无位置指示。
- 输出入环 `t_ring_push`（剥 ESC/`\r`/C0，换行拆行，超宽截断）。

### 记事本 `src/gui/notepad.c`
- 模型：`np_buf[FS_DATA_MAX]`、`np_len/np_pos/np_row/np_col/np_scroll`；`np_line_count/line_start/line_len`；`np_recompute_cursor` 已保证光标行可见。
- 键盘：Enter/Backspace/Left/Right/Up/Down/Home/End/**PgUp/PgDn**（PgDn 未钳到下界）；**无滚轮、无 thumb 拖动、状态行只有 R/C 无总行数**。
- 自绘 `np_render`：按 `np_scroll` 起画 `rows_visible=NP_BODY_H/16` 行；右侧**未画滚动条**。
- 打开 `gui_notepad_open` / 关闭 `gui_notepad_close`；钩子 `np_key`。

### 输入分发 `src/gui/input.c`
- 单槽 `key_hook`；**无组件级滚轮钩子**。
- `on_wheel(x,y,dz)`：先 `scroll_ancestor`（`OVF_SCROLL` + sb.c 可见）走 `sb_wheel`；否则找带 `owner` 祖先 `decl_post_wheel`。终端/记事本是自绘块、非 OVF_SCROLL、无 owner → **滚轮被丢弃**。
- 探针注入口：`gui_inject_wheel(x,y,dz)` → `on_wheel`；`gui_inject_key(code)` → `key_hook`。

### 滚动条 `src/gui/sb.c`
- 与 `OVF_SCROLL` 子树布局强耦合（内容高=子块包围盒，`scroll_y` 在 block 上）。自绘缓冲组件不宜整体复用；本批在组件内自绘 track/thumb。

### 键盘 `src/keyboard.c` / `include/keyboard.h`
- `KB_PGUP/PGDN/HOME/END/UP/DOWN/...`；Ctrl 仅把方向键折成 `KB_CTRL_*`；**无 Ctrl+Home/End 编码**。要做需在 `e0_map` + 头文件追加码（内部头，CE ABI 不动）。
- 滚轮 dz：GUI 路径跟随 `sb_wheel` 约定 `dz>0` 向下滚、`dz<0` 向上。

## 设计

### 0) 共用：组件滚轮钩子（input.c + gui_int.h，append）
- 新增 `static int (*wheel_hook)(int dz, void *ud); static void *wheel_ud;`，导出 `gui_set_wheel_hook(fn, ud)`。
- `on_wheel`：`scroll_ancestor` 未命中后、owner 兜底前，`if (wheel_hook && wheel_hook(dz, wheel_ud)) return;` 消费。
- `gui_input_reset` 一并清零 `wheel_hook/wheel_ud`。
- 终端 / 记事本 open/聚焦时挂钩子，close 时摘挂。

### B1 终端滚动（term.c）
- 字段：保留 `view_top`（首行逻辑行号），新增 `follow`（1=贴底跟随）。
- 派生：`show_limit=T_ROWS-1`；`max_top = max(0, ring_n - show_limit)`。
- 布局 `t_layout(t)`：`follow` 时 `view_top=max_top`；再把 `view_top` 钳到 `[0,max_top]`。
- 渲染：首行 `first=view_top`；画 `show_limit` 行 `ring_at(first+v)`（越界行留空）；**输入行恒在第 `show_limit` 行（框底），不随滚动**。
- 输出到来（`t_ring_push` 后 / submit / run）：`follow==1` 自动贴底；`follow==0` 保持当前 `view_top` 不跳。
- 按键：
  - `KB_PGUP`：脱跟随，`view_top -= show_limit`；`KB_PGDN`：`view_top += show_limit`；钳制。
  - 滚轮（钩子）：步长 3 行；`dz>0` 向下、`dz<0` 向上；向上时若处于跟随先脱跟随到 `max_top` 再减；不在底部则 `follow=0`。
  - Ctrl+Home 到顶（`view_top=0, follow=0`）/ Ctrl+End 到底（`follow=1`）——**砍项顺位第 2**，时间不够可略。
- 状态行：`Terminal n/m  ↑top+1/ring_n  cwd`；串口打点 `SCROLL:term top=.. total=..`。
- 探针访问器（append 到 gui.h）：`gui_term_scroll_top(i)`、复用 `gui_term_lines(i)`。

### B2 记事本滚动（notepad.c）
- 钳制：`np_scroll` 下界 0、上界 `max(0, line_count - rows_visible)`；`np_recompute_cursor` 与 PgDn 后都钳。
- 滚轮钩子：步长 3 行，上下钳制；光标仍由 `np_recompute_cursor` 保证可见。
- 状态行：`path  行 r/N  c  dirty/saved`；串口打点 `SCROLL:note top=.. total=..`。
- thumb 拖动（**砍项顺位第 1**，时间不够先丢）：`np_render` 右侧自绘 track+thumb；按下/拖动/松开走组件鼠标钩子（仿 input.c 拖拽态），按 thumb 比例反算 `np_scroll`。

## 验收
- 四门禁全绿：`tools/check_link_layout.py build/kernel.pe --strict` RC0、`e3_regress.py` 2/2、`gui_pixel_regress.py` 6/6、`vprobe_regress.py` 10/10，外加 `gui_drag_probe.py` 2/2。
- 新增滚轮/滚动串口打点 `SCROLL:term top=.. total=..`、`SCROLL:note top=.. total=..`。
- 截图落 `artifacts/final5/scroll/`：`term-scroll-mid.png`、`term-scroll-bottom-follow.png`、`note-scroll-60l-mid.png`、`note-thumb-drag.png`（每张配串口数字：可见行数、top/total）。
- commit `feat(gui): 终端与记事本滚动（翻页/滚轮/thumb/自动跟随）` + push。

## 砍项顺序（时间不够按序丢）
1. 记事本 thumb 拖动 → 2. 终端 Ctrl+Home/End → 3. 记事本状态栏行号。
**不可砍：终端滚轮 + 输入行定底。**

## 红线
CE ABI append-only；无 GPL；版本号不动；ISO/bin 不入库；无 `window/win_id/wm_`；不整屏标脏；大数组不进 .bss；01:00 硬停回退未验证改动、树不留脏。

## 待 00:00 释放资源后做
构建 → 四门禁 → 探针造 60 行文件 / 多输出终端，滚轮翻页截图 → 串口 top/total 核验 → commit/push。
