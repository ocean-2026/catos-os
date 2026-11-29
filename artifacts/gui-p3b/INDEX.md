# P3-b1 脏位直写收口台账

## §0 权威基数（父代理逐行核定，2026-11-29 16:17）

全树 `dirty_paint = 1` 共 **42 行**，归属如下（此前"34–35""37""40"三种说法以本节为准）：

### 违例 34 处（收口目标，8 个文件）

| 文件 | 行数 | 批次 |
|---|---:|---|
| `input.c` | 7 | **P3-b2（先做，拖动/滚动链，紧邻几何 setter）** |
| `chrome.c` | 12 | P3-b3（P2 刚改过 z 规则，复用同批探针） |
| `browser.c` | 9 | P3-b4（最独立，放最后） |
| `images.c` | 2 | P3-b5 |
| `inputbox.c` | 1 | P3-b5 |
| `popover.c` | 1 | P3-b5 |
| `settings.c` | 1 | P3-b5 |
| `anim.c` | 1 | P3-b5 |

### 合法 8 处（不动，且不得计入违例）

| 位置 | 理由 |
|---|---|
| `layout.c:450` / `layout.c:464` | `gui_set_pos` / `gui_set_geom` setter 自身单源标脏 |
| `desc.c:124` | 声明期 `geo_changed` 分支 |
| `canvas.c:142/176/184` | 画布例外通道（03 附则 D1） |
| `compose.c:486` / `compose.c:496` | 内部子树标脏辅助（D4 正式登记） |

### 终态判据（唯一口径）

```
grep -rn "dirty_paint *= *1" kernel_v25/src/gui | grep -vE "compose.c|layout.c|desc.c|canvas.c" | wc -l   # 必须 = 0
```

> 说明：此前用 `grep -v compose.c` 统计会把 `layout` 2 + `desc` 1 + `canvas` 3 一并算成违例，得出 40/37 的错误基数；子代理的 34（含 35 的估差）才对齐。已收口 16 处（term 7 / notepad 3 / filemgr 6）不计入上表 34。


基线 commit：`a1434d8`（P3-a）。本批未做 git 操作，改动待父代理统一提交。
口径：`grep -rn "dirty_paint *=" kernel_v25/src/gui kernel_v25/include`。
本批只收口 `= 1` 标脏直写；`= 0` 清理/入口实现不计违例。

## 1. 写点计数（before → after，按文件）

| 文件 | before 直写 | after 直写 | 分类 | 本批动作 |
|---|---:|---:|---|---|
| term.c | 7 | 0 | 组件直写（违例 D2） | 已收口 → `gui_mark_dirty(b->id)` |
| notepad.c | 3 | 0 | 组件直写（违例 D3） | 已收口 → `gui_mark_dirty` |
| filemgr.c | 6 | 0 | 组件直写（违例 D5） | 已收口 → `gui_mark_dirty` |
| browser.c | 9 | 9 | 组件直写（违例 D4） | 残留，下一批 |
| chrome.c | 12 | 12 | 组件直写（违例 D8） | 残留，下一批 |
| images.c | 2 | 2 | 组件直写（违例 D7） | 残留，下一批 |
| inputbox.c | 1 | 1 | 组件直写（违例 D9） | 残留，下一批 |
| input.c | 7 | 0 | 组件直写（违例 D1） | **P3-b2 已收口** → `gui_mark_dirty`（见 §2b） |
| popover.c | 1 | 1 | 组件直写（违例 D10） | 残留，下一批 |
| settings.c | 1 | 1 | 组件直写（违例 D6） | 残留，下一批 |
| anim.c | 1 | 1 | 组件直写（违例 D12） | 残留，下一批 |
| canvas.c | 3 | 3 | 附则 D1 画布例外通道族（cv_pixel/cv_blit24/cv_dirty 本体） | 保留，不动 |
| compose.c | 2(+1 清理) | 3 | 合法：`mark_all_paint`/`mark_subtree_paint` 入口实现 | 保留，不动 |
| layout.c | 2 | 2 | 合法：`gui_set_pos`/`gui_set_geom` setter 入口实现 | 保留，不动 |
| desc.c | 1(+1 清理) | 2 | 合法：`apply_spec` 提交期 diff | 保留，不动 |
| paint.c | 0 | 1 | 内部清理/清位路径 | 保留，待下一批逐点核 |

