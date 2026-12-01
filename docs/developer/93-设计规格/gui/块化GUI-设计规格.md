# CatOS 块化声明式 GUI —— 设计规格（内核级 v1）

| 项 | 内容 |
|---|---|
| 状态 | Draft v1.0，可实现 |
| 范围 | `kernel_v25` 内的 GUI 子系统（无独立 Shell 进程、无显示服务进程） |
| 输入文档 | `声明式GUI系统设计计划-zh.md`（用户态 Shell 版，作为语义参考） |
| 核心命题 | 桌面是一棵**块树**，是内核块表的**声明式投影**；没有窗口概念，一切 UI 都是块 |

## 0. 与参考文档的差异（先定调，避免照搬）

1. **只有块（Block）**：不存在 window/win_id/窗口表。标题栏、任务栏、开始菜单、通知、工具提示都是块；一个"窗口"只是带边框和标题栏子块的 `BLK_STACK` 子树。
2. **内核级**：块树、布局、脏标记、合成全部在 `kernel_v25` 内核态完成，不做进程间提交、不做 IPC 协议。参考文档的"Shell 进程 + 显示服务进程 + 隔离档位 B/C"在 v1 全部不实现。
3. **借鉴 ArkUI 的"声明式"**：每帧由 `build()` 重建**描述**，与上一帧描述 diff，只把差异落到块树；再 measure → layout → paint。这是 ArkUI 的核心循环，不是 HTML 的 DOM/CSS。
4. **借鉴 HTML 的部分只有三样**：块树嵌套、样式继承（令牌）、事件命中。不引入 DOM API、不引入选择器、不引入"标签"。`div` 这个词在本项目禁止出现。
5. **性能优先于表达力**：v1 砍掉圆角、阴影、半透明、变换动画；令牌里保留字段但实现为直角/单描边，动画只允许"位置瞬移 + 帧计数 Presence"。

## 1. 数据模型

```c
typedef uint32_t block_id;          /* 0 = 无效；>=1 全局唯一 */

typedef enum {
    BLK_ROOT = 0, BLK_COLUMN, BLK_ROW, BLK_STACK,   /* 容器 */
    BLK_TEXT, BLK_RECT, BLK_IMAGE, BLK_SURFACE,      /* 叶 */
    BLK_SPACER, BLK_DIVIDER, BLK_CANVAS,
    BLK_FREE,                                       /* v2 追加在末尾：自由布局容器，规格见 块化GUI-v2-规格.md */
    BLK_BUTTON, BLK_INPUT, BLK_TERM               /* desk 追加：按钮 / 单行输入框 / 块内终端 */
} blk_kind;

typedef struct block {
    block_id   id;
    blk_kind   kind;
    struct block *parent, *first_child, *next_sibling;

    int32_t    req_w, req_h;        /* 声明尺寸，-1 = auto */
    int32_t    x, y, w, h;          /* 布局结果（像素，绝对坐标） */
    int32_t    pad_t, pad_r, pad_b, pad_l;
    int32_t    gap;                 /* ROW/COLUMN 子块间距 */
    uint8_t    align_main, align_cross, align_self;

    uint16_t   layer;               /* 见 §5 层枚举 */
    int32_t    z;                   /* 层内相对序 */
    uint8_t    visible, focusable, focused, inert;

    uint8_t    dirty_layout, dirty_paint, dirty_children, leaving;

    const char *text;               /* BLK_TEXT */
    const uint8_t *pix;             /* BLK_IMAGE / BLK_SURFACE，24bpp */
    int32_t    pix_w, pix_h;
    uint8_t    pix_opaque_only;     /* v1 只支持不透明位图 */

    struct style st;                /* 已解析的样式（§6） */

    void (*on_click)(block_id id, int32_t lx, int32_t ly);
    void (*on_drag )(block_id id, int32_t dx, int32_t dy, uint8_t phase);
} block;
```

块表（内核唯一真源，`gui/btable.c`）：`block_id → block*` 的定长数组 + 空闲链；`owner` 字段预留（0 = 内核，>0 = pid，v1 恒为 0）。

**投影规则（幂等）**

- `build()` 产出的是"描述"（`blk_desc` 数组 + 父子关系），不是直接改块树。
- `gui_commit_desc()` 负责 diff：`id` 相同则只更新变化属性并打脏位；新增则插入；本轮描述里消失的进入 `leaving`。
- 全量重建（`gui_rebuild()`）与增量提交必须得到同一棵块树——这是验收第 1 条。

