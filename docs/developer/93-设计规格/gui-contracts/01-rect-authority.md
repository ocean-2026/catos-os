# 01 几何权威契约（谁写 rect）

| 项 | 内容 |
|---|---|
| 状态 | Draft v1.0，可实现规格（非散文） |
| 基线 | HEAD `ce3e250`；本文件只定契约，不改 `kernel_v25/` 源码、不构建、不提交 |
| 适用范围 | `kernel_v25/src/gui/` 全部块树、布局、绘制、命中、组件（term/notepad/browser/filemgr/settings/images/canvas/popover/sak/chrome） |
| 上游口径 | `docs/developer/93-设计规格/gui/块化GUI-设计规格.md` §1 数据模型；`docs/developer/93-设计规格/gui/块化GUI-v2-规格.md` §2.3 几何口径、§3 三级落点、§3.1 三态对齐表 |
| 术语 | 块 / 生效区（父内容框或父整框，按 bleed 取） / 脏区 / 合成（compose） |

> 证据口径：每条条款挂「现存散点」，均为 `grep`/逐行读过的具体 `file:line`；
> 「要删除什么」一节给出后续 P1/P3 照单删除的清单。行号对应当前 HEAD。

---

## 1. R1 唯一几何写入者

### 1.1 规格

**几何字段归属（`include/gui/block.h`）**

| 字段 | 归属阶段 | 语义 | 证据 |
|---|---|---|---|
| `x, y, w, h` | 只读于 paint/input，只写于 layout | 布局结果，像素绝对坐标 | `block.h:211` |
| `req_w, req_h` | 声明属性，setter 可写 | 声明尺寸，`-1 = auto` | `block.h:210` |
| `pos_x, pos_y` | 声明属性，setter 可写 | 拖拽收敛的偏移属性，跨帧保持 | `block.h:236` |
| `moved` | 声明属性，setter 置位 | 被拖拽过，布局保留绝对几何，跨帧不重置 | `block.h:221`；`layout.c:276-279`、`layout.c:317-318` |

**唯一写入窗口**

1. 一帧内只有 layout 阶段允许落绝对几何 `x/y/w/h`：
   `layout_run()`（`layout.c:357-362`）→ `measure_dirty()`（`layout.c:326-337`）→
   `layout_dirty()`（`layout.c:339-348`）→ `layout_node()`（`layout.c:293-324`）。
2. 事件回调、组件 `render` 回调、paint 路径、命中路径**禁止**直接写 `b->x / b->y / b->w / b->h`。
3. 组件要改几何，只能走下列声明几何 setter（新增内部接口，挂 `gui_int.h`）：

```c
/* 声明几何 setter：事件/组件路径改几何的唯一入口。
 * 不直接写 b->x/y/w/h；只写声明属性（FREE 下 pos_x/pos_y，流式下 req_w/req_h），
 * 置 moved=1、dirty_layout=1；下一帧 layout_run 落绝对几何。 */
void gui_set_geom(block_id id, int32_t x, int32_t y, int32_t w, int32_t h);
void gui_set_pos (block_id id, int32_t x, int32_t y);
```

4. 拖拽 / 缩放语义：`on_drag_move` 只把位移交给 setter（改 `pos_x/pos_y` 或 `req_w/req_h`），
   不直接落绝对坐标；绝对几何由下一帧 layout 按 `moved` 保留口径生成。
   `drag_bounds`（`block.h:67-72`）是声明约束，不在 input 阶段就地回写坐标（见 R3）。

### 1.2 现存散点（非 layout 直写绝对几何）

