# 03 脏标记权威契约（谁标脏）

| 项 | 内容 |
|---|---|
| 状态 | Draft v1.0，可实现规格（非散文） |
| 基线 | HEAD `ce3e250`；本文件只定契约，不改 `kernel_v25/` 源码、不构建、不提交 |
| 适用范围 | `kernel_v25/src/gui/` 标脏入口、脏位传播、damage 收集、光标平面、关闭/销毁路径 |
| 上游口径 | `docs/developer/93-设计规格/gui/块化GUI-设计规格.md` §4 脏标记与帧调度、§15 损伤区覆盖兜底；`docs/developer/93-设计规格/gui/块化GUI-v2-规格.md` §3.1 三态 damage 列、§5 画布子矩形脏区 |
| 术语 | 脏位（`dirty_layout/dirty_paint/dirty_children`） / 脏区（damage 矩形集） / 合成（compose） / 离屏影子缓冲 |

> 证据口径：每条条款挂「现存散点」，均为 `grep`/逐行读过的具体 `file:line`；
> 「要删除什么」一节给出后续 P1/P3 照单删除的清单。行号对应当前 HEAD。

---

## 1. D1 唯一标脏入口

### 1.1 规格

**两个且仅两个标脏入口**（内部接口，声明于 `gui_int.h`）：

```c
/* 标脏单块子树：子树全部置 dirty_paint，本帧快照命中后整组重绘。 */
void gui_mark_dirty(block_id id);

/* 标脏「子树 b ∪ 与矩形 r 相交的同层兄弟」：被遮挡/释放出的旧像素由兄弟/背景同帧补齐。
 * b 可为 0（仅按矩形并集扫同层兄弟）。 */
void gui_mark_dirty_union(block *b, int x, int y, int w, int h);
```

**强制规则**

1. 任何会改变屏上像素的行为（文本/颜色/可见性/焦点/hover/几何/位图内容/弹出层关闭），
   **落笔之前**必须经上述两个入口之一标脏；禁止「直接画像素而不标脏」。
2. 事件回调、`render` 回调、组件钩子内只打脏位，不做嵌套提交（v1 §4：提交期禁止嵌套提交）。
3. 画布子矩形脏区是唯一例外通道：`cv_dirty(id, x, y, w, h)`（`canvas.c:184-186`）
   在块内子矩形粒度标脏，绘后清位（v2 §5）；除此之外不允许第三条标脏路径。
4. 禁止直接给块写 `dirty_paint = 1` / `dirty_layout = 1` 来绕过入口：
   直写脏位既不走「兄弟相交并集」，也不保证祖先脏位与快照语义一致。

### 1.2 现存散点（绕过入口直写脏位）

> 下列各点当前只置自身（或子树）`dirty_paint/dirty_layout`，未走 `gui_mark_dirty*`，
> 因而未与同层相交兄弟做矩形并集；组件重绘后被遮挡兄弟可能残留旧像素。

| # | file:line | 现状 | 场景 |
|---|---|---|---|
| M1 | `input.c:275` | `sc->dirty_layout = 1; sc->dirty_paint = 1;` | 滚轮滚滚动容器 |
| M2 | `input.c:298` | `sc->dirty_layout = 1; sc->dirty_paint = 1;` | 滚动条 thumb 按下 |
| M3 | `input.c:376` | `sb->dirty_layout = 1; sb->dirty_paint = 1; sb->moved = 1;` | 拖动滚动条 |
| M4 | `input.c:426` | `b->parent->dirty_paint = 1;` | VISIBLE 子块移动并入父块 |
| M5 | `input.c:452-453` | `b->dirty_layout = 1; b->dirty_paint = 1;` | 拖拽/缩放收尾 |
| M6 | `input.c:511`、`input.c:515` | hover 旧/新目标父链逐节点 `dirty_paint = 1` | hover 切换补脏 |
| M7 | `term.c:289`、`term.c:313`、`term.c:316`、`term.c:426`、`term.c:494`、`term.c:541`、`term.c:616` | 终端状态行/体块/提示逐点 `dirty_paint = 1` | 终端输出、输入行、满屏提示 |
| M8 | `notepad.c:149`、`notepad.c:370`、`notepad.c:382` | 记事本状态行/正文 `dirty_paint = 1` | 编辑、光标移动 |
| M9 | `browser.c:397`、`browser.c:413` | 浏览器状态行 `dirty_paint = 1` | 加载状态更新 |
| M10 | `browser.c:903`、`browser.c:1062`、`browser.c:1066`、`browser.c:1115`、`browser.c:1202`、`browser.c:1227`、`browser.c:1310` | 地址栏/旧新实例 `dirty_paint = 1` | 聚焦、切换实例、地址编辑 |
| M11 | `filemgr.c:97`、`filemgr.c:223`、`filemgr.c:281`、`filemgr.c:284`、`filemgr.c:344`、`filemgr.c:467` | 状态行/行标签/前后条目 `dirty_paint = 1` | 目录刷新、选中切换、重命名 |
| M12 | `settings.c:120` | 选项标签 `dirty_paint = 1` | 选项切换 |
| M13 | `images.c:221`、`images.c:275`、`images.c:320` | 状态行/图像块 `dirty_paint = 1`、`dirty_layout = 1` | 翻图、打开图像 |
| M14 | `chrome.c:215`、`chrome.c:996`、`chrome.c:1009`、`chrome.c:1010`、`chrome.c:1313`、`chrome.c:1345`、`chrome.c:1513`、`chrome.c:1692`、`chrome.c:1695`、`chrome.c:3842`、`chrome.c:3851`、`chrome.c:3857` | 桌面条目/菜单行/时钟/选中态逐节点 `dirty_paint = 1` | 桌面选中、菜单滚动、时钟跳秒 |
| M15 | `inputbox.c:141` | 输入框 `live->dirty_paint = 1` | 键入/光标移动 |
| M16 | `popover.c:236` | 浮层选中行 `c->dirty_paint = 1` | 浮层键盘导航 |
| M17 | `canvas.c:142`、`canvas.c:176`、`canvas.c:184` | 像素/线条/blit 后 `b->dirty_paint = 1` | 画布绘制（子矩形脏区通道之外的整标脏） |
| M18 | `anim.c:155` | 动画推进后 `b->dirty_paint = 1` | 动画帧 |