## 2. 声明式 API（ArkUI 形态）

```c
void        gui_begin(void);                  /* 进入图形块桌面，保存文本控制台状态 */
block_id    b_column(block_id parent, const blk_spec *s);
block_id    b_row   (block_id parent, const blk_spec *s);
block_id    b_stack (block_id parent, const blk_spec *s);
block_id    b_text  (block_id parent, const blk_spec *s, const char *txt);
block_id    b_rect  (block_id parent, const blk_spec *s);      /* 纯色矩形 */
block_id    b_image (block_id parent, const blk_spec *s, const uint8_t *pix, int w, int h);
block_id    b_surface(block_id parent, const blk_spec *s);     /* 内容协议 §7 */
block_id    b_space (block_id parent, int w, int h);
void        b_set_props(block_id id, const blk_spec *s);       /* 属性更新，不重建 */
void        b_remove(block_id id);                             /* 两阶段销毁 */
void        gui_frame(void);                                   /* 一帧：measure→layout→paint→flush */
void        gui_end(void);                                     /* 退回文本控制台 */
```

`blk_spec` 是"声明的属性集合"（尺寸、padding、gap、对齐、层、令牌引用、文本/位图、回调）。**禁止**任何 API 用 `window` 命名。

`build()` 由三处驱动：内部 UI 模块（任务栏/开始菜单/时钟）、应用模块（内核内 demo）、以及后续 CE ABI 提交（§7）。

## 3. 布局

- 两阶段：`measure`（自底向上算 auto 尺寸，约束 = 父给的最大可用空间）→ `layout`（自顶向下写绝对 x/y）。
- 支持三种容器：`COLUMN`（主轴纵向）、`ROW`（主轴横向）、`STACK`（层叠，子块各自定位，默认左上+居中选项）。
- 对齐：主轴 `start/center/end/space_between`，交叉轴 `start/center/end/stretch`。
- `gap`、`padding` 四边独立；`req_w/req_h >= 0` 为固定尺寸，`-1` 为 auto。
- 文本度量：`w = 8 * scale * strlen`，`h = 16 * scale`（scale ∈ {1,2}，v1 只用 1 和 2）；不换行，超宽截断并写 `…`（用 ASCII `...`）。
- 禁用"父脏则全子树重算"：只有 `dirty_layout` 的子树参与 measure/layout。

## 4. 脏标记与帧调度

- `dirty_layout`：几何/尺寸/最小化/令牌尺寸类变化 → 冒泡到最近布局容器。
- `dirty_paint`：焦点/文本/颜色/可见性 → 只标自身。
- 帧节拍：PIT 100 Hz → **每 3 tick 合成一次（≈33 fps）**；`gui_frame()` 可被显式调用（demo/探针用），但同一 tick 内重复调用只算一次提交。
- 提交期禁止嵌套提交：事件回调里只打脏位，由帧调度器统一提交。
- damage：合成阶段把脏块的旧矩形与新矩形合并成 damage 矩形链表（上限 8 个，超出退化为"包围盒"），只 blit 这些区域。

## 5. 层与绘制

```
LAYER_BG      = 0     /* 壁纸/桌面底色 */
LAYER_CONTENT = 100   /* 图标、普通块 */
LAYER_WORK    = 200   /* 应用块子树（z 决定前后） */
LAYER_CHROME  = 3000  /* 任务栏 */
LAYER_OVERLAY = 4000  /* 开始菜单、右键菜单 */
LAYER_TOAST   = 5000
```

- 绘制顺序：layer 升序 → z 升序 → 树先序；`STACK` 子块按 z。
- 绘制原语（内核内直接写 LFB）：`fill_rect`、`blit24`、`draw_text`（8×16 位图字形）、`draw_border`（1px，可 2 层）。全部走**裁剪栈**（clip rect 与父链求交）。
- 光标：合成结束后统一画 12×12 箭头，使用内核已有的 save/restore 精灵机制（`mouse.c` + `be_vbe24` 的 MC 逻辑），不参与块树。
- 无效区域外不重绘；`visible=0` 的块不参与 measure/paint。

## 6. 样式令牌

