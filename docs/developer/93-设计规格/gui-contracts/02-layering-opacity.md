# 契约 02 · 层叠与不透明体（Layer / Z / Opaque Body）

| 项 | 内容 |
|---|---|
| 状态 | Draft v1，可实现规格（非散文说明） |
| 范围 | `kernel_v25` GUI 子系统：层归属、显式 z、绘制顺序、不透明底规则、裁剪栈与层逃逸 |
| 上游规格 | `docs/developer/93-设计规格/gui/块化GUI-设计规格.md` §1/§5（数据模型、层枚举、幂等投影）；`docs/developer/93-设计规格/gui/块化GUI-v2-规格.md` §3.0/§3.2（三级落点、层高于父层不受父框裁剪）、§5（脏区） |
| 冻结对象 | 本契约只规定口径与门禁断言；本轮不改 `kernel_v25/` 源码、不构建、不提交 |
| 术语 | 沿用既有规格：块（block）、层（layer）、z（层内相对序）、裁剪栈（clip stack）、不透明体（opaque body）、损伤区（damage） |

> 编号约定：条款号 `02-Cx.y`；每条条款下挂「现存散点」，散点格式 `file:line`，
> 行号均经 grep / 通读核实。阶段归属见文末「缺陷归因表」：P2 = 布局与容器，
> P3 = 交互完整度，P4 = 系统层（z-order / 多窗口）。

---

## 1. 字段归属（谁持有层序与可见性）

### 02-C1.1 层序字段只挂在块上

- 块的层序归属字段为 `block.layer`（`uint16_t`）、`block.z`（`int32_t`）、
  `block.visible`、`block.inert`、`block.overflow`、`block.alpha`；不存在第二份
  「容器级 z 表」或「会话级层序」副本。
- `blk_spec.layer / blk_spec.z` 是声明入口；提交期由 `desc.c` 镜像到块，禁止在
  绘制期再改写层序字段（除本契约 02-C2.2 列出的唯一提升入口）。

**现存散点**
- `kernel_v25/include/gui/block.h:99-106`：层枚举 `BG=0 / CONTENT=100 / WORK=200 / CHROME=3000 / OVERLAY=4000 / TOAST=5000`；`:216-218` `layer/z/visible/focusable/focused/inert`；`:226` `overflow`；`:239` `alpha`；`:268` `pix_opaque_only`。
- `kernel_v25/src/gui/desc.c:35`：`b->z = s->z;`（声明 → 块的唯一镜像点）。

### 02-C1.2 层枚举取值冻结

- 层值只允许取 02-C1.1 枚举内的值；`CHROME / OVERLAY / TOAST` 属于「层高于父级」
  的浮层类，其裁剪口径见 02-C5。
- 禁止组件自造层号（如把任务栏子块挂到 `LAYER_WORK` 之下又期望盖过任务栏）。

**现存散点**
- `kernel_v25/src/gui/chrome.c:101-103`：`spec_panel` 按层派生 `role_bg`：BG→ROLE_BG，CHROME/OVERLAY→ROLE_BAR，其余→ROLE_PANEL。
- `kernel_v25/src/gui/term.c:371`、`browser.c:908`、`filemgr.c:368`、`notepad.c:259`：应用根块一律 `LAYER_WORK`；`chrome.c:1376 / 1386 / 1397 / 1402`：任务栏与其子块一律 `LAYER_CHROME`。

---

## 2. 显式 z：声明决定，禁止隐式递增兜底

### 02-C2.1 z 由声明决定

- 块的 `z` 初值只能来自 `blk_spec.z`（经 `desc.c` 镜像）；未声明时 `z = 0`。
- 同层内排序键为 `(z 升序, id 升序)`，稳定排序：z 相同的两块，`block.id` 较小者
  先画；id 相同不可能（块表全局唯一 id，`block.h:19`）。
- 同 z 平局**不许**依赖挂树先序作为隐式次序；先序只用于收集阶段的原始顺序，
  排序后必须被 `id` 平局键固定。

**现存散点**
- `kernel_v25/include/gui/block.h:119-120`：`blk_spec.layer / z` 声明字段。
- `kernel_v25/src/gui/compose.c`：`sort_paint()` 稳定插入排序，现键见 §9 **02-C9.6**（结构序 → layer ↑ → z ↑ → id ↑）；`collect()` 先序入表仅作原始收集顺序。

### 02-C2.2 唯一允许改写 z 的入口

- 运行期提升某实例到同层最前，只允许走唯一入口：

  ```c
  /* compose.c 既有入口，语义按本契约冻结；签名不变。 */
  void gui_raise_to_front(block_id id);
  ```

  语义：把目标块摘挂回同一父链末尾，并将其**显式 z 置为同层当前最大声明 z + 1**；
  不允许全量重排同层其他块的 z（现状 `reorder_z()` 全量赋 0..n-1 属禁止路径，见 D-02-02）。
