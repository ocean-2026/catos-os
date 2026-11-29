# 批次 C 证据索引：层叠组 / 区域组像素门禁

> ## ⚠ 证据资格声明（2026-11-29 20:17 补，`826f070` 之后）
>
> - **`826f070`（#228 修复）之前生成的窗口类帧全部作废**，不得再引用。
> - 有效的新证据（均为修复后重生）：`stack-full.png`（19:41）、`region-after.png`（19:42）、`region-base.png`（19:42）、`flip-before.png` / `flip-after.png`（19:43）。
> - 本索引下面的层叠/区域/翻转五组绿基线，已于 `826f070` **修复后重跑确认**，不是坏渲染期的拟合结果；`STACK_BUTTON` 修前 RED 是本 bug 症状，修后转 GREEN 属真值转正（期望像素零改动）。
> - 采样红线：空桌面占位文字 `Empty`／`空桌面` 屏幕居中于 `(400,300)`（`chrome.c:1105-1115`，`trs("Empty","空桌面")`，`LAYER_WORK`），可被同层窗口遮挡，属**预期语义**；像素类门禁若采样中心区，须显式排除 `(370,288,60,28)`，不得当作残影追查。


- 脚本：`tests/gui_stack_gate.py`
- 用法：`python3 tests/gui_stack_gate.py [all|stack|region]`
- VGA：`-vga vmware`（与 `tests/gui_pixel_regress.py` capture() 对齐）
- 帧规格：800x600 P6 PPM（include/gfx24.h:24-25）
- 令牌：桌面底 DARK_BG=(30, 30, 38)；面板 DARK_PANEL=(42, 42, 52)；任务栏/slot 底 DARK_BAR=(58, 58, 72)

## 1. 层叠组 STACK_BUTTON（预期 RED：按钮被父 slot 底色盖住）
- 结论：**GREEN**
- 按钮矩形：`(322, 572, 80, 25)`；来源：frame cluster scan (strip y=572..596)
- 取样中心点：`(362, 584)` got=(42, 42, 52)；slot_bg=(58, 58, 72)；按钮期望底 PANEL=(42, 42, 52)
- 3x3 均值：(168, 168, 174)
- delta：center→slot=20，center→panel=0；mean→slot=110，mean→panel=126
- 矩形内网格取样：[(42, 42, 52), (42, 42, 52), (232, 232, 236), (42, 42, 52), (42, 42, 52), (42, 42, 52)]（命中 slot 底 0/6）
- 串口 TB:entry（证明按钮块已注册存在）：
  - `TB:entry kind=term idx=0 label=Terminal 1 active=0`
  - `TB:entry kind=files idx=0 label=Files 1 active=1`
- 帧内可见像素聚类：[(322, 401, 572, 596), (406, 461, 572, 596)]

### 矩形推算依据（源码 file:line）
- 屏 800x600：`kernel_v25/include/gfx24.h:24-25`
- 任务栏高 32：`kernel_v25/src/gui/chrome.c:116`（taskbar_h）
- 任务栏 pad_l/r=8、满宽出血：`chrome.c:1377-1382`
- Start 按钮行宽 64：`chrome.c:1386-1389`
- 实例按钮容器 tb_slot：h=24、gap=4：`chrome.c:1396-1399`
- 按钮规格：h=24、pad_l/r=6、role_bg=ROLE_PANEL：`chrome.c:1263-1270`；挂入 `chrome.c:1272`（b_button）
- 垂直落点：任务栏 y=568..600，按钮 h=24 交叉轴居中 → y=572..595
- 水平：任务栏行 ALN_SPACE_BETWEEN（`chrome.c:1383`），Start 钉左、时钟行宽 80 钉右（`chrome.c:1405`），slot 居中；按钮宽 = 文字宽 + pad 6*2 + border 1*2。现有探针 tb_dump（`chrome.c:1317-1327`）不转储按钮 rect，故水平矩形以帧内聚类为准、常量推算兜底。

### 守卫口径（RED 症状 vs GREEN 正常）
- RED（被盖住）：按钮中心与矩形内多数取样点 == 父 slot 底 DARK_BAR=(58, 58, 72)；按钮面板底/文字不上屏。
- GREEN（正常）：按钮中心 / 内部取样落在按钮底 DARK_PANEL=(42, 42, 52) 或聚焦反色/文字色，center→panel 距离明显小于 center→slot 距离。
- 根因收口（reorder_z 同层 z 重排）后，本门禁应稳定保持 GREEN；若补丁回潮导致按钮重新铺满 BAR，门禁翻 RED 作为回归证据。