```c
struct style {
    uint32_t fg, bg, accent;   /* 0x00RRGGBB */
    uint8_t  scale;            /* 字缩放 1/2 */
    uint8_t  pad;              /* 令牌级 padding */
    uint8_t  border_w;         /* 0/1/2 */
};                             /* v1 无 radius / elevation / alpha */
```

- 定义在 `gui/tokens.c`：`TOK_DARK`、`TOK_LIGHT`、`TOK_HIGH_CONTRAST` 三套值。
- 解析：子块未显式给 `fg/bg` 则继承父块已解析值；令牌变更 = 全局 `dirty_paint`。
- `radius.window`/`elevation.window`/`anim.*` 在 v1 的等价实现：直角 + 1px 双层描边 + 无动画（`anim.duration.*` 恒 0）。它们的字段可以留，但实现必须是"无效果"，避免假承诺。

## 7. 内容协议 v1（应用怎么画进来）

- `BLK_SURFACE`：一块 24bpp、不透明的像素缓冲 + 尺寸；内核合成时 1:1 blit，超出裁剪，不缩放、不做 alpha。
- `BLK_BUTTON`：单行按钮，绘制底/边/居中文案，聚焦（按压）时反色反馈；点击冒泡到自身 `on_click`。
- `BLK_INPUT`：单行输入框，聚焦后接管键盘（可打印字符 / Backspace / Left/Right / Home/End），绘制文本与光标竖线，Enter 触发 `on_submit`；v1 单实例，复用现有全局 key_hook 路径。
- v1 供给方只有内核内模块（任务栏时钟、demo 应用）。CE 侧接入留到 v2：新增 ABI 槽位 `gui_surface_attach(w,h)->ptr` + `gui_surface_dirty(rect)`，由 `gui/compose` 在读帧时检测 dirty 队列；**v1 不实现**，但结构体与 API 预留。
- 该协议是 v1 唯一的"应用内容"通道；块节点化（应用直接建块）留 v2。

## 8. 输入与交互

- 原始输入：`mouse_get_state()`（绝对像素 + 按键位）+ 键盘 `kb_getkey_timed()`。
- 命中：layer 降序 → z 降序 → 坐标落在块矩形内 → 取最深的可命中块（`inert` 跳过）。
- **捕获阶段系统手势优先**：桌面上边缘/角落热区（唤起开始菜单）、任务栏点击、块标题栏拖拽、右下角 resize、`Alt+Tab` 等价切换、`Esc` 退出桌面。命中即消费，不下发。
- 拖拽：改 `req` 位置→打 `dirty_layout`；拖拽期间该子树内容块设 `no_input`，其他子树不重排（验收第 2 条）。
- 焦点：`focused_block` 单槽 + `focus_stack[4]`；模态块（v1 只有开始菜单）出现时向下块设 `inert`。

## 9. 验收（可测，探针必须能打点）

1. **投影幂等**：随机生成 20 组块描述，分别走"全量 rebuild"与"增量 commit"，块树结构哈希（id/kind/父子/几何）一致。
2. **脏标记正确性**：拖动单个块一轮，`stat_layout_nodes` ≤ 该子树节点数；记录到串口。
3. **系统手势优先**：demo 块的 `on_click` 返回"消费一切"，拖拽标题栏仍生效。
4. **重建**：`gui_reset()` 后按块表重建，节点数/几何与 reset 前快照一致，孤儿数 0。
5. **无泄漏**：开关 1000 次块，`stat_blocks_live` 与块表条目数一致，`stat_blocks_leaked == 0`。
6. **提交对齐**：连续 1 秒，`stat_frames` ≤ 33，且 `stat_double_commit == 0`。
7. **帧耗时**：800×600 全量首帧 ≤ 8 ms，拖拽帧（damage ≤ 25% 屏）≤ 4 ms（QEMU `-cpu qemu32 -m 256 -smp 1`，3 次中位数）。

探针口径：串口输出 `GUI:` 前缀行（`GUI:frames=...`），文本控制台在 `gui` 激活期间不参与；探针用 `-serial file:` 抓取，必要时配合 screendump 做视觉回归。

## 10. 里程碑（每阶段必须有可跑命令 + 验收）

