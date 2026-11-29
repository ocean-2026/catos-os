# CatOS GUI P1b —— 几何写方收口批次证据（P1b）

- 基线 HEAD：`9774715`（批次 A 已落，工作树起点干净）
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`
- 范围：几何直写点收口到两个 setter；P1a 抽出的 `drag_clamp_bounds()` 接回；补 x<0 半出屏实机证据。
- 约束遵守：未改 `reorder_z` / `gui_mark_dirty`(union) / damage 统计 / z 赋值 / clip 栈上限；未改 `catos_version.h`、CE ABI、8KB 栈、`.bss` 约束；未引 GPL/AGPL；未动既有门禁断言语义；未 git add/commit/push；无残留 QEMU。

## 1. 两个 setter 最终签名 / 位置

声明：`kernel_v25/src/gui/gui_int.h:78-79`

```c
void gui_set_pos(block *b, int x, int y);
void gui_set_geom(block *b, int w, int h);
```

实现：`kernel_v25/src/gui/layout.c`

| setter | 行号 | 只写的声明属性 | 约束 / 标脏 |
|---|---|---|---|
| `drag_clamp_bounds(block *b, int *nx, int *ny)`（static，R3.1/R3.3 C4 唯一夹紧落点） | layout.c:407 | — | drag_bounds 单次收敛：SCREEN 整屏 / LOOSE 标题条+6px / PARENT 父内容框 |
| `gui_set_pos(block *b, int x, int y)` | layout.c:442 | `pos_x` / `pos_y` / `moved=1` | 夹紧在 setter 内单次应用；`dirty_layout=1`、`dirty_paint=1`；不落绝对 x/y |
| `gui_set_geom(block *b, int w, int h)` | layout.c:453 | `req_w` / `req_h` / `moved=1` | `dirty_layout=1`、`dirty_paint=1`；不写位置、不落绝对 w/h |

共同规则（落码于两 setter 内）：不直接写 `b->x / b->y / b->w / b->h`；只标脏、不出帧；moved 块的跨帧绝对几何由 layout 读 pos 落。

配套布局落点（layout.c，moved 块由 pos 落绝对几何）：

- layout.c:232（STACK 分支）：`if (c->moved) { c->x = c->pos_x; c->y = c->pos_y; }`
- layout.c:321（叶子分支）：`if (c->moved) { c->x = c->pos_x; c->y = c->pos_y; }`

## 2. 改造点清单（生产直写 → setter）

| file:line（改造前语义） | 改后调用 |
|---|---|
| input.c:407 拖拽 MOVE（原直写 `b->x/b->y/pos_x/pos_y/moved`） | `gui_set_pos(b, nx, ny)` |
| input.c:433 缩放尺寸（原直写 `b->w/b->h/req_w/req_h`） | `gui_set_geom(b, nw, nh)` |
| input.c:434 缩放位置（原直写 `b->x/b->y`） | `gui_set_pos(b, nl, nt)` |
| compose.c:457 `ui_cascade_place` 级联摆放（原直写 `b->x/b->y/moved`） | `gui_set_pos(b, x, y)` |
| notepad.c:269 开面板定位（原 `pr->x=140; pr->y=64; moved=1`） | `gui_set_pos(pr, 140, 64)` |
| browser.c:915 开面板定位（原 `pr->x=112; pr->y=48; moved=1`） | `gui_set_pos(pr, 112, 48)` |
| settings.c:169 开面板定位（原 `pr->x=140; pr->y=64; moved=1`） | `gui_set_pos(pr, 140, 64)` |
| chrome.c:1151 桌面条目摆放（原直写 `pi->x/pi->y/pos_x/pos_y/moved`；`px_x/px_y` 锚点偏移保留直写） | `gui_set_pos(pi, ix, iy)` |

`drag_clamp_bounds()` 已从 input.c 移入 layout.c:407（static），仅由 `gui_set_pos` 调用一次；input 拖拽路径不再就地夹紧、不回写几何。

附带收口（读侧 R2/R5.2，非几何写线）：`input.c:113-117` `hit_allowed()` 对 `BLK_ROOT` 祖先补屏幕天花板裁剪——根不论层高低，屏外点一律不可命中。此前 WORK 级浮层因 `layer > parent->layer` 逃逸连根屏裁剪一并跳过，x<0 段会被误命中；本批按 R2「根块生效区即屏幕」补齐。

探针侧配套（不改断言语义，仅补泵帧）：`gui_probe_loose`、`gui_probe_deny` 在注入序列后补一次 `layout_run()`，让 setter 标脏的 pos 落成绝对几何再回读。

## 3. 收敛前后 grep 度量

原命令（A7.1 §3.1 S1，原样）：

```
cd kernel_v25/src/gui
grep -nE -e '->(x|y|w|h|pos_x|pos_y|moved)[[:space:]]*=[^=]' *.c | grep -v '==' | wc -l
```

| 口径 | before（HEAD 9774715） | after（本批工作树） |
|---|---|---|
| 全树 S1 直写总数 | **135** | **129** |
| 其中 layout.c（S2 布局落盘，允许） | 16 | 22（两个 setter 内 6 处声明属性写入） |

说明：剩余 129 处中，生产事件/组件路径直写已按本批清单全部改走 setter；未动部分为——
探针/演示注入、根框帧尺寸重置（compose.c:590-591）、P3/P4 待收敛模块（images.c / anim.c / canvas.c / sak.c / popover.c / svg.c / cap2* / cvchan / decl 等）、以及 input.c:384 滚动条 thumb 的 `moved` 标记（P3 脏位/thumb 语义）。

## 4. 五门禁 RC（全跑，关键行原样）

构建：`cd kernel_v25 && sh build.sh iso` → `OK -> .../kernel_v25/catos.iso`。

| 门禁 | 命令 | RC | 关键行 |
|---|---|---|---|
| 链接布局严格校验 | `python3 tools/check_link_layout.py build/kernel.pe --strict` | **0** | `[link] _bss_end = 0x0215cc78 ...`；仅既有 bss arena 告警，无 fatal |
| e3 回归 | `python3 tests/e3_regress.py kernel_v25/catos.iso` | **0** | `PASS badptr verdict PASS` / `PASS conc verdict PASS`；`steps=2 ok=2 fail=0`（2/2） |
| vprobe 回归 | `python3 tests/vprobe_regress.py kernel_v25/catos.iso` | **0** | `steps=10 ok=10 fail=0`（10/10；fr/cat/hw/str/strcpy/wr/fw/pw 全 PASS） |
| 像素回归 | `python3 tests/gui_pixel_regress.py kernel_v25/catos.iso` | **0** | `== 6/6 checks passed ==` / `RESULT=PASS`（6/6） |
| 拖拽探针 | `python3 tests/gui_drag_probe.py` | **0** | `SUMMARY 2/2 PASS`；deny `sample_moved=1 result=1`；drag `damage_rects=1 damage_area=768 ... b_same=1 result=1`（2/2） |

额外验收（批次 A 定稿口径下 setter 接回应转绿）：

| 探针 | RC | 关键行 |
|---|---|---|
| `python3 tests/gui_loose_probe.py` | **0** | `GUI:loose w=96 h=52 lx=4294967206 ly=0 rx=794 ry=576 partial=1 result=1`；`LOOSE_RESULT 1`（lx=-90 / rx=794，宽松档夹紧成立） |

原始日志：`gate-link.log`、`gate-e3.log`、`gate-vprobe.log`、`gate-pixel.log`、`gate-drag.log`、`gate-loose.log`（同目录）。

## 5. x<0 半出屏实机证据

取证脚本：`tests/gui_offscreen_shot.py`（独立新增，不改既有门禁断言）；内核侧 `gui offscreen before|after` 探针（chrome.c），复用真实记事本实例 `gui_notepad_open`，经真实注入路径 `gui_inject_press/move/release` 拖拽。

| 图 | 文件（绝对路径） | 串口打点 | 说明 |
|---|---|---|---|
| 拖动前（x>=0） | `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/gui-p1b/offscreen-before.png`（`.ppm` 同源） | `GUI:offscreen before x=140 y=64 w=520 h=328` | 记事本完整在屏内：标题「Notepad」、「Close」、状态行齐全 |
| 拖到 x<0 后 | `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/gui-p1b/offscreen-after.png`（`.ppm` 同源） | `GUI:offscreen after x=4294967176 y=64 w=520 h=328 ox=4294967180 oy=74 hit_out=0 hit_in=4 target=1` | x=-120（无符号 4294967176）；左缘被裁、标题栏左段不可见、右缘（Close 按钮 + 右边框）仍完整 |
| 命中探针结果 | 串口行留证（`serial-offscreen-after.log`），画面同 after 图 | 被裁左段点 `(ox,oy)=(-116,74)` → `hit_out=0`（未命中任何窗口）；屏内右段点 `(x+w-20, y+10)` → `hit_in=4`（命中本窗子块，`target=1`） | 屏外/被裁段不可命中，可视区仍命中；与视觉同真 |

串口原始：`serial-offscreen-before.log`、`serial-offscreen-after.log`（同目录）。

## 6. 已修功能抽验（两项）

- **拖动残影**：drag 探针串口 `GUI:drag ... measured=0 total=5 subtree=2 damage_rects=1 damage_area=768 ... b_same=1`——拖拽只重绘目标子树，damage 矩形单块、面积 768，第二帧 `b_same=1` 几何稳定，无旧帧残留；after 截图窗口平移后旧位置为纯背景，无拖影。
- **光标刷新**：before/after 两张截图均只渲染单个干净箭头光标（after 图光标位于右段可视区 ~(380,300)），无光标拖尾/重影；拖拽松手后光标随帧刷新到位。

## 7. 未做完 / 留到 P2-P4 的项

- **滚动条 thumb 的 `moved` 标记**（input.c:384）：thumb 位置由滚动状态驱动，非声明位置语义，留 P3 随脏位/thumb 模型一起收口。
- **images.c(5) / anim.c(5) / canvas.c(1) / sak.c(1) / popover.c(2) / svg.c(3) / cap2p_* / cvchan / decl / blkgen** 等模块内的几何直写：按 A7.1 优先级留 P3/P4，本批未触碰。
- **探针 / 演示注入直写与根框帧尺寸重置**（chrome.c 71 处、compose.c:590-591 等）：按合同明确不动。
- **脏位直写**（`dirty_layout`/`dirty_paint`/damage 统计）：属 S3，留 P3；本批仅 setter 内部置位，调用点原有脏位写入保留。
- **FREE 容器内 moved 块的 pos 落点**：本批只接 STACK / 叶子两条 moved 分支；FREE moved 跨帧保持沿用旧行为，待 P3 核 FREE 声明偏移语义后统一。
- 未做 git commit/push（按约束）；ISO 未拷贝到 `D:\CatOs`（本批为云内批次 B，交付以本目录证据为准）。

## 8. 收口追加（合并前由父代理复核的三处修正）

1. **`gui_set_geom` 去掉 `moved=1`**：`moved` 只由 `gui_set_pos` 置位（语义是「位移已定，x/y 取 pos_x/pos_y」）。尺寸变更若顺带置 moved，单独调用 `gui_set_geom` 的块（最大化 / 程序化改尺寸）会立刻跳到 `pos` 默认值 (0,0)。改尺寸必须与本块 `set_pos` 成对调用（resize 路径即 `input.c` 先 `gui_set_geom` 再 `gui_set_pos`），该约束已写进 setter 注释。改动后重建并五门禁复跑：link RC=0 / e3 2/2 / vprobe 10/10 / pixel 6/6 / drag 2/2（`frame_us=3147 budget_ok=1 result=1`）。
2. **初始落位在布局前调用**：`chrome.c:1151`（桌面条目）、`browser.c:915`、`notepad.c:269`、`settings.c:169` 的 `gui_set_pos` 发生在首次 `layout_run()` 之前，此刻 `BOUND_PARENT` 分支读到的父块几何还是上一帧（首帧为 0 尺寸）。当前 PIXEL 6/6 说明未露头，但**不要把它当稳定契约使用**：任何依赖父框夹紧的初始定位，都应在父块完成一次布局后再调用，或显式给父块尺寸后再 `set_pos`。
3. **命中根屏裁剪**：`hit_allowed()` 对 `BLK_ROOT` 单独按屏幕矩形裁剪（详见 `docs/CatOS-内核问题清单.md` #226 与 `docs/history.md` 同批易错点）。这属 R2 读侧收口，已在 A7.1 S1 清单标记「已收敛(P1b)」。