| # | file:line | 现状（直写了什么） | 裁决 |
|---|---|---|---|
| G1 | `input.c:420-422` | DRAG_MOVE 中直接 `b->x = nx; b->y = ny; b->pos_x = nx; b->pos_y = ny; b->moved = 1;` | 迁到 `gui_set_pos`；删除直写 `x/y` |
| G2 | `input.c:447-449` | DRAG_RESIZE 中直接 `b->x = nl; b->y = nt; b->w = nw; b->h = nh; b->req_w = nw; b->req_h = nh; b->moved = 1;` | 迁到 `gui_set_geom`；删除直写 `x/y/w/h` |
| G3 | `compose.c:456` | `ui_cascade_place()` 直接 `b->x = x; b->y = y; b->moved = 1;` | 改为写 `pos_x/pos_y` + `dirty_layout`，落点交 layout |
| G4 | `notepad.c:269` | 开面板直接 `pr->x = 140; pr->y = 64; pr->moved = 1;` | 改走 `gui_set_pos`（或锚点/偏移声明） |
| G5 | `browser.c:915` | 开面板直接 `pr->x = 112; pr->y = 48; pr->moved = 1;` | 同 G4 |
| G6 | `settings.c:169` | 开面板直接 `pr->x / pr->y / pr->moved`（见同函数 169 行附近） | 同 G4 |
| G7 | `popover.c:146` | 浮层 place 直接 `b->x = cx; b->y = cy; b->w = cw; b->h = ch;` | 保留浮层第二趟 place 职责，但须收敛为经 setter 写声明属性，不在 input/paint 回写 |
| G8 | `popover.c:152` | 子块 `if (!c->moved) { c->x = b->x + b->pad_l; c->y = ly; }` | 迁回 layout 口径 |
| G9 | `chrome.c:187`、`chrome.c:189`、`chrome.c:204-205`、`chrome.c:265`、`chrome.c:326`、`chrome.c:332`、`chrome.c:337`、`chrome.c:352`、`chrome.c:396`、`chrome.c:471`、`chrome.c:529`、`chrome.c:534`、`chrome.c:559`、`chrome.c:564`、`chrome.c:569`、`chrome.c:606`、`chrome.c:634`、`chrome.c:641`、`chrome.c:667`、`chrome.c:673`、`chrome.c:678`、`chrome.c:692`、`chrome.c:698`、`chrome.c:715`、`chrome.c:731`、`chrome.c:747`、`chrome.c:755` | 探针/demo 块直写 `x/y/moved` | 探针可保留注入口径，但生产路径一律走 setter；探针直写须标注 `gui_inject_*` 等价入口 |
| G10 | `chrome.c:1150-1153` | 桌面条目摆放 `pi->x = ix; pi->y = iy; pi->pos_x = ix; pi->pos_y = iy; pi->moved = 1;` | 改走 `gui_set_pos` |
| G11 | `chrome.c:1623`、`chrome.c:1640` | 菜单浮层 `mr->w = mw; mr->h = mh;` 与 `mr->x = x; mr->y = y;` | 属浮层第二趟 place（同 G7），收敛为声明属性写入 |
| G12 | `chrome.c:2101`、`chrome.c:2111` | 半出屏探针直写 `x/y/pos_x/pos_y/moved` | 探针专用，保留但须经 `gui_inject_*` 钩子，不得作为生产范式 |

**layout 内合法写入点（保留，作为对照基准）**：`layout.c:152`（`place_child` 写 `x/y`）、
`layout.c:179`（column 落位）、`layout.c:210`（row 落位）、`layout.c:230`（stack 落位）、
`layout.c:259`（FREE 落 `w/h`）、`layout.c:277-278`（FREE 落 `x/y = 锚点 + pos`）、
`layout.c:315`、`layout.c:318`（叶子子块继承父内容框）。

### 1.3 要删除什么（P1/P3 照单删）

1. 删除 `input.c:420-422` 中 `b->x = nx; b->y = ny;` 两句；位移只落 `pos_x/pos_y`。
2. 删除 `input.c:447` 中 `b->x = nl; b->y = nt; b->w = nw; b->h = nh;` 四句；尺寸只落 `req_w/req_h`。
3. 删除 `compose.c:456` 中 `b->x = x; b->y = y;`；`ui_cascade_place` 只写 `pos_x/pos_y`。
4. 删除 `notepad.c:269`、`browser.c:915`、`settings.c:169` 中的直写 `pr->x / pr->y`。
5. 删除 `chrome.c:1150-1151` 中直写 `pi->x / pi->y`（保留 `pos_x/pos_y` 经 setter）。