| 阶段 | 内容 | 验收 |
|---|---|---|
| M0 | `gui/` 骨架：块树、btable、样式解析、`gui_frame` 提交链、LFB 原语封装、`gui` 命令进出 | 屏幕出桌面底色 + 一个 320×200 带标题栏的块 + 一条任务栏；`Esc` 干净退回文本控制台；文本侧 vprobe 等门禁不受影响 |
| M1 | measure/layout（COLUMN/ROW/STACK、padding/gap/对齐）、diff 提交、脏位 | 改一个块 `req_w` 只重排该子树；20 组随机描述幂等探针通过 |
| M2 | damage 合成 + 块拖拽/resize + 命中 + 焦点 + 层/z | 拖两个块互不干扰；拖拽帧 ≤4 ms；`stat_layout_nodes` 达标 |
| M3 | 任务栏（开始按钮/块列表/时钟）、开始菜单（块列表 + 启动 demo）、Presence 帧计数 | 点开始按钮弹菜单；关闭块有 leaving 帧且句柄回收 |
| M4 | 令牌三套主题切换 + `gui_reset` 重建 + demo 块树应用 + 全量回归 | 切主题无硬编码色残留（静态检查脚本）；reset 重建 100%；vprobe 10/10、E3 2/2、F11 9/9 仍全绿 |

## 11. 代码结构

```
kernel_v25/
  include/gui/{block.h, gui.h, tokens.h}
  src/gui/{btable.c, tree.c, desc.c, layout.c, paint.c, compose.c,
           input.c, tokens.c, chrome.c, demo.c}
  src/shell.c            # 新增 `gui` 内建命令（进入/退出）
  tests/gui_{layout,paint,idempotent,drag,leak}.py
docs/临时废弃/块化GUI-进度.md      # 每轮更新的进度与打点
```

## 12. 风险与砍项

| 风险 | 处理 |
|---|---|
| 块树在内核态出 bug = 内核崩 | `gui_reset()` 可重入；每次 frame 前后做节点计数断言；`gui` 命令可随时退出 |
| 像素带宽（800×600×3 ≈ 1.37 MB/帧） | 只 blit damage；帧上限 33 fps；VMware SVGA 25 Hz flush 下不追求更高 |
| 无 alpha/圆角导致"看起来不像桌面" | 用 token 配色 + 1px 双层描边补偿；不为观感引入混合 |
| 应用接入缺失导致"只有壳" | 先做内核内 demo 块树（文本/矩形/位图/任务栏）确保链路完整；CE 接入明确列为 v2 |
| 布局引擎复杂度失控 | v1 只有三种容器；不做 Grid/Flex-wrap/基线对齐 |

## 13. 明确不做（v1）

多显示器、吸附分屏、圆角/阴影/半透明/变换动画、Grid、文本换行与富文本、应用节点化、跨进程代理与沙箱、无障碍 AT 协议、FLIP 动画。

## 14. 圆角与贴边策略（per-corner radius，v2 calm 外观档位）

> 本节为 v2 calm & soft 外观档位的追加规格，不回溯改写上文 v1 砍项约定。圆角不再按块整体取
> 统一半径，而是**逐角判定**；与兄弟块或父块完全贴边的那一侧走方角对接。本节决定 cov 形状，
> 覆盖率合成（见 §14.4）决定 cov 如何落到像素，两者同时生效后才出图。

### 14.1 逐角判定（禁全局统一半径）
- 每个角由两条边界定；**任一条边贴边，该角半径 = 0（方角）**。
- 贴边定义：布局量化（走 8pt 网格归整）后坐标**精确相等**——x/y/w/h 与父内容区边界或兄弟块
  边界同值，**容差 0**；不许用“看起来接近”的阈值判定贴边。
- 圆角半径按块自由边尺寸走既有阶梯档（小控件 8 / 按钮图标 12 / 面板弹出层 16 / 大卡片 24），
  但每个角独立取值；贴边角强制取 0。

### 14.2 贴父内容区边界
- 内嵌卡片的上下左右内边：贴到父内容区边界的那一侧，该侧两角方角。
- full-bleed 通栏块：左右全方角，外侧沿用父外形，不新画弧。

### 14.3 与兄弟块紧贴
- 相接那条边整条方角；两块间**零缝隙、零叠压**——不得因各自圆角在接缝漏出父底色缝，也不得
  两边各画一条描边形成 2px 双线。
- 描边在贴边侧合并：共享边只画 **1px 分隔线**（取父/子描边色中较暗一档），各自贴边侧描边省略；
  自由边照常画描边。