- 另一入口为声明期 API：`b_set_props(id, spec)` 允许显式改写 `z`（走 `desc.c` 镜像），
  不得在回调里直接写 `b->z`。

**现存散点**
- `kernel_v25/src/gui/compose.c:514-522`：`gui_raise_to_front()` 现状 = `tree_detach` + `tree_attach` 回挂 + `reorder_z()` 全量重排 + 整树标脏。
- `kernel_v25/src/gui/compose.c:491-501`：`reorder_z()` 按先序把同层 z 重赋为 0..n-1（隐式重排，禁止保留）。
- `kernel_v25/src/gui/gui_int.h:34`：`gui_raise_to_front` 内部声明。

### 02-C2.3 禁止隐式 max+1 兜底

- 禁止在「新建实例」路径上调用「扫同层取最大 z + 1」作为 z 的隐式兜底；新建实例
  的 z 必须来自显式声明（默认 0，或由调用方在 spec 中给定）。需要置前的新实例，
  在挂树后显式调用 02-C2.2 的提升入口。
- `layer_max_z(layer)` 只允许作为调试/探针读取口径，禁止作为 z 赋值来源。

**现存散点（待删隐式递增点）**
- `kernel_v25/src/gui/compose.c:460-467`：`layer_max_z()` 扫块表取同层最大 z。
- 隐式 max+1 赋值点：`kernel_v25/src/gui/term.c:381`（终端）、`kernel_v25/src/gui/notepad.c:271`（记事本）、`kernel_v25/src/gui/filemgr.c:377`（文件管理器）。
- `kernel_v25/src/gui/browser.c:906-913`：浏览器根块走 `br_panel` 默认 `z=0`（`browser.c:220`），未做 max+1；四组件口径不一致，属同类缺口 D-02-06。

### 02-C2.4 兄弟与子块的 z 归属

- 子块的 z 只在**自身所在层**内参与排序；子块不继承、不复用父块的 z。
- 同容器内兄弟需要固定相对次序时，由声明 z 给出（如列表行 `z = i`），禁止靠
  「后挂树的兄弟自然压过先挂兄弟」的先序副作用。

**现存散点**
- `kernel_v25/src/gui/tree.c:16-27`：`tree_attach()` 只挂兄弟链尾，不分配、不改写 z。
- 兄弟显式 z：`kernel_v25/src/gui/chrome.c:1142`（桌面条目）、`:1158`（图标）、`:1169`（标签）；`kernel_v25/src/gui/filemgr.c:149`（列表行）；`kernel_v25/src/gui/settings.c:206`；`kernel_v25/src/gui/sak.c:89`。
- `kernel_v25/src/gui/chrome.c:1158` 注释：「与容器同 z：合成按 layer→z 升序，父先序在前，底色才不会盖掉子块」——**该表述已过时**：结构序现由 §9 02-C9.6 的祖先判据强制保证，不再依赖「先序碰巧父在前」。

### 02-C2.5 门禁断言（z 口径）

- A1：全量 rebuild 与增量 commit 后，同层块按 `(z asc, id asc)` 排序结果一致（幂等投影，对齐 v1 §1 投影规则）。
- A2：扫描全块表，新建路径上不存在 `layer_max_z(...) + 1` 形式的 z 赋值（静态检查门禁）。
- A3：两块同层同 z 时，绘制先后与先序无关，只由 `id` 升序决定；探针构造同 z 兄弟互换挂树顺序，帧像素 diff = 0。
- A4：`gui_raise_to_front(id)` 前后，除目标块外，其他块的 `z` 字段值不变。

---

## 3. 绘制顺序：按 (layer, z) 的统一层序

### 02-C3.1 单一收集入口，层序跨子树合并

- 整帧只有一棵根树（`gui_root_block()`）；chrome 子树（任务栏/开始菜单）与 content
  子树（桌面图标/应用面板）都是根的后代，**不存在第二棵独立根树**。
- 收集阶段从根树先序遍历一次，把所有 `visible=1` 的块放进同一 `paint_list`；
  排序在**收集之后**统一做，禁止按「chrome 树画一遍、content 树再画一遍」分两轮。

**现存散点**
- `kernel_v25/src/gui/compose.c:307-308`：`collect(gui_root_block()); sort_paint();`；`:159-165` `collect()` 递归先序，`visible` 判断在收集点。
- `kernel_v25/src/gui/tree.c:11`：静态根节点 `root_node`；`:14` `gui_root_block()`；`kernel_v25/src/gui/compose.c:148-150` `paint_list[256]` 平面缓冲。

### 02-C3.2 遍历与绘制的先序/后序口径

- 排序后 `paint_list` 的顺序即绘制顺序：`layer 升序 → z 升序 → id 升序`。
- 递归绘制 `paint_node()` 为**先序**：先画本块 body，再按兄弟链依次递归子块；
  子块 body 落在父 body 之上。