**P3-b1 收口 16 处**（term 7 + notepad 3 + filemgr 6）。
**P3-b2 收口 7 处**（input.c，见 §2b）。三 + 一文件 after 计数均 0，grep 复核无命中。
**残留违例合计 27 处**：browser 9 / chrome 12 / images 2 / inputbox 1 / popover 1 / settings 1 / anim 1。
终态判据实测：`grep -rn "dirty_paint *= *1" kernel_v25/src/gui | grep -vE "compose.c|layout.c|desc.c|canvas.c" | wc -l = 27`（目标 0，下一批继续）。
**保留合法/例外**：canvas 3（附则 D1）+ compose/layout/desc/paint 内部路径。

## 2. 本批替换点（语义等价，未扩脏区）

- term.c:289 状态行；313/316 t_focus 新旧标题条；426 开实例到上限 body；494 滚动 body；541 键入 body；616 探针键入 body → `gui_mark_dirty(b->id)`（子树 bbox 被父块包含，范围不扩大）。
- notepad.c:149 状态行；370 np_key body；382 np_wheel body → `gui_mark_dirty`。
- filemgr.c:97 状态行；223/344/467 行标签循环；281/284 fm_focus 新旧标题条 → `gui_mark_dirty`。

## 2b. P3-b2 input.c 7 处逐处收口表

| # | 位置 | 原语义 | 新入口 | 是否改范围 |
|---|---|---|---|---|
| 1 | input.c:283（on_wheel 滚动容器） | 整块：滚动容器子树重绘；同句 `dirty_layout=1` 保留 | `gui_mark_dirty(sc->id)`（284 原有调用点保留，删直写） | 否。子树 bbox = 容器块 bbox，未扩 |
| 2 | input.c:306（on_press 抓到 thumb） | 整块：容器子树重绘；`dirty_layout=1` 保留 | 新增 `gui_mark_dirty(sc->id)`（307） | 否。按下不改几何，仅补损伤标记 |
| 3 | input.c:384（on_drag_move 拖 thumb） | 整块：容器子树重绘；`dirty_layout=1`、`sb->moved=1` 保留 | `gui_mark_dirty(sb->id)`（387 原有调用点保留，删直写） | 否。thumb/track 均在容器子树内 |
| 4 | input.c:411（OVF_VISIBLE 逃逸子块父块） | 父块自身脏（补旧位底色）；子块本身已在 #5 标脏 | `gui_mark_dirty(b->parent->id)`（412） | 入口为整父子树标记；损伤并集仍取父块 bbox，未扩到父块外 |
| 5 | input.c:438（拖拽/缩放被拖块） | 整块：被拖块子树；`dirty_layout=1` 保留 | `gui_mark_dirty(b->id)`（443 原有调用点保留，删直写） | 否。损伤 = 新 bbox ∪ 旧 bbox，口径未变 |
| 6 | input.c:495（hover 旧目标上溯链） | 整条祖先链逐块补脏（到 root 直接子层止） | 链内逐块 `gui_mark_dirty(p->id)` | 否。逐块子树标记，链口径与原一致 |
| 7 | input.c:499（hover 新目标上溯链） | 同上 | 链内逐块 `gui_mark_dirty(p->id)` | 否 |

**thumb `moved` 悬案核查结论**：sb 架构里 thumb/track **不是独立 block**，滚动容器 `sb` 即 `overflow=OVF_SCROLL` 的容器块，thumb 几何由 `scroll_y` 在绘制期派生（sb.c:52-73）。拖动态 `sb->moved=1` 在 input.c:384（drag-move 帧）已置；press 帧（305）不改几何，无需 `moved`。未发现"直写脏位掩盖 thumb 未标 moved"的情况；此处不立悬案，留 P3-b3 复核 chrome/input 其余 moved 点。

## 2c. chrome.c 手动 `layout_run()` + `mark_subtree_paint` 补偿点登记（附则 D4）

枚举 `layout_run()` 后紧跟 `mark_subtree_paint` 的位置，分两类：

| file:line | 路径 | 为什么必须手动布局 | 处置 |
|---|---|---|---|
| chrome.c:1278-1281（`tb_rebuild`） | **运行期真实路径**（任务栏动态重建按钮） | 重建子树后新块默认几何未落，需一次 `layout_run` 收敛自然宽高/位置；该遍会清脏位，故整子树补标 | 保留手动 layout；已补注释 `/* 此处手动 layout_run 会清脏位，故补 mark_subtree_paint */`；mark_subtree_paint 按附则 D4 登记为第四条正式入口（整子树强制重绘，不做矩形并集） |
| chrome.c:3548-3549（`mw ovl`/`open2` 探针） | **探针取证路径** | 探针帧需在同一 tick 内强制过 sort_paint 并整树重绘，供主机截屏比对 | 保留；已补同类注释，标注非运行期旁路 |