**直接写像素路径核查**

| # | file:line | 现状 | 裁决 |
|---|---|---|---|
| P1 | `paint.c:86` `gfx24_rect`；`paint.c:115` `gfx24_blit_stride`；`paint.c:422` `gfx24_putpx` | 原语内部直写 LFB，上游 `gui_fill_rect/gui_blit24/clip_putpx` 已过裁剪栈 | 保留；只允许出现在 paint 原语层 |
| P2 | `textlayout.c:521-527`、`shadows.c:51-57` | 覆盖率混合逐像素写，经 `clip_putpx/blend_px` 收口 | 保留；属 paint 内部路径 |
| P3 | 历史绕过：`gui_draw_text()` 曾直写 `gfx24_putpx()` 绕过裁剪栈（问题清单 #222，见 `块化GUI-v2-规格.md:90`） | 现状已归入 `clip_putpx` | 门禁：禁止新代码在 paint 原语层之外调 `gfx24_putpx/gfx24_rect/gfx24_blit*` |

### 1.3 要删除什么（P1/P3 照单删）

1. 上述 M1–M18 全部直写 `dirty_paint/dirty_layout` 点：替换为 `gui_mark_dirty(id)`；
   凡涉及与兄弟面板重叠/释放区域的（M5、M6、M10、M13、M14 桌面条目与菜单），
   改用 `gui_mark_dirty_union(b, x, y, w, h)`。
2. 删除组件文件内自定义的「局部标脏」静态辅助；标脏语义只留 compose.c 两个入口。
3. 静态扫描门禁：`src/gui/` 内除 `compose.c`（入口实现）、`layout.c:335`（脏位冒泡）、
   `desc.c:123-124,136,281`（commit diff）、`decl.c:399,465`（声明提交）外，
   不允许出现 `->dirty_paint = 1` / `->dirty_layout = 1`。

---

## 2. D2 块级脏传播与一帧合并规则

### 2.1 规格

**传播方向**

1. 子块脏 → 祖先脏：几何脏位沿父链冒泡到最近布局容器（`dirty_layout` 上行）；
   绘制脏位 `dirty_paint` 标自身，damage 收集时按子树包围盒上卷。
2. 祖先脏 → 子树脏：整树标脏用于打开/抬层/换主题等场景，由入口 `mark_all_paint` 下行覆盖。
3. 合成入口：`gui_frame()`（`compose.c:297-420`）按快照 `snap` 收集脏块，
   第一遍算 damage，第二遍按 damage 矩形重合成。

**一帧内脏区合并规则**

1. 单块 damage = 本子树绝对坐标包围盒（含 OVF_VISIBLE 逃逸子块、阴影外扩边）；
   移动/缩放损伤 = 旧子树包围盒 ∪ 新子树包围盒，旧包围盒在改几何前快照（`has_old`）。
2. 相交矩形并集：新矩形与既有矩形相交（含 1px 邻接）即合并为包围盒。
3. 整块升级条件：脏区数量超过小数组容量（见 D3）→ 退化为全部已有 damage 的包围盒；
   父块标脏时其子树整体进入 damage。