- damage 重合成第二遍是**平面遍历**：对每条损伤矩形，按已排好的 `paint_list`
  顺序逐节点调用 body-only 绘制，不再走递归父子压栈顺序；祖先裁剪框由
  `paint_node_body_clipped()` 沿父链压栈补齐。

**现存散点**
- `kernel_v25/src/gui/paint.c:1066-1097`：`paint_node()`：`paint_node_body(b)`（1071）→ 压自身裁剪框（1075-1076）→ 兄弟递归（1079-1087）→ 弹栈。
- `kernel_v25/src/gui/compose.c:352-375`：damage 矩形循环；`:368-373` 按 `paint_list` 顺序调 `paint_node_body_clipped(b)`；`kernel_v25/src/gui/paint.c:1123-1145` body-only 祖先链压栈；`:1102-1119` 递归路径压栈版本。

### 02-C3.3 多子树在同一层序里的排位

- 不同子树（如任务栏子树 vs 应用面板子树）在 `paint_list` 中按同一 `(layer, z, id)`
  键混排；子树根的层归属决定整棵子树的基准层，子块在父层之上抬层时按 02-C5 逃逸。
- 命中测试顺序与绘制顺序同真：`layer 降序 → 深度降序 → z 降序`，首个框内可命中
  块返回；层序口径与 02-C3.2 一致，不允许命中表另排一套顺序。

**现存散点**
- `kernel_v25/src/gui/input.c:136-159`：`hit_test()` 选择排序，键 `layer 降序 → 深度降序 → z 降序`（`:143-146`）。
- `kernel_v25/src/gui/input.c:124-133`：`hit_collect()` 从根树先序收集，`inert` 跳过（`:126`）。

### 02-C3.4 光标不进块树层序

- 鼠标光标在整帧合成结束后统一绘制，不占 `paint_list`、不参与 layer/z 排序、
  不产生 damage；光标压在所有块之上。

**现存散点**
- `kernel_v25/src/gui/compose.c:385-388`：damage 回拷之后 `mouse_get_state` + `be->mouse_cursor(mx, my, 1)`。
- `docs/developer/93-设计规格/gui/块化GUI-设计规格.md:120`：光标口径（save/restore 精灵机制，不参与块树）。

### 02-C3.5 门禁断言（绘制顺序）

- B1：同一帧 `paint_list` 相邻节点满足 `(layer_i < layer_j) || (layer 相等 && (z_i < z_j || (z 相等 && id_i < id_j)))`。
- B2：任务栏子树全部节点的 `layer == LAYER_CHROME`，应用根块全部 `layer == LAYER_WORK`；整帧不存在 content 子树节点排在任务栏节点之前的样本。
- B3：damage 第二遍重画后，损伤矩形内像素与全量重绘同坐标一致（顺序同真）。

---

## 4. 不透明体规则：谁画底、谁被盖

### 02-C4.1 容器默认不画不透明底盖子

- 容器分支（`BLK_COLUMN / ROW / STACK / FREE / ROOT`）**默认不画 body 底色**；
  只有显式声明了 `bg` 或 `role_bg` 时才 `body_fill()`。
- 容器不允许为了「盖住子块」或「兜底清底」而隐式铺一层不透明底色；兜底清底属于
  damage 预填职责（02-C4.4），不是容器 body 职责。

**现存散点**
- `kernel_v25/src/gui/paint.c:1034-1040`：容器分支 `if (b->st.bg || b->st.role_bg) body_fill(b, bg);`——无声明则不画底。
- `kernel_v25/src/gui/paint.c:854-864`：`body_fill()` 分发 cap2 圆角 / calm 圆角 / 直角 `gui_fill_rect`。
- `kernel_v25/src/gui/paint.c:866-893`：`body_border()` 描边路径；描边不负责铺底。

### 02-C4.2 叶子 / 控件按显式 bg 画底

- `BLK_RECT`：恒画 `body_fill(bg)`，有描边再画边。
- `BLK_TEXT`：仅当 `bg != 0` 才先铺底，再画文本。
- `BLK_BUTTON`：画按钮底色（聚焦反色）+ 描边 + 图标/文字；`BLK_INPUT`：铺底 + 描边。
- `BLK_POPOVER`：浮层本体显式 `bg || role_bg` 才铺底，再画描边。
- 位图类（`IMAGE / SURFACE / CANVAS`）按自身像素 blit，不额外铺容器底色。

**现存散点**
- `kernel_v25/src/gui/paint.c:977-981`：`BLK_RECT` 铺底 + 描边；`:982-986` `BLK_TEXT` `if (bg) body_fill(...)`；`:1014-1027` `BLK_BUTTON` 聚焦反色（1016）+ body_fill（1017）+ 描边 + 图标 + 文字；`:1029-1033` `BLK_INPUT` 铺底 + 描边；`:1041-1046` `BLK_POPOVER` 显式底色 + 描边；`:987-1010` `IMAGE/SURFACE/CANVAS` blit 路径。

### 02-C4.3 不透明块作为合成优化边界