---

## 2. R2 生效区（clip/内容框）归属

### 2.1 规格

**生效区定义**：某块在「绘制裁剪」与「命中判定」中被允许使用的父框矩形。
- `bleed=0`：父内容框 = 父原点 + 父 pad（`pad_l/t/r/b`）。
- `bleed=1`：父整框（忽略父 pad）。

**归属规则**

1. 生效区由 layout 阶段一次性算出并挂到块上，paint/input 只读该结果。
2. 新增内部访问器（字段 append-only 挂在 `block` 尾部，不改动既有偏移语义）：

```c
typedef struct { int32_t x, y, w, h; } eff_rect_t;
/* layout 期写入；paint/input 期只读。bleed 子块返回父整框，否则返回父内容框。 */
const eff_rect_t *gui_eff_clip(const block *b);
```

3. paint 侧：进入块子树前 `paint_clip_push(gui_eff_clip(b))`，不得在 paint 里再算 pad / 父框。
4. input 侧：`hit_allowed` 沿父链取各祖先 `gui_eff_clip()` 判点，不得在 input 里重算父 `x/y/w/h` 与 pad。
5. 禁止条款：paint/input 中出现 `b->pad_l`（或 `pad_t/r/b`）参与矩形推导，即视为越权重算。

### 2.2 现存散点

| # | file:line | 现状 | 问题 |
|---|---|---|---|
| E1 | `layout.c:295-300` | `layout_node` 内局部算 `cax/cay/caw/cah`（父内容框），仅作传参，不落块 | 生效区没有持久归属，下游各算一遍 |
| E2 | `layout.c:130-136` | `child_box()` 每次调用按 `c->bleed` 选父整框/内容框，结果只作局部出参 | 同一框在 column/row/stack/free/叶子五处重复推导 |
| E3 | `paint.c:1075-1076` | `paint_node` 直接 `paint_clip_push(b->x, b->y, b->w, b->h)` 压自身整框，未取生效区 | paint 自算裁剪框 |
| E4 | `paint.c:1110-1115` | `paint_node_clipped` 沿父链 `paint_clip_push(p->x, p->y, p->w, p->h)`，未扣父 pad | 祖先裁剪框与 layout 内容框口径可能不一致 |
| E5 | `paint.c:1132-1136` | `paint_node_body_clipped` 同上，父链压 `p->x/p->y/p->w/p->h` | 同 E4 |
| E6 | `input.c:103-106` | `inside()` 用块整框 `x/y/w/h` 判点 | 命中框未走生效区 |
| E7 | `input.c:110-117` | `hit_allowed` 沿父链 `inside(p, x, y)`，用父整框，未扣父 pad，也未读任何缓存生效区 | input 自算父框 |

### 2.3 要删除什么（P1/P3 照单删）

1. `paint.c:1076`：删除裸 `b->x, b->y, b->w, b->h` 压栈，改取 `gui_eff_clip(b)`。
2. `paint.c:1114`、`paint.c:1136`：删除父链裸 `p->x/p->y/p->w/p->h` 压栈，改取 `gui_eff_clip(p)`。
3. `input.c:111-115`：删除 `hit_allowed` 内对父框的 `inside(p,…)` 自算，改遍历祖先 `gui_eff_clip(p)`。
4. `layout.c:130-136` `child_box` 的局部选框结果，在 layout 落位时写入块生效区字段，不再向下游重复推导。

---

## 3. R3 半出屏口径（单一口径）

### 3.1 单一口径裁决