- 阴影在贴边侧取消：贴边处不得投影（避免接缝造假空隙/暗带）；阴影只出现在自由边外侧。

### 14.4 覆盖率合成（cov 如何落像素）
- 每块对每像素算覆盖率 `cov ∈ [0,255]`，`out = under*(1-cov) + color*cov`，`under` 为该像素
  当前已合成好的父表面结果；不使用 XOR、`dst=src` 或“先写再抠”。
- `cov=0` 的角外区域必须逐像素等于父表面原值（再由父形状裁剪兜底）；`cov=255` 块内等于块色；
  边缘 1px 带内 cov 单调过渡（连续曲率，非锯齿弧）。
- 父形状裁剪：子块/子文本按父的圆角形状裁剪，不只矩形裁剪；子块贴到父圆角区时跟随父曲线，
  但子块靠内的那个角方角。
- 阴影为块本体之下、父表面之上的独立外扩合成层，不靠压暗块色伪造；阴影 alpha 叠加后角部不得
  把父内容透出当“阴影纹理”。

### 14.5 组件成组规则
- 按钮、输入栏、菜单项、列表行成组紧贴时（菜单项纵向排列、Settings 行列表）：**组内相接边
  方角，只有整组最外沿的角圆**；只有独立浮起的卡片/窗口四角才全圆。

### 14.6 验收用例（像素可判定）
1. 父卡内嵌子块贴左 / 贴顶；
2. 两块横向紧贴；
3. 纵向菜单项整组；
4. full-bleed 通栏块。

每例采样接缝两侧像素，断言：无父底色缝（接缝处无第三方颜色行）、无双线（分隔线厚度 = 1px）、
贴边侧角点 3×3 邻域内无弧线过渡像素（方角）、接缝处与两侧块色差 ≤1 级（无阴影暗带）。
dark / light / hc 三主题各跑一遍，附修前/修后同坐标截图与 diff。

### 14.7 术语表（追加）
- **radius（逐角半径）**：单个角的圆角半径 px；贴边角为 0。
- **flush（贴边）**：布局量化后坐标与父内容区边界或兄弟块边界精确相等（容差 0）。
- **packed（成组紧贴）**：兄弟块间零缝隙、零叠压地排成一组；组内相接边方角，仅整组外沿圆角。

### 14.8 C 轮贴边方角实测现状（calm，dark/light/hc）
- 四组探针场景（inset 贴父左/顶 + 右/底对照、hpair 横向紧贴、vgroup 纵向成组、bleed 通栏底条）
  × 三主题 × J1–J6 共 72 格，实测 **72/72 PASS**；明细与逐例 JSON/放大图见仓库外
  `evidence-fix/00-composite/c-flush/summary.md`。
- 实测口径：兄弟共享边收敛为 1px 分隔线（HC 同）；贴父/屏幕边不描边、不投影；贴边侧接触角方角，
  整组最外沿四角保留圆角；bleed 左右顶满屏、外侧沿用屏幕边。
- 已修：vgroup 组内接缝左右外沿 1px 边框缺口——`body_border()` 贴边擦除条带收进未擦除侧边框之内
  （水平条带避开侧边框列、垂直条带避开上下边框行）；J6「接缝侧边框连续」中段缺失 0px。
- 采样限制：自由根子块与根层面板同色，接缝父底色不可靠颜色区分；外沿圆角角点 cov=0 露出同色父表面，
  圆角几何以边框弧线放大图为准。

## 15. 损伤区覆盖兜底（新增规格）

> 本节为本轮残影收口追加的新增规格，不改动前述条目口径。

15.1 **present 前必须完成损伤区覆盖兜底**：每条 damage 矩形在重合成前，先以当前主题
bg 角色色填实整条矩形，再按 layer→z→树先序重画相交节点 body。即使某块生命周期出错、
某片区域无人落笔，屏上也只能是纯底色，不得保留上一帧内容形成残影。

15.2 **损伤范围按子树包围盒取并集**：拖动 / 缩放的损伤 = 旧子树包围盒 ∪ 新子树包围盒，
遍历子树取绝对坐标并集（计入 OVF_VISIBLE 逃逸子块与阴影外扩边）；不得只取被拖块自身矩形。
旧包围盒在改几何前快照，新包围盒在改完布局后计算。