## 2. 区域组 REGION_CLOSE（预期 GREEN：关窗后矩形回到底层）
- 结论：**GREEN**
- 被关窗口矩形：`(8, 8, 384, 448)`（级联常量 M=8 首槽 + T_WIN_W=384, TERM_H=448）
- 关窗后中心像素 after=(42, 42, 52)；基线中心=(42, 42, 52)
- 矩形内非基线像素：0 / 172032（容差 max_bad=50）
- 串口：POS(pre-layout stale)={0: (0, 0), 1: (0, 0)}；close=['TERM:close idx=0']
- P3a damage 只读导出：安静帧={'rects': 0, 'area': 0, 'rs': []}；关窗帧 rects=1 area=480000
- 正交对照：并集覆盖率=1.0，并集外变化像素=0，窗口内区变化=28871/28871
  - PASS :: close frame rects>=1
  - PASS :: union covers window interior >=85%
  - PASS :: changed pixels outside union = 0 (<=50)
  - PASS :: window interior changed >=40% vs pre-close
- P3a 证据目录：`artifacts/gui-p3a/`（DMG 串口 / 关窗前帧 PPM/PNG / dmg-evidence.txt）

### 窗口矩形依据
- T_WIN_W=384：`kernel_v25/src/gui/term.c:36`
- T_TITLE_H=24 / T_BODY_H=392 / T_STAT_H=16 / T_PAD=4：`term.c:37-41`；root_h=24+392+16+16=448
- 窗口级联摆放：`compose.c:441-455` ui_cascade_place，M=8，idx0 首列首行 → (8,8)；串口 `POS:term`（`term.c:382-384`）在 layout_run 前打点，P1b 几何写方收口（f11fbdb）后 x/y 尚未落位，读数为 0，仅留档不入算。

## 3. 证据文件清单
- `artifacts/gui-p2/stack-full.png`（存在）
- `artifacts/gui-p2/stack-btn-crop.png`（存在）
- `artifacts/gui-p2/region-base.png`（存在）
- `artifacts/gui-p2/region-after.png`（存在）
- `artifacts/gui-p2/serial-stack.log`（存在）
- `artifacts/gui-p2/serial-region.log`（存在）
- `artifacts/gui-p2/serial-base.log`（存在）
- `artifacts/gui-p2/flip-before.png`（存在）
- `artifacts/gui-p2/flip-after.png`（存在）
- `artifacts/gui-p2/serial-flip-before.log`（存在）
- `artifacts/gui-p2/serial-flip.log`（存在）
- `artifacts/gui-p2/serial-ztwo.log`（存在）

## 4. 既有五门禁复核（本批未改既有断言 / 内核源码）
- link：`check_link_layout.py build/kernel.pe --strict` RC=0（仅 arena warn）
- e3：2/2 PASS（badptr / conc）
- vprobe：10/10 PASS
- pixel：6/6 PASS（gui_pixel_regress dark 组，既有期望值未改）
- drag：2/2 PASS（deny + drag，result=1；budget_ok 仅报告）

## 5. 备注
- 本脚本独立于 `tests/gui_pixel_assert.py` 既有 6 条断言，未改其期望值。
- 桌面初始帧无实例，任务栏不画按钮；`gui mw tb` 先开终端 + 文件管理器，TB:entry 串口行用于证明按钮块确实存在。

## 6. 预期 vs 实际（偏差说明）
- 本批任务书预期层叠组基线 RED（按钮被父 slot 底盖住）；实测 HEAD f11fbdb / 12:05 构建 iso 下 STACK_BUTTON=GREEN。
- 已复核取样点：中心 + 矩形内左右两内区 6 点网格 + 左内区 3x3 均值，未取文字/边框点充数；按钮内部为面板底 PANEL 或聚焦反色 FG，不是 slot 底 BAR。
- 已试路径：`gui mw tb`（term+fm）、`gui mw tbactive`（双终端聚焦切换）、`gui shot-notepad`（空闲循环内建打开），三条路径按钮均可见。
- 背景：提交 4e9bd2c「任务栏实例按钮上屏（根因）」已落地 z 跟随父 slot （chrome.c:1274-1283）+ 按钮 role_bg=ROLE_PANEL（chrome.c:1264）；reorder_z 同层 z 重排（compose.c:492-501）的根因收口仍在待办，当前由该症状级补丁在已测路径上掩盖。本门禁保留为回归守卫：补丁失效 / 根因回潮时按钮内部重新铺满 BAR，STACK_BUTTON 即翻 RED。