其余 `layout_run()` + `mark_subtree_paint(root)` 成对位置（chrome.c:185-757 一带）均为 demo-build 探针夹具，不在本批收口范围；P3-b3 处理 chrome 12 处违例时再逐点区分夹具/应用路径。

## 3. 面积口径冻结（P3-b2 收口后实测，门禁基线未变）

- 桌面首帧（pixel-serial.log 实测）：`GUI:frame first=1 us=21397 rects=1 area=480000` —— **首帧 area 仍 480000、rects 仍 1**。
- 拖拽帧（drag 门禁实测）：`GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 damage_rects=1 damage_area=768 frame_us=2604 budget_ok=1 b_same=1 result=1` —— **拖拽 area 仍 768、rects 仍 1、b_same=1**。
- 关窗帧（region 组实测）：`DMG: rects=1 rect0 x=0 y=0 w=800 h=600 area=480000`；region 断言 `outside_changed=0`、窗口内部变更占比 PASS。

## 4. 门禁结果（P3-b2 构建后实测，分组跑未用 all）

- region 组：REGION_CLOSE=GREEN；pixel：**6/6 PASS**；drag：**2/2 PASS**；e3：**2/2 PASS**（badptr/conc）；vprobe：**10/10 PASS**；link `--strict`：**RC=0**（仅 `net_fail_code` arena window warn）；stack GREEN；flip GREEN；ztwo GREEN。
- 未改几何 setter / clip 栈 / 光标平面；未改 `catos_version.h`(2.82)；未改 CE ABI；未改 `gui_pixel_assert.py` 期望值；未放宽断言。

## 5. 滚动残影证据位（`artifacts/gui-p3b/scroll-residue.*`）

- 探针：`gui scroll-residue bottom|up`（chrome.c 主流程钩子，留活会话进 idle_loop 供截屏）；串口 `SCROLL:residue` 行。
- 种子编号行 `L01..L30`；帧 `scroll-bottom/up.ppm/png`；串口 `serial-scroll-bottom/up.log`。

### 5.1 取帧路径（P3-b2b 重写，对齐 `gui_pixel_regress.py`）

控制台提示符 → 单条 shell 命令 `gui scroll-residue bottom|up`（主流程 `con_request_mode(CON_MODE_VBE24)` 切图形面 → `gui_begin` → `demo_build` → 钩子开终端灌编号行）→ settle 8s → screendump。脚本硬校验 PPM 必须 **800×600**，否则判 ERROR（640×400 控制台假帧不再计入）。实测两帧均 `800x600`。

### 5.2 模型侧断言（串口）—— GREEN

- bottom `top=38 total=61 follow=1`；up `top=32 total=61 follow=0`，delta=6（两轮滚轮 ×3 行）；块矩形 `(8,8,384,448)`。
- up 可见顶带 [32..37]：`L16, > echo L17, L17, > echo L18, L18, > echo L19`；底带 [49..54]：`> echo L25, L25, > echo L26, L26, > echo L27, L27`。
- 顶带无 L25–L30 残留；底带无 L01–L03 残留。

### 5.3 三条决定性判别（P3-b2c 实测）

**判别 1：产品侧 vs 探针侧（同口径 body 非底色像素数，body=(12,40,376,392)）**
- `gui mw term`（既有多实例探针路径）：**body ink=0**；
- `gui scroll-residue up`（本批探针路径）：**body ink=0**。
- 两帧均 800×600。产品路径模型数据在位（`MW:term buf0=hel buf1=xy hist0=2 hist1=1`），
  但像素同样空白。**定性：不是探针 bug，属产品侧真实缺陷方向**（按父代理规则停手，未改产品绘制代码）。
- 旁证：mwterm 帧仅在分隔线处看到输入行缓冲碎片 `xy`，环回输出行未上屏。

**判别 2：body 进没进绘制链（DRAW_ORDER 已加 `snap=` 字段）**
- up 帧 DRAW_ORDER 共 25 块；body id=23 **in_order=True，snap=0**（出现两次，bottom/up 帧各一）。
- 定性：body 已进 paint 收集链，但 `snap=0`；脏位未按整子树传到子块（与"字画不出来"是两件事）。

