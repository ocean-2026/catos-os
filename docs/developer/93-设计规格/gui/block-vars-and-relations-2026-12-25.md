# 块系统作用域变量与块间关系设计规格（2026-12-25）

> 分支：`docs/v295-design-1225`（基线 `origin/main` = `2f966835`，v2.94.0）。
> 背景用户原话：「块间关系处理不好，有没有类似 CSS 变量的东西」。
> 范围：盘点现有令牌/声明式布局能力，给出两部分第一阶段可落地设计——
> ① 可继承/作用域化的语义变量（类 CSS custom properties）；
> ② 常用块间约束（兄弟相对 / 对齐 / 尺寸联动 / pin 贴边）。
> 本文为规格 + 阶段一骨架建议；代码改动必须先保证 `cd kernel_v25 && sh build.sh iso` 通过。

---

## 0. 结论摘要

| 能力 | 现状（v2.94.0） | 第一阶段目标 | 主要缺口 |
|---|---|---|---|
| 语义变量 | 全局 `struct style` 主题令牌（tokens.c，5 套静态主题）；块级只有显式 RGB / 角色色 / 继承哨兵；**无局部变量、无引用机制** | 块作用域变量表：子树继承、`var(name, fallback)` 引用、循环保护、类型区分；先接颜色/间距/圆角/字号 | 作用域表、求值时机/缓存、字符串池声明、ABI 扩展 |
| 块间关系 | 父容器流式布局（COL/ROW/STACK）+ FREE 自由容器；anchor/pct/px/min-max/grow；**无跨块引用**（仅 POPOVER `anchor_id` 特例） | 兄弟相对边、对齐、尺寸联动、pin 贴边的声明式约束 + 两轮布局求解；冲突/环检测 DRC | 约束模型、求解算法、与流式/grow 兼容、引用合法性 |

---

## 1. 现状盘点（代码实证）

### 1.1 全局主题令牌：`src/gui/tokens.c`

- 五套静态 `const struct style`：`tok_dark / tok_light / tok_hc / tok_fresh / tok_upstream`（`tokens.c:9-150`），字段覆盖颜色（fg/bg/accent/panel/bar/border/line/muted/hover/sel/sidebar/toolbar/status/icon/dot…）、间距 `spacing`、字号四档 `font_small/body/title/display`、`line_h`、圆角 `radius4[4]`、阴影 `shadow[6]`、描边 `border_w` 等（结构见 `include/gui/tokens.h:13` 起）。
- 当前生效主题：`active_style` 全局指针（`tokens.c:217`）；`gui_set_token()` 切换；accent 运行期覆盖走 `tok_override` 副本（`tokens.c:264-291`）。
- 绘制路径一律取 `gui_active_style()`，不允许 UI 路径写死 RGB（`tokens.c:216` 注释口径）。
- **缺口**：
  - 令牌是**全局单份**，没有「某个块/子树用另一套局部取值」的能力；
  - 块与令牌之间没有命名引用：块只能选「角色色」（`role_fg/role_bg/role_accent`）或直接写 RGB；
  - 无变量定义、无 `var()` 引用、无 fallback、无继承链解析。

### 1.2 块级样式：`include/gui/block.h` + `src/gui/desc.c`

- 每个 `block` 内嵌一份 `struct style st`（`block.h:300`）；声明属性集合 `blk_spec`（`block.h:121-217`）携带 `fg/bg/accent`、`role_*`、`pad_t/r/b/l`、`gap`、`min/max`、`anchor`、`pct_*`、`px_*`、`grow` 等。
- 颜色哨兵：`INHERIT_COLOR 0xFFFFFFFF`（继承父/角色）、`NO_FILL_COLOR 0xFFFFFFFE`（显式不铺底，`block.h:17-19`）。
- `spec_or_inherit()`（`desc.c:200-209`）目前只做「父层 layer 继承 + 缺省 visible=1」；颜色/间距并不沿父块继承，文本叶子甚至强制清掉父底色（`desc.c:216-219`）。
- **缺口**：块间没有「引用兄弟/父块的取值」的字段；样式取值是拍平的字面量 + 角色枚举。

### 1.3 声明式 ABI：`include/ce_rec_gen.h` + `src/gui/decl.c`