- 一块 `alpha` 未声明（≡255）且底色不透明的块，其矩形区域内可作为合成优化边界：
  后续同层/低层像素被该块整块覆盖，合成时不要求先清底、不要求逐像素保留父表面。
- 半透明块（`alpha` 1..254）、圆角角外 cov=0 区域、`OVF_VISIBLE` 逃逸部分**不**
  构成覆盖边界；这些区域必须保留父表面原值，不得用块色整块覆盖。

**现存散点**
- `kernel_v25/include/gui/block.h:239`：`alpha` 字段；`:155-156` spec 镜像（0=未声明 ≡255）；`kernel_v25/src/gui/paint.c:855` `body_fill()` 在 `cap2_shape_declared(b) || b->alpha` 时走 cap2 混合路径。
- `kernel_v25/src/gui/gui_int.h:116-121`：`blk_alpha_of()`、`blk_cov()`、`blk_px_blend()` 覆盖率合成接口。

### 02-C4.4 damage 预填是唯一清底兜底

- 每条损伤矩形在节点重画前，先以当前主题 bg 角色色填实整条矩形；无人落笔的区域
  只能是纯底色，不得保留上一帧内容（对齐 v1 §15.1 覆盖兜底）。
- 该预填发生在 damage 循环内、节点遍历之前；容器 body 不承担该兜底。

**现存散点**
- `kernel_v25/src/gui/compose.c:357-367`：损伤矩形预填 `gui_fill_rect(..., gui_active_style()->bg)`；`:360-366` 面积 ≤0 告警 `GUI:warn coveredskip`。
- `docs/developer/93-设计规格/gui/块化GUI-设计规格.md:270-283`：§15.1–15.3 损伤区覆盖兜底口径。

### 02-C4.5 任务栏 slot（容器）与按钮（叶子）的底盖关系

- 任务栏根行（`taskbar_id`）是 `LAYER_CHROME` 容器，按 `ROLE_BAR` 铺任务栏底；
  `tb_slot` 是其内部按钮容器行，同层同角色，**自身不另铺面板底**。
- 实例按钮是 `BLK_BUTTON` 叶子，显式 `role_bg = ROLE_PANEL` 铺按钮面板底，与任务栏
  bar 底拉开层次；按钮文字/图标画在按钮底之上。
- 绘制先后：任务栏 bar 底 → slot 容器（无额外底）→ 各按钮面板底 → 按钮文字/图标。
  按钮中心像素必须是按钮面板底（或聚焦反色），不得是任务栏 bar 底。

**现存散点**
- `kernel_v25/src/gui/chrome.c:1376-1381`：任务栏根行 `spec_panel(LAYER_CHROME, ...)`，`bleed=1`；`:1397-1400` `tb_slot = b_row(taskbar_id, &tb_s)`，gap=4，无独立 bg 声明；`:101-103` CHROME 层默认 `role_bg = ROLE_BAR`。
- `kernel_v25/src/gui/chrome.c:1263-1265`：按钮 `spec_panel(LAYER_CHROME, 0, 24, 1)` + `b.role_bg = ROLE_PANEL`；`:1273` `b_button(tb_slot, ...)` 挂入 slot。

### 02-C4.6 门禁断言（不透明体）

- C1：容器块采样自身内部区域，未声明 `bg/role_bg` 时不得出现与父表面不同的整块铺底色（三主题正反例）。
- C2：按钮中心像素 ≠ 任务栏 bar 底色（详见 02-C6.3 像素取样口径）。
- C3：半透明/圆角块角外 3×3 邻域保留父表面原值；不透明块内部区域无逐像素父表面读取依赖（优化边界成立）。

---

## 5. 层高于父层的块不受父框裁剪

### 02-C5.1 逃逸判定

- 子块满足下列任一条件即逃逸父框裁剪：
  1. `c->layer > b->layer`（层高于父级，CHROME / OVERLAY / TOAST 相对 WORK/CONTENT）；
  2. 子块自身 `overflow == OVF_VISIBLE`；
  3. 父块 `overflow == OVF_VISIBLE`。
- 其余情况（CLIP/SCROLL）子块几何、绘制、命中三处都不得超出父内容框（对齐 v2 §3.0 三级落点）。

**现存散点**
- `kernel_v25/src/gui/paint.c:1081-1083`：`escape = c->layer > b->layer || c->overflow == OVF_VISIBLE || b->overflow == OVF_VISIBLE;`。
- `kernel_v25/src/gui/paint.c:1084-1086`：escape 时先弹父裁剪框，递归后再压回。
- `kernel_v25/src/gui/paint.c:1113`、`:1135`：平面遍历压栈路径 `if (b->layer > p->layer) continue;`（浮层逃逸父框）。
- `kernel_v25/src/gui/input.c:110-117`：`hit_allowed()` 同口径：层高于祖先跳过框检查，VISIBLE 跳过，其余必须落在祖先框内。
- `docs/developer/93-设计规格/gui/块化GUI-v2-规格.md:100-104`：§3.2 硬天花板——根块永不溢出；层高于父层的块不受父框裁剪，层内仍按 z 序。