15.3 **覆盖结论由构造保证，不做逐像素位图记账**：每条 damage 矩形在重合成前已由 15.1
预填 bg 结构性全覆盖，损伤区内 `uncovered ≡ 0` 是构造性结论，无需再分配覆盖位图逐像素
记账（内核无多帧堆分配，60KB 位图亦放不下单帧）。唯一告警点：矩形面积 ≤0 或预填被跳过时，
串口 `GUI:warn coveredskip rect=x,y,w,h`；除此之外不设 uncovered 扫描，也不以位图
记账作为覆盖证据。

15.4 **验收口径**：拖动后旧位置（扣除新旧矩形重叠区）非背景像素 = 0；损伤带外区域与基线
diff = 0（时钟区除外）；整屏触碰像素相对 480000 显著小于整屏重绘。

## 16. 组件圆角半径档（新增规格）

> 本节为 B 轮角部透底验收追加的新增规格，不改动 §15 口径。半径阶梯与
> `docs/developer/93-设计规格/gui/桌面美学-苹果G2规格.md` §2.1 对齐；无 alpha 下用超椭圆掩码逐像素混合
> （paint.c `CALM_RADII` 路径），角外覆盖率 0 必须保留父表面原值。

### 16.1 六组件目标半径档

| 组件 | 块 / 层 | 目标半径 | 档位依据（G2 §2.1） |
|---|---|---:|---|
| Settings 卡片（外框） | LAYER_WORK 面板 | **r = 16** | 面板 / 窗口外框、弹出层 |
| 开始菜单（外框） | LAYER_OVERLAY 菜单 | **r = 16** | 弹出层 / 菜单外框 |
| 按钮（BLK_BUTTON，高 24px） | 内嵌控件 | **r = 12**（高 = 24 时即胶囊 r=h/2） | 标准按钮 / 桌面图标卡 |
| 输入栏（BLK_INPUT） | 内嵌控件 | **r = 8** | 小控件 / 单行输入框 |
| Notepad 窗口（外框） | LAYER_WORK 窗口 | **r = 16** | 窗口外框 |
| 浏览器窗口（外框） | LAYER_CONTENT 窗口 | **r = 16** | 窗口外框 |

### 16.2 嵌套与贴边规则
- 嵌套块半径不得大于父块半径（同心法则：内层半径 + 内外间距 ≤ 外层半径）；
  按钮 / 输入栏落在窗口或卡片内，半径档低于外框。
- 贴父内容区四边、或与同列兄弟上下紧贴的边，该边角强制方角（`flush` 判 0），
  不得为凑圆角冲出父块边界。
- 胶囊形（按钮）半径恒为高度一半，不参与同心减法。

### 16.3 现状普查（B 轮，dark / calm 档实测）
- 令牌层 `tokens.c` 三套主题 `.radius = 0`；圆角实际由 paint.c `CALM_RADII = {8,12,16,24}`
  按块短边分档（≥128→24，≥64→16，≥32→12，其余 8）。
- 圆角路径仅在 **calm 样式档**（`gui_style_calm()`，命令 `gui style calm|app`，落盘
  `/etc/style`）且块非 ROOT / 非 bleed / 非 CHROME / 非 BG、`corner_mode != 1` 时生效；
  默认 app 档下六组件均为方角。采样必须在 calm 档进行。
- 浏览器外框根块为 LAYER_WORK（`browser.c br_build_ui`），资格合格；其内容视图
  LAYER_CONTENT 被排除，属正常分层。浏览器外框 `corner_mode` 保持 0（继承圆角），无需强改。
- 菜单行 / 关闭块等与父内容区或同列兄弟紧贴的边，按 flush 规则该边角强制方角；
  菜单行本身是贴列面板行，四角方角是规则结果，不是漏圆。
- 当前 demo 桌面**无独立 BLK_BUTTON / BLK_INPUT 实例**：按钮工厂在 `decl.c`，
  输入框在 `inputbox.c`，但未被 Settings / Notepad / 浏览器开屏实例化；菜单行是面板行，
  浏览器地址栏是面板条。按钮 r12 / 输入栏 r8 档待对应实例落地后再采。
- 验收采样：通用设施 `evidence-fix/scripts/corner_probe.py`；每角采角外 8 点零差异、
  块内 4 点 + 中心填充色、法线序列无尖峰、父层单渲染帧同坐标 diff = 0，
  外加几何存在性：绝对角点 ≠ 填充色、距角心 r-1 内点 = 填充色。

