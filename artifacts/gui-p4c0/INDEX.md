# P4-C0：菜单行身份化（负 z → 行序索引 / block_id）

把开始菜单行的"身份/动作"从 `z` 字段迁出：`z` 只表达同层叠压次序。行序由既有
`menu_row_ids[]` 索引承载，行动作由平行表 `menu_row_act[]` 承载；未新开"专用负 z"。
`terms[4]` 迁堆与 registry 未并入本批。

## 1. 六处（含派生点）逐处表

| # | 位置（改后 chrome.c） | 原用途 | 改法 |
|---|---|---|---|
| 1 | 应用行构建循环（旧 `app.z = -(a + 1)`） | 用负 z 编码应用动作码 1..7（a=0 → z=-1 …） | 删 `app.z = …`；动作码存平行表 `menu_row_act[n] = -a - 1`，行 id 仍入 `menu_row_ids[n]`。 |
| 2 | `on_menu_row`（旧 `int32_t act = row->z`） | 点击时从行 z 反查动作：<0 应用 / 0 示例 / >0 raise 目标 id | 按 `id` 在 `menu_row_ids[]` 查索引，动作取 `menu_row_act[i]`；分派三分支原样保留。 |
| 3 | `gui_probe_menuclick`（旧子树扫 `c->z == -1` 找 Notepad 行） | 反查首行 | 直接取 `btable_get(menu_row_ids[0])`（Notepad 恒为首行，行序索引）。 |
| 4 | `gui_probe_clickup` 正常点按（旧 `c->z == -1`） | 同上 | `menu_row_ids[0]`。 |
| 5 | `gui_probe_clickup` 移出松手（旧 `c->z == -1`） | 同上 | `menu_row_ids[0]`。 |
| 6 | `gui_probe_menu_itest` 回车定位（旧扫 `r->z == -1` 得 `np_idx`） | 同上 | `np_idx = menu_row_n > 0 ? 0 : -1`。 |
| 派生 | menuclick raise 路径（旧扫 `c->z > 0`、`(block_id)srow->z`） | 遗留：用 z 携带待 raise 工作块 id | 一并迁到平行表：扫 `menu_row_act[i] > 0`，目标 id 取 `menu_row_act[idx]`；不再读行 z。 |

- 行身份：`block_id`（`menu_row_ids[]`）；行序：数组索引（与 `menu_sel`/`menu_paint_sel` 既有口径一致）。
- 菜单行不再写任何 z；`spec_panel` 默认 `z=0`，兄弟行同层不叠压，叠压次序由插入序决定。
- 平移栈、块树、z 合法来源（compose raise/new、canvas/desc 拷贝）未动。

## 2. 判据两条（实测数字）

### 判据 1：`z == -1` / `(a + 1)` 残留 = 0
命令：`grep -nE "z == -1|\(a \+ 1\)" kernel_v25/src/gui/chrome.c`
结果：**无匹配（RC=1，0 行）**。

### 判据 2：全树 `->z =` 总数不增
字面量 `->z =`（含 `==` 前缀误匹配）计数：

| 口径 | 改前 | 改后 |
|---|---|---|
| 字面 `->z =` 全树计数 | **9** | **5** |
| 其中真实赋值（排除 `==`） | 4 | **4**（不增） |

改后真实赋值 4 处（合法叠压来源，与改前一致）：
```
canvas.c:107   b->layer = s->layer; b->z = s->z; b->visible = s->visible;
compose.c:558  b->z = layer_max_z(b->layer) + 1;
compose.c:592  b->z = layer_max_z(b->layer) + 1;
desc.c:35      b->z = s->z;
```
改后字面计数 5 = 上述 4 真实赋值 + `popover.c:63` 一处只读比较 `b->z == best->z`。
脏位直写违例计数（排除 compose/layout/desc/canvas）：**0**（前后不变）。

## 3. 三态帧 + 新断言

帧目录：`artifacts/gui-p4c0/`（800×600 PPM/PNG）。