**判别 3：render 时刻几何（`TR:render` 行）**
- `TR:render id=23 w=376 h=392 show_limit=23`（两次一致）。
- 定性：**几何非 0**，排除"body h=0 空画、行循环 0 次"假设；render 被调用、底色 fill 上屏，
  环回文本行未绘制。

### 5.4 像素侧口径修正（P3-b2c 落定）

- 带内（DMG damage 矩形）diff>0 **只证明重绘过**，依赖字形上屏；字形不上屏时不成立，记信息项，不作硬失败。
- **带外为零才是残影的反面判据**：damage 矩形之外、排除任务栏时钟豁免矩形
  `EXEMPT=(700,575,100,25)` 后，其余区域 diff 必须 ==0。豁免矩形显式写进断言与本文档，
  不靠"有时钟所以不算数"。
- 本批实测：band-in `px=176076 diff=0`；band-out(excl. clock) `px=301424 diff=0` —— 带外零残留成立。

### 5.5 残留挂账

终端体块环回文本不上屏为产品侧待修缺陷（判别 1/2/3 数据见上）；修复前带内 diff>0 的
严格重绘断言无法成立。脚本 `tests/gui_scroll_residue.py` 已含三 guest 对照、DRAW_ORDER/snap
解析、TR:render 几何取证、时钟豁免带外统计与 800×600 假帧拦截。

## 6. 预留证据位（护栏 ② ③ ④）

- ② 滚动残影：见 §5，严格像素断言下一批补。
- ③ 拖拽旧位：drag 门禁复测 `damage_rects=1 / damage_area=768 / b_same=1`，未变大。
- ④ 光标独立平面（后一批）：预留验收两条 —— (a) 光标区无残影（旧位置被底层像素覆盖）；(b) 拆平面后整帧 blit 面积不得变大（需给出拆平面前后面积对比数字，防全帧重刷副作用）。

## 7. 未收口残留清单及原因

| 组 | 处数 | 原因/下一步 |
|---|---:|---|
| browser.c | 9 | P3-b4；需逐点核对列表/标题/链接行标脏口径 |
| chrome.c | 12 | P3-b3；探针/状态栏/菜单等，注意探针路径与 UI 路径分开（补偿点见 §2c） |
| images.c | 2 | P3-b5；含大图缩放/标签标脏，需核对子矩形口径 |
| inputbox.c | 1 | P3-b5 |
| popover.c | 1 | P3-b5 |
| settings.c | 1 | P3-b5 |
| anim.c | 1 | P3-b5；动画帧标脏，注意周期标脏范围 |
| canvas.c | 3 | 附则 D1 画布例外通道，按契约保留 |
| compose/layout/desc/paint | 内部 | 入口实现/setter 提交期 diff/清位路径，合法保留 |

本批未遇到「入口无法等价替换」的点位；input.c 7 处均为整块/整链 `gui_mark_dirty` 等价口径，无 `gui_mark_dirty_union` 子矩形替换（滚动条 thumb 非独立块，无子矩形直写）。

## 8. P3-b3：chrome.c 12 处脏位收口（#228 修复后基线）

### 8.1 收口对照表（终态 `grep -rn "dirty_paint *= *1" kernel_v25/src/gui | grep -vE "compose.c|layout.c|desc.c|canvas.c" | wc -l`：27 → **15**）

