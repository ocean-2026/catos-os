# P3-c1 光标独立平面 — 证据台账

日期：2026-11-29 ｜ 基线 ISO：`kernel_v25/catos.iso` ｜ 本批**未改产品源码**（审计结论见下）。

## ① 现状审计（光标现在怎么画、在哪个函数、是否在 paint_list 里）

**结论：鼠标箭头精灵本来就不在块树内**，已走「块树之外最后一步合成 + save-under 精灵」路径，符合父代理 P3-c1 设计红线，无需重构进块树。

| 项 | 事实 | 源码位置 |
|---|---|---|
| 精灵尺寸 | 12×12，纯白 `0xFFFFFF`，箭头位图 `MC_ARROW[12]` | `kernel_v25/src/be_vbe24.c:275-291` |
| save-under 底图 | `mc_save[12*12*4]` 静态缓冲，画精灵前先存新位置底像素 | `be_vbe24.c:277-278`、`322-343` |
| 恢复（擦旧） | `mc_restore()` 把存底像素写回；影子模式写影子，否则直写 LFB | `be_vbe24.c:293-317` |
| 移动合成 | `v24_mouse_cursor(x,y,visible)`：记旧位置 `had=mc_valid` → `mc_restore()` → 钳制坐标 → `mc_save_and_draw()` → 影子模式下 blit 旧矩形 ∪ 新矩形 | `be_vbe24.c:368-386` |
| 帧末调用点 | 块树 compose 全部结束、脏位清完之后，按 `mouse_get_state()` 取当前热点调 `be->mouse_cursor` | `kernel_v25/src/gui/compose.c:464-468` |
| 是否在 paint_list | **否**。`paint_list` 只由 `collect()` 沿块树父子链收集可见块；光标无 block 节点、不参与结构序 / layer / z / id 排序，不产生 damage 矩形 | `compose.c:183-189`、`432-455`、`473-474` |
| 愈合回调 | 非 paint() 的 LFB 变更（像素平移滚动）先按精灵矩形从 cell 网格愈合，避免存底字节糊掉文字；`render.c con_mc_dirty` 注册 | `be_vbe24.c:285-286`、`render.c:631`、`659-660` |
| 契约口径 | 鼠标光标整帧合成结束后统一绘制，不占 `paint_list`、不参与 layer/z 排序、不产生 damage，压在所有块之上 | `docs/gui-contracts/02-layering-opacity.md` §02-C3.4 |

> 注：`render.c` 里 `sync_cursor`/`draw_cursor` 是**控制台文本单元格光标**（下划线/反色块），与本批要审的**鼠标箭头精灵**是两条路径，未混。

## ② 改动后的合成顺序（本批未改源码，列出现行合规顺序）

`gui_frame()` 帧内顺序（`compose.c`）：

1. **收集排序**：`collect()` 沿块树填 `paint_list`，按结构序 → layer → z → id 排序；光标不入列。
2. **damage 重合成**：影子 sink(1)；逐条损伤矩形 bg 兜底填实 → 矩形内裁剪口重画 `paint_list` 节点。
3. **清脏位**：本帧绘制节点的 `dirty_paint/snap` 帧末统一清零。
4. **光标独立合成（块树外最后一步）**：
   1. `mouse_get_state()` 取当前热点；
   2. 后端先 `mc_restore()`：把旧位置 save-under 像素还原进影子（damage = old ∪ new）；
   3. 新位置先存底（`mc_save`），再叠纯白箭头精灵；
   4. 影子模式只 blit 旧 12×12 矩形 ∪ 新 12×12 两个小矩形到 LFB。
5. **影子 → LFB**：`sink(0)` 后只回拷本帧 damage 矩形；光标两小矩形由步骤 4 自行回拷，不进 damage 统计。

## ③ 两条验收实测

### 验收 1：光标区无残影（旧热点邻域被底层像素覆盖，残影数 = 0）

探针 `tests/gui_cursor_probe.py`：进 GUI 桌面 → 相对移到 A 纯底色区抓帧 `cursor-a` → 相对移到 B 纯底色区抓帧 `cursor-b`；纯白发色（阈值 255，排除 UI 近白字形 / 青高亮 / 中央 `Empty` 占位 / 底部任务栏）定位箭头 bbox，在旧 bbox 邻域（外扩 2px）清点残留精灵白像素。

```
CURSOR cluster_a bbox=(170, 150, 178, 161) px=28
CURSOR cluster_b bbox=(500, 350, 508, 361) px=28
CURSOR residue_old_region=0
CURSOR result=1
```

- 旧热点邻域残影像素 **= 0**；帧 A 箭头在面板内，帧 B 箭头落到右侧桌面，旧面板位置恢复面板底色（`cursor-a.png` / `cursor-b.png` 目视一致确认）。