### 02-C5.2 裁剪栈交互

- 递归路径：父块 CLIP/SCROLL 时先压自身框入栈；逃逸子块绘制期间栈上不保留父框，
  绘制结束后按原深度恢复；SCROLL 额外压平移栈，滚动条 track/thumb 在平移栈之外画。
- 平面路径：沿父链自顶向下压祖先框，遇 VISIBLE 或层高于父级的祖先跳过该层框；
  退出时按记录的栈深度逐一弹回。
- 栈深度有上限 `CLIP_DEPTH`；超深链由调用方保证（现状链深 = 面板标题/工具行/列表等，远低于上限）。

**现存散点**
- `kernel_v25/src/gui/paint.c:1075-1078`：`clip_self` 判定 + `paint_clip_push` / `paint_trans_push`；`:1088-1091` `paint_trans_pop`，SCROLL 滚动条在平移栈外 `sb_paint`。
- `kernel_v25/src/gui/paint.c:1104-1118`：`paint_node_clipped()` 链栈 `chain[CLIP_DEPTH]` 与深度恢复；`:1127-1144` body-only 路径裁剪栈 + 平移栈分别恢复。

### 02-C5.3 悬浮 / 浮层 / 任务栏断言口径

- 悬浮球 / 徽标：`OVF_VISIBLE`，可越出父框绘制与命中；移出旧位置后旧像素由父底色补齐。
- 浮层（`BLK_POPOVER` / 开始菜单 `LAYER_OVERLAY`）：层高于父级，不受父框裁剪；
  浮层矩形内不得透出下层块像素或桌面透明洞（对齐 v1 §17.3）。
- 任务栏（`LAYER_CHROME`）：全出血贴底，`bleed=1` 忽略父级 padding；其子块在
  CHROME 层内按 z 序，不被桌面 WORK 层块覆盖。
- 根块（屏幕）永不溢出；任何子块不得越出屏幕矩形。

**现存散点**
- `kernel_v25/src/gui/chrome.c:1381`：任务栏 `taskbar->bleed = 1;`。
- `kernel_v25/include/gui/block.h:223`：`bleed` 字段定义。
- `docs/developer/93-设计规格/gui/块化GUI-v2-规格.md:21-23`：`OVF_VISIBLE` 语义（越界仍绘制、仍可命中）。
- `docs/developer/93-设计规格/gui/块化GUI-设计规格.md:387-391`：§17.3 overlay 不透明、与任务栏零相交像素。

### 02-C5.4 门禁断言（裁剪与逃逸）

- D1：`OVF_CLIP` 子块越界部分：像素为父表面原值、命中返回 0；`OVF_VISIBLE` 越界部分可画可点。
- D2：OVERLAY 菜单矩形内取样，不透出任务栏 bar 色或桌面 bg 洞；菜单矩形 ∩ 任务栏矩形 = 0 相交像素。
- D3：WORK 层面板被拖拽出自身旧框时，旧位置残留像素 = 0（损伤区兜底补齐）。

---

## 6. 缺陷归因：任务栏运行实例按钮被父容器底色盖住

### 02-C6.1 三类可能根因与对应条款

「任务栏运行实例按钮被父容器底色盖住」必须能归到下列条款之一，不允许笼统记为
「绘制顺序 bug」：

| 根因类别 | 判定口径 | 对应条款 |
|---|---|---|
| R1 z 隐式递增 / z 归属错误 | 按钮挂入时 z 未显式声明，落规格默认 0；父容器在首次 raise 后被 `reorder_z` 赋了递增 z（容器 z > 按钮 z），排序把按钮排到父容器之前，父容器不透明底后画盖住按钮 | 02-C2.1 / 02-C2.3 / 02-C2.4 |
| R2 容器后画不透明底 | 容器块显式带了 `bg/role_bg` 面板底，且其绘制顺序排在按钮之后（同层 z 更大或层更高），body_fill 整块覆盖按钮矩形 | 02-C4.1 / 02-C4.5 |
| R3 层归属错误 | 按钮或 slot 被挂到低于任务栏的层（如 WORK/CONTENT），整棵被 CHROME 任务栏底盖住；或任务栏根块层号被改低 | 02-C1.2 / 02-C3.3 |

### 02-C6.2 现状取证（当前 workaround）

- 现状根因属 R1：动态挂入的按钮带规格默认 `z=0`，静态桌面子树在首次 raise 时被
  `reorder_z` 按先序赋了递增 z；排序落在父容器之前，父容器底色后画盖掉按钮。
- 当前临时修补：按钮 z 直接复制父 slot 的 z（同 z 走树先序，父先于子），未从条款
  口径上解决。