| 维度 | 契约口径 | 唯一落点函数 |
|---|---|---|
| 几何是否越界 | **允许越界**：layout 阶段绝不 clamp 子块坐标（v2 §2.3，`块化GUI-v2-规格.md:73`）；越界与否不在布局层静默改写 | 无几何钳制函数 |
| 绘制在哪截 | 像素层唯一裁剪：clip 栈非空时丢弃框外像素 | `paint.c::clip_putpx()`（`paint.c:417-424`），经 `clip_rect()`（`paint.c:65-74`）收口 |
| 命中在哪截 | 命中层唯一判定：祖先 CLIP/SCROLL 时点必须落在祖先生效区内 | `input.c::hit_allowed()`（`input.c:110-117`） |
| `drag_bounds` 是否回写 | **不在 input 阶段回写几何**。`BOUND_PARENT/SCREEN/LOOSE` 只作为声明约束，由 setter/布局期收敛；input 不就地夹坐标、不直写 `x/y` | 无 input 侧回写点 |

### 3.2 现状三处各自钳制（散点核实）

| # | 落点 | file:line | 现状行为 |
|---|---|---|---|
| C1 | 几何 | `layout.c:18-30` `clamp_child()` | 父 `OVF_CLIP` 下，非 moved/bleed/VISIBLE/浮层子块矩形被收缩进父内容框；调用点 `layout.c:180`、`layout.c:211`、`layout.c:231`、`layout.c:319-320` |
| C2 | 像素 | `paint.c:65-74` `clip_rect()`；压栈 `paint.c:1076`；逐像素收口 `paint.c:417-424` `clip_putpx()` | clip 栈顶矩形外的矩形/像素被丢弃 |
| C3 | 命中 | `input.c:110-117` `hit_allowed()`；调用 `input.c:155` | 祖先 CLIP 时点不在祖先框内即判不可命中 |
| C4 | 输入阶段几何回写 | `input.c:396-418`（`BOUND_SCREEN/LOOSE/PARENT` 就地夹 `nx/ny`）；`input.c:420-422` 回写 `b->x/b->y` | input 阶段把约束钳制直接落进几何，绕过 layout |

### 3.3 保留 / 删除裁决

- **保留**：
  - C2 像素裁剪（`paint.c:65-74` + `paint.c:417-424`）——绘制落点唯一实现。
  - C3 命中判定（`input.c:110-117`）——命中落点唯一实现；框读数改读 R2 的 `gui_eff_clip()`，不再自算父框。
- **删除**：
  - C1 几何收缩：删除 `layout.c:18-30` `clamp_child()` 本体，并删除四个调用点
    `layout.c:180`、`layout.c:211`、`layout.c:231`、`layout.c:319-320`。
    几何越界交由 C2 截绘制、C3 截命中，不再由 layout 改矩形。
  - C4 输入阶段回写：删除 `input.c:396-418` 内对 `nx/ny` 的就地夹紧，删除 `input.c:420-422` 对 `b->x/b->y` 的直写；
    `drag_bounds` 收敛移到 setter/布局期统一处理。

### 3.4 半出屏一致性断言口径

- 几何探针（`gui bounds`，见 R5）：CLIP 块几何可越界，不要求 `x/y/w/h` 落父框内。
- 像素断言：越界部分不出现在屏上（C2 兜底）；屏内部分像素归属正确。
- 命中断言：越界部分不可命中（C3 兜底）；屏内部分可命中。

---

## 4. R4 与 v2 overflow 三态的关系

### 4.1 三态唯一落点表

| 态 | 几何（layout） | 绘制（paint）唯一函数 | 命中（input）唯一函数 | damage |
|---|---|---|---|---|
| `OVF_CLIP=0` | 不钳制坐标，允许几何越界 | `paint_node` 压自身生效区裁剪栈（`paint.c:1075-1076`）；逐像素 `clip_putpx()`（`paint.c:417-424`） | `hit_allowed()` 祖先 CLIP 框内判定（`input.c:113-114`） | 常规脏区 |
| `OVF_VISIBLE=1` | 不钳制；逃逸子块保留几何 | 逃逸判定后 `paint_clip_pop()` 放开父裁剪，画完再 `paint_clip_push()` 恢复（`paint.c:1081-1086`） | `hit_allowed` 遇自身/祖先 VISIBLE 直接 `continue` 放开（`input.c:113`） | 子块脏区并入父块脏区（`compose.c:339-341`）；移出后旧位置由父底色补齐 |
| `OVF_SCROLL=2` | 不改子块几何、不重排子树 | `paint_trans_push(scroll_x, scroll_y)` 平移内容（`paint.c:1077-1078`），退出 `paint_trans_pop()`（`paint.c:1088`）；裁剪仍压自身生效区 | 视口外不可命中（`hit_allowed` 同 CLIP 祖先判定）；**现存缺口**：命中未按 `scroll_x/scroll_y` 逆平移，留 P3 补齐 | 同 CLIP；滚动只改偏移 |