### 16.4 收尾轮实测补充（dark / calm，探针场景）
- 探针专用开屏档（不进产品默认桌面）：`gui shot-controls calm dark` 建一张卡片内含
  BLK_BUTTON 120×24 与 BLK_INPUT 180×24；`gui shot-empty calm dark` 出干净参照帧；
  `shot-settings/notepad/browser/menu` 抑制示例面板或上移菜单。
- **实测缺口（待下一轮修绘制，本轮不改）**：按钮、输入栏在 calm 档**未吃到圆角**，
  角点 = 填充色，crop 为带边框直角矩形；工厂 `b_button`/`b_input` 未显式置 `corner_mode`，
  其绘制路径是否绕过 `calm_shape_eligible` 掩码需核查。
- 外框类（Settings/Notepad/浏览器/菜单）四角角点实测为 bg/过渡色，圆角存在；代码按短边
  落 r24 档（≥128），与 16.1 目标 r16 存在档位差距，留待档位调优轮处理。
- 嵌套 flush 正文体（Settings/Notepad 正文卡片）按 16.2 规则方角，几何角点=填充色，
  属规则结果；圆角证据取外框根块，填充色证据取正文体，分两份 JSON 留存。

### 16.5 （新增规格 · B 轮圆角修复后实测，dark / calm 档探针场景）

- **半径落地规则（新增实现口径）**：`paint.c base_radius_px()` 按块类型取固定档——
  BLK_BUTTON r12、BLK_INPUT r8；外框根块（Settings/Notepad/浏览器/菜单）经
  `st.corner_radius=16` 显式收档；其余仍按短边阶梯。`base_rad_ri()` 统一取
  `min(r, w/2, h/2)` 后映射掩码档。
- **资格复核结论**：按钮/输入栏在 calm 档**未被** `calm_shape_eligible()` 排除
  （`paint.c:289`：非 ROOT/bleed、layer=LAYER_WORK、corner_mode=0）；上一轮方角观感
  源于短边阶梯落 r8 + 父卡同色掩盖角部，非绘制路径绕过圆角掩码。
- **实测半径（dark / calm）**：Settings/Notepad/浏览器/菜单 r16；按钮 r12（24 高胶囊）；
  输入栏 r8。`body_border` 沿同一 cov 掩码 `fill_round` 走，不允许方角边框盖圆角。
- 探针口径补充：同色父表面上的控件，角点=父色也算圆角切出；标题/行前景字形覆盖在
  表面色之上不计填充不符；兄弟控件矩形可在父层 diff 中 `--exclude`。


### 16.6 （新增规格 · 第二轮 light/hc 同口径验收）

- **三主题同一路径（规则变更）**：圆角 calm 路径只受样式档 `gui_style_calm()` 门控，
  dark / light / hc 三套令牌共享同一 `fill_round` cov 掩码；`calm_on()` 不再按
  `TOK_HIGH_CONTRAST` 整体豁免方角。HC 的 2px 边框由 `body_border` 沿同一掩码收边，
  不允许方角边框盖圆角。
- **HC 角部判定顺序（探针口径）**：先判绝对角点是否 = 块填充色（等于即几何不存在=真
  FAIL）；若角点 = 边框色，再看 r-1 内点，标 `edge-carrier` 单列说明，不算 PASS 也不算
  漏底；其余读数按父表面色/背景色/阴影过渡常规口径。角外对角线另查边框色残留点清单。
- **实测半径（light / hc，calm 档）**：与 dark 一致——外框根块 r16、按钮 r12、输入栏
  r8；主题只换色，几何矩形不变。light 24/24 PASS，hc 24/24 PASS，两轮 edge-carrier
  角均为 0；父卡片自身边框矩形在子控件角外扫描中按 `--exclude` 跳过。


## 17. 开始菜单 overlay 几何契约（新增规格 · D 轮）

> 适用对象：`LAYER_OVERLAY` 开始菜单浮层。overlay 与任务栏**不同父**，不套 §14 贴边方角规则。

