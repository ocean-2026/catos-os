# P4-C1 / #229 光标绘制顺序 — 证据索引

构建：`kernel_v25/catos.iso`（mtime 02:41:08，晚于全部源码改动）；`build/kernel.pe` 02:41:08。
改动面（仅本批真实改动）：`kernel_v25/include/render_be.h`、`kernel_v25/src/be_vbe24.c`、`kernel_v25/src/gui/compose.c`、`tests/gui_cursor_static.py`。
未碰 `chrome.c`、未改版本号 / CE ABI / pixel 期望值、未做 git。

## 1. hide / show 调用时机与差分

**旧路径（`compose.c` 改前）**：合成完成、脏位清理之后，帧末才调 legacy
`be->mouse_cursor(mx,my,1)`，而它内部是 `mc_restore() → mc_save_and_draw() →
blit old∪new`。调用点在**影子→LFB 的 dmg blit 循环之前**：

- `mc_save[]` 存的是上一帧底色。帧 N 合成新内容后，`mc_restore()` 用上一帧旧底色
  覆盖光标区 → 又把这堆旧底色存成新 `mc_save`，自延旧画面；光标停着、底下内容变了
  （时钟每秒、终端滚动）时，压着的 12×12 永久停在两帧前画面，只有移动才恢复。
- 箭头先 blit、dmg blit 后到，箭头落在 dmg 内会被后续 dmg blit 切掉一角。

**新路径（改后）**：

- `render_be` 头 **append-only** 两个可空函数指针 `mouse_cursor_hide(void)` /
  `mouse_cursor_show(void)`；`NULL` 后端回退 legacy `mouse_cursor()`，既有字段语义未改。
- `be_vbe24.c`：
  - `v24_mouse_cursor_hide()`：纯 `mc_restore()`，把上一帧存底还原进影子（**不回拷
    LFB**）；`mc_restore` 清 `mc_valid`，保留 `mc_x/mc_y` 供 show 重采。
  - `v24_mouse_cursor_show()`：帧末从鼠标状态取回指针坐标并夹紧，`mc_save_and_draw()`
    从影子重采**最新**底色 + 画白箭头；影子模式下仅回拷箭头 12×12 矩形。
  - legacy `v24_mouse_cursor(x,y,visible)` 保留兼容，内部补写 `mc_visible`。
- `compose.c`：
  - 帧开头（`dmg_reset()` / `paint_begin_frame()` 之后、第一遍收集 dmg 之前）调
    `be->mouse_cursor_hide()`；
  - 删除旧帧末 `mouse_get_state` + `be->mouse_cursor(mx,my,1)` 块；
  - 影子→LFB 的 dmg blit 循环**之后**调 `be->mouse_cursor_show()`。

完整差分见 `source.diff`。

## 2. 三条验收实测（探针 `tests/gui_cursor_static.py`）

产品路径进 GUI，指针甩到右下角时钟一带停留；连取两帧，间隔 2.5s（≥2s）。
原始串口帧：`serial-static.log`；两帧 PPM：`cursor-static-a.ppm` / `cursor-static-b.ppm`。

探针输出（`static-probe.log`）：

```
CURSOR_STATIC bbox_a=(788, 588, 796, 599) bbox_b=(788, 588, 796, 599)
CURSOR_STATIC white_a=28 white_b=28
CURSOR_STATIC third_a=[] third_b=[]
CURSOR_STATIC ring_a=2 ring_b=2
CURSOR_STATIC same_pos=1 static_area=480000
CURSOR_STATIC result=1
```

1. **无第三种颜色**：12×12 箭头矩形内非白像素只与矩形外环带（当前底色/文字色，
   ring 2 色）匹配，`third_a=[] third_b=[]`——无旧底色残留。两帧一致。
2. **箭头置位像素全白**：`MC_ARROW` 点阵共 28 个置位像素；两帧 `white=28/28`，
   全部为纯白 `0xFFFFFF`，无被 dmg blit 切角的缺角。
3. **静止帧 blit 面积不因光标增大**：箭头矩形在 dmg[] 循环**之后**单独回拷，不计入
   `stat_damage_area()`。本构建 stack 门禁 REGION_CLOSE 实测**静止帧**
   `DMG quiet={'rects': 0, 'area': 0}`；拖拽基线 `damage_rects=1 damage_area=768`；
   首帧 `rects=1 area=480000`；关窗 `rects=1 area=480000 [(0,0,800,600)]`。
   探针内 `static_area=480000` 是首帧打点值（dmg dump 未开，非静止帧），静止帧面积
   以 stack 门禁 quiet 行 `area=0` 为准。