- 记录结构：`ce_blk_rec_t`（40B 基础，`ce_rec_gen.h` DECL_TYPES）与 append-only 扩展 `ce_blk_rec2_t`（cap2 段：alpha/elevation/圆角/折行/字体/动画/滚动条/图标/锚定浮层…）；`decl_caps()` 能力位探测（`decl.h:72-86`）。
- 字符串池：提交批次带 `strings` 池，`text_off/pix_off` 偏移定位文本；校验整批拒绝、不触碰旧子树（`decl.c:167-194`）。
- **缺口**：记录里没有「变量声明段」「约束声明段」；字符串池目前只承载文本/图片路径，没有命名值表；ABI 为 append-only，新增能力只能加新段/新槽位。

### 1.4 布局能力：`src/gui/layout.c`

- 容器类型：`BLK_COLUMN / BLK_ROW / BLK_STACK / BLK_FREE`（`block.h:23-35`）；
- 流式：主轴 `align_main`（START/CENTER/END/SPACE_BETWEEN）、交叉轴 `align_cross`（START/CENTER/END/STRETCH）；`gap`、`pad_*`；
- 弹性：`grow` 权重吸收主轴剩余空间（`layout.c:177-221`）；`min_h/max_h` 钳制；
- 自由定位：`anchor` 位掩码（L/R/T/B/HCENTER/VCENTER）、`pct_x/y/w/h`（1/1000 父框）、`px_x/y` 偏移、`min/max`（`block.h:147-151`）；FREE 容器内子块按锚点 + 百分比/像素落位；
- **已有但仅限容器内**：锚点是「相对父框某条边/中心」，不是相对兄弟；百分比是相对父框，不能引用兄弟尺寸；
- **缺口**：
  - 兄弟相对：「A 底边贴 B 顶边」「A 左边对齐 B 左边」这类约束无表达；
  - 尺寸联动：「宽 = 父宽 − 侧栏宽」「两栏等高」无表达；
  - pin 贴边：现有 anchor 是 pin 的退化子集（只到父框边/中心），没有「贴某兄弟边 + 间隙」「贴角」组合约束；
  - 跨块引用只存在于 POPOVER 的 `anchor_id`（锚定浮层特例，`block.h:181`），不走通用约束通道。

### 1.5 现状结论

- 令牌体系是「全局主题 + 角色色 + 字面量 RGB」，缺一层**命名、可继承、可局部覆写**的中间层；
- 布局是「父容器流式 + 自由锚点」，缺一层**跨块几何关系**（相对/对齐/联动/贴边）。两者相互独立：变量解决「取值从哪来」，约束解决「块摆在哪、多大」。

---

## 2. 方案一：作用域语义变量（类 CSS custom properties）

### 2.1 模型

#### 2.1.1 名称与类型

- 命名：`--<名称>`（沿用 CSS 习惯，内核内存储去掉前缀；字符集 `[a-z0-9-]`，宿主校验拒绝其它字符）；
- 类型（第一阶段固定四类，避免任意字符串求值）：

| 类型 | 用途 | 取值形态 | 消费点示例 |
|---|---|---|---|
| `color` | 颜色 | `#RRGGBB` / 角色名 / 另一颜色变量引用 | `fg/bg/accent/border/line/…` |
| `space` | 间距/长度 | 整数 px（可带 `px` 后缀） | `pad_*`、`gap`、`margin`、`line_h` |
| `radius` | 圆角 | 整数 px / `pill` / `auto` | `corner_tl/tr/br/bl` |
| `font` | 字号 | 四档枚举（small/body/title/display）或 px | `font_size` |

- 类型不匹配（如 space 变量喂给颜色字段）：求值失败 → 回退 fallback；无 fallback → 保留主题令牌缺省，并打 DRC 诊断。

#### 2.1.2 作用域与继承

- 每个块持有一份**本块变量表快照**：`继承父块表 + 本块声明覆盖`；根块（WORK 根）继承当前活动主题令牌作为内置缺省；
- 查找顺序（解析 `var(--x)` 时）：
  1. 本块表；
  2. 沿父链向上逐层找；
  3. 都找不到 → fallback；fallback 也缺省 → 当前主题令牌对应字段；
- 子树内覆写只影响本子树，不外泄到兄弟/父（与 CSS 自定义属性一致）。

#### 2.1.3 引用与 fallback