### 4.2 禁止条款

1. 不允许出现第四处三态判定：除上表「绘制 = paint 裁剪/平移栈」「命中 = `hit_allowed`」外，
   任何组件、探针、`render` 回调不得自行按 `overflow` 再裁一遍坐标或像素。
2. `OVF_VISIBLE` 的父脏并入只允许在 damage 收集处做（`compose.c:339-341`），
   组件路径不得自行把父块矩形塞进脏区。
3. 层高于父级的浮层逃逸（`c->layer > b->layer`）与 VISIBLE 同口径：
   绘制 `paint.c:1081-1083`、命中 `input.c:112`；两处判断条件必须逐字对齐。

### 4.3 现存散点与待补

| # | file:line | 现状 | 动作 |
|---|---|---|---|
| O1 | `paint.c:1075` | `clip_self = (b->overflow != OVF_VISIBLE)` | 保留作为绘制唯一分支 |
| O2 | `paint.c:1081-1083` | escape = 层高 / 自身 VISIBLE / 父 VISIBLE | 保留；条件与 `input.c:112-113` 对齐 |
| O3 | `input.c:113` | VISIBLE 放开命中 | 保留 |
| O4 | `input.c:110-117` | SCROLL 命中未应用 `scroll_x/scroll_y` 逆平移 | P3 补：命中坐标先减祖先平移栈再判生效区 |
| O5 | `compose.c:339-341` | VISIBLE 子块并入父块矩形 | 保留为 damage 唯一并入点 |

---

## 5. R5 可断言形态（探针 + 像素断言）

### 5.1 探针入口

- 几何探针：`gui bounds` → `chrome.c:2076-2088` `gui_probe_bounds()`；
  逐块校验在 `chrome.c:2050-2074` `bounds_walk()`。
  口径按 R3：CLIP 块允许几何越界，探针不得再把「几何出父框」直接判失败（现 `bounds_walk:2058-2059`
  的整框包含判定需改为「绘制/命中生效区」口径）。
- 像素断言：合成后取点 `gfx24_getpx()`，样例 `cap2p_render.c:165-166`、`cap2p_render.c:210-217`。
- 命中断言：`gui_hit_test(x, y)`（`input.c:597-600`），探针经 `gui_inject_press/move/release`
  （`input.c:588-591`）复用真实路径。

### 5.2 半出屏窗口复现步骤与期望

场景：取一个 `DRAG_FULL / BOUND_LOOSE` 工作层面板，注入拖拽使其左移 40px。

1. 前置：`gui_begin()` → 建面板 → `layout_run()` → 记面板根矩形 `(x0,y0,w,h)`。
2. 动作：`gui_inject_press(中心)` → `gui_inject_move(x0-40, y0)` → `gui_inject_release()`。
3. 断言（修复后口径）：
   - 几何：面板根 `x = x0 - 40`（几何允许出屏，layout 未收缩宽度）。
   - 命中：标题条左起前 40px（屏外/父外段）逐点 `gui_hit_test` 返回 0（不可命中）；
     屏内段仍命中该面板。
   - 像素：窗口右缘仍在屏内的列，像素 = 该窗口底色；越出左缘的像素不出现窗口边框/标题墨迹；
     被让出的左侧区域像素 = 桌面底色或下层窗口像素。
4. 反例（修复前现状）：几何被 `clamp_child`/bounds 就地夹回，或框外像素被画到屏上、
   框外点仍触发按钮——三态任一不一致即 FAIL。

### 5.3 门禁断言口径

- 每帧 layout 后：除 layout 写入点外，无任何模块在事件/render/paint 路径写 `x/y/w/h`
  （静态扫描 + 探针快照几何哈希）。
