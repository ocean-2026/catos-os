# 缺陷 3 RCA — notepad 按 Enter 后编辑区内容整体消失

- 任务：只读代码分析（未改任何仓库源码、未跑 QEMU / 门禁 / 构建）。
- 仓库：`/home/user/work/catos-os`，基线 HEAD `de0a617`（任务给定事实）。
- 分析时间：2026-12-05 20:05–20:10（CST）。
- 现象：GUI 记事本打开多行文本，光标在任意行按 Enter，编辑区内容整体看不见（非排版错位）。历史记录 T-2026-12-04-05 记「🟡 未复现 + 已硬化」（`docs/developer/90-待办/全局待办总表.md:608`），本次读码定位机制。

---

## 0. 结论摘要（先给定论）

**主根因（读码已闭环证实）：Enter 被桌面「打开选中条目」分支在记事本键盘钩子之前抢走，记事本根本没收到 Enter；随后 `desk_open_entry()` 重开选中条目，把当前记事本实例关闭并从磁盘重载（或叠开另一窗口盖住），未保存内容 / 可视内容消失。**

- 输入路由顺序：`kernel_v25/src/gui/input.c:549` 先判 `k == 10 && gui_desk_key_enter()`，`input.c:551` 才走 `key_hook`（即 `np_key`）。
- `gui_desk_key_enter()`（`chrome.c:1085-1091`）**只校验 `desk_sel` 范围，不校验当前焦点**；只要桌面有选中条目（`desk_sel ≥ 0`），即使焦点在记事本，Enter 也被桌面消费。
- 桌面选中态在记事本开窗 / 聚焦后**不会被清除**：全表仅 `chrome.c:1064`（点桌面空白）与 `chrome.c:1178`（重建桌面）两处把 `desk_sel = -1`；双击桌面图标打开记事本时，第一次单击已把 `desk_sel` 置位（`chrome.c:1075`），双击打开后选中态仍残留。
- 被抢后路径：`desk_open_entry(desk_sel)`（`chrome.c:991-1030`）：
  - `.txt` → `gui_notepad_open(path)`（`chrome.c:1027`）→ 入口先 `gui_notepad_close()`（`notepad.c:503`）→ `np_close_now()` 释放 `np_buf`、`np_len=0/np_pos=0/np_scroll=0`、移除旧树（`notepad.c:437-454`）→ `np_load()` 从磁盘重读（`notepad.c:470-481`）。**内存里未保存的编辑全部丢弃**；磁盘文件为空 / 很短时，编辑区看起来就是空白。
  - 目录 → `gui_filemgr_open(path)`（`chrome.c:1026`）；图片 → `gui_images_open(path)`（`chrome.c:1028`）：新窗口置顶盖住记事本，内容「看不见」。

**次要嫌疑（推断，需实机确认）：body 块几何退化（h=0 或极小）导致可视行数塌缩为 1、滚动把前面行全部滚出视口。** 正常 512×272 几何下该路径不触发；触发条件见 §1-D。

**已排除：除零、渲染映射丢行、第二条直接清 `np_buf` 的代码路径、弹窗误吞。** 逐项核算见 §1。

**为什么历史无头探针没复现**：探针走 `gui_inject_key()`（`input.c:613`）直调 `key_hook`，**绕过了 `input.c:539-556` 的输入路由**，桌面抢键分支（549）永不被执行。前次 `ROOTCAUSE.md:43-46` 已把该路径列为遗留嫌疑，本次读码坐实。

---

## 1. 逐项核算（对应任务 a–e）

### 1-A. `np_render` 视觉行→逻辑行初始定位循环（`notepad.c:276-282`）

```c
int v = 0, row = 0, sub = 0, found = 0;
for (row = 0; row < nlines; row++) {
    int nv = np_line_vis(row);
    if (v + nv > np_scroll) { sub = np_scroll - v; found = 1; break; }
    v += nv;
}
if (!found) { row = 0; sub = 0; }
```