4. VISIBLE 逃逸子块：脏区并入父块矩形，旧位置由父底色补齐防残影。

### 2.2 现存散点

| # | file:line | 现状 | 对照规格 |
|---|---|---|---|
| T1 | `layout.c:330-335` | `measure_dirty` 子树有脏则 `child_dirty=1`，冒泡 `b->dirty_layout = 1` | 几何脏冒泡，保留 |
| T2 | `compose.c:432-437` | `mark_subtree_paint` 只下行置 `dirty_paint`，不上行 | 绘制脏不向上冒泡；damage 靠子树包围盒上卷，符合 2.1-2 |
| T3 | `compose.c:311-313` | 布局清位前快照 `snap = dirty_layout || dirty_paint` | 快照口径，保留 |
| T4 | `compose.c:90-98` | `subtree_bbox` 遍历子树取绝对坐标并集 | 2.1-1，保留 |
| T5 | `compose.c:333-337` | `has_old` 旧包围盒按父位移回推并入 damage | 2.1-1，保留 |
| T6 | `compose.c:339-341` | VISIBLE 子块并入父块矩形 | 2.1-4，保留 |
| T7 | `compose.c:59-67` | `dmg_add` 相交即并成包围盒 | 2.1-2，保留 |
| T8 | `compose.c:112-118` | `dmg_touch` 允许 1px 邻接并条 | 合并阈值：1px 邻接，保留 |
| T9 | `compose.c:134-144` | `dmg_coalesce` 两两 union 收敛 + 水平扫描带 | 合并后处理，保留 |
| T10 | `compose.c:75-86` | 超容量退化为全部 damage 包围盒，`dmg_full=1` | 2.1-3，保留 |
| T11 | `compose.c:101-109` | `dmg_add_pad` 加阴影外扩保守量（L10/T10/R16/B16）并裁到屏内 | 阴影外扩纳入 damage，保留 |
| T12 | `compose.c:368-373` | damage 矩形内按层序重画相交节点 body | 覆盖兜底，保留 |

### 2.3 缺口与要删除什么

1. 组件直写脏位（M1–M18）导致祖先脏位/兄弟并集缺失：按 D1.3 收口后，传播只由入口保证。
2. 关闭路径未把阴影外扩、焦点框、弹出子块纳入释放矩形（见 D5）。

---

## 3. D3 脏区集结构（多矩形，去固定上限）

### 3.1 规格

**结构**

- 帧内脏区为**多矩形集合**，不是单一包围盒；静态小数组 + 溢出升级策略。
- 建议容量：`DMG_MAX = 16` 个矩形（沿用现状常量），每矩形 `{x, y, w, h}` 四个 `int32_t`（16 B），
  数组静态占用 ≤ 256 B。
- 溢出升级：集合满后新矩形并入现有矩形总包围盒，置 `dmg_full`；此后不再逐矩形细分，
  整盒进入重合成（现状 `compose.c:75-86` 口径保留）。

**容量与内存约束**

1. 脏区数组允许静态 `.bss` 存放，但单个数组 ≤ 256 B；禁止在 `.bss` 放整张像素位图/大块矩形表。
2. 内核栈硬限 8 KB（`task.c:143` `task_kstacks[][8192]`；`task.c:3446` `THREAD_KSTACK_SZ 8192u`）：
   damage 遍历/合并的局部矩形数组必须走静态集合或帧分配器，**不得在栈上放大数组**。
3. 大块缓冲（画布页池等）走帧分配器 create 申请 / destroy 归还，不进 `.bss`
   （v2 §5，`块化GUI-v2-规格.md:132` 既有口径）。
4. 统计口径：帧末上报「矩形数 + 覆盖面积 + 周期」，集合本体供合成消费；探针可导出当前集合矩形列表。

### 3.2 现存散点

| # | file:line | 现状 | 问题 |
|---|---|---|---|
| S1 | `compose.c:28-31` | `#define DMG_MAX 16`；`static struct { int x,y,w,h; } dmg[DMG_MAX]; dmg_n; dmg_full;` | 集合已存在于合成内部；契约将其升格为正式脏区集结构 |
| S2 | `compose.c:202-209` | `stat_note_frame(cycles, rects, area)` 只记录矩形数 `s_damage_rects` 与面积 `s_damage_area` | **统计只有计数，没有集合**：集合本体不导出，探针无法逐矩形断言 |
| S3 | `compose.c:220-221` | `stat_damage_rects()` / `stat_damage_area()` 仅返回计数与面积 | 同 S2 |
| S4 | `compose.c:400-401` | 帧末面积 = 各 `dmg[i].w*h` 求和，再入 `stat_note_frame` | 面积口径保留；需补集合导出入口 |
| S5 | `compose.c:148-150` | `paint_list[GUI_PAINT_MAX=256]` 静态节点表 | 256 指针 ×4B = 1 KB，在容量约束内；新增脏区表不得超出同档体量 |

