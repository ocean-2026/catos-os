# P3a 证据索引：damage 只读导出 + 区域组正交对照

批次：P3 第一批（damage 从"只有计数"升级为只读导出的矩形集合；区域组基线断言）。
基线 commit：`origin/main = 24ae15c`。本批未改脏位直写、未改 `gui_mark_dirty` /
`gui_mark_dirty_union` 语义、未改几何 setter / clip 栈 / 光标逻辑、未改 CE ABI、
未改 `gui_pixel_assert.py` 既有 6 条期望值。

## 1. 本批落地

- 只读导出接口 `gui_damage_export(int *n, struct gui_dmg_rect *out, int cap)`：
  拷贝本帧合并后、实际刷屏那组 `dmg[]` 矩形，纯读，不改合并/提交行为。
- 探针转储开关 `gui_probe_dmg_dump(int on)`（默认关，探针显式打开）；帧提交后
  打 `DMG: rects=<n> [rect i= x= y= w= h= ...] area=<total>` 单行汇总。
- 探针分派：`gui mw close`（关窗取证）、`gui mw open2`（关窗前帧对照）。
- 区域组新增正交对照：导出并集覆盖被关窗口内区、并集外 0 意外变化、窗口内区
  相对关窗前确已改变。

## 2. DMG 串口原文（artifacts/gui-p3a/serial-region.log）

安静帧（两窗落定后无新增脏标记）：

```
DMG: rects=0 area=0
```

关窗帧（关 idx0 后第一条 DMG）：

```
DMG: rects=1 rect0 x=0 y=0 w=800 h=600 area=480000
```

说明：安静帧 `rects=0 / area=0`；关窗帧 `rects=1 / area=480000`。本批基线
下关窗损伤退化为全屏矩形（`b_remove` 摘根级子树后 `gui_mark_dirty(root)`
整树标脏，属既有脏位口径；脏位直写收口是下一批范围，本批只如实导出该组）。

## 3. damage 面积口径复核（只读导出未改合并语义）

| 帧 | 实测 rects | 实测 area | 基线口径 | 结论 |
|---|---|---|---|---|
| 桌面首帧（serial-base.log） | 1 | 480000 | 首帧 area=480000 / rects=1 | 未变 |
| close 探针首帧（serial-region.log） | 3 | 7324 | 与旧 audit `serial-mw-close.log` 同值 | 未变 |
| 拖拽帧（gui_drag_probe.py） | 1 | 768 | 拖拽 area=768 / rects=1 | 未变 |

拖拽门禁原始行：

```
GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 damage_rects=1 damage_area=768 frame_us=3911 budget_ok=1 b_same=1 result=1
```

## 4. 三类残影证据位（护栏 1）

| 编号 | 证据类型 | 状态 | 取证位置 / 口径 |
|---|---|---|---|
| ① | 关窗残影：关窗后矩形像素 == 底层像素 | **本批已实测 GREEN** | REGION_CLOSE：after vs base 0/172032 非基线像素；`region-after.ppm/png`、`serial-region.log` |
| ② | 滚动残影：滚动区内无旧文本残留 | **预留（下一批补实测）** | 待加滚动探针：滚动前后帧差分，滚动区外不得出现旧文本像素；证据位 `artifacts/gui-p3a/scroll-residue.*` |
| ③ | 拖拽旧位：旧位置被底层补齐，damage 口径不变 | **证据位保留，本批已留实测值** | drag 探针：`damage_rects=1 damage_area=768 b_same=1`；下一批脏写收口后复测同值不得变大 |

## 5. 光标独立平面验收位（护栏 4，后一批落地，本批预留）

- 光标区无残影：鼠标移动后旧光标位置被底层像素覆盖，不留精灵残影；
  关窗前/后两帧在旧光标热点 3x3 邻域比对底层色。
- 拆平面后整帧 blit 面积不得变大：记录拆平面前后各帧 shadow blit 矩形总面积
  （`perf_area` / DMG area）对比数字，禁止"把全帧刷一遍"的副作用；阈值待
  光标平面批定档后写入断言。

## 6. cv_dirty 例外通道调用点清单（护栏 3）

当前全部调用点（`kernel_v25/src` + `include`）：

| file:line | 符号 | 性质 | 分类 |
|---|---|---|---|
| `gui/canvas.c:180` | 定义 `cv_dirty` | 画布子矩形脏区并入 + `dirty_paint=1` | 画布专用 |
| `gui/canvas.c:187` | 定义 `cv_dirty_rect` | 读取画布脏区并集矩形 | 画布专用（绘制消费侧） |
| `gui/canvas.c:195` | 定义 `cv_dirty_clear` | 清画布脏区并集 | 画布专用（绘制消费侧） |
| `gui/chrome.c:2807` | `cv_dirty(cid, 10,10,20,20)` | `gui_probe_cvdirty` 自测探针，块由 `b_canvas` 创建 | 画布专用（探针） |
| `gui/paint.c:999` | `cv_dirty_clear(b)` | `BLK_CANVAS` FIT_FILL 分支绘后清位 | 画布专用（绘制消费侧） |
| `gui/paint.c:1003` | `cv_dirty_rect(b,...)` | `BLK_CANVAS` 子矩形 blit 取脏区 | 画布专用（绘制消费侧） |
| `gui/paint.c:1007` | `cv_dirty_clear(b)` | 子矩形 blit 后清位 | 画布专用（绘制消费侧） |
| `include/gui/gui.h:94` | `cv_dirty` 声明 | CE 画布公开 API 面（与 `cv_pixel`/`cv_fill_rect` 同族） | 画布专用 API |
| `gui/gui_int.h:70-71` | `cv_dirty_rect` / `cv_dirty_clear` 内部声明 | 内部跨模块接线 | 画布专用 |

结论：**当前无非画布旁路**。风险点：`cv_dirty` 挂在公开 `gui.h` 面上，CE
程序理论上可对非画布块调用；收口批次需在契约层限定块类型。

### 拟写入 `03-dirty-marking.md` 的条款措辞（供父代理落文档，本批未改契约）

> **cv_dirty 例外通道限定**：`cv_dirty` / `cv_dirty_rect` / `cv_dirty_clear`
> 仅服务 `BLK_CANVAS` 画布块的独立子矩形脏位语义（`canvas.c` 内部脏区并集，
> `paint.c` 的 `BLK_CANVAS` 分支消费）。除画布块及其自测探针外，任何组件、
> 布局、输入、合成路径不得调用 `cv_dirty` 标脏；非画布块标脏只能走
> `gui_mark_dirty` / `gui_mark_dirty_union` 两个合法入口。CE 侧 `cv_dirty`
> 仅允许作用于 `b_canvas` 创建的块；作用于其他块类型时静默忽略并打点告警。

## 7. 本批证据文件

- `artifacts/gui-p3a/serial-region.log` — 关窗客人完整串口（含 DMG 安静帧 / 关窗帧）
- `artifacts/gui-p3a/serial-open2.log` — 关窗前帧客人串口
- `artifacts/gui-p3a/serial-base.log` — 无实例基线桌面串口（首帧 area=480000）
- `artifacts/gui-p3a/region-pre.ppm` / `region-pre.png` — 关窗前两终端帧
- `artifacts/gui-p3a/region-after.ppm` / `region-after.png` — 关 idx0 后帧
- `artifacts/gui-p3a/dmg-evidence.txt` — 解析后的 DMG 帧与正交断言结果