- 正常路径下 `np_scroll` 经过 `np_clamp_scroll()`（`notepad.c:199-203`）：`max_scroll = np_total_vis() - np_rows_visible()`，`<0` 取 0；`rows_visible ≥ 1`（`notepad.c:191`），故 `np_scroll ≤ total_vis - 1`。循环累计 `v` 最终等于 `total_vis`，必然在某行满足 `v + nv > np_scroll`，**`found=1`**。
- `found=0` 只在 `np_scroll ≥ total_vis`（未 clamp / 被外部推越界）时发生；此时回落 `row=0, sub=0`（282 行），**只会重画首行，不会清空内容**——不是「整体消失」的成因。
- 严格 `>` 边界：当 `scroll` 恰好等于某逻辑行首视觉行起点（`v = vis_top(row)`），`v + nv > v` 恒真（`nv ≥ 1`），命中正确，`sub=0`。
- 结论：**该循环在 clamp 正常时不会造成只画一行 / 空行；回落分支本身也不清空。**

### 1-B. 末尾换行空行与除零（`np_line_vis` / `np_line_cols`）

```c
/* notepad.c:118-124 */
static int np_cols(void) {
    block *b = btable_get(np_body);
    int w = b ? b->w : NP_BODY_W;
    int c = (w - NP_PAD * 2) / 8;
    if (c < 8) c = 8;
    return c;
}
/* notepad.c:140-145 */
static int np_line_vis(int row) {
    int c = np_cols();
    int w = np_line_cols(row);
    int v = (w + c - 1) / c;
    return v < 1 ? 1 : v;
}
```

- `c` 不可能为 0：`np_cols()` 兜底 `c < 8 → 8`；`w` 为 0 / 负 / 缺失时同样落到 8。全文件列宽除数只有 `np_cols()` 一个出处，未发现别处用裸 `w/8`。
- 空行 `w=0`：`(0 + c - 1)/c = (c-1)/c = 0`（整数除法），再由 `v < 1 ? 1 : v` 回落为 1，边界安全。
- `np_line_cols()`（127-137）不做除法，无除零面。
- 结论：**不存在除以 0；空行视觉行数正确回落为 1。**

### 1-C. `np_recompute_cursor` 的除零与 `np_col > ln`（`notepad.c:206-234`）

```c
int skip = np_cols();          /* ≥8，安全 */
...
vrow += disp / skip;          /* 227 行 */
int rows_visible = np_rows_visible();
if (vrow < np_scroll) np_scroll = vrow;
if (vrow >= np_scroll + rows_visible)
    np_scroll = vrow - rows_visible + 1;
np_clamp_scroll();
```

- `disp / skip`：`skip = np_cols() ≥ 8`，无除零。
- `np_col > ln` 的保护：UP/DOWN 移动时 `np_col = np_col < ln ? np_col : ln`（640、647 行）钳到本行长度；`np_pos` 入口先钳到 `[0, np_len]`（207-208）。221 行循环 `i < end` 且按字节步长走，不会越界读到下一行。
- 结论：**`np_recompute_cursor` 内无除零面；光标列有钳制。**

### 1-D. Enter 时 `np_scroll` 被推出可视区（重点验证几何退化路径）

```c
/* notepad.c:187-192 */
static int np_rows_visible(void) {
    block *b = btable_get(np_body);
    int h = b ? b->h : NP_BODY_H;
    int r = h / 16;
    return r < 1 ? 1 : r;
}
/* notepad.c:194-203 */
static int np_max_scroll(void) {
    int m = np_total_vis() - np_rows_visible();
    return m < 0 ? 0 : m;
}
```