**现存散点**
- `kernel_v25/src/gui/chrome.c:1274-1278`：代码注释记录的根因（同层绘制序 = layer→z→树先序；动态按钮 z=0 落在父容器之前；父不透明底色后画盖掉按钮）。
- `kernel_v25/src/gui/chrome.c:1279-1283`：临时修补 `bb->z = slot->z;`（按钮跟随父容器 z）。
- `kernel_v25/src/gui/compose.c:491-501`：`reorder_z()` 全量按先序重赋同层 z（R1 的直接来源）。
- `kernel_v25/src/gui/compose.c:167-181`：排序平局保留先序，未用 id 键固定。

### 02-C6.3 修复后可断言形态（像素取样）

- 前置：任务栏 ≥1 个在跑实例按钮；主题 dark/light/hc 各跑一遍。
- 取样点：按钮几何中心 `(btn.x + btn.w/2, btn.y + btn.h/2)`，按钮内 4 个角内缩 4px 点。
- 断言：
  1. 按钮中心色 ≠ 任务栏 bar 底色（ROLE_BAR）；
  2. 按钮中心色 == 按钮面板底色（ROLE_PANEL）或聚焦反色（`BLK_BUTTON` focused 态，paint.c:1016）；
  3. 按钮文字墨迹区（标签首字符 8×16 矩形内）存在前景色像素；
  4. 连续两帧按钮区 diff = 0（无闪烁、无先后两态打架）。
- 反例回归：移除 02-C6.2 临时修补后，上述断言必须能复现「中心色 = bar 底色」，
  证明探针口径确实锁定本缺陷而非误报。

**现存散点**
- `kernel_v25/src/gui/chrome.c:1263-1265`：按钮 `role_bg = ROLE_PANEL`。
- `kernel_v25/src/gui/chrome.c:1264` 注释：「按钮面板底，与任务栏 bar 底拉开层次」。
- `kernel_v25/src/gui/paint.c:1014-1017`：按钮 body_fill 取聚焦反色后的 `bgc`。

---

## 7. 禁止条款汇总

- F-1：禁止在新建实例路径使用「同层最大 z + 1」隐式兜底（02-C2.3）。
- F-2：禁止 `reorder_z()` 式全量重排同层 z；除 `gui_raise_to_front` 外不得改写 z（02-C2.2）。
- F-3：禁止容器为兜底而隐式铺不透明底；清底只走 damage 预填（02-C4.1 / 02-C4.4）。
- F-4：禁止把浮层/任务栏子块挂到低层级再靠 z 硬压（02-C1.2）。
- F-5：禁止收集/命中/合成各排一套层序；三处共用 `(layer, z, id)` 口径（02-C3.3）。
- F-6：禁止光标进入块树层序或产生 damage（02-C3.4）。

---

## 8. 缺陷归因表

| # | 缺陷 | 条款号 | file:line | 修复归属阶段 |
|---|---|---|---|---|
| D-02-01 | 新建面板用 `layer_max_z()+1` 隐式分配 z，层序依赖运行时扫描结果，声明不可重放 | 02-C2.3 | `kernel_v25/src/gui/term.c:381`；`kernel_v25/src/gui/notepad.c:271`；`kernel_v25/src/gui/filemgr.c:377`；`kernel_v25/src/gui/compose.c:460-467` | P4 |
| D-02-02 | `gui_raise_to_front` 摘挂后 `reorder_z()` 全量重赋同层 z，其他块层序被连带改写 | 02-C2.2 / 02-C2.5 A4 | `kernel_v25/src/gui/compose.c:491-501`；`kernel_v25/src/gui/compose.c:514-522` | P4 |
| D-02-03 | 排序平局保留挂树先序，未按 `id` 升序固定；同 z 兄弟顺序随挂树次序漂移 | 02-C2.1 / 02-C2.5 A3 | `kernel_v25/src/gui/compose.c:167-181` | P4 |
| D-02-04 | 任务栏按钮 z 未显式声明，落默认 0；父容器 z 更大导致按钮排到父前，父底色后画盖按钮（R1） | 02-C6.1 R1 / 02-C2.4 | `kernel_v25/src/gui/chrome.c:1279-1283`；`kernel_v25/src/gui/chrome.c:1274-1278`；`kernel_v25/src/gui/compose.c:491-501` | P4 |
| D-02-05 | 同 z 父子靠「父先序在前」兜底，注释明确记录该隐式次序依赖；子块 z 未独立声明 | 02-C2.4 | `kernel_v25/src/gui/chrome.c:1158`；`kernel_v25/src/gui/chrome.c:1142`；`kernel_v25/src/gui/chrome.c:1169` | P4 |
| D-02-06 | 浏览器根块未做 z 置前处理，与终端/记事本/文件管理器 max+1 口径不一致，同层叠压次序不可预测 | 02-C2.3 / 02-C3.2 | `kernel_v25/src/gui/browser.c:906-913`；`kernel_v25/src/gui/browser.c:220` | P4 |
| D-02-07 | 容器 body 铺底条件未在契约层固化，存在组件为遮盖子块隐式加面板底的风险（R2 类根因待防） | 02-C4.1 / 02-C4.6 C1 | `kernel_v25/src/gui/paint.c:1034-1040` | P2 |
| D-02-08 | 子树/节点层归属无门禁校验，低层级块被高层级容器底盖住时无法在静态检查期定位（R3 类根因待防） | 02-C1.2 / 02-C3.5 B2 | `kernel_v25/src/gui/chrome.c:1376`；`kernel_v25/src/gui/term.c:371` | P4 |
| D-02-09 | 平面 damage 重合成的祖先裁剪逃逸判定与递归路径各写一份，口径漂移时会出现「框被切掉、字还在」 | 02-C5.2 / 02-C3.2 | `kernel_v25/src/gui/paint.c:1081-1086`；`kernel_v25/src/gui/paint.c:1113`；`kernel_v25/src/gui/paint.c:1135` | P2 |
| D-02-10 | 半透明 / 圆角块的覆盖边界未成文，合成优化可能误把 cov<255 区域当不透明整块覆盖 | 02-C4.3 / 02-C4.6 C3 | `kernel_v25/src/gui/paint.c:855`；`kernel_v25/src/gui/gui_int.h:116-121` | P2 |

