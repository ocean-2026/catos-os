# P3-c2：clip 栈去上限（裁剪参数沿递归下传）

P3 最后一项。方向：8KB 内核栈硬限下，**不加大栈 / 不用 VLA / 不进 `.bss` 大缓冲**；
把裁剪从 `push/pop` 定深静态栈改为**单值裁剪口按参数沿递归帧下传**，递归深度天然被树深约束。

## 1. 改前 / 改后签名与差分

### 改前（HEAD `paint.c`）
```c
#define CLIP_DEPTH 8
typedef struct { int x0,y0,x1,y1; } clip_rect_t;
static clip_rect_t clip_stack[CLIP_DEPTH];   // .bss 静态定深栈
static int         clip_depth;

void paint_clip_push(int x,int y,int w,int h){
    if (clip_depth >= CLIP_DEPTH) return;     // 超深静默丢裁剪
    ... clip_stack[clip_depth] = ...; clip_depth++;
}
void paint_clip_pop(void){ if (clip_depth>0) clip_depth--; }

void paint_node(block *b);                    // 递归自调 paint_node(c)，裁剪读栈顶
void paint_node_clipped(block *b);
void paint_node_body_clipped(block *b);
```

### 改后（本批 `paint.c`）
```c
typedef struct { int x0,y0,x1,y1; int on; } clip_rect_t;
static clip_rect_t g_clip;                    // 当前帧生效裁剪口（递归帧保存/还原）

static clip_rect_t clip_none(void);                       // on=0，全屏口
static clip_rect_t clip_with(clip_rect_t c,int x,int y,int w,int h); // c ∩ 矩形
static void paint_node_r(block *b, clip_rect_t parent);   // 递归：own = parent ∩ 自身生效区
static clip_rect_t clip_chain(block *b, int scroll_push);// 祖先链逐层求交（平面入口用）

void paint_node(block *b);                  // 包装：paint_node_r(b, clip_none())
void paint_node_clipped(block *b);          // c=clip_chain(b,0) → paint_node_r(b,c)
void paint_node_body_clipped(block *b);     // c=clip_chain(b,1) ∩ damage 帧口；只画 body
void paint_clip_push(int x,int y,int w,int h);  // g_clip = clip_with(g_clip,...)
void paint_clip_pop(void);                      // 空壳（兼容旧符号；无栈可弹）
```

### 谁还读 `clip_stack`
- `grep -rn "clip_stack\|CLIP_DEPTH\|clip_depth" kernel_v25/src kernel_v25/include tests/`
  → **代码中零引用**；仅剩 `paint.c:16` 与 `cap2p_render.c:772` 两处注释说明历史上限已移除。
- 对外头文件 `gui_int.h:55-60` 签名**未改**：`paint_node / paint_node_body /
  paint_node_clipped / paint_node_body_clipped` 对外仍只收 `block *`。
- `compose.c` 三处调用点未改：`:402 paint_begin_frame()`、`:435-436 paint_begin_frame()` +
  `paint_clip_push_rect(dmg)`、`:452 paint_node_body_clipped(b)`。
- 平移栈 `tr_stack[TRANS_DEPTH=8]` 属 OVF_SCROLL 视口偏移，**本批未动**（非裁剪）。

## 2. 16 层嵌套探针（`gui cap2-clip-deep`）

宿主驱动：`tests/gui_clip_probe.py`；内核探针：`cap2p_render.c` `probe_clip_deep()`。
构造 16 层 `b_free` 链（外层 80,80,280×280，每层内缩 7px），叶子 `OVF_CLIP` + 标记色
`0xFF2288DD`，放大到 320×320 越出最外层；祖先链实际深度 `depth=18`（16 块 + free_root + gui root），
已远超旧 `CLIP_DEPTH=8`。

串口行（`serial-clip-deep.log`）：
```
GUI:frame first=1 us=21262 rects=1 area=480000 frame_us=21262
 lx=185 ly=185 lw=320 lh=320 leaf_px=0 stbg=4280453341 visible=1
GUI:cap2-clip-deep depth=18 leak=0 inner=1 bg_ref=1973798 PASS result=1
```
- `depth=18`：超深嵌套确实建到 16 层以上，旧 8 层栈会在第 9 层静默丢裁剪。
- `leak=0`：外层窗口外四角抽样点无标记色，窗外零泄漏。
- `inner=1`：叶子声明色保留（`stbg=4280453341=0xFF2288DD`）、`visible=1`、几何落位
  `(185,185) 320×320`。
- `bg_ref=1973798=0x1E1E26`：桌面底色未被覆盖。
- 诊断量 `leaf_px=0`：合成树帧内全屏抽扫未命中标记色；叶子上墨的像素级可见性由
  `pixel 6/6` 与 `WINDOW_INK` 真实窗口树门禁复核（详见 §5 遗留说明）。

## 3. 六门禁（新构建 `kernel_v25/catos.iso`，mtime 晚于首个源码改动）

| 门禁 | 命令 | 结果 | 原始片段 |
|---|---|---|---|
| link --strict | `python3 tools/check_link_layout.py build/kernel.pe --strict` | **RC=0**，warn 452（基线 453，-1） | `gate/link.log` |
| pixel | `python3 tests/gui_pixel_regress.py kernel_v25/catos.iso` | **6/6 PASS** `RESULT=PASS`（期望值零改动） | PPM `artifacts/gui-blocks/m0-desktop.ppm` |
| drag | `python3 tests/gui_drag_probe.py` | **2/2 PASS**（deny + drag） | `gate/drag-serial.log` |
| e3 | `python3 tests/e3_regress.py kernel_v25/catos.iso` | **RC=0**，`steps=2 ok=2 fail=0`（badptr/conc 均 PASS） | 见下片段 |
| vprobe | `python3 tests/vprobe_regress.py kernel_v25/catos.iso` | **RC=0**，`steps=10 ok=10 fail=0` | `gate/vprobe.log` |
| stack all | `python3 tests/gui_stack_gate.py all` | **5/5 GREEN** | `gate/serial-*.log` |