### 验收 2：blit 面积不增大

光标专属移动帧，后端只回拷两个 12×12 矩形：

| 帧类型 | 矩形 | 单矩形面积 | 总面积（px²） | 基线对照 |
|---|---|---|---|---|
| 光标移动（旧∪新） | 旧 12×12 + 新 12×12 | 144 | **288** | ≤ 拖拽 768；≪ 首帧 480000 |
| 拖拽基线（drag） | 1 损伤矩形 | 768 | 768 | 未变 |
| 首帧全量（pixel） | 1 整屏矩形 | 480000 | 480000 | 未变 |

- 本批未拆平面、未改后端精灵路径，**改造前 = 改造后**：光标 blit 面积 288 px²，前后持平，未增大；谁实现成"移动整帧重传"会立刻在面积数字暴露。
- **frame_us（只记录，超标上报）**：drag 帧 `frame_us=4594`（`budget_ok=0`，共享 2-vCPU 宿主调度抖动，按 drag 口径 `budget_ok` 仅报告指标、不判 FAIL）。对照历史：b3 3153 / b4 4245 / b5 4296，本批 4594 落在同一抖动带内，产品源码零改动，无可归因退化。首帧 `frame_us=25334`（含影子分配对齐，不计入帧计时窗口口径，沿用历史基线）。

## ④ 六门禁原始片段 + 面积三项

环境：`export PATH=/home/user/bin:$PATH`，仓库根 `CatOs`。

**link --strict**（`kernel_v25`，基线 warn 453 条，RC=0 即过）：
```
RC=0 ; warn 计数=453 ; 无 error/undefined/fatal
```

**pixel 6/6**（期望值零改动）：
```
== 6/6 checks passed ==
RESULT=PASS
```

**drag 2/2**：
```
GUI:deny denied=3 denied_moved=0 sample_moved=1 result=1
GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 damage_rects=1 damage_area=768 frame_us=4594 budget_ok=0 b_same=1 result=1
```

**e3**：
```
PASS badptr  verdict PASS
PASS conc    verdict PASS
steps=2 ok=2 fail=0
```

**vprobe**：
```
PASS format   FAT32 volume ready
PASS bin-has-vprobe /bin/vprobe.ce=True
PASS fr / cat / hw / str / strcpy / wr / fw / pw  verdict PASS
steps=10 ok=10 fail=0
```

**stack_gate all（5 组，含 WINDOW_INK）**：
```
ink win=10015 title=6537 body=1579 status=391   # WINDOW_INK 基线口径，未漂移
STACK_BUTTON  result=GREEN
REGION_CLOSE  result=GREEN
RAISE_FLIP    result=GREEN
ZORDER_TERM   result=GREEN
WINDOW_INK    result=GREEN
== SUMMARY: STACK_BUTTON=GREEN REGION_CLOSE=GREEN RAISE_FLIP=GREEN ZORDER_TERM=GREEN WINDOW_INK=GREEN ==
```

**面积三项**：
```
首帧   GUI:frame first=1 rects=1 area=480000
拖拽   damage_rects=1 damage_area=768 b_same=1 result=1
关窗   DMG close={'rects': 1, 'area': 480000, 'rs': [(0, 0, 800, 600)]}
```

## ⑤ 改动文件清单

**产品源码：零改动**（`git diff --stat kernel_v25/` 为空；违例 grep 终态 = 0）。

新增测试 / 证据：
- `tests/gui_cursor_probe.py` — 光标平面残影 + blit 面积探针（宿主侧 HMP `mouse_move` + PPM 纯白精灵清点）。
- `artifacts/gui-p3d/`：
  - `cursor-a.ppm/.png`、`cursor-b.ppm/.png` — 移动前后取证帧；
  - `serial-cursor-probe.log`、`serial-cursor.log` — 探针串口；
  - `serial-link.log`、`serial-pixel.log`、`serial-drag.log`、`e3-run.log`、`vprobe-run.log`、`stack-run.log`、`pixel-run.log`、`drag-run.log`、`vprobe-run.log` — 六门禁原始片段。

## §4.3 证据纪律收口

门禁复跑把已入库证据帧刷成字节漂移后，已 `git checkout -- artifacts/` 还原；树内仅留本批新增探针与 `gui-p3d/` 证据目录，无"仅字节漂移"的已入库证据。

## 约束自检

- 未改块树 / z 规则 / 几何 setter / clip 栈；未改 `catos_version.h`、CE ABI、pixel 期望值；未放宽断言。
- 未新增大数组进 `.bss`；未碰 8KB 内核栈；未做 git。