| # | 行号（收口后） | 原语义 | 新入口 | 是否改脏区范围 |
|---|---|---|---|---|
| 1 | `chrome.c:1003` `desk_blank_click` | 取消选中：旧选中桌面条目边框重绘 | `gui_mark_dirty(o->id)` | 否（整块） |
| 2 | `chrome.c:1016` `desk_icon_click` | 选中切换：旧条目重绘 | `gui_mark_dirty(o->id)` | 否（整块） |
| 3 | `chrome.c:1017` `desk_icon_click` | 选中切换：新条目重绘 | `gui_mark_dirty(nb->id)` | 否（整块） |
| 4 | `chrome.c:1312` `tb_poll` | 按钮活动态翻转重绘 | `gui_mark_dirty(bb->id)` | 否（整块） |
| 5 | `chrome.c:1344` `clock_refresh` | 时钟文本块自身重绘（叶子无子树） | `gui_mark_dirty(tb->id)` | 否（整块；原注释「只打自身脏位」保留） |
| 6 | `chrome.c:1512` `menu_paint_sel` | 菜单行选中高亮重绘 | `gui_mark_dirty(r->id)` | 否（整块） |
| 7 | `chrome.c:1691` `menu_scroll_bottom` | 菜单浮层滚动根整子树重绘 | `gui_mark_dirty(mr->id)` | 否（整子树） |
| 8 | `chrome.c:1694` `menu_scroll_bottom` | 可见菜单行逐行重绘 | `gui_mark_dirty(r->id)` | 否（整块） |
| 9 | `chrome.c:4058` `shot_hov` 夹具 | 桌面条目 hover 重绘 | `gui_mark_dirty(b0->id)`（夹具标注） | 否（整块） |
| 10 | `chrome.c:4067` `shot_hov_gap` 夹具 | 留白处 hover 重绘 | `gui_mark_dirty(b0->id)`（夹具标注） | 否（整块） |
| 11 | `chrome.c:4073` `shot_sel` 夹具 | 桌面条目选中重绘 | `gui_mark_dirty(b0->id)`（夹具标注） | 否（整块） |
| 12 | 原 `chrome.c:213-218` 局部 `mark_subtree_paint` 辅助 | chrome 内重复实现的整子树标脏 | **删除**；调用点改走 `gui_mark_dirty(id)`（compose 第四条入口包装） | 否 |

无一处改用 `gui_mark_dirty_union`：11 个直写点均为整块/整子树语义，无子矩形脏区。

### 8.2 D4 登记清单（整子树强制重绘；契约文档由父代理落表）

`grep -rn "mark_subtree_paint" kernel_v25/src/gui/*.c | wc -l` = **5**，全部在 `compose.c`
（`:513` 定义、`:517` 递归下行、`:564` `gui_mark_dirty_union`、`:570` union 兄弟、`:579` `gui_mark_dirty`），为入口合法实现。

经 `gui_mark_dirty` 走整子树标脏的 chrome 调用点（语义等同 D4，需在附则 D4 表内逐条登记）：

| 登记序 | 位置 | 类型 | 理由 |
|---|---|---|---|
| 1 | `chrome.c:1289` `tb_rebuild` | 运行期真路径 | 任务栏动态重建子树；手动 `layout_run()` 清脏位，整棵补标（附则 D4，不做矩形并集） |
| 2 | `chrome.c:3579` `gui_probe_mw`（ovl/open2） | 探针夹具 | 探针自造块取证帧，整树强制重绘供截屏比对；非运行期应用旁路 |
| 3 | `chrome.c:276` `shot_free_overflow_build` | 探针夹具 | 取证帧手动 layout 后整树补标 |
| 4 | `chrome.c:335` `shot_controls_build` | 探针夹具 | 同上 |
| 5 | `chrome.c:358` `shot_e1_btn_build` | 探针夹具 | 同上 |
| 6 | `chrome.c:398` `shot_icons_build` | 探针夹具 | 同上 |
| 7 | `chrome.c:472` `shot_decl_img_build` | 探针夹具 | 同上 |
| 8 | `chrome.c:537` `shot_e1_outline_build` | 探针夹具 | 同上 |
| 9 | `chrome.c:572` `shot_e1_residue_build` | 探针夹具 | 同上 |
| 10 | `chrome.c:610` `shot_e3_input_build` | 探针夹具 | 同上 |
| 11 | `chrome.c:647` `shot_e2_z_build` | 探针夹具 | 同上 |
| 12 | `chrome.c:684` `shot_flush_inset_build` | 探针夹具 | 同上 |
| 13 | `chrome.c:706` `shot_flush_hpair_build` | 探针夹具 | 同上 |
| 14 | `chrome.c:723` `shot_flush_vgroup_build` | 探针夹具 | 同上 |
| 15 | `chrome.c:741` `shot_flush_bleed_build` | 探针夹具 | 同上 |
| 16 | `chrome.c:764` `shot_free_interact_build` | 探针夹具 | 同上 |

夹具调用点均已在源码内显式标注「夹具，非运行期路径」。

### 8.3 门禁复验（修后构建，产物 mtime 晚于本批首个源码改动 20:21 前）

| 门禁 | 结果 | 原始读数 | RC |
|---|---|---|---:|
| link `--strict` | PASS | 仅既有 arena warn（453 条基线 warn） | 0 |
| pixel | 6/6 PASS | `rects=1 area=480000` 首帧 | 0 |
| drag | 2/2 PASS | `damage_rects=1 damage_area=768 b_same=1 result=1` | 0 |
| e3 | 2/2 PASS | badptr / conc | 0 |
| vprobe | 10/10 PASS | steps=10 ok=10 fail=0 | 0 |
| stack_gate all | 5/5 GREEN | STACK_BUTTON / REGION_CLOSE / RAISE_FLIP / ZORDER_TERM / WINDOW_INK | 0 |