### 3.3 要新增 / 删除什么

1. 新增脏区集只读导出接口（供探针）：遍历当前帧 `dmg[]` 矩形列表，不得在调用方栈上复制大数组。
2. 保留 S1 小数组 + S5 溢出包围盒升级；不引入第二份 damage 静态表。
3. 删除任何组件内自管的「脏矩形小列表」（若后续发现），统一进 compose 集合。

---

## 4. D4 光标独立平面

### 4.1 规格

1. 光标不参与块树、不进入块脏位体系；光标在独立平面上合成。
2. 光标移动一帧内只做两件事：
   - 把**上一帧光标矩形**加入 damage（恢复其下 underlying 像素）；
   - 在新位置画光标箭头（后端精灵路径回拷）。
3. 光标移动不得触发整块/整树重绘；上一帧光标矩形按光标尺寸（12×12，含热点偏移）单独成条 damage。
4. 接口（新增内部入口）：

```c
/* 每帧合成末尾调用；内部记录上一帧光标矩形并入本帧 damage，再令后端精灵画新位置。
 * 光标矩形不经过块树脏位。 */
void gui_cursor_frame(int mx, int my);
```

### 4.2 现存散点

| # | file:line | 现状 | 问题 |
|---|---|---|---|
| C1 | `compose.c:385-388` | 每帧 `mouse_get_state(&mx,&my,&btn)` 后 `be->mouse_cursor(mx, my, 1)` 直接画光标 | 无独立光标平面：没有保存/恢复上一帧光标矩形，旧箭头位置依赖 damage 兜底擦除；光标区残留归不到块脏位 |
| C2 | `compose.c:391-395` | 影子 → LFB 只回拷 `dmg[]` 矩形 | 光标旧位若不在 damage 内，旧精灵像素可能残留 |

### 4.3 要删除 / 新增什么

1. 新增 `gui_cursor_frame()`：首帧记录光标矩形；后续帧先把旧矩形并入 damage，再画新位置。
2. `compose.c:385-388` 改为调用 `gui_cursor_frame(mx, my)`，删除直接 `be->mouse_cursor` 裸调用。
3. 光标矩形不计入块树 `paint_list`（`compose.c:159-165` 收集路径不含光标）。

---

## 5. D5 关闭 / 销毁路径标脏

### 5.1 规格

1. **detach 之前**必须先标脏：在 `b_remove()` 摘树前，按「块矩形 ∪ 阴影外扩边 ∪ 焦点框 ∪ 子块弹出部分 ∪ 相交同层兄弟矩形」取并集标脏。
2. 标脏矩形必须覆盖块本体之外的外扩视觉：阴影/光晕外扩（HALO_PAD 口径，`compose.c:36-39`）、
   hover/focus 描边、逃逸出本体的 VISIBLE 子块。
3. 两阶段销毁（leaving）期间，释放矩形在 detach 当帧进入 damage；旧像素由背景/下层块同帧补齐，不留待下一帧。
4. 批量关闭 / 会话复位：每个实例关闭都走同一标脏口径；整屏清空只作为会话级兜底，不能替代逐矩形标脏。

### 5.2 现存 close 路径散点

