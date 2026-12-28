# 块化 GUI 模型

这是整个 GUI 层的宪法，也是改动最容易出问题的地方。四份契约（`docs/developer/93-设计规格/gui-contracts/01-rect-authority`、`02-layering-opacity`、`03-dirty-marking`、`04-focus-instance`）是条文，本文只讲怎么用。

## 一种节点

`struct block` 就是全部。没有窗口、没有控件、没有图层三种对象：

```c
typedef struct block {
    block_id id;                 /* 0 = 无效；>=1 全局唯一，= 块表下标 + 1 */
    blk_kind kind;
    struct block *parent, *first_child, *next_sibling;

    int32_t req_w, req_h;        /* 声明尺寸，-1 = auto */
    int32_t x, y, w, h;          /* 布局结果（绝对坐标，只由 layout 写） */
    int32_t pad_t, pad_r, pad_b, pad_l, gap;
    uint8_t align_main, align_cross, align_self;

    uint16_t layer;  int32_t z;  /* 层叠键 */
    uint8_t visible, focusable, focused, inert;

    uint8_t dirty_layout, dirty_paint, dirty_children, leaving;
    ...
} block;
```

`blk_kind` 是**追加式枚举**（append-only）：新 kind 只能加在末尾，旧值一个都不能动。现有档位：

`ROOT / COLUMN / ROW / STACK / TEXT / RECT / IMAGE / SURFACE / SPACER / DIVIDER / CANVAS / FREE`，其后追加 `BUTTON / INPUT / TERM`，cap2 再追加 `POPOVER / ICON`。

一个带标题栏的应用容器 = 一个 `BLK_STACK`，第一个子块是标题条（`ROLE_CHROME` 的 `ROLE_BAR`），第二个是内容 `BLK_COLUMN`，第三是状态行。**这就是“窗口”，但代码里不许叫窗口。**

## 建块：描述式，不是命令式

两条路，最终都落到块表：

1. **直接 API**：`b_column / b_row / b_stack / b_text / b_button / b_input / b_icon / b_image / b_rect / b_space / b_divider / b_surface / b_free`。适合静态骨架（任务栏、菜单）。
2. **声明式**：`build()` 产 `blk_desc[]`，`gui_commit_desc(desc, n)` 按 `id` 做 diff 提交，`gui_rebuild` 全量重建。适合内容会变、需要复用 id 的场景。

`blk_spec` 里能声明的东西远比想象的多：尺寸（auto/px/pct/min/max）、四边 padding 与外边距、主轴/交叉轴对齐、`overflow` 三态（`CLIP` / `VISIBLE` / `SCROLL`）、锚点位掩码、`alpha`、`elevation`、四角圆角、字级、动画、滚动条、边框四边、`icon` + `tint_role`。**界面的能力边界就是这些字段；不够加字段，不要在组件里另开一套绘制。**

## 几何只有一个写者

顺序固定：`measure`（自底向上算 auto 尺寸）→ `layout`（自顶向下写 `x/y/w/h`）。只有 `layout.c` 写这四个字段，`paint.c`、各组件、输入命中一律**只读**。

这条规则是 P1 那一刀的核心。违反它的表现很隐蔽：某个组件在自己身上手动 `b->x += 8`，单帧看着对，一旦父容器重排就错位，而且脏标记算不到，帧间残影。历史上这类点有 31 处，已全部收口；新增代码不许再出现。

## 层叠是显式的

绘制顺序（`compose.c`）：按 `layer` 升序 → `z` 升序 → `id` 升序。同时保证**父块先于子块**：`block_is_ancestor()` 判定，`paint_before()` 调整。

不变量：

- 父块的 `z` 大于子块时，父会盖掉子——这是曾经的真 bug（父面板盖掉自己的内容），现在靠 `block_is_ancestor` 强制父子顺序。
- `layer` 是粗粒度车道（桌面 / 普通块 / chrome / 通知 / 安全覆盖层），`z` 只在同层内比较。不要再引入“后创建的在上”的隐式规则。