---

## 9. 批次 D（P2）定稿：z 显式声明 + 单一入口（2026-11-29 落地）

> 本节是 z 口径的**定稿规则**；与上文 02-C2.1 / 02-C2.2 / 02-C2.3 / 02-C2.4 表述
> 冲突时，以本节为准。上文散点行号为本批次改动前留档。

### 02-C9.1 z 的合法来源只有三个

全树对 `block.z` 的写点只允许出现在以下三处（声明镜像含 `b_canvas` 规格镜像变体）：

| 来源 | 入口 | 表达式 | 作用范围 |
|---|---|---|---|
| (a) 声明镜像 | `desc.c` `apply_spec()`（`:35` `b->z = s->z;`）；`canvas.c:107` `b_canvas()` 内同口径规格镜像 | `b->z = spec.z` | 建块 / 声明提交期，整块规格镜像 |
| (b) 抬块单点置 z | `gui_raise_to_front(block_id)`（`compose.c`） | `b->z = layer_max_z(b->layer) + 1` | 只改被抬的那一个块；同层其他块 z 不变（A4） |
| (c) 新实例挂树入口 | `ui_z_front(block *)`（`compose.c`，新 helper） | `b->z = layer_max_z(b->layer) + 1` | 新建实例挂树后调一次，只赋这一个块 |

- `layer_max_z(layer)` **只允许**在 (b)、(c) 两个入口内部被读取来给一个块赋值；
  组件回调、探针、绘制路径禁止各自调用它分配 z。
- 禁止任何「扫同层全量重赋 z」的路径（原 `reorder_z()` 已删）；禁止组件直接写
  `b->z`（声明期走 spec / `b_set_props` 镜像，运行期只走上面两个入口）。

### 02-C9.2 新窗口 / 抬块的 z 取值规则（回答「新窗口首次出现 z 从哪来」）

- **新窗口首次出现**：实例根块挂树后调 `ui_z_front(root)`，`z = 本层当前最大 z + 1`。
- **抬到最前**：`gui_raise_to_front` 内同一表达式 `z = 本层当前最大 z + 1`。
- 由此：再开一个窗口永远取新的 max+1，叠在上一个同层窗口之上；整个过程不需要、
  也不允许做任何全量 z 重排。
- 四个应用组件（终端 / 记事本 / 文件管理器 / 浏览器）新建路径统一走 (c)；
  浏览器此前未置前的口径不一致问题已随本批收口。

### 02-C9.3 排序键（显式，不留先序兜底）

- 整帧绘制排序键固定为 **`layer 升序 → z 升序 → block.id 升序`**（`compose.c`
  `sort_paint()`）；`collect()` 先序入表仅作原始收集顺序，排序后不参与平局判定。
- 平局键选 `id` 升序的依据：块按创建顺序分配全局唯一 id，父块先于子块创建，
  父 id < 子 id，故同 z 父子关系下 id 升序等价于「父先子后」；若实测出现父子同 z
  但 id 次序反转的构造，再改用「深度优先序 + id」并把选因回写本节（本批实测
  stack_gate / pixel 门禁保持 GREEN，未触发该回退）。

### 02-C9.4 z 的作用域与持久性

- z **只决定同层内的绘制先后**；跨层叠压由 `block.layer` 决定，z 不能跨层压过
  更高 layer 的块（层逃逸 / 裁剪口径见 02-C5）。
- z **不持久到磁盘**：CE 声明重建 / 会话复位后，块 z 由 (a)(b)(c) 规则在会话内
  重新取得。
- z **不参与幂等结构哈希**：`gui_tree_hash()`（`desc.c:305-315`）只混入
  id / kind / parent / x / y / w / h，不含 z；同层叠序变化不改变结构哈希。