| # | file:line | 现状 | 缺口 |
|---|---|---|---|
| X1 | `notepad.c:220-232` | `gui_notepad_close()` 摘树前快照 `pr->x/y/w/h`，`gui_mark_dirty_union(0, rx,ry,rw,rh)`（`231`） | 本体矩形已并兄弟；未显式纳入阴影外扩/焦点框 |
| X2 | `term.c:329-353` | `t_close_inst()` 快照根矩形，`gui_mark_dirty_union(0, …)`（`352`） | 同 X1；终端自绘体块的弹出/滚动部分未单独核算 |
| X3 | `filemgr.c:289-311` | `fm_close_inst()` 快照根矩形，`gui_mark_dirty_union(0, …)`（`310`） | 同 X1 |
| X4 | `browser.c:862-870` | `br_close_subtree()` 快照并 `gui_mark_dirty_union(0, …)`（`869`） | 同 X1；位图/图像缓存释放区域未并入 |
| X5 | `browser.c:1145-1163` | `br_close_inst()` 快照后 `gui_mark_dirty_union(0, …)`（`1163`） | 同 X4 |
| X6 | `settings.c:146-155` | `gui_settings_close()` 快照并 `gui_mark_dirty_union(0, …)`（`154`） | 同 X1 |
| X7 | `images.c:246-257` | `gui_images_close()` 快照并 `gui_mark_dirty_union(0, …)`（`256`） | 同 X1；图像缓冲外扩未并入 |
| X8 | `canvas.c:252-260` | `gui_canvas_close_all()` 快照并 `gui_mark_dirty_union(0, …)`（`259`） | 画布子矩形脏区在关闭时未汇总进释放矩形 |
| X9 | `chrome.c:1652-1659` | `gui_menu_close()` 仅 `b_remove(menu_root)` + 清状态，**无显式标脏** | 缺口：菜单矩形 ∪ 相交兄弟未并集；只靠 `b_remove` 回标父树（见 X13），遮罩/弹出行旧像素可能残留 |
| X10 | `sak.c:99-108` | `sak_close()` 对 dim/panel 两次 `b_remove`，两次 `gui_presence_sweep`，**无标脏并集** | 缺口：模态遮罩整框与面板矩形未显式进 damage；依赖 sweep 后重绘 |
| X11 | `popover.c:170-177` | `dismiss_pop()` `b_remove` 后 `gui_mark_dirty(gui_root_block()->id)`（`176`） | 整根粗标脏，未按浮层矩形 ∪ 相交兄弟细分；过量重绘且未含锚点附近弹出部分 |
| X12 | `term.c:635-644` | `gui_term_reset()` 循环 `b_remove`，**无标脏并集** | 会话复位路径；依赖 `gui_begin` 整屏 `gfx24_clear`（`compose.c:582`）兜底 |
| X13 | `desc.c:219-232` | `b_remove()`：`mark_leaving` 先清 `dirty_layout/dirty_paint`（`213-214`），再 `gui_mark_dirty(parent->id)`（`230-231`） | 只标父子树；不含相交同层兄弟、不含阴影外扩；leaving 块自身旧矩形未进 damage 并集 |

### 5.3 要删除 / 补齐什么

1. X9 `chrome.c:1652-1659`：关闭前补 `gui_mark_dirty_union(menu_root, mr->x, mr->y, mr->w, mr->h)`（含菜单阴影/弹出行）。
2. X10 `sak.c:99-108`：dim 层与 panel 分别快照矩形，`gui_mark_dirty_union` 并集后再 `b_remove`。
3. X11 `popover.c:176`：整根粗标脏改为按浮层矩形 ∪ 相交兄弟的 `gui_mark_dirty_union`。
4. X12 `term.c:635-644`：复位循环内逐实例走 close 标脏口径；禁止只靠整屏 clear 兜底。
5. X13 `desc.c:219-232`：`b_remove` 在 detach 前把块矩形（含 HALO_PAD 外扩）并入 damage 候选；
   父树标脏与兄弟并集分工明确，不留「无人负责的旧像素」。
6. X1–X8：释放矩形补阴影外扩 pad 与焦点/hover 描边带；可复用 `dmg_add_pad` 同口径外扩量。

---

## 6. D6 残留归因与前后对照断言

### 6.1 归因条款

- **「close 帧残留」**（关后面板/菜单/浮层原地留下旧像素、边框、文字残影）一律归因到
  D1（标脏入口被绕过）+ D5（detach 前释放矩形标脏缺口）；不允许记为「绘制层 bug」另立修复项。
- **「光标区残留」**（移动后旧箭头位置留墨、新位置旁有上一帧残影）一律归因到 D4
  （无独立光标平面、旧光标矩形未进 damage）。
- 两类残留不得归到布局或几何问题；先核对对应标脏矩形是否进入本帧 damage 集合。

### 6.2 修复前后对照断言

**关闭路径断言**

1. 前置：干净桌面基线帧，记录待关闭块矩形 `R = (rx, ry, rw, rh)` 及其下层块/底色基线像素。
2. 动作：触发关闭（关闭按钮 / Esc / 点外 dismiss），等一帧合成完成。
3. 修复后断言：
   - `R` 矩形内逐像素（按 4px 采样网格）== 桌面底色，或 == 下层窗口在该坐标的基线像素；
   - `R` 外扩 HALO_PAD 带（L10/T10/R16/B16）内无块边框/文字/阴影像素残留；
   - `stat_damage_rects()` 非 0，且 damage 集合覆盖 `R`（D3 导出接口可读）。
4. 修复前反例：`R` 内残留旧面板底色/标题文字；damage 集合不含 `R` 或只含块本体、漏外扩带。

**光标路径断言**

1. 前置：记录光标初始位置 `(mx0, my0)` 与该矩形 underlying 基线像素。
2. 动作：注入鼠标移动到 `(mx1, my1)`，一帧后采样。
3. 修复后断言：
   - 旧光标矩形（`(mx0,my0)` 12×12）内像素 == underlying 基线，无箭头墨迹；
   - 新光标位置箭头可见；光标移动帧 damage 仅含旧矩形 + 新矩形两条（不含整屏/整块）。