声明形态（概念语法，落地走记录 + 字符串池）：

```
/* 块 A 定义局部变量 */
vars: {
  "--panel-bg":   "#2A2A34",
  "--panel-gap":  "8",
  "--panel-radius": "12"
}

/* 子块引用，可带 fallback */
bg:   "var(--panel-bg, #1E1E26)"
pad:  "var(--panel-gap)"
radius: "var(--panel-radius, 8)"
```

- 引用值可以再引用变量（`"var(--panel-bg)"` 指向另一个颜色变量）；解析按链展开；
- fallback 本身可以是 `var()` 引用（`"var(--x, var(--y, #fff))"`）；
- 循环保护：解析过程记录「正在解析的变量链」，重复出现同一名称即判环 → 该引用回退 fallback，不允许无限展开。

### 2.2 求值时机、缓存与失效

- **求值时机**：提交落地（commit）阶段把每块引用解析成具体值，存入块的变量快照与样式字段；运行期布局/绘制不做名称解析；
- **缓存**：每块存「已求值值 + 来源版本号」；父块变量表变更 → 子树标 `dirty_layout/dirty_paint`，下帧重求值；
- **失效场景**：
  - 主题切换（`gui_set_token`）：全树重求值（主题是最顶层缺省来源）；
  - 本块/父块变量声明变更：按子树脏标记传播；
  - 应用重新提交批次：diff 出变量段变化后再触发子树失效。

### 2.3 与现有主题令牌的关系

- **不替换**全局主题令牌：主题令牌仍是最高层缺省与整套配色基准；变量是夹在「块字面量」和「主题令牌」之间的命名层；
- 角色色（`role_fg/role_bg/…`）保留：变量可解析到角色名，也可解析到具体 RGB；
- 主题切换后，未被变量覆写的字段仍跟随主题；被变量固定的字段保持变量值（与 CSS 自定义属性覆盖原生属性一致）。

### 2.4 ABI 落地（append-only）

> 约束：CE ABI 只允许 append-only；旧应用按旧记录提交，行为逐像素不变。

- **字符串池扩展**：池内新增变量声明段，每行一条：`v:<name>=<value>`；约束段见 §3.5；
- **记录扩展**：新增 `ce_blk_rec3_t`（前 N 字节与 `rec2` 一致，后接变量段偏移/计数）；能力位 `DECL_CAP_VARS`；旧应用不探测该位则走旧路径；
- **内核内建块**（chrome/桌面/内置应用）：先用内部 `blk_spec` 字段表（不入 CE ABI），跑通求值与继承后再开放记录段；
- 校验：整批校验变量名合法字符、类型可解析、引用可解析（或有 fallback）；非法整批拒绝，复用现有 `E_DECL_BADREC` 等拒绝码，必要时追加新码。

### 2.5 第一阶段接入点（最小集合）

- 颜色：`fg/bg/accent/border/line`；
- 间距：`pad_t/r/b/l`、`gap`；
- 圆角：`corner_tl/tr/br/bl`；
- 字号：`font_size`。
- 其余字段（阴影/描边宽/渐变角色等）留后。

---

## 3. 方案二：块间约束（兄弟相对 / 对齐 / 尺寸联动 / pin）

### 3.1 约束类型

#### 3.1.1 兄弟相对边

块的某条边贴到另一兄弟块的某条边，可带间隙：

```
A.bottom = B.top + 8      /* A 底边贴 B 顶边，间隙 8px */
A.left   = B.right + 4
```

- 参照对象限定：同父兄弟（第一阶段）；跨层引用留后；
- 边：`top/bottom/left/right`；间隙可为正（推开）/0（贴合）。

#### 3.1.2 对齐

- 轴向对齐：左/右/顶/底对齐兄弟或父；水平/垂直居中；基线对齐（文本块第一阶段可只做顶/中/底）；
- 声明：`align: { axis: "x", with: <block_id>, edge: "left" }`；
- 与现有 `align_cross/align_main` 的关系：流式对齐作用于「游标排布结果」，约束对齐作用于「具体块对具体块」，二者并存时约束优先（见 §3.3）。

#### 3.1.3 尺寸联动

- 宽度/高度引用父或兄弟尺寸：

```
body.w  = parent.w - sidebar.w
panel.h = list.h            /* 等高 */
side.w  = parent.w * 0.25  /* 占比，第一阶段可选 */
```