命中顺序与绘制相反：`layer` 降序 → `z` 降序 → 最深层优先；`inert` 块跳过。

## 只画脏的

每个块带 `dirty_layout / dirty_paint / dirty_children` 三个位。约定：

- 改尺寸/结构 → 置 `dirty_layout`（向上冒泡，因为父要重算）。
- 改颜色/文本/图标 → 置 `dirty_paint`。
- 子树整体变化 → `mark_subtree_paint`（全树只剩 `compose.c` 里 5 行，别在别处再实现一遍）。

`compose.c` 把脏块折算成 damage 矩形，**上限 16 个**，超了退化成包围盒。整帧重绘是缺陷不是懒惰；`stat_damage_area` / `stat_damage_rects` 会记录每帧实际覆盖面积，门禁用它们做断言（安静桌面应为 `0/0`，首帧 `480000/1`，拖拽 `768/1`）。

同一 PIT tick 内重复调用 `gui_frame()` 只算一次提交，`stat_double_commit` 计数，门禁要求为 0。

## 焦点与实例

多实例组件（终端、文件管理器、浏览器、记事本、图片查看器）**不各存一份“当前谁在前”**，统一走 `registry.c`：

```
inst_register(kind, root, title, focus_ud)  → inst_id
inst_unregister(inst_id)
inst_iterate(out, cap)                       /* 按最近使用顺序 */
inst_active()
gui_focus_set(inst_id)                       /* 切挡位、切键盘钩子、置前 */
```

约束：

- 登记表 **16 个在跑实例**，独立堆池（`kvmalloc`），按实例 id 管理、不按 tid 索引，与任务槽位 `MAX_TASKS=32` 解耦；描述符每条 ≤32 B。
- kind 必须在 `k_inst_kinds[]` 里登记过，`inst_register` 拒收未登记 kind；`kinds_selfcheck()` 启动自检。
- 组件的大缓冲（行环、条目表、HTML 缓冲）**不进登记表**，注册时只把句柄塞进 `focus_ud`。
- `INST_KIND_MAX` 是哨兵，真 kind 必须小于它。

新增组件时漏登记是典型事故：能开窗、不能聚焦、标题条 accent 不生效。`settings.c` 就踩过（P2 遗留，见第 3 轮审美报告）。

## 加一个组件（照 filemgr 抄）

1. `src/gui/gui_int.h`：加 `INST_KIND_XXX`（放在 `INST_KIND_MAX` 前），并在 `registry.c` 的 `k_inst_kinds[]` 补一行（`name / tb_kind / key / wheel`）。
2. 新建 `src/gui/xxx.c`：定义 `xxx_inst_t`（含全部实例状态），`xxx_reg_slot()` 找空槽，`xxx_open()` 建块子树（标题条 + 内容 + 状态行）并 `inst_register`，`xxx_close_inst(slot)` 两阶段销毁 + `inst_unregister`。
3. 关闭控件用 `b_button` 做 20×20 方形钮，不要用文本块画 `×`——文本块没有钮面，命中区也不对。
4. 键盘/滚轮事件通过 `focus_ud` 回到本实例，不要用全局单例。
5. 加进 `build.sh` 的源清单（否则链接缺符号）。
6. 自拍一张帧，再跑门禁（`kinds` 那道会查 kind 表一致性）。

## 契约怎么查

| 你要确认的事 | 契约 |
|---|---|
| 谁能改几何、越界怎么裁 | `01-rect-authority.md`（R3.3 等条款） |
| 层叠与透明度、父子顺序 | `02-layering-opacity.md` |
| 脏位由谁置、damage 上限 | `03-dirty-marking.md` |
| 焦点唯一性、实例登记 | `04-focus-instance.md` |

本文说的“不许”如果和契约冲突，以契约为准，并回来修本文。