- 新块 `memset` 后 `w=h=0`（`btable.c:37,51`）；`apply_spec` 只写 `req_w/req_h`（`desc.c:28`），不写真几何；真几何由 `layout_run()` 落。`np_open()` 在 541 行调 `layout_run()`，正常开窗后 body `h=272`。
- 退化场景（**推断，需实机确认触发时序**）：若自绘回调在布局未完成 / 布局脏位未跑时先跑，或父框 OVF_CLIP 把 body 收缩到 h=0 / 很小（`layout.c:28,30`：`c->h = cy+ch-c->y`，`<0 → 0`），则：
  1. `rows_visible = h/16 < 1 → 1`（191 行兜底）；
  2. `max_scroll = total_vis - 1`（195 行），上限被放到接近总行数；
  3. `np_recompute_cursor` 231 行：`vrow ≥ scroll + 1` → `np_scroll = vrow`，光标在哪行就滚到哪行，**前面所有行被滚出这 1 行视口**；
  4. `np_render` 284 行循环 `i < rows_visible`（=1），只画一行，其余行不可见；底色仍在，观感为「编辑区空了 / 只剩一行」。
- 反证：正常 512×272 下 `rows_visible=17`，5 行文本 `max_scroll=0`，滚动推不动（算例见 §2）。
- 触发该路径需要的前置条件：body `h ≤ 16`（含 0）。代码里能把 h 压小的位置：`clamp_child`（`layout.c:19-31`，父 OVF_CLIP 且子非 moved/bleed/高层）、缩放后 `dirty_layout` 未重跑、弹窗 `layout_run()`（`notepad.c:428`）与主体布局不同步。**具体哪一帧 h=0 无法静态断定，列需实机确认。**

### 1-E. 第二条清 `np_buf` 的路径排查

枚举所有写 / 释放 `np_buf` 的位置（`notepad.c`）：

| 位置 | 动作 | 触发条件 |
|---|---|---|
| `569-572` `np_insert` | 移位插入、`np_len++`、补 NUL | 编辑器键入 |
| `578-580` `np_backspace` | 收缩、`np_len--`、补 NUL | 退格 |
| `476-479` `np_load` | 从文件拷入、`np_len=size` | 开窗 / 重载 |
| `586` `np_save` | `np_buf → np_file->data` | 保存 |
| `448` `np_close_now` | `kvmfree(np_buf); np_buf=0` | 关闭实例 |
| `453` `np_close_now` | `np_len=0; np_pos=0; np_scroll=0` | 关闭实例 |
| `549` 注册表满拆除 | `kvmfree(np_buf); np_buf=0` | 描述符满半初始化拆除 |

- **除「关闭实例」外，没有任何代码路径清 `np_buf` / `np_len`。** 而关闭实例被 Enter 间接触发，正是 §0 的桌面抢键 → `gui_notepad_open → gui_notepad_close` 链路。
- 弹窗分支（`dlg_open`，`notepad.c:600-615`）：Enter 激活当前选中按钮（保存 / 不保存 / 取消），不向编辑器喂字；其中「不保存」走 `np_close_now()` 丢内容，属关闭流程，不是编辑态回车。
- `pop_key`（`popover.c:243-276`）：仅在有顶层浮层时消费 Enter；路由顺序上它在 `key_hook` 之后（`input.c:553`），记事本聚焦且无浮层时不介入。
- 结论：**第二条直接改 buffer 的路径不存在；buffer 消失只可能来自实例被关闭重载（§0-A）或几何退化下的不可见（§1-D）。**

---

## 2. 数值算例（读码可判定）

设定：body `512×272`；文本 5 行、每行 10 个 ASCII 字符；光标在第 1 行（行索引 0）行末。

### 开窗后、按 Enter 前

- `np_cols = (512 − 2×4)/8 = 504/8 = 63`（`notepad.c:118-124`）。
- `np_rows_visible = 272/16 = 17`（`notepad.c:187-192`）。
- 缓冲：`np_len = 5×10 + 4(\n) = 54`；`np_pos = 10`；`np_row = 0`；`np_col = 10`；`np_scroll = 0`。
- `nlines = np_line_count() = 5`；`total_vis = 5`（每行 10 < 63，无软换行）；`max_scroll = max(5 − 17, 0) = 0`。