- 第一阶段表达式限：`尺寸 = 基准 ± 常量`、`尺寸 = 兄弟尺寸`、`尺寸 = 父尺寸 − 兄弟尺寸`；乘除/比例留后；
- 联动只解尺寸，不直接定位位置（位置由相对边/对齐/pin 约束给）。

#### 3.1.4 pin（贴边约束）

- 贴父容器边/角：`pin: { edges: ["left","top"], gap: 8 }`；等价于现有 anchor 的超集；
- 贴兄弟边：复用 §3.1.1；
- pin 与现有 `anchor` 兼容：旧记录的 anchor 位掩码继续按旧路径消费；新 pin 约束作为新段叠加。

### 3.2 引用范围与合法性

- 可引用：同一 WORK 子树内的父块、兄弟块；
- 禁止：向上形成环（A 约束 B、B 又约束 A）、跨应用子树、引用未提交/已删除块；
- 引用目标按 block id 解析；提交时校验目标存在且同属一个 owner 子树。

### 3.3 布局算法（两轮 + 约束修正）

1. **第一轮 measure（自然尺寸）**：现有流式/FREE measure 路径不变，算出每块自然宽高；
2. **第二轮 place（几何落位）**：
   - 先按现有流式游标/anchor 给出基础 `x/y/w/h`；
   - 再按约束通道施加修正：
     a. 尺寸联动：先解尺寸依赖（父宽 − 兄弟宽、等高），更新 `w/h`；
     b. pin：贴父边/角；
     c. 兄弟相对：按边关系解 `x/y`；
     d. 对齐：对齐边/中心；
3. **优先级**：显式约束 > 流式对齐 > 自然尺寸；`min/max` 钳制始终最后生效；
4. **冲突与环检测**：
   - 过约束：同一轴上互相矛盾的固定位置（如同时钉死 left 和 right 且宽度被联动锁死）→ DRC 报错，保留先声明者；
   - 依赖环：尺寸/位置约束成环 → 整批拒绝或回退基础流式结果；
   - 第一阶段求解为确定性顺序求解（不做通用约束求解器），超秩复杂布局回退流式。

### 3.4 与现有 FREE / grow 的兼容

- **FREE 容器**：子块本来就脱离游标，约束直接落在 FREE 子块的几何上；anchor/pct/px 继续作为单块定位手段；
- **COLUMN/ROW**：流式游标负责排布顺序，兄弟相对/对齐约束作为对游标结果的修正；`grow` 吸收剩余空间的规则不变，约束只改位置/联动尺寸，不推翻弹性分配；
- **STACK**：叠放容器内对齐约束居中/铺满为主；尺寸联动等高可直接复用。

### 3.5 ABI 落地（append-only）

- 字符串池约束段：每行一条：`c:<kind>:<target>:<edge>:<expr>`；例如 `c:rel:B:top:bottom+8`；
- 记录段跟随 `rec3`：约束偏移/计数；能力位 `DECL_CAP_RELFLOW`；
- 内核内建块先走内部 `blk_spec` 约束表；CE 应用走记录段；
- 校验：目标 id 存在/同 owner、表达式在白名单算子内、无环；非法整批拒绝。

---

## 4. 测试计划

### 4.1 宿主单测（纯函数，不启 QEMU）

参照现有 `tests/preview_mode_host_test.c` + `.sh` 模式（`-DCATOS_HOST_TEST` 编译纯逻辑）：

| 测试项 | 覆盖点 |
|---|---|
| 变量解析：继承链 | 本块 → 父 → 祖 → 主题缺省逐级命中；子树覆写不外泄 |
| 变量 fallback | 未定义名称 → fallback；fallback 缺省 → 主题令牌；类型不匹配回退 |
| 变量循环 | 自引用、A→B→A 成环 → 判环回退，不死循环 |
| 变量类型 | color/space/radius/font 合法/非法取值 |
| 约束求解：相对边 | `A.bottom=B.top+gap` 解出 A 的 y；左/右/顶/底四向 |
| 约束求解：尺寸联动 | `w=parent.w−sidebar.w`、等高；整帧/尾帧边界 |
| 约束冲突/环 | 过约束检测、依赖环检测、非法目标 id |