### 02-C9.5 本批收口对照（A7.1 S2 违例 → 处置）

| # | 改动前位置 | 违例 | 处置 |
|---|---|---|---|
| 1 | `compose.c:491-501` `reorder_z()` | 按先序全量重赋同层 z | 删除（连同仅服务它的 `preorder()`） |
| 2 | `chrome.c:1274-1283` | 按钮 `bb->z = slot->z` 症状补丁 | 删除；按钮保留规格默认 z=0，同 z 平局由 id 键固定父先子后 |
| 3 | `term.c:381` / `notepad.c:271` / `filemgr.c:377` | `layer_max_z(LAYER_WORK)+1` 组件隐式分配 | 改为调 `ui_z_front(pr)`（来源 c） |
| 4 | `browser.c:906-916` | 浏览器根块未置前，四组件口径不一致 | 挂树后补 `ui_z_front(pr)`（来源 c） |
| 5 | `compose.c:167-181` `sort_paint()` | 平局保留树先序（隐式次序） | 平局键改为显式 `id` 升序（02-C9.3） |

## 10. 已知例外登记：开始菜单行把 z 当行序与行身份用（待 P4 身份化收口）

> 本节登记一处**不符合 §9 语义、但在 P2 边界内不动**的用法。它不是合法来源的扩张，
> 而是明确挂账的技术债；P4 收口时**不得**把它当作「声明镜像」合法项漏过。

### 02-C10.1 事实（实测，2026-11-29）

| 位置 | 用法 | 性质 |
|---|---|---|
| `chrome.c:1563` | `app.z = -(a + 1)`（a = 0..6，七个应用行） | 用 z 的负值**承载菜单行的显示顺序**（负 z 在同层内倾向前画） |
| `chrome.c:2308` | `if (c->z == -1)` 反查「Notepad 那一行」 | 用 z 的**具体值兼任行身份哨兵** |
| `chrome.c:2439` / `:2456` / `:2504` | 同类 `z == -1` / 负 z 反查 | 同上，行身份依赖点 |

- 全树对菜单行 z 的依赖共 **6 处**（1 写 + 5 读）。
- 字母上它穿过 §9 的「声明镜像」入口（`spec.z` 经 `desc.c:35` 落地），**所以
  现有写点统计不会把它算作违例**；但语义上 §9 规定 z 只表达同层叠压次序，
  这里却把层叠字段当数组索引与主键在用。

### 02-C10.2 为什么不现在改

- 改它要动菜单行序与行身份两套语义（选择态、键盘导航、点击命中都按行序/身份走），
  P2 的边界是「只把 z 显式化」，夹带菜单语义会破坏 P2 可回滚性。
- 因此本节的目标只是**让它不被忘记**：登记在案 + 在 A7.1 交叉项里挂账 + P4 任务定义
  里写死解法方向。

### 02-C10.3 P4 收口方向的硬要求（写死，不允许换写法绕过）

| 维度 | 现状 | P4 必须变成 |
|---|---|---|
| 行序 | `z = -(a+1)` 承担 | 显式 `order` 属性（或数组索引），由布局/绘制读取，**与 z 无关** |
| 行身份 | `z == -1` 当哨兵 | `block_id`（或行稳定标识），查行一律按 id / 显式 key，**禁止 `z == 常量` 判定身份** |
| z 语义 | 被借用 | 回到 §9：只表达同层叠压次序，合法来源仍只有三处 |

- 判据：P4 收口后 `grep -n "z == -1\|z == -2\|-(a + 1)" kernel_v25/src/gui/chrome.c` = **0 命中**；
  且 `->z =` 写点总数**不增加**（只允许三处合法来源）。
### 02-C9.6 绘制序的完整键（P3-c 补句，#228）

> **绘制序 = 结构序（祖先先于后代），其后 layer ↑ → z ↑ → id ↑；z 只在兄弟/非祖先关系之间裁决。**

- 第一优先：若 a 是 b 的祖先，a 必先绘（沿 `parent` 链上溯判断；树深 ≤6、`n ≤ GUI_PAINT_MAX`，成本可忽略）。
- 第二优先（互不为祖先时）：`layer ↑ → z ↑ → id ↑`。跨子树浮层的层叠仍由 `layer` 决定，行为不变。
- **为什么必须有这一条**：`ui_z_front()` 给窗口根 `z = 层内 max+1`（≥1），而窗口内子块多为 `z = 0`。若键只有 `layer/z/id`，父根排在子块之后，父块不透明 `body_fill` 会覆盖标题条 / 正文 / 状态行上的全部文字——**整窗平底**。P2b 用显式键替换树先序时删掉了这条隐性保障且未补新保障，导致 P2 之后所有窗口类截图失效（#228）。
- 回归守卫：`tests/gui_stack_gate.py` 的 `WINDOW_INK` 组（产品路径开终端，窗口 ink ≥200、title ≥8、body ≥20、status ≥8）；整窗平底即判 RED。