### 按 Enter（code 10 → `np_insert('\n')`，`notepad.c:633,560-574`）

- 插入后：`np_pos = 11`；`np_len = 55`；`np_buf[55] = 0`。
- `np_recompute_cursor()`（206-234）：
  - 扫到 `np_buf[10] == '\n'` → `np_row = 1`，`np_col = 0`；
  - `vrow = vis_top(1) = 1`；`rows_visible = 17`；`1 ≥ 0+17` 不成立，`1 < 0` 不成立 → `np_scroll = 0`；
  - `np_clamp_scroll()`：`max_scroll = 6 − 17 → 0`，`scroll=0`。
- 事后状态：`np_len=55`，`np_pos=11`，`np_row=1`，`np_col=0`，`np_scroll=0`，`nlines=6`，`total_vis=6`，`rows_visible=17`。
- 渲染（`np_render` 264-333）：映射循环 `v=0,row0,nv=1, 0+1>0` → `found=1, row=0, sub=0`；绘制循环 `i=0..16`，画出逻辑行 0–5 共 6 行，其余行位留空。**正文全部可见，不消失。**

### 算例结论

> 健康几何（body 512×272、布局已跑、焦点在记事本且桌面无残留选中）下，按 Enter **能正常显示**，内容不消失。

### 「内容消失」的完整条件集

**路径 A — 桌面抢键重载 / 盖窗（证实）**，须同时满足：
1. `desk_sel ≥ 0`：此前单击选中过桌面条目，或双击打开记事本时第一次单击已置位（`chrome.c:1075`）；
2. 开窗后未点桌面空白取消选中（唯一清零点 `chrome.c:1064`）；记事本开窗 / 聚焦路径不清 `desk_sel`；
3. 按键在 `input.c:549` 被桌面分支截走：`gui_desk_key_enter()` 不查焦点（`chrome.c:1085-1091`）；
4. 分派结果：
   - 选中条目是 `.txt` → 旧记事本被 `np_close_now()` 释放 buffer（`notepad.c:448,453`），从磁盘重载（`notepad.c:470-481`），未保存编辑丢失；磁盘文件空 / 短时编辑区呈空白；
   - 选中条目是目录 / 图片 → FM / 图片窗置顶盖住记事本。

**路径 B — 几何退化滚出视口（推断，需实机确认）**，须同时满足：
1. `np_body` 的 `h ≤ 16`（含 0）：布局未跑 / 脏位未重算 / 被 `clamp_child` 收缩（`layout.c:28,30`）；
2. `rows_visible` 兜底为 1（`notepad.c:191`），`max_scroll = total_vis − 1`；
3. 光标所在视觉行 `vrow` 把 `np_scroll` 推到 `vrow`（`notepad.c:231-232`），前面行全部滚出唯一可视行；
4. 渲染只画 1 行（`notepad.c:284`），其余行不可见。

**不构成消失的路径（已排除）**：除零（§1-B/1-C）、`found=0` 回落丢行（§1-A）、弹窗 / 浮层误吞 buffer（§1-E）。

---

## 3. 最小修复方案草案（仅草案，未改动源码）

按优先级：