### 17.1 块属性（append-only，新增字段不改既有语义）
- `anchor`：锚定参照（取任务栏 Start 按钮左边）。
- `place`：`above` | `below`，菜单相对任务栏的放置侧，默认 `above`。
- `flip`：上方可用空间不足时翻到另一侧。
- `clamp`：把整框钳制进可用区（屏幕 − 任务栏带 − 安全边距）。
- `max_w` / `max_h`：宽高上限，按可用区给出；超高时菜单内部滚动。

### 17.2 求解顺序（固定，不可调换）
1. **期望尺寸**：shrink-to-content，列布局按内容收敛自然宽高；
2. **按可用区钳制宽高**：`max_w`/`max_h` = 屏幕 − 任务栏带 − 安全边距；超出则压到上限并进入滚动；
3. **最后才定锚点 / 方向**：按 `anchor` 取 Start 左边，按 `place` 落位；上方不足按 `flip` 翻侧；
   最后把整框 `clamp` 回屏内安全区。
> 顺序颠倒会出现“钳制完还越界”或“翻转到仍放不下的一侧”。

### 17.3 硬约束（像素可判定）
- 菜单矩形 ∩ 任务栏矩形 = **0 相交像素**；
- 菜单四边完整落在屏内并留安全边距（本轮安全边距 8px）；
- 超高时菜单内部滚动，首末项都可达；滚到底末项 bbox 完整在内容框内、首项已滚出视口；
- overlay 在任务栏之上且不透明：菜单矩形内不得透出任务栏像素 / 桌面底色透明洞。

### 17.4 交互
- 点菜单外部关闭；`Esc` 关闭；方向键上下移动选中，回车执行当前选中项；再次点 Start 切换开/关。

### 17.5 D 轮实测（calm，dark/light/hc）
- 两档任务栏高度：默认 32（顶 y=568）、加高 48（顶 y=552）；3 主题 × 普通/加高/超高共 9 例，
  几何 D1–D4 **9/9 PASS**；交互自检 4 项全 PASS。明细见仓库外 `evidence-fix/00-composite/d-overlay/summary.md`。

## 18. 基础缺陷与 Settings 外观修正（新增规格 · E 轮）

> 本节为 E 轮追加的新增规格，append-only 字段，不改 §14–§17 既有口径。

### 18.1 容器描边 `stroke`（E1-①）
- 块 spec 与 block 各追加一份 append-only `stroke` 字段；`desc.c` apply_spec 镜像。
- 容器分支（COLUMN/ROW/STACK/FREE/ROOT）在 `border_w` 非零时补 `body_border`；`stroke` 未设则不画环。
- 可判定：设描边块四边取色 = 主题 border 色，内区域 = panel 色；未设块四边 = panel 色（无环）。三主题正反例均通过。

### 18.2 按钮三态色阶（E1-③）
- 按钮维护 `pressed_block` 静态槽与 hover/focus 态；注入钩子 `gui_inject_press_block/hover_block/hover`。
- 色阶：闲置本体填充；hover 向白混 12%（`mix_white`）；pressed 向黑混 18%（`mix_black`）；聚焦反色优先。
- 可判定：同点亮度单调 pressed < idle < hover，相邻态差 ≥2 级；连续两帧 hover 读数与像素一致。

### 18.3 标题行两端分列（E4-⑦ / 08a）
- 窗口/面板标题行（标签 + Close）`align_main = ALN_SPACE_BETWEEN`，标签居左、关闭钮居右，不再同 row 左端堆叠连写叠压。
- Notepad 标签固定串 `"Notepad"`，文件路径留在状态行，不拼进标题。
- 可判定：修复后两帧标题区 diff=0；标签 fg 墨迹完整成词。

### 18.4 自绘 radio 图形（08c）
- radio 由 ASCII 占位 `"( ) "/"(*)"` 改为自绘真图形：16×16 外环 border 色；选中态中心 8×8 accent 内点；
  `usr` 存选项序号，render 回调 `st_radio_render`。
- 可判定：选中环顶 = border 色、内点 = accent；未选环为空环无内点。

### 18.5 E 轮实测（calm）
- E1-① 三主题正反例 PASS；E1-③ 亮度 pressed=34 / idle=43 / hover=67；E4-⑦ 标题区 diff=0/13000；
  08c 选中环顶 (85,90,102)、内点 (76,141,255)。C 轮回归 12 场景 × J1–J6 = 72/72 PASS。
  明细见仓库外 `evidence-fix/05-e-basic/summary.md`。