4. 修复前反例：旧位留箭头残影；光标移动触发整树重绘或旧位无人擦除。

### 6.3 探针口径

- 复用 `gui_inject_press/release_at`（`input.c:588-591`）触发真实关闭路径；
  像素取点 `gfx24_getpx`（样例 `cap2p_render.c:210-217`）；
  damage 矩形清单经 D3.3 新增导出接口读取比对。

---

## 7. 禁止条款汇总

1. 禁止 paint/input/render/组件路径绕过 `gui_mark_dirty` / `gui_mark_dirty_union` 直写脏位（D1.1）。
2. 禁止在 paint 原语层之外直接调 `gfx24_putpx/gfx24_rect/gfx24_blit*` 写像素（D1.2-P3）。
3. 禁止组件自管脏矩形列表；脏区只进 compose 统一集合（D3.1）。
4. 禁止在栈上分配大块 damage/像素数组；禁止 `.bss` 放大静态脏区表（D3.1）。
5. 禁止光标进入块树脏位体系；光标移动不得触发整块重绘（D4.1）。
6. 禁止 detach 后再补标脏；释放矩形必须在摘树前并入 damage（D5.1）。
7. 禁止用整屏 `gfx24_clear` 替代逐实例关闭标脏（会话级兜底除外，`compose.c:582`）。

---

## 8. 缺陷归因表

| # | 缺陷 | 条款号 | file:line | 修复归属阶段 |
|---|---|---|---|---|
| D-01 | 滚轮滚容器直写脏位，未走标脏入口，相交兄弟可能残留 | D1.1 / D1.2 | `input.c:275` | P1 |
| D-02 | 滚动条按下/拖动直写脏位 | D1.1 / D1.2 | `input.c:298`；`input.c:376` | P1 |
| D-03 | 拖拽收尾直写 `dirty_layout/dirty_paint`，未做兄弟并集 | D1.1 / D2.1 | `input.c:452-453` | P1 |
| D-04 | hover 切换逐节点直写脏位，未走 union 入口 | D1.1 / D1.2 | `input.c:511`；`input.c:515` | P1 |
| D-05 | 终端各输出点直写脏位，未标相交兄弟 | D1.1 / D1.2 | `term.c:289`、`313`、`316`、`426`、`494`、`541`、`616` | P1 |
| D-06 | 记事本编辑/光标移动直写脏位 | D1.1 / D1.2 | `notepad.c:149`；`notepad.c:370`；`notepad.c:382` | P1 |
| D-07 | 浏览器状态/地址栏/实例切换直写脏位 | D1.1 / D1.2 | `browser.c:397`、`413`、`903`、`1062`、`1066`、`1115`、`1202`、`1227`、`1310` | P1 |
| D-08 | 文件管理器刷新/选中/重命名直写脏位 | D1.1 / D1.2 | `filemgr.c:97`、`223`、`281`、`284`、`344`、`467` | P1 |
| D-09 | 设置选项切换直写脏位 | D1.1 / D1.2 | `settings.c:120` | P1 |
| D-10 | 图像查看器翻图/打开直写脏位并直写几何 | D1.1 / D1.2 | `images.c:221`、`275`、`320` | P1 |
| D-11 | 桌面条目/菜单行/时钟/选中态逐节点直写脏位 | D1.1 / D1.2 | `chrome.c:215`、`996`、`1009`、`1010`、`1313`、`1345`、`1513`、`1692`、`1695`、`3842`、`3851`、`3857` | P3 |
| D-12 | 输入框键入直写脏位 | D1.1 / D1.2 | `inputbox.c:141` | P1 |
| D-13 | 浮层导航选中行直写脏位 | D1.1 / D1.2 | `popover.c:236` | P3 |
| D-14 | 画布绘制后整标脏，未走子矩形脏区通道 | D1.1 / D1.2 | `canvas.c:142`、`176`、`184` | P3 |
| D-15 | 动画帧直写脏位 | D1.1 / D1.2 | `anim.c:155` | P3 |
| D-16 | damage 统计只有矩形数/面积计数，脏区集合不导出，探针无法逐矩形断言 | D3.1 / D3.2 | `compose.c:202-209`；`compose.c:220-221` | P3 |
| D-17 | 光标无独立平面：旧光标矩形未并入 damage，旧位可能残留箭头墨迹 | D4.1 / D4.2 | `compose.c:385-388`；`compose.c:391-395` | P1 |
| D-18 | 开始菜单关闭无显式标脏并集，菜单/弹出行旧像素残留 | D5.1 / D5.2 | `chrome.c:1652-1659` | P1 |
| D-19 | SAK 模态关闭只摘树不标脏并集，遮罩/面板残留 | D5.1 / D5.2 | `sak.c:99-108` | P3 |
| D-20 | 浮层 dismiss 整根粗标脏，未按浮层矩形细分，过量重绘且漏锚点弹出部分 | D5.1 / D5.2 | `popover.c:176` | P3 |
| D-21 | 终端会话复位逐实例摘树不标脏，依赖整屏 clear 兜底 | D5.1 / D5.2 | `term.c:635-644`；兜底 `compose.c:582` | P3 |
| D-22 | `b_remove` 只标父子树，不含相交兄弟与阴影外扩；leaving 块旧矩形未进 damage | D5.1 / D5.2 | `desc.c:213-214`；`desc.c:230-231` | P1 |
| D-23 | 各组件 close 释放矩形未含阴影外扩/焦点描边带 | D5.1 / D5.2 | `notepad.c:231`；`term.c:352`；`filemgr.c:310`；`browser.c:869`；`browser.c:1163`；`settings.c:154`；`images.c:256`；`canvas.c:259` | P3 |
| D-24 | VISIBLE 子块移动只置父块 `dirty_paint`，未走 union 入口纳入父矩形 damage | D1.1 / D2.1 | `input.c:426` | P1 |