1. **（首选，路由层）给桌面回车加焦点守卫**：`gui_desk_key_enter()` 仅在「当前活跃实例是桌面 / 无登记窗口」时才消费 Enter；记事本等已登记窗口聚焦时直接返回 0，让键落到 `key_hook`。备选：`gui_notepad_open()` 成功后把 `desk_sel = -1`（与 `chrome.c:1064` 同一清零口径）。
2. **（几何兜底）`np_rows_visible()` 对 `h ≤ 0` 直接取 `NP_BODY_H` 兜底**，而不是 `r < 1 ? 1 : r`：避免可视行数塌缩为 1、`max_scroll` 被放到 `total_vis − 1`。`np_cols()` 已有 ≥8 兜底，保持现状。
3. **（渲染兜底）`np_render` 的 `found=0` 回落改为 `row = nlines − 1, sub = 0`**（`notepad.c:282`），避免越界滚动时错误回到首行；同时在 `np_key` 每次改键后再显式 `np_clamp_scroll()`（现有 233 / 238 行已有钳制，可在 659 行后补一道防御）。
4. **（防御性除零保护）** `np_recompute_cursor` / `np_render` 取 `np_cols()` 后断言 `≥ 1`；`np_rows_visible` 同上。
5. **（观察性）补串口打点**（见 §4），先用实机串口区分路径 A / B，再落修复。

> 备注：路径 A 的正确修法在路由 / 焦点归属，不应在 notepad 组件内部打补丁；路径 B 的兜底只防「不可见」，不修抢键本身。

---

## 4. 串口 / 像素判别方案

现有打点：`SCROLL:note top=<scroll> total=<逻辑行数>`（`notepad.c:237-242`），只记滚动顶与逻辑行数，**缺缓冲长度、光标位置、body 几何、路由归属**，不足以区分 A / B。

### 建议增补打点（读码口径，未实现）

路由层（`input.c:539-556` 附近）：
- 命中桌面分支时：`DESK:enter stolen=1 sel=<desk_sel>`（对照 `chrome.c:1087` 现有 `GUI:desk key=enter idx=`）；
- 进入 `key_hook` 前：`KEY:enter hook=<kind>`（标识当前钩子归属）。

记事本侧（`np_key` Enter 分支 `notepad.c:633` 之后 / `np_recompute_cursor` 之后）：
```
NP:enter len=<np_len> pos=<np_pos> row=<np_row> col=<np_col> \
         lines=<nlines> vis=<total_vis> rows=<rows_visible> \
         scroll=<np_scroll> body=<b->w>x<b->h>
```
开窗 / 重载 / 关闭：
- `NP:open path=<path> len=<np_len>`（`np_load` 后）；
- `NP:close reason=<desk-reopen|dialog|probe> len=<np_len>`（`np_close_now` 入口）。

### 像素 / 串口对照判别

| 现象 | 路径 A（抢键重载 / 盖窗） | 路径 B（几何退化） |
|---|---|---|
| 串口 | 出现 `DESK:enter stolen=1`；紧随 `NP:open` / 另一开窗打点；`NP:enter` **不出现** | `NP:enter` 出现；`body=<w>x<h>` 中 `h ≤ 16`；`SCROLL:note top=` 偏大 |
| 像素 | 屏幕上叠出第二个窗口（FM / 图片 / 新记事本）置顶；旧编辑区被盖 | 编辑区底色在，只显 1 行或空白；无第二窗口 |
| buffer | 磁盘文件为重载来源；未保存编辑已丢 | buffer 仍在（`len` 不变），只是不可见 |

### 实机需采集的现场信息

1. 记事本开窗方式：双击桌面图标 / 单击选中后按 Enter / 开始菜单 / 命令探针；
2. 按 Enter 前后串口全文（重点有无 `DESK:enter`、`NP:open`、`NP:enter`）；
3. 按 Enter 后是否叠出第二窗口、窗口标题；
4. `body w×h` 打点值（路径 B 判据）；
5. 现场文件路径与是否已保存（区分「重载回磁盘旧内容」与「buffer 被清」）。

---

## 5. 已证实 / 仅推断 / 需实机确认 分界

### 5.1 已证实（读码可闭环，带 file:line）