## 7. RAISE_FLIP 重叠翻转（批次 D 新增；口径：合成链表序判别）
- 结论：**GREEN**
- 口径：**合成链表序翻转证据**（非像素）。探针全屏 BLK_FREE 包装帧内挂两个 WORK 面板：A=`(8, 8, 300, 220)`；B=`(140, 64, 300, 220)`；重叠区 `(140, 64, 308, 228)`。开启只读转储开关 `gui_probe_order_dump`，把 `sort_paint()` 输出的绘制顺序表逐项打成 `DRAW_ORDER` 串口行（seq/id/layer/z/x/y/w/h）。

| 阶段 | 期望（按 layer→z→id 排序合成） | 实测 z | 链表 rank（A/B） |
|---|---|---|---|
| before（B 后开在上） | Bz0>Az0，B 排在 A 后（后画覆盖） | Az=1，Bz=2 | A=12，B=13 |
| after（gui_raise_to_front 抬 A） | Az1>Bz0；Bz1=Bz0 不变；A 排在 B 后 | Az=3，Bz=2 | A=13，B=12 |

- before 链表序（id,z）：[(1, 0), (2, 0), (3, 0), (4, 0), (5, 0), (6, 0), (7, 0), (8, 0), (9, 0), (16, 0), (17, 0), (18, 0), (19, 1), (20, 2), (10, 0), (11, 0), (12, 0), (13, 0), (14, 0), (15, 0)]
- after  链表序（id,z）：[(1, 0), (2, 0), (3, 0), (4, 0), (5, 0), (6, 0), (7, 0), (8, 0), (9, 0), (16, 0), (17, 0), (18, 0), (20, 2), (19, 3), (10, 0), (11, 0), (12, 0), (13, 0), (14, 0), (15, 0)]
- 第三人次序：before=[1, 2, 3, 4, 5, 6, 7, 8, 9, 16, 17, 18, 10, 11, 12, 13, 14, 15]；after=[1, 2, 3, 4, 5, 6, 7, 8, 9, 16, 17, 18, 10, 11, 12, 13, 14, 15]（一致即未被抬块带动）
- PASS：rects overlap
- PASS：before B after A in draw list (B on top)
- PASS：after A after B in draw list (A on top)
- PASS：before Bz > Az (later B on top)
- PASS：after Az > Bz (A raised on top)
- PASS：Bz unchanged by raise (A4)
- PASS：third-party draw order unchanged

## 8. ZORDER_TERM 双终端叠序（批次 D 新增）
- 结论：**GREEN**
- 实测：active=1；t0 id=18 layer=200 z=2；t1 id=25 layer=200 z=5。
- 规则推算：t0 开窗 z=M+1；t1 开窗 z=t0+1；故 t1 z>t0，后开在上。
- PASS：same layer WORK=200
- PASS：ids differ
- PASS：t1 z > t0 z (later on top)
- PASS：active == 1

## 9. WINDOW_INK 产品路径终端窗口上墨守卫（P3c 新增）
- 结论：**GREEN**
- 路径：普通 `gui` 进桌面 → 产品菜单 Alt+T 直达 Terminal → Enter 激活（不经 `gui mw` / `gui scroll-residue` 探针分派）。
- 矩形：窗口 `(8, 8, 384, 448)`；标题条 `(8, 8, 384, 24)`；体块 `(12, 40, 376, 392)`；状态行 `(12, 432, 376, 16)`。
- 非底色像素：win=10015（≥200），title=6537（≥8），body=1579（≥20），status=391（≥8）。
- 串口 `TERM:open`：True
- PASS：TERM:open in serial
- PASS：window ink >= 200
- PASS：title band ink >= 8
- PASS：body band ink >= 20
- PASS：status band ink >= 8
- 证据帧：`artifacts/gui-p3c/window-ink.png`；串口 `artifacts/gui-p3c/serial-window.log`。