### 4.2 客态探针（CE 应用 + 内核落地校验）

- 提交带变量声明/引用的块树：检查落地后块上解析值正确、子树继承生效；
- 提交带兄弟相对/对齐/联动/pin 的布局：探针读布局结果坐标/尺寸，与纯函数预期比对；
- 主题切换后：变量固定字段不漂、未覆写字段跟随主题。

### 4.3 DRC 诊断

- 串口打点前缀沿用 `GUI:decl reject code=` / `GUI:decl toast code=`；
- 新增诊断类：未定义变量（无 fallback）、类型不匹配、约束目标非法、约束成环、过约束；
- 探针脚本按前缀匹配计数，防止诊断静默丢失。

---

## 5. 阶段一最小实现清单

### 5.1 变量（先纯函数 + 内核内建接入）

1. **纯函数解析器**（无内核依赖，可宿主测）：
   - 变量表结构：`name → (type, value)`；
   - 查找：沿父链快照；`var()` 展开；fallback；循环链检测；类型校验；
2. **块侧快照**：`block` 增加变量表指针/快照槽（内部字段，不入 ABI）；commit 时按父链求值；
3. **字符串池解析**：`v:<name>=<value>` 段解析 + 整批校验；
4. **接入点**：fg/bg/accent、pad/gap、圆角、font_size 走变量解析。

### 5.2 约束（先纯函数 + 单容器探针）

1. **纯函数求解器**：相对边、对齐、尺寸联动、pin；输入基础流式几何 + 约束表，输出修正后几何；冲突/环检测；
2. **第一阶段支持子集**：同父兄弟相对边、对齐（左/右/顶/底/居中）、等高/父宽减兄弟宽、pin 贴父边；
3. **留后**：跨层引用、比例/乘除表达式、基线对齐、通用求解器。

### 5.3 ABI 草案（示意，字段名以落地评审为准）

```c
/* ce_blk_rec3_t：前 40B 与 ce_blk_rec_t 一致，cap2 段后追加（append-only） */
typedef struct {
    ce_blk_rec2_t r2;
    uint16_t vars_off;      /* 字符串池变量段偏移，0 = 无 */
    uint16_t vars_cnt;
    uint16_t rel_off;       /* 约束段偏移，0 = 无 */
    uint16_t rel_cnt;
    uint8_t  cap_ver3;
    uint8_t  pad_[3];
} ce_blk_rec3_t;

/* 池内行格式 */
/* v:<name>=<value>                     变量定义 */
/* c:<rel|align|size|pin>:<target>:<edge>:<expr>   约束 */
```

### 5.4 起步代码骨架建议

- `include/gui/varscope.h` + `src/gui/varscope.c`：变量表/解析/求值纯函数（宿主可编译）；
- `include/gui/rellayout.h` + `src/gui/rellayout.c`：约束表 + 两轮求解纯函数（宿主可编译）；
- 宿主测试：`tests/varscope_host_test.sh`、`tests/rellayout_host_test.sh`；
- 接入 `decl.c`：记录段解析 + 校验；接入 `layout.c`：第二轮约束修正钩子。

---

## 6. 剩余待实现清单（Backlog）

**变量**
- [ ] 纯函数解析器：继承链 / fallback / 循环检测 / 类型校验（宿主测）
- [ ] 块侧变量快照 + commit 求值 + 子树失效传播
- [ ] 字符串池 `v:` 段解析与整批校验；`DECL_CAP_VARS` 能力位
- [ ] 接入颜色/间距/圆角/字号；其余字段（阴影/描边/渐变）留后
- [ ] 主题切换全树重求值探针

**约束**
- [ ] 纯函数求解器：相对边 / 对齐 / 尺寸联动 / pin（宿主测）
- [ ] 两轮布局钩子：measure 不变，place 阶段施加约束修正
- [ ] 约束合法性校验：同 owner、目标存在、无环、白名单算子
- [ ] DRC 诊断打点 + 探针计数
- [ ] 留后：跨层引用、比例/乘除、基线对齐、通用约束求解器

**验证基建**
- [ ] 宿主单测脚本（varscope / rellayout）并入回归
- [ ] CE 客态探针：变量继承/覆写、约束布局坐标/尺寸比对
- [ ] 既有 `decl` 提交批次全量回归（旧记录行为零漂移）