### 修前对照（未采集，说明）

旧 ISO 已被 02:41:08 新构建覆盖，本轮无法在旧二进制上复跑同探针；修前第三种颜色
（旧底色残留）未在本批抓帧。复现依据来自改前代码读码定位：旧帧末 `mc_restore()` 用
上一帧旧存底覆盖并回存，静止帧自延旧画面。探针判据（环带对照 + 纯白点阵）在修后构建
上全绿；若需修前对照，需回退到 P4-C0 `8ce3e44` 二进制另跑，留待后续批次。

### 前后次序对比（箭头切角）

- 改前：箭头在 dmg blit **之前**画入影子，dmg 矩形后到 LFB 会把落在其内的箭头像素盖掉；
- 改后：dmg 矩形先回拷 LFB，`show()` 再重画箭头并仅回拷箭头矩形，箭头在最上层，
  28/28 白像素完整（断言 2 实测）。

## 3. 六门禁片段（本构建 02:41:08）

| 门禁 | 命令 | 结果 |
|---|---|---|
| link | `check_link_layout.py build/kernel.pe --strict` | RC=0，warn=453（基线） |
| pixel | `gui_pixel_regress.py catos.iso` | 6/6 PASS，`RESULT=PASS` |
| drag | `gui_drag_probe.py` | 2/2 PASS，`damage_rects=1 damage_area=768 b_same=1` |
| e3 | `e3_regress.py catos.iso` | steps=2 ok=2 fail=0 |
| vprobe | `vprobe_regress.py catos.iso` | steps=10 ok=10 fail=0 |
| stack | `gui_stack_gate.py all` | 6 组全 GREEN |

stack SUMMARY：

```
== SUMMARY: STACK_BUTTON=GREEN REGION_CLOSE=GREEN RAISE_FLIP=GREEN
            ZORDER_TERM=GREEN WINDOW_INK=GREEN MENU_SEL_ROW=GREEN ==
```

WINDOW_INK 墨量基线逐项一致：`win=10015 title=6537 body=1579 status=391`。
违例计数：`dirty_paint=1` 非白名单写点 = 0。

## 4. 文件清单

- `kernel_v25/include/render_be.h` — append `mouse_cursor_hide` / `mouse_cursor_show`
- `kernel_v25/src/be_vbe24.c` — `mc_visible` 静态；hide/show 实现；legacy 补写
  `mc_visible`；struct 注册两钩子；include `mouse.h`
- `kernel_v25/src/gui/compose.c` — 帧前 hide、dmg blit 后 show；删旧帧末 legacy 块
- `tests/gui_cursor_static.py` — 静止帧探针（两帧 ≥2s、环带第三色对照、箭头全白）
- `artifacts/gui-p4c1/source.diff` — 三源码文件完整差分
- `artifacts/gui-p4c1/{link,pixel,drag,e3,vprobe,stack}.log` — 六门禁原始片段
- `artifacts/gui-p4c1/static-probe.log` / `serial-static.log` / 两帧 PPM

## 5. 问题清单 #229 落库素材（供父代理成文）

- **症状**：光标停着不动、底下内容变化（时钟秒跳、终端滚动输出）时，光标压着的
  12×12 区域永久停在两帧前画面；移动鼠标后才恢复。箭头落在后续刷新的窗口/面板内时
  被切掉一角。
- **根因**：软件光标旧生命周期 `mc_restore() → mc_save_and_draw() → blit old∪new`
  在合成之后、dmg blit 之前执行；`mc_save[]` 是上一帧存底，`mc_restore()` 把旧底色
  盖回当前帧并再次回存，形成旧画面自延。箭头先画、dmg blit 后到，箭头像素被后到的
  损伤矩形覆盖。
- **判据**：① 静止两帧（间隔 ≥2s）箭头矩形内无非环带颜色（无第三色）；② 箭头点阵
  置位像素帧内全部纯白（无切角）；③ 静止帧 dmg 面积不被光标增大（箭头矩形在 dmg[]
  之外单独回拷，quiet 帧 area=0）。