## 附则 D（P3 落地）：`cv_dirty` 例外通道的限定与 damage 观测口径

### D1 `cv_dirty` 只服务画布块（写死，不留第二入口）

`cv_dirty` / `cv_dirty_rect` / `cv_dirty_clear` **仅服务 `BLK_CANVAS` 画布块**的独立子矩形脏位语义（`canvas.c` 内部脏区并集，`paint.c` 的 `BLK_CANVAS` 分支消费）。**除画布块及其自测探针外，任何组件、布局、输入、合成路径不得调用 `cv_dirty` 标脏**；非画布块的标脏只能走 `gui_mark_dirty` / `gui_mark_dirty_union` 两个合法入口。

CE 侧 `cv_dirty` 仅允许作用于 `b_canvas` 创建的块；作用于其他块类型时**静默忽略并打点告警**（不允许静默生效，否则等于开放第三条标脏通道）。

判据：P3 收口后 `grep -rn "cv_dirty" kernel_v25/src/gui` 只应命中 `canvas.c`（定义与并集实现）、`paint.c` 的 `BLK_CANVAS` 分支（消费侧）、`chrome.c` 的画布自测探针、`gui.h`/`gui_int.h` 声明；命中数增加即为新增旁路，门禁判 RED。

### D2 damage 必须是**可观测集合**，且面积口径冻结

- 一帧的 damage 必须能只读导出为矩形集合（`gui_damage_export(int *n, struct gui_dmg_rect *out, int cap)`，读合并后最终提交的那组），并支持开关式串口转储 `DMG: rects=<n> rect0 x=.. y=.. w=.. h=.. area=<total>`。
- **口径冻结（不得因收口而变）**：首帧 `area=480000 / rects=1`；拖拽帧 `detail damage_area=768 / damage_rects=1`；安静帧 `rects=0 / area=0`。这三个数变了就说明改的是合并/提交语义而不是写点收敛，必须解释或回滚。
- `area` 口径 = 各矩形 `w*h` 求和、不做交叠去重（与帧末统计同口径）。

### D3 每收口一类脏写，必须配一条残影证据

| 类别 | 证据 | 判据 |
|---|---|---|
| 关窗残影 | 关窗后帧 vs 关窗前帧逐像素 | 差集非基线像素 = 0（`REGION_CLOSE` 已具备） |
| 滚动残影 | 滚动区内旧文本残留扫描 | 滚动区非基线像素 = 0（待 P3 收口批补） |
| 拖拽旧位 | drag 探针 | `damage_rects=1 / damage_area=768 / b_same=1` 收口后不变大 |
| 光标平面（后批） | 光标移动后旧热点邻域 + 整帧 blit 面积 | 旧位置被底层像素覆盖；拆平面后整帧 blit 面积**不得变大** |
### D4 `mark_subtree_paint()` 是**第四条正式入口**（登记，不折进 union）

`mark_subtree_paint(block*)`（`compose.c:496` 附近，配合 `compose.c:486`）语义与另外三个入口**不同**，因此不并入 `gui_mark_dirty_union`：

| 入口 | 语义 | 矩形粒度 |
|---|---|---|
| `gui_mark_dirty(id)` | 标一个块重绘 | 块整框 |
| `gui_mark_dirty_union(b, x,y,w,h)` | 标块内子矩形重绘（并集合并） | 子矩形 |
| `cv_dirty(...)` | 画布块独立子矩形脏位（附则 D1，画布专用） | 画布子矩形 |
| **`mark_subtree_paint(b)`** | **整子树强制重绘，不做矩形并集、不按脏位裁剪** | 子树所有块整框 |