| 态 | 帧 | 驱动 | 串口/观测 |
|---|---|---|---|
| 键盘导航·首行选中 | `menu-open.ppm/.png` | `gui shot-menu-geo` | `sel=0 rows=8 first=(4,4,172,24) last=(4,186,172,24)` |
| 键盘下移·高亮跟随 | `menu-down.ppm/.png` | 开菜单后 `Down` 键 | 与 open 帧 PPM 字节级不同（高亮下移） |
| 菜单滚到底 | `menu-tall.ppm/.png` | `gui shot-menu tall` | `rows=24 ovf=2 scroll=78 nat=630 maxh=552`（超高走内部滚动，已到底） |
| 点击选中 | 复用 `gui-p3c/window-ink` 帧（产品路径 Alt+T → Enter 激活 Terminal） | 真实按键 | `TERM:open`，WINDOW_INK GREEN |

新断言（`tests/gui_stack_gate.py` 新增组 `MENU_SEL_ROW`）：按串口 `menu-rect` 给出的
第 `sel` 行矩形（`sel=0` → 首行 `menu_row_ids[0]`），断言高亮/字形像素落在该行矩形内，
不只看 dirty 有没有改。PASS 行：
```
== MENU_SEL_ROW 菜单高亮落点行矩形守卫 ==
sel=0 rows=8 first=(4, 4, 172, 24) last=(4, 186, 172, 24)
selected-row ink=244
  PASS :: rows >= 8
  PASS :: sel == 0 (首行选中)
  PASS :: expected row on screen
  PASS :: highlight/text ink in selected row >= 20
  PASS :: row order first above last
MENU_SEL_ROW result=GREEN
```

## 4. 六门禁（新构建 `kernel_v25/catos.iso`，mtime 01:23:58 晚于首个源码改动 01:22:29）

| 门禁 | 结果 | 片段 |
|---|---|---|
| link --strict | **RC=0**，warn 453（基线 453） | `gate/link.log` |
| pixel | **6/6 PASS**（期望值零改动） | `gate/pixel.log` |
| drag | **2/2 PASS**，`damage_rects=1 damage_area=768 b_same=1 result=1` | `gate/drag.log` / `drag-serial.log` |
| e3 | **RC=0**，`steps=2 ok=2 fail=0` | `gate/e3.log` |
| vprobe | **RC=0**，`steps=10 ok=10 fail=0` | `gate/vprobe.log` |
| stack all | **6/6 GREEN**（含新增 MENU_SEL_ROW） | `gate/stack-all.log` |

SUMMARY：
```
== SUMMARY: STACK_BUTTON=GREEN REGION_CLOSE=GREEN RAISE_FLIP=GREEN
             ZORDER_TERM=GREEN WINDOW_INK=GREEN MENU_SEL_ROW=GREEN ==
```
WINDOW_INK 墨量（基线逐项一致）：`win=10015 title=6537 body=1579 status=391`。

### 面积三项（新构建实测，基线未变）
| 项 | 串口行 | rects | area |
|---|---|---|---|
| 桌面首帧 | `GUI:frame first=1 us=25483 rects=1 area=480000`（`gate/serial-base.log`） | 1 | 480000 |
| 拖拽 | `GUI:drag … damage_rects=1 damage_area=768 … b_same=1 result=1` | 1 | 768 |
| 关窗 | `DMG: rects=1 rect0 x=0 y=0 w=800 h=600 area=480000`（`gate/serial-region.log`） | 1 | 480000 |

## 5. 改动文件清单

- `kernel_v25/src/gui/chrome.c` — 菜单行动作/身份迁出 z：新增 `menu_row_act[32]` 平行表；6 处 + raise 派生点改读索引/表。
- `tests/gui_stack_gate.py` — 新增 `run_menu()` 组 `MENU_SEL_ROW`（高亮落点行矩形断言），接入 `all`/SUMMARY/rc；`ART_P4C` 证据目录。
- `artifacts/gui-p4c0/` — 本批证据（三态帧 + 串口 + 六门禁片段 + 本索引）。

未改：块树 / z 合法来源 / 几何 setter / 光标 / 版本号 2.82 / CE ABI / pixel 期望值；无大数组进 `.bss`（`menu_row_act[32]` 与既有 `menu_row_ids[32]` 同规模静态表，沿用既有容量）。