面积口径三项照旧：首帧 `480000/1`；拖拽 `768/1 b_same=1`；关窗 `DMG rects=1 area=480000`。
WINDOW_INK 复跑 ink `win=10015 title=6537 body=1579 status=391`，与 P3-c 修后基线一致，收口未碰坏结构序/body 脏位。

串口归档：`serial-stack-b3.log` / `serial-pixel-b3.log` / `serial-drag-b3.log` / `serial-e3-b3.log` / `serial-vprobe-b3.log` / `serial-link-b3.log`（本目录）。

## 9. P3-b4：browser.c 9 处脏位收口 + 长→短旧尾帧差探针

### 9.1 收口对照表（终态 `grep -rn "dirty_paint *= *1" kernel_v25/src/gui | grep -vE "compose.c|layout.c|desc.c|canvas.c" | wc -l`：15 → **6**）

| # | 行号（收口后） | 原语义 | 文本/几何 | 新入口 | 是否改脏区范围 |
|---|---|---|---|---|---|
| 1 | `browser.c:398` `br_set_status` | 状态行消息文本替换 | 文本 | `gui_mark_dirty(st->id)`（状态行固定 BR_VP_W×16 矩形容器） | 否（固定整行） |
| 2 | `browser.c:415` `br_compose_status` | 状态行 URL/计数拼装文本 | 文本 | `gui_mark_dirty(st->id)`（同一固定状态行） | 否（固定整行） |
| 3 | `browser.c:906` `br_root_click` | 点窗置前，地址栏失焦光标翻转 | 渲染态（文本未变） | `gui_mark_dirty(ab->id)`（地址栏面板整块） | 否（整块） |
| 4 | `browser.c:1067` `br_focus` 旧实例 | 失焦光标翻转 | 渲染态（文本未变） | `gui_mark_dirty(ab->id)`（整块） | 否（整块） |
| 5 | `browser.c:1072` `br_focus` 新实例 | 聚焦光标翻转 | 渲染态（文本未变） | `gui_mark_dirty(nb->id)`（整块） | 否（整块） |
| 6 | `browser.c:1122` `br_addr_click` | 各实例聚焦光标翻转 | 渲染态（文本未变） | `gui_mark_dirty(ob->id)`（整块） | 否（整块） |
| 7 | `browser.c:1211` `br_submit` 空输入回填 | 地址栏文本回填当前 URL | 文本 | `gui_mark_dirty(ab->parent->id)`（固定工具栏行 BR_VP_W×22） | 否（固定父容器整行） |
| 8 | `browser.c:1237` `br_key` | 地址栏键入/退格/光标移动 | 文本 + 渲染态 | `gui_mark_dirty(ab->parent->id)`（固定工具栏行） | 否（固定父容器整行） |
| 9 | `browser.c:1326` `gui_br_type` | 探针批量键入地址栏 | 文本 | `gui_mark_dirty(ab->parent->id)`（固定工具栏行） | 否（固定父容器整行） |

**文本陷阱处置（父代理点名）**：地址栏块 `addr` 声明 `req_w=-1`，行布局不做弹性分配，块宽随文本自然宽收紧；纯文本变更只清 paint 脏位、不重排几何，块宽冻结。若只标地址栏块，改短后旧长文本尾部落在新块矩形之外，damage 矩形覆盖不到 → 文字残影。故 #7/#8/#9 改标其父级固定工具栏行（`ab->parent`，BR_VP_W×22），整行底色补齐旧尾。#1/#2 状态行本身即固定 BR_VP_W×16 容器，标自身整行即可。#3–#6 文本未变、仅光标竖线翻转，光标位置落在当前文本块矩形内，标地址栏整块即可。未用 `gui_mark_dirty_union`（无旧∪新矩形并集需求）；脏区范围未顺手放大。

### 9.2 长→短旧尾帧差证据（`tests/br_tail_probe.py`，探针 `gui brcase tail`）

探针（chrome.c 夹具，非运行期路径）：样本页起浏览器 → 地址栏键入 32 字符长文本出帧 → 改写短文本 `ab` 再出帧；串口回打两帧地址栏块与工具栏行矩形。宿主 screendump 短文本帧，在「短文本右缘 +4px（避光标竖线）→ 长文本视觉右缘」条带内逐像素比对工具栏底色。