- 输入路由顺序：桌面 Enter 分支先于组件钩子 — `input.c:549` → `input.c:551`。
- 桌面回车不查焦点：`chrome.c:1085-1091`（仅 `desk_sel` 范围校验）。
- `desk_sel` 清零仅两处：点桌面空白 `chrome.c:1064`；重建桌面 `chrome.c:1178`。双击打开不选中清零：单击置位 `chrome.c:1075`，`desk_open_entry` `chrome.c:991-1030` 不清 `desk_sel`。
- `.txt` 分派会重开记事本：`chrome.c:1027` → `gui_notepad_open`；开窗入口先关旧实例：`notepad.c:503`；关实例释放 buffer / 归零状态：`notepad.c:437-454`（`448` 释放、`453` 归零）；重载来源磁盘：`notepad.c:470-481`。
- 目录 / 图片分派盖窗：`chrome.c:1026`、`1028`。
- 除零排除：`np_cols ≥ 8` 兜底 `notepad.c:118-124`；`np_line_vis` 空行回落 1 `notepad.c:140-145`；`np_recompute_cursor` 除数 `skip=np_cols` `notepad.c:217,227`。
- `found=0` 回落不清空：`notepad.c:276-282`；clamp 后 `scroll ≤ total_vis−1`，循环必命中：`notepad.c:194-203`。
- buffer 写 / 释放点枚举完整：§1-E 表；除关闭实例外无清零路径。
- 探针直调钩子绕过路由：`input.c:613` `gui_inject_key`；前次无头复现因此未触发抢键分支。
- 弹窗 / 浮层不写编辑器 buffer：`notepad.c:600-615`；`popover.c:243-276`。

### 5.2 仅推断（代码倾向支持，未闭环）

- 路径 B 中 body `h` 被压到 ≤16 的具体帧与时序：候选为 `clamp_child` 收缩 `layout.c:19-31`、缩放后 `dirty_layout` 未重算、弹窗布局 `notepad.c:428` 与主体不同步；静态读码无法断定哪一帧几何为 0。
- 路径 A 下「编辑区全白」的现场观感：取决于磁盘文件是否为空 / 很短；若磁盘有旧内容，重载后应显示旧内容而非全白——需现场文件佐证。
- 桌面选中条目若为目录 / 图片，盖窗后记事本实例仍在树下，只是被遮挡；遮挡层级以 `gui_raise_to_front` / z 序为准，未逐帧核验。

### 5.3 需实机确认

- 用户现场 `desk_sel` 当时值、开窗方式、按 Enter 后串口是否出 `DESK:enter stolen=1` 与 `NP:open`。
- 按 Enter 后是否叠出第二窗口及其类型（记事本 / FM / 图片）。
- body `w×h` 实测值，判定是否落入路径 B（`h ≤ 16`）。
- 现场文本是否已保存、磁盘文件长度，区分「重载回旧内容」与「buffer 被清」。
- 1024×768 分辨率下列 / 行口径（本树历史仅 800×600 一档可启动验证，前次 `ROOTCAUSE.md:47-48` 已记）。

---

## 附：关键代码位置索引

| 主题 | 位置 |
|---|---|
| Enter 键进入 notepad | `notepad.c:632-633` |
| `np_insert` | `notepad.c:560-574` |
| `np_recompute_cursor` | `notepad.c:206-234` |
| 行模型 count/start/len | `notepad.c:164-185` |
| 视觉行映射 / 渲染 | `notepad.c:264-333` |
| `np_cols` / `np_line_cols` / `np_line_vis` / `np_vis_top` / `np_total_vis` | `notepad.c:118-160` |
| `np_rows_visible` / `np_max_scroll` / `np_clamp_scroll` | `notepad.c:187-203` |
| 输入路由（抢键顺序） | `input.c:539-556` |
| 桌面回车消费 | `chrome.c:1085-1091` |
| 桌面条目分派 | `chrome.c:991-1030` |
| 选中态置位 / 清零 | `chrome.c:1075`、`1064`、`1178` |
| 关实例释放 buffer | `notepad.c:437-454` |
| 块几何初值 0 / 布局落几何 | `btable.c:37,51`；`layout.c:121-126,262` |
| 父框收缩子块几何 | `layout.c:19-31` |
