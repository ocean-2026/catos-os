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
| input.c | 7 | 7 | 组件直写（违例 D1） | 残留，下一批 |
| popover.c | 1 | 1 | 组件直写（违例 D10） | 残留，下一批 |
| settings.c | 1 | 1 | 组件直写（违例 D6） | 残留，下一批 |
| anim.c | 1 | 1 | 组件直写（违例 D12） | 残留，下一批 |
| canvas.c | 3 | 3 | 附则 D1 画布例外通道族（cv_pixel/cv_blit24/cv_dirty 本体） | 保留，不动 |
| compose.c | 2(+1 清理) | 3 | 合法：`mark_all_paint`/`mark_subtree_paint` 入口实现 | 保留，不动 |
| layout.c | 2 | 2 | 合法：`gui_set_pos`/`gui_set_geom` setter 入口实现 | 保留，不动 |
| desc.c | 1(+1 清理) | 2 | 合法：`apply_spec` 提交期 diff | 保留，不动 |
| paint.c | 0 | 1 | 内部清理/清位路径 | 保留，待下一批逐点核 |

**本批收口 16 处**（term 7 + notepad 3 + filemgr 6）。三文件 after 计数均 0，grep 复核无命中。
**残留违例合计 35 处**：browser 9 / chrome 12 / images 2 / inputbox 1 / input 7 / popover 1 / settings 1 / anim 1。
**保留合法/例外**：canvas 3（附则 D1）+ compose/layout/desc/paint 内部路径。

## 2. 本批替换点（语义等价，未扩脏区）

- term.c:289 状态行；313/316 t_focus 新旧标题条；426 开实例到上限 body；494 滚动 body；541 键入 body；616 探针键入 body → `gui_mark_dirty(b->id)`（子树 bbox 被父块包含，范围不扩大）。
- notepad.c:149 状态行；370 np_key body；382 np_wheel body → `gui_mark_dirty`。
- filemgr.c:97 状态行；223/344/467 行标签循环；281/284 fm_focus 新旧标题条 → `gui_mark_dirty`。

## 3. 面积口径冻结（收口后实测，门禁基线未变）

- 桌面首帧（pixel-serial.log 实测）：`GUI:frame first=1 ... rects=1 area=480000` —— **首帧 area 仍 480000、rects 仍 1**。
- 拖拽帧（drag 门禁实测）：`GUI:drag ... damage_rects=1 damage_area=768 ... b_same=1 result=1` —— **拖拽 area 仍 768、rects 仍 1、b_same=1**。
- 关窗帧（region 组实测）：`DMG close=rects1 area480000`、`union coverage=1.00 outside_changed=0`、`window_changed=28871/28871`。

## 4. 门禁结果（本批构建后实测）

- region 组：GREEN；pixel：6/6 PASS；drag：2/2 PASS；e3：2/2 PASS；vprobe：10/10 PASS；link `--strict`：RC=0（仅 arena window warn）；stack GREEN；flip GREEN；ztwo GREEN。
- 未改几何 setter / clip 栈 / 光标平面；未改 `catos_version.h`(2.82)；未改 CE ABI；未改 `gui_pixel_assert.py` 期望值；未放宽断言。

## 5. 滚动残影证据位（`artifacts/gui-p3b/scroll-residue.*`）

- 探针：`gui scroll-residue bottom|up`（chrome.c 新增，留活会话供主机截屏）；串口 `SCROLL:residue` 行。
- 实测：bottom `top=38 total=61 follow=1`；up `top=32 total=61 follow=0` —— 模型确实上翻 6 行。
- 帧：`scroll-bottom.ppm/png`、`scroll-up.ppm/png`；串口：`serial-scroll-bottom.log`、`serial-scroll-up.log`。
- **未完成项（下一批补）**：两帧 body 区逐行旧文本残留像素断言。本批种子内容为同文 `echo scroll-line`，行级像素不可区分，body diff=0 不能作为「未重绘」判据；需改为可区分编号行（line-01…line-30）后再做严格残留比对。残留判定脚本 `tests/gui_scroll_residue.py` 已就位，diff 阈值与内容可区分性待下一轮校准。

## 6. 预留证据位（护栏 ② ③ ④）

- ② 滚动残影：见 §5，严格像素断言下一批补。
- ③ 拖拽旧位：drag 门禁复测 `damage_rects=1 / damage_area=768 / b_same=1`，未变大。
- ④ 光标独立平面（后一批）：预留验收两条 —— (a) 光标区无残影（旧位置被底层像素覆盖）；(b) 拆平面后整帧 blit 面积不得变大（需给出拆平面前后面积对比数字，防全帧重刷副作用）。

## 7. 未收口残留清单及原因

| 组 | 处数 | 原因/下一步 |
|---|---:|---|
| browser.c | 9 | 下一批；需逐点核对列表/标题/链接行标脏口径 |
| chrome.c | 12 | 下一批；探针/状态栏/菜单等，注意探针路径与 UI 路径分开 |
| images.c | 2 | 下一批；含大图缩放/标签标脏，需核对子矩形口径 |
| inputbox.c | 1 | 下一批 |
| input.c | 7 | 下一批；光标/按键回显标脏，与光标平面批交叉前先核范围 |
| popover.c | 1 | 下一批 |
| settings.c | 1 | 下一批 |
| anim.c | 1 | 下一批；动画帧标脏，注意周期标脏范围 |
| canvas.c | 3 | 附则 D1 画布例外通道，按契约保留 |
| compose/layout/desc/paint | 内部 | 入口实现/setter 提交期 diff/清位路径，合法保留 |

本批未遇到「入口无法等价替换」的点位；所有替换均为单块/叶子块 `gui_mark_dirty` 等价口径。