- 生效区一致：同一块在 paint 裁剪框与 hit 判定框取同一 `gui_eff_clip(b)`，串口探针输出二者矩形比对一致。
- 半出屏：R5.2 三步全部通过；`GUI:bounds result=1`（`chrome.c:2086`）。

---

## 6. 禁止条款汇总

1. 禁止 paint/input/render 回调直接写 `block.x/y/w/h`（R1.1）。
2. 禁止事件路径绕过 setter 改 `pos_x/pos_y`、`req_w/req_h`、`moved`（R1.1）。
3. 禁止 paint/input 重算 pad 或父框矩形；生效区只从 `gui_eff_clip()` 读（R2.1）。
4. 禁止 layout 阶段 clamp 子块坐标/尺寸（R3.1）。
5. 禁止 input 阶段按 `drag_bounds` 就地夹坐标并回写几何（R3.1）。
6. 禁止 overflow 三态在「绘制 / 命中」之外出现第四处裁剪或放开判定（R4.2）。
7. 禁止组件自行把父块/兄弟矩形并入脏区；脏区并入只在 compose damage 收集处做（R4.2）。

---

## 7. 缺陷归因表

| # | 缺陷 | 条款号 | file:line | 修复归属阶段 |
|---|---|---|---|---|
| D1 | 拖拽在 input 阶段直写绝对几何，绕过 layout，跨帧位置可被布局纠正 | R1.1 / R3.1 | `input.c:420-422` | P1 |
| D2 | 缩放在 input 阶段直写 `x/y/w/h/req_w/req_h` | R1.1 | `input.c:447-449` | P1 |
| D3 | `ui_cascade_place` 组件摆放直写绝对坐标 | R1.1 | `compose.c:456` | P1 |
| D4 | 打开面板时组件直写根块 `x/y/moved`（记事本/浏览器/设置） | R1.1 | `notepad.c:269`；`browser.c:915`；`settings.c:169` | P1 |
| D5 | 桌面条目摆放直写 `x/y/pos` | R1.1 | `chrome.c:1150-1153` | P3 |
| D6 | 生效区不落块，paint 自压自身整框 | R2.1 | `paint.c:1076` | P1 |
| D7 | 平面遍历入口沿父链裸压父整框、未扣 pad | R2.1 | `paint.c:1110-1115`；`paint.c:1132-1136` | P1 |
| D8 | 命中判定沿父链自算父整框、未扣 pad、未读生效区 | R2.1 / R3.1 | `input.c:103-106`；`input.c:110-117` | P1 |
| D9 | layout 几何收缩与 v2「布局不 clamp 坐标」口径冲突，三处钳制各自为政 | R3.1 / R3.3 | `layout.c:18-30`；调用点 `layout.c:180`、`211`、`231`、`319-320` | P1 |
| D10 | `drag_bounds` 在 input 阶段就地夹紧并回写几何 | R3.1 / R3.3 | `input.c:396-418`；回写 `input.c:420-422` | P1 |
| D11 | SCROLL 命中未按 `scroll_x/scroll_y` 逆平移，视口外内容可能误命中 | R4.1 / R4.3 | `input.c:110-117` | P3 |
| D12 | 探针 `bounds_walk` 按整框包含判越界，与「几何可越界、绘制/命中才裁」口径不符 | R5.1 | `chrome.c:2058-2059` | P3 |
| D13 | 浮层第二趟 place 直接写块几何，未走声明属性 setter | R1.1 | `popover.c:146`；`popover.c:152`；`chrome.c:1623`；`chrome.c:1640` | P3 |
| D14 | 探针块大量直写 `x/y/moved`，生产/探针口径混用 | R1.2 | `chrome.c:187`、`204-205`、`265`、`326`、`332`、`337`、`352`、`396`、`471`、`529`、`534`、`559`、`564`、`569`、`606`、`634`、`641`、`667`、`673`、`678`、`692`、`698`、`715`、`731`、`747`、`755`、`2101`、`2111` | P3 |