实测（`artifacts/gui-p3b/br-tail-short.ppm` / `.png`，串口 `br-tail-serial.log`）：

```
long ab=(360,56,112,20) len=32 visual_right=616
short ab=(360,56,112,20) len=2
bar=(120,56,560,22) bg=(42,42,52) region x=[476,616) y=[58,76)
residue_non_bg=0
PASS long text reached inspected strip    visual_right=616 region_left=476
PASS old tail zero residue after shorten  residue=0 expect=0
```

旧尾残留非底色像素数 = **0**；长文本视觉右缘 616 越过被检区左界 476，对照有效。

### 9.3 六门禁复验（ISO 21:34:53，产物 mtime 晚于本批源码改动 21:33:40）

| 门禁 | 结果 | 原始读数 | RC |
|---|---|---|---:|
| link `--strict` | PASS | 仅既有 arena warn（453 条基线 warn） | 0 |
| pixel | 6/6 PASS | 首帧 `rects=1 area=480000` | 0 |
| drag | 2/2 PASS | `damage_rects=1 damage_area=768 b_same=1 result=1` | 0 |
| e3 | 2/2 PASS | badptr / conc | 0 |
| vprobe | 10/10 PASS | steps=10 ok=10 fail=0 | 0 |
| stack_gate all | 5/5 GREEN | STACK_BUTTON / REGION_CLOSE / RAISE_FLIP / ZORDER_TERM / WINDOW_INK | 0 |

面积口径三项照旧：首帧 `480000/1`；拖拽 `768/1 b_same=1`；关窗 `DMG rects=1 area=480000`。
WINDOW_INK 复跑 `win=10015 title=6537 body=1579 status=391`，与 P3-c/b3 基线一致，收口未碰坏结构序/body 脏位。

串口归档：`serial-stack-b4.log` / `serial-pixel-b4.log` / `serial-drag-b4.log` / `serial-e3-b4.log` / `serial-vprobe-b4.log` / `serial-link-b4.log` / `br-tail-probe.log`（本目录）。

### 9.4 改动面与残留

- 源码：`browser.c`（9 处收口 + 新增内部 getter `gui_br_addr_blk`）；`chrome.c`（`brcase tail` 探针分支，VBE24 留帧供截屏）；`include/gui/gui.h`（getter 内部声明，非 CE ABI）；新增 `tests/br_tail_probe.py`。
- 未改几何 setter/clip/光标/版本号/CE ABI/pixel 期望值；未做 git。
- 终态剩余违例 **6**：images 2 / inputbox 1 / popover 1 / settings 1 / anim 1；browser 已清零。

## 10. P3-b5：余 6 处脏位收口（违例 6 → **0**，P3 收口收尾批）

### 10.1 收口对照表

| # | 行号（收口后） | 原语义 | 文本/几何 | 新入口 | 是否改脏区范围 |
|---|---|---|---|---|---|
| 1 | `images.c:222` `im_update_status` | 图片查看器状态行（文件名/尺寸/偏移/解码耗时）文本拼装 | 文本 | `gui_mark_dirty(st->id)`（状态行固定 VP_W×16 矩形容器） | 否（固定整行） |
| 2 | `images.c:277` `im_key` 方向键 | 图像块平移（`im_off_x/y` 改变 → 块 x/y） | 几何/渲染态 | `gui_mark_dirty(b->id)`（图像块整块） | 否（整块，口径同原单块标脏） |
| 3 | `anim.c:155` `anim_apply_walk` | 动画节拍推进：x/y/w/h/alpha/elevation 逐帧插值 | 几何/渲染态 | `gui_mark_dirty(b->id)`（动画目标块整块） | 否（整块） |
| 4 | `inputbox.c:142` `ib_key` | 键入/退格/光标移动后输入框缓冲 + 光标刷新 | 文本 + 渲染态 | `gui_mark_dirty(live->id)`（输入框根块固定规格控件） | 否（整块） |
| 5 | `popover.c:237` `pop_paint_sel` | 菜单逐项 `focused` 选中态高亮翻转 | 渲染态（文本未变） | `gui_mark_dirty(c->id)`（菜单项整块） | 否（整块） |
| 6 | `settings.c:121` `st_refresh_options` | 两个单选选项标签文本随样式档位切换 | 文本 | `gui_mark_dirty(b->id)`（选项行固定 160×24 矩形容器，整行含子文本叶子） | 否（固定整行） |