- 它可以存在，但**必须按上表理解**：调用后该子树每块都进绘表，代价是面积，收益是"新子树第一次出现一定上屏"。
- 判据：`mark_subtree_paint` 的调用点必须可枚举且带理由注释；新增调用点须在本节登记，未登记即为隐形旁路（P3 收口后不允许）。
- **可验证判据（父代理口径）**：`grep -rn "mark_subtree_paint" kernel_v25/src/gui/*.c | wc -l` **恒等于本节登记数**（登记表见下）。新增一处而未改登记表，即判 RED；登记表与实际不符，同判。
- **demo 夹具不得照抄真路径写法**：`chrome.c` 那批成对 `layout_run()` + `mark_subtree_paint(root)` 的探针夹具，必须在调用点显式标注「夹具，非运行期路径」，否则后人会把夹具当合法样板再长出一处真旁路——这是本条要防的具体事故，不是洁癖。

| 登记序 | 位置 | 类型 | 理由 |
|---|---|---|---|
| 1 | `chrome.c:1278-1281`（`tb_rebuild`） | 运行期真路径 | 重建任务栏子树需手动落几何，布局会清脏位，故整棵补标 |
| 2 | `chrome.c:3548-3549`（`mw ovl`/`open2` 探针） | 探针夹具 | 探针自造块不上屏，整棵补标（已在 HISTORY 记为易错点） |
| 3 | `chrome.c` 185–757 一带成对夹具 | 探针夹具（**P3-b3 待逐处标注/收编**） | 同上；收编后并入上表逐条登记 |

- **已知补偿点（必须一并处理）**：`chrome.c` 至少两处在手动 `layout_run()` 之后靠 `mark_subtree_paint` 把新子树整棵标脏。根因是"手动 `layout_run()` 会清 `dirty_layout`/脏位，于是必须手工补标"。这两处应在 P3 收口批中改为：不得手动 `layout_run()` 后再补标，而是让 setter/声明路径自然产生脏位；若确实必须手动布局，则必须在调用点写明"此处手动 layout 会清脏，故补 `mark_subtree_paint`"并登记。
### D4 修订（P3-b3 落地，2026-11-29 20:35）

实际落地结果比"登记为第四条入口"更收敛，按事实改写：

| 事实 | 值 |
|---|---|
| `grep -rn "mark_subtree_paint" kernel_v25/src/gui/*.c` | **5 行，全部在 `compose.c`**（`:513` 定义 + `:517` 递归 + `:564/:570/:579` 三个入口内部调用） |
| `chrome.c` 内直接调用 | **0**（原 `chrome.c:213-218` 的本地重复实现已删） |
| 对外的标脏入口 | 仍只有三个：`gui_mark_dirty` / `gui_mark_dirty_union` / `cv_dirty`（画布例外，D1） |

- 结论：`mark_subtree_paint` **不是第四条对外入口**，而是 `gui_mark_dirty` / `gui_mark_dirty_union` 的**内部实现细节**（`static`，只在 `compose.c` 内被调用）。这比"登记为并列入口"更好——它不再是任何组件可绕开的通道。
- 语义保留：整子树强制重绘、不做矩形并集（与 `gui_mark_dirty_union` 的子矩形合并不同），但只由两个合法入口间接触发。
- 判据更新：`grep -rn "mark_subtree_paint" kernel_v25/src/gui/*.c | wc -l` **恒为 5 且文件集合 ⊆ {compose.c}**；出现其他文件命中即为旁路回潮，判 RED。
- `chrome.c` 侧 18 处 `layout_run()` 成对调用点已逐处标注「夹具，非运行期路径」（清单见 `artifacts/gui-p3b/INDEX.md §8.2`）；运行期真路径只剩 `tb_rebuild`。
### D5 z 赋值的唯一计数口径（锚定标识符，2026-11-30 定）

`(.z|->z)` 在 ERE 下是"任意字符 + z"，会把 `icon_sz = 16`、`sel_z = menu_sel`、`e2_z = 0` 一并吞进去，据此计数会虚高一倍以上（曾量出 58/24，真实值 21/4）。**判 z 只用这条锚定式**：

```
grep -rnE '([A-Za-z_][A-Za-z0-9_]*)(\.|->)z *= *' kernel_v25/src/gui | grep -v '=='
```

- 基线（2026-11-30）：`8ce3e44` 全树 **24** / `chrome.c` **7**；`83f8e16`（P4-C0b 删三条图标行序 z 后）全树 **21** / `chrome.c` **4**。
- 任何批次声称"z 写点减少"，必须贴这条口径的前后两个数字，否则不予采信。
- 同族提醒：其它字段（脏位、几何、焦点）的写点统计也要锚定标识符，别用"任意字符 + 字段名"的松式 grep。