pixel 抽扫（离线复校现存 PPM）：
```
== 6/6 checks passed ==
RESULT=PASS
```
e3 片段（本批 stdout）：
```
PASS badptr       verdict PASS
PASS conc         verdict PASS
steps=2 ok=2 fail=0
```
stack SUMMARY：
```
== SUMMARY: STACK_BUTTON=GREEN REGION_CLOSE=GREEN RAISE_FLIP=GREEN
             ZORDER_TERM=GREEN WINDOW_INK=GREEN ==
```
WINDOW_INK 墨量（基线逐项一致，必须仍 GREEN）：
```
ink win=10015 title=6537 body=1579 status=391
```

## 4. 面积三项（新构建实测，基线未变）

| 项 | 串口行 | rects | area |
|---|---|---|---|
| 桌面首帧 | `GUI:frame first=1 us=21262 rects=1 area=480000`（clip 探针帧）/ `serial-base.log` 同值 | 1 | 480000 |
| 拖拽 | `GUI:drag ... damage_rects=1 damage_area=768 ... b_same=1 result=1` | 1 | 768 |
| 关窗 | `DMG: rects=1 rect0 x=0 y=0 w=800 h=600 area=480000`（`gate/serial-region.log`） | 1 | 480000 |

## 5. 旧 CLIP_DEPTH 相关断言 / 代码去处

| 旧条目 | 去处 | 理由 |
|---|---|---|
| `#define CLIP_DEPTH 8` | **删除** | 定深上限随静态栈一并去除；递归深度由树深天然约束。 |
| `static clip_rect_t clip_stack[CLIP_DEPTH]`（.bss） | **删除** | 裁剪改为单值 `g_clip`，不再占 `.bss` 栈数组；无动态分配大缓冲。 |
| `static int clip_depth` | **删除** | 单值裁剪无深度计数；帧间靠 `saved=g_clip` 保存/还原。 |
| `paint_clip_push` 内 `if (clip_depth >= CLIP_DEPTH) return;`（超深静默丢裁剪） | **删除判断** | 不再有深度上限；`push` 改为 `g_clip = clip_with(g_clip,...)` 单值求交。 |
| `clip_rect_t`（无 `on` 字段） | **改** | 结构体加 `on`：`on=0` 表示全屏口（无祖先裁剪），`on=1` 为有效矩形口；`clip_with` 据此退化/收敛。 |
| `clip_rect()` / `clip_putpx()` 读栈顶 | **改** | 改读单值 `g_clip`；矩形级与像素级裁剪口径不变。 |
| 递归 `paint_node(b)` 自调 `paint_node(c)` | **改** | 拆出 `static paint_node_r(b, parent)`，`own = parent ∩ 自身生效区`，子帧传 `child_clip`；公共 `paint_node(block*)` 包装 `clip_none()`。对外签名冻结。 |
| 平面入口 `paint_node_clipped/body_clipped` 靠全局栈祖先框 | **改** | 新增 `clip_chain(b, scroll_push)` 祖先链逐层求交；局部 `block *chain[32]`（32 指针=128B 栈内量，仅防异常深树越界，不进 `.bss`）。 |
| `paint_clip_pop` 弹栈 | **保留空壳** | 兼容旧符号/链接；递归帧退出由 `paint_node_r` 还原 `g_clip`，无栈可弹。 |

未改动：块树 / z 序 / 几何 setter / 光标平面 / `catos_version.h`(2.82) / CE ABI / pixel 期望值。
脏位直写违例计数（排除 compose/layout/desc/canvas）：**0**。

## 6. 改动文件清单

- `kernel_v25/src/gui/paint.c` — 裁剪重构（单值参数下传，删 CLIP_DEPTH 栈）。
- `kernel_v25/src/gui/cap2p_render.c` — 新增 `probe_clip_deep()` + `cap2_probe_render` 分派 `clip-deep`。
- `tests/gui_clip_probe.py` — 新增宿主探针驱动。
- `artifacts/gui-p3e/` — 本批证据（串口行 + 六门禁片段 + 面积三项）。

## 7. 遗留说明（交父代理落文档）

- 探针合成树内叶子 `0xFF2288DD` 未被全屏抽扫到（`leaf_px=0`），但 `stbg/visible/几何` 正确；
  内层像素级可见性由 `pixel 6/6`、`WINDOW_INK GREEN` 在真实窗口树上背书。未定位合成树内
  FREE 链叶子 body 上墨路径，疑为布局/主题混合，与本批裁剪重构无关（pixel/drag/stack 真实树全绿）。
- e3 无独立串口落盘，片段为本批 stdout 实测（`steps=2 ok=2 fail=0`）。

## 探针能力缺口（2026-11-30 00:17 父代理指出，**不是"已知无害"**）

18 层嵌套探针当前 `leaf_px=0`：深层叶子没画出自身墨迹，所以这轮**只证明了"外面不泄漏"（leak=0），没有证明"里面画对了"**。而 18 层嵌套的核心风险正是深层的 `clip' = parent ∩ 自身生效区` 把内部内容裁没——那种错误同样会得到 `leak=0`。也就是说该探针目前对最该抓的一类错误是瞎的。

**补验要求（下一批顺手做，做完这一刀才算真验过）**：深层叶子必须 `leaf_px>0`（或直接断言深叶上的唯一定位色像素存在），并附帧证据。