**文本类判断依据**：
- `images.c:222` 状态块规格 `im_panel(VP_W, 16, 0)`，`req_w=VP_W` 固定，块宽不随文本收紧；标整行即覆盖旧尾，无需标父行。
- `settings.c:121` 选项行规格 `st_panel(160, 24, 1)`，`req_w=160` 固定；文本叶子是行的子块，`gui_mark_dirty(b->id)` 走整子树标脏，子文本叶子随父行一并重绘。
- 两处均为固定宽容器，不存在 b4 地址栏那种「块宽随文本收紧、旧尾落块外」的窄块场景，故不套用长→短窄块帧差；等价证据见 10.3（pixel 6/6 + stack 5/5 GREEN，图片/设置组件在既有回归面内）。
- `anim.c:155` 为逐帧动画绘制标脏（几何以帧值为准、不参与父级重排）；`images.c:277` 为图像平移；`popover.c:237` 为选中高亮翻转；三者均非文本变更，整块标脏即可。未用 `gui_mark_dirty_union`，脏区范围未放大。

### 10.2 终态 grep 实测

```
$ grep -rn "dirty_paint *= *1" kernel_v25/src/gui | grep -vE "compose.c|layout.c|desc.c|canvas.c" | wc -l
0
```

全量剩余直写（均为合法实现/例外通道）：`canvas.c` 3（附则 D1 画布例外）、`compose.c` 2（`mark_all_paint`/`mark_subtree_paint` 内部实现）、`desc.c` 1（setter 提交期）、`layout.c` 2（清位/布局路径）。

### 10.3 六门禁复验（ISO 21:53:16，产物 mtime 22:06 晚于本批首个源码改动 21:51:40）

| 门禁 | 结果 | 原始读数 | RC |
|---|---|---|---:|
| link `--strict` | PASS | 仅既有 arena warn（453 条基线 warn） | 0 |
| pixel | 6/6 PASS | 首帧 `rects=1 area=480000` | 0 |
| drag | 2/2 PASS | `damage_rects=1 damage_area=768 b_same=1 result=1` | 0 |
| e3 | 2/2 PASS | badptr / conc | 0 |
| vprobe | 10/10 PASS | steps=10 ok=10 fail=0 | 0 |
| stack_gate all | 5/5 GREEN | STACK_BUTTON / REGION_CLOSE / RAISE_FLIP / ZORDER_TERM / WINDOW_INK | 0 |

面积口径三项照旧：首帧 `480000/1`；拖拽 `768/1 b_same=1`；关窗 `DMG rects=1 area=480000`。
WINDOW_INK 复跑 `win=10015 title=6537 body=1579 status=391`，与历批基线一致。

串口归档：`serial-stack-b5.log` / `serial-pixel-b5.log` / `serial-drag-b5.log` / `serial-e3-b5.log` / `serial-vprobe-b5.log` / `serial-link-b5.log`（本目录）。

### 10.4 P3 收口全批次 27→0 对照表

| 批次 | commit | 文件/范围 | 收口处数 | 违例前后（grep 口径，除外 compose/layout/desc/canvas） |
|---|---|---|---:|---|
| P3-b1 | `06cacc0` | term / notepad / filemgr | 16 | 审计基线 34 → （b1 后台账，本批未回算） |
| P3-b2 | `cb86a5b` | input.c（+ chrome 补偿点登记注释） | 7 | → 27（b3 起点） |
| P3-b3 | `91698d2` | chrome.c 12 处（含本地 `mark_subtree_paint` 删除） | 12 | 27 → 15 |
| P3-b4 | `5500559` | browser.c 9 处（文本改标固定父行 + 长→短帧差探针） | 9 | 15 → 6 |
| P3-b5 | 本批（未入库） | images 2 / anim 1 / inputbox 1 / popover 1 / settings 1 | 6 | 6 → **0** |

合计收口 16+7+12+9+6 = 50 处直写；b3 起按本批 grep 口径的可核对链：27（b3 前）→ 15（b3 后）→ 6（b4 后）→ 0（b5 后），与上述各批 commit message 及当前 grep 实测一致。

### 10.5 改动面
- 源码：`images.c` / `anim.c` / `inputbox.c` / `popover.c` / `settings.c` 各收口直写；无新增探针文件。
- 未改几何 setter/clip/光标/版本号/CE ABI/pixel 期望值；未做 git。
