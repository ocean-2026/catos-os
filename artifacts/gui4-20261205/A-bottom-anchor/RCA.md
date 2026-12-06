# RCA — 缺陷 1：窗口拉高后底部元素不贴底（底部状态行 / 中部内容区不随高度下移）

- 任务类型：只读代码分析。**未改任何仓库源码，未跑 QEMU / 门禁 / 构建。**
- 分析窗口：2026-12-05 20:08 → 20:12 (CST, UTC+8)。
- 仓库：`/home/user/work/catos-os`。
- 版本核验：任务给定基线 HEAD=`de0a617`；实际工作树 `git log` 显示当前 HEAD=`561e5d7`（`de0a617` 之上的 docs 台账提交），父提交即 `de0a617`。工作树另有 `kernel_v25/src/shell.c` 未提交修改（M）与一个未跟踪探针脚本，与本缺陷无关。本报告结论基于当前工作树源码；未与 `de0a617` 做逐文件 diff。

---

## 1. 根因定论（file:line 证据链）

### 1.1 现象重述
窗口被拉高（resize 增大高度）后：
- 底部状态行仍停留在打开时的 y 位置，**不贴内容框底**，窗口底边多出一条空白带；
- 中部文本/视口/列表区**不增高**；
- 宽度方向标题条能跟随窗口变宽（既有能力），但高度方向的"贴底 / 拉伸"完全没有对应声明。

### 1.2 根因链（按调用顺序）

**(a) 窗口根容器是 COLUMN 流布局，三个子块尺寸全部写死。**
- 记事本：`np_root = b_column(root_id, &root)` —— `kernel_v25/src/gui/notepad.c:519`。
- 根高预算写死：`req_h = NP_TITLE_H + NP_BODY_H + NP_STAT_H + NP_PAD*4` —— `notepad.c:510-512`；常量 `NP_BODY_H 272 / NP_TITLE_H 24 / NP_STAT_H 16 / NP_PAD 4` —— `notepad.c:21-25`。
- 三个子块 spec 均为固定 `req_w/req_h`，无 `anchor`、无 `align_cross=XALN_END`、无 `pct_h`：
  - 标题 `512×24` —— `notepad.c:526`；
  - 文本体 `512×272` —— `notepad.c:532`（`body.render = np_render`，`notepad.c:533`）；
  - 状态行 `512×16` —— `notepad.c:538-539`。

**(b) COLUMN 布局只从内容框顶按子块固定高度顺排，父框多余高度不回流给子块。**
- `layout_column()`：先累计 `total_h = Σ c->h + gap`（`kernel_v25/src/gui/layout.c:162-164`）；主轴起点 `y0` 仅由父容器自身 `align_main` 决定 —— 默认 `ALN_START` 时 `y0 = cy`（`layout.c:166-169`）。
- 多余高度 `ch - total_h` **只在 `ALN_SPACE_BETWEEN` 时才被瓜分**（`layout.c:171-175`）；`ALN_START`（默认，见 `blkgen.c:24` `.align_main = ALN_START`）下，空隙整段留在流尾（底部），任何子块都拿不到。
- 放置循环逐块 `y += c->h + gap + slot`（`layout.c:176-184`）：子块 y 只依赖前面兄弟的 h，**从不读取父内容框底 `cy+ch`**。

**(c) 子块高度被 `req_h` 锁死，resize 后不会重算成弹性高度。**
- `measure_node()`：`req_h > 0` 时 `b->h = req_h`（`layout.c:121-126`）；auto 自然高只在 `req_h <= 0` 时才聚合子树。
- 记事本三个子块 `req_h` 均 > 0，因此根被拉高后，子块 h 仍是打开时的 24 / 272 / 16。

**(d) `ANC_B`（贴底锚点）语义只在 FREE 容器路径被消费，COLUMN 路径完全不读子块 anchor。**
- 锚点计算只出现在 `layout_free_child()`：`if (c->anchor & ANC_B) y = ay + ah - h - c->px_y;` —— `layout.c:271`；同函数还处理 `ANC_R / ANC_HCENTER / ANC_VCENTER` 与 `pct_w/pct_h/pct_x/pct_y`（`layout.c:250-276`）。
- `layout_free_child` 仅由 `layout_free()`（`BLK_FREE`）调用 —— `layout.c:290-299`、分发 `layout.c:315`。
- COLUMN 的放置循环（`layout.c:177-184`）没有任何一处引用 `c->anchor`；即使给 COLUMN 子块声明 `ANC_B`，也没有消费点。
- 声明侧透传是齐全的：`desc.c:32-45` 把 `align_main/align_cross/anchor/pct_w/pct_h/px_x/px_y` 全部镜像到块上 —— 也就是说**字段能存、能透传，缺的是 COLUMN 布局里的消费语义**。

**(e) 缩放路径只改根块声明尺寸并标脏，不会替子块补锚定/弹性。**
- resize 手势：`input.c:423-446`；`gui_set_geom(b, nw, nh)` 只写 `req_w/req_h` 并置 `dirty_layout/dirty_paint`（`layout.c:478-485`），不置 `moved`、不改子块声明。
- 随后 `layout_run()` → `measure_dirty()` / `layout_dirty()`（`layout.c:494-499`）：根 h 按新 `req_h` 落位，但子块仍走 (b)(c) 的顶对齐固定高顺排。

### 1.3 为什么"高度增加后仍不贴底"（机制结论）

窗口是 **COLUMN 单向流布局**，模型里只有"主轴顺排 + 父容器整体对齐（START/CENTER/END/SPACE_BETWEEN）"，**没有两种垂直伸缩语义**：
1. 末尾子块锚定父框底（anchor-to-bottom）；
2. 中间子块按剩余高度弹性伸展（flex）。

resize 把根 `req_h` 抬高后：
- 子块 h 被 `req_h` 钉死（1.2c），body 不长高；
- COLUMN 在 `ALN_START` 下不把多余高度分配给任何子块（1.2b），状态行 y 相对顶部的位置 = `cy + title_h + gap + body_h + gap`，与新的 `ch` 无关；
- `ANC_B` 只对 FREE 子块生效（1.2d），而这些窗口根是 COLUMN。

三者叠加：**窗口底边被向下拉长，状态行被留在旧 y，空白带出现在状态行与窗口底之间**。宽度方向之所以正常，是因为标题条走 `XALN_STRETCH`（交叉轴横向拉伸，`titlebar.c:138`；消费点 `layout.c:145`），与纵向贴底是两条互不相关的路径。

> 对照（仓库内已正确的范式）：桌面侧栏 / 主区用 `BLK_FREE` + `anchor=ANC_R|ANC_T|ANC_B` + `pct_h=1000` / `pct_w=700` —— `chrome.c:270、276-277`；示例锚底块 `anchor=ANC_L|ANC_B`（`chrome.c:3092`）、`ANC_R|ANC_B`（`chrome.c:3577`）。这些正是本缺陷窗口缺失的声明组合。

---

## 2. 受影响窗口普查（窗口 × 底部/中部元素 × 现有声明 × 是否贴底）

普查范围：`notepad.c / filemgr.c / settings.c / images.c / browser.c / term.c / canvas.c` 建窗代码。
标记口径：
- **stretch** = 子块 `align_cross=XALN_STRETCH`；**END** = `align_cross=XALN_END`；**anchor** = `anchor=ANC_B`（或其它锚点位）；**pct** = `pct_h>0`。
- 全仓 grep 结论：7 个业务窗口自建子块**无一使用 `ANC_B` / 其它 anchor / `pct_h`**；`pct_h` 与 `ANC_B` 仅出现在 `chrome.c`（桌面骨架与探针样本）。

| 窗口（文件:行 建根） | 底部 / 中部元素（file:line） | 现有尺寸声明 | stretch / END / anchor / pct_h | resize 拉高后是否贴底 / 长高 |
|---|---|---|---|---|
| 记事本 `notepad.c:519`（`b_column`） | 状态行 `notepad.c:538-539` | 固定 `512×16`（`NP_STAT_H`） | 均无 | **不贴底**：停在旧 y，底出空白带 |
| 同上 | 文本体 `notepad.c:532-535` | 固定 `512×272`（`NP_BODY_H`），自绘 `np_render` | 均无 | **不长高**；自绘回调读 `b->h`（`notepad.c:189、120`），h 不变则可视行数不变 |
| 同上 | 标题条 `notepad.c:526`（经 `gui_tbar_build`） | 固定高 `24`；`req_w=0` + `XALN_STRETCH`（`titlebar.c:138`） | 仅横向 stretch | 宽度跟随正常；纵向无声明 |
| 文件管理器 `filemgr.c:461`（`b_column`） | 状态行 `filemgr.c:499-500` | 固定 `FM_BODY_W×16` | 均无 | **不贴底** |
| 同上 | 文件列表 `filemgr.c:496-497` | 固定 `FM_BODY_W×FM_BODY_H(280)`，`filemgr.c:30` | 均无 | **不长高**；列表行 `b_row`（`filemgr.c:150`）逐行固定 |
| 同上 | 路径条 `filemgr.c:480-481`；工具行 `filemgr.c:483-484` | 固定高 16 / 20 | 均无 | 不跟随 |
| 同上 | 标题条 `filemgr.c:473-477`（tbar） | tbar 同款横向 stretch | 仅横向 stretch | 宽度正常 |
| 设置 `settings.c:452`（`b_column`） | 主体行（左分类列 + 右选项列）`settings.c:465-468` | 固定高 `ST_PANEL_H(400) − ST_TITLE_H − ST_PAD*2`；`settings.c:31` | 均无 | **不伸展**：拉高后 body 行高度不变，空隙沉到底部 |
| 同上 | 选项各行 `settings.c:487、508、523、546、560` | 固定高 24 / 20 | 均无 | 不跟随；设置窗无独立状态行 |
| 同上 | 标题条 `settings.c:458-461`（tbar） | tbar 同款 | 仅横向 stretch | 宽度正常 |
| 图片查看器 `images.c:351`（`b_column`） | 状态行 `images.c:383-384` | 固定 `VP_W×16` | 均无 | **不贴底** |
| 同上 | 视口画布 `images.c:370-380` | 固定 `VP_W×VP_H(400)`，`b->req_w/req_h` 直写；`images.c:30、373` | 均无 | **不长高**；图片偏移按固定 VP_H 居中（`images.c:386-387`） |
| 同上 | 标题条 `images.c:356-361` | `align_cross=XALN_CENTER`（`images.c:358`）；关闭钮 `XALN_CENTER`（`365`） | 无 stretch / END / anchor / pct | 无纵向跟随 |
| 浏览器 `browser.c:935`（`b_column`） | 状态行 `browser.c:986-987` | 固定 `BR_VP_W×16` | 均无 | **不贴底** |
| 同上 | 内容视口列 `browser.c:982-984` | 固定 `BR_VP_W×BR_VP_H(300)`；`browser.c:42` | 均无 | **不长高**；内部段落块按自身 req/pct 落（`browser.c:503-508`） |
| 同上 | 工具栏 `browser.c:955-957`；地址块 `browser.c:974-979` | 工具行固定高 22；按钮 `XALN_CENTER`（`967`）；地址 `req_w=-1` | 无 END / anchor / pct_h | 不跟随 |
| 终端 `term.c:411`（`b_column`） | 状态行 `term.c:447-448` | 固定 `T_BODY_W×T_STAT_H` | 均无 | **不贴底** |
| 同上 | 终端体 `term.c:441-445` | 固定 `T_BODY_W×T_BODY_H`（`T_ROWS*16+T_PAD*2`，`term.c:39`），自绘 `t_render` | 均无 | **不长高**；行数由 T_ROWS 常量决定，不随块高 |
| 同上 | 标题条 `term.c:419-425` | `XALN_CENTER`（`421`）；关闭钮 `XALN_CENTER`（`436`） | 无 stretch / END / anchor / pct | 无纵向跟随 |
| 画布演示 `canvas.c:278`（`b_column`） | 画布块 `canvas.c:285-287` | 固定 `CV_DEMO_W×CV_DEMO_H(160)`；`canvas.c:21` | 均无 | **不长高**；无状态行 |
| 同上 | 标题文字 `canvas.c:282-283` | 固定高 16 | 均无 | 不跟随 |

**普查结论**：7 个窗口根容器全部是 `b_column`；底部状态行（记事本/文件管理器/图片/浏览器/终端）与中部内容区（全部 7 个）都缺纵向锚定/弹性声明。缺陷不是记事本独有，是同一套建窗语汇的系统性缺口；记事本只是首个被用户发现的表现窗口。

补充：resize 命中带默认 `RESIZE_R|RESIZE_B`、边缘宽 6px —— `input.c:173-179、174`；业务窗口 spec 均未显式设 `resize_dir`（grep 仅 `chrome.c` 探针样本设置），故默认右下把手生效。

---

## 3. 最小补丁方案（按优先级）

> 纪律说明：以下为方案设计，**本轮不改代码**。每个方案落到具体字段；回归面分开评估。

### 方案 A（推荐先做，局部改声明，不动通用布局语义）：根改 `BLK_FREE`，状态行 `ANC_B`，中部块锚顶 + 显式几何

适用：先修"状态行贴底"这一用户可见缺陷；改动面限制在各窗建窗函数。

以记事本为例（`notepad.c:519-539`）：
1. 根容器：`b_column` → `b_free`（`np_root = b_free(root_id, &root)`）。
2. 标题块（`notepad.c:526`）：保持固定高；FREE 下默认锚顶（`anchor=ANC_L|ANC_T` 或不显式置位），用 `m_t/px_y` 表达顶部 padding；宽度仍可由父内容框宽 + `req_w=0` 路径参照 FREE 尺寸口径（`layout.c:250-253`）。
3. 文本体（`notepad.c:532`）：锚顶 `anchor=ANC_T`，`px_y = NP_TITLE_H + NP_PAD`；高度本期仍保留 `NP_BODY_H`（只修贴底，不做弹性）。若要顺带长高，见方案 B 的 flex 字段。
4. 状态行（`notepad.c:538`）：`st.anchor = ANC_B; st.px_y = 0;`（必要时 `m_b = NP_PAD`）。布局落点：`y = ay + ah - h - px_y`（`layout.c:271`），即底边距 = `px_y`/`m_b`。
5. 其余 6 窗同构迁移：状态行 `ANC_B`；中部列表/视口/终端体锚顶；工具行/标题条保留既有几何。

**字段清单（FREE 路径已有消费点，无需改 layout.c）**：`anchor`、`px_y`、`m_t/m_b`、`req_w/req_h`、`pct_w/pct_h`（`layout.c:243-276`；透传 `desc.c:43-49`）。

优点：
- 不碰 `BLK_COLUMN` 通用语义，存量 COLUMN 样本与窗口行为零变化；
- 锚点/百分比是仓库已验证范式（`chrome.c:270-277、3092、3577`）。

风险 / 注意：
- FREE 子块**不参与主轴流**（`layout.c:239-242` 注释），`gap` 不再自动累加：标题→体→状态行之间的 4–8px 间距必须手工折算进 `px_y / m_t / m_b`，各窗现有 `gap` 常量（`NP_PAD`、`FM gap=4`、`ST_PAD`、`VP gap=4`…）要逐窗换算，漏一处就重叠或脱缝。
- FREE 几何不做流内溢出保护：窗口被**缩小**时，锚底状态行与锚顶 body 可能叠到一起；几何层靠 `clamp_child`（`layout.c:19-31`）与绘制裁剪栈收口，需补缩短方向的目视验证。
- `pct_h` 在 FREE 下相对父内容框高 `ah` 计算（`layout.c:252`），可用于中部块弹性高度，但"夹在标题与状态行之间"的剩余高无法用单个 `pct_h` 精确表达（不含标题/状态行自身高度扣除），需在代码里按 `ah − title_h − status_h − 2*gap` 折算，或等方案 B。
- 迁移要逐窗核对：各窗 padding/gap 常量不同，不能复制记事本的偏移值。

### 方案 B（治本，通用语义扩展）：给 COLUMN 增加 flex 子块 + 主轴锚点消费

在 `layout_column()` 内新增两类显式声明语义，**仅在子块显式置位时生效**，未声明的旧流行为不变。

1. **弹性子块（flex）**：新增子块标志（复用 spec 现有空位或加 `flex` 字段；经 `desc.c` 透传）。`layout.c:171-184` 改为：
   - `extra = ch - total_h`；统计 flex 子块数 `k`；`extra > 0` 时按比例（或均分）把 `extra` 加到每个 flex 子块 `c->h`，再顺排；
   - `extra < 0`（父变小）时维持 `req_h`/自然高，交由现有 `clamp_child` 与裁剪栈收口。
   - 记事本落地：body 置 flex（文本区吃剩余高）；状态行固定高。
2. **主轴锚点（COLUMN 内消费 `ANC_B`）**：流尾（或任意）声明 `anchor & ANC_B` 的子块，落点 `y = cy + ch - h - px_y`，不再参与顺排累加；与 FREE 口径对齐（`layout.c:271`）。
3. 配套修正 `measure_node()` 的自然高聚合：flex 块在 auto 容器内的自然高口径要同步（`layout.c:111-113`），否则 `req_h=-1` 的 auto 窗会塌成 0 高。

**回归面评估（通用语义改动波及范围）**：
- 直接消费 `BLK_COLUMN` 的既有代码：
  - 门禁探针样本：`cap2p_text.c:287`（bold 文本列）、`cap2p_interact.c:120、248`（popover / 列样本）；
  - 业务窗口：本报告第 2 节全部 7 窗；
  - 桌面骨架及其余面板：`chrome.c` 内列/行组合（需二次全量 grep `b_column` 复核）。
- 现有门禁产物清单（`tools/gate_all.sh` 头部注释）：`e3 / vprobe / pixel / drag / stack-<group> / dedup / link` 日志，外加 cap2 四族串口用例（render / text / interact / ce，`cap2probe.c:10-14`）。
  - **render 断言**：样本块多为 `b_free`（`cap2p_render.c:71、720、791`），不受 COLUMN 改动直接影响；
  - **text 断言**：`cap2p_text.c:287` 是 COLUMN 双文本行，若新语义默认不触发（无 flex/anchor 声明即旧行为），`lit_count`/行数断言不变；若隐式改流，文本 bbox 与行数像素断言会漂移；
  - **interact / pixel 断言**：`cap2p_interact.c:120、248` 的列样本矩形、命中区与像素比对依赖固定样本几何，必须回归；
  - **drag / stack / dedup / link**：损伤矩形、z 序、去重与链接标识与几何相关，flex 改 h 后需重跑基线常量（参照 `gui_drag_probe.py` 内 `b_same / measured / damage_area` 口径）。
- 风险边界：方案 B 必须保证"未声明 flex / ANC_B 的 COLUMN 子树，布局结果与改动前逐像素一致"，否则 14 门基线全部需要重算。

### 备选止血（不推荐长期保留）：父容器 `align_main = ALN_SPACE_BETWEEN`

根 spec 置 `root.align_main = ALN_SPACE_BETWEEN`（消费点 `layout.c:172-175`）：多余高度被摊到相邻 gap，状态行会被推到底部。
- 优点：一行声明，不改布局代码、不改容器类型；
- 缺点：body 仍然不长高；空隙分散在两个 gap 里（标题–体、体–状态行），间距被拉大、不均匀；父变矮时无保护。仅可作为方案 A/B 落地前的临时缓解。

### 方案选择建议
1. 先方案 A 修 5 个状态行贴底（记事本/文件管理器/图片/浏览器/终端），中部块本期保持固定高；
2. 中部内容区弹性长高（文本区/列表/视口/终端行随窗高扩展）走方案 B，按"显式声明才生效"落地，并先回跑 cap2 text/interact/pixel 三族样本确认基线不动。

---

## 4. QEMU 复现与证据方案（可执行操作 + 像素/几何断言）

> 本轮未执行；以下为待主线门禁窗口空闲时执行的步骤。QEMU 被另一条线上游占用期间不得抢用。

### 4.1 打开被测窗口并取基线几何
1. 启动 ISO（参照 `tests/geom_probe.py` / `tests/gui_drag_probe.py` 的 `qemu_driver.boot` 用法），进 shell 后打开记事本（启动命令沿用现有 GUI 探针路径；本报告未核到 shell 内打开记事本的确切命令名，列入第 5 节待确认项）。
2. 基线帧：`screendump` 存 PPM（`geom_probe.py` 同款）；记录根块与状态行/body 的 `x/y/w/h`。
   - 几何直读参照现有模式：`settings.c:582-586` 的 `st_layout_rects()` 串口导出块矩形；记事本/其它窗若暂无导出钩子，需临时探针遍历 `btable` 打印 `id/x/y/w/h`（或在 PPM 上按状态行底色/字色扫 bbox）。

### 4.2 拉高窗口（两条路径，优先确定性注入）

**路径 ①（推荐）内核侧确定性注入**：仿照 `gui drag` 自注入探针（见 `tests/gui_drag_probe.py` 头部注释：内核注入、串口回 `result=` 行，规避鼠标坐标漂移），临时探针命令对目标根块调用 `gui_set_geom(root, w, h+Δ)`（`layout.c:478-485`），Δ 取 64–96px；随后触发 `layout_run()`，dump 新矩形。
- 优点：不依赖 PS/2 相对位移累积精度；几何断言直接对块矩形。

**路径 ② 真实鼠标拖拽把手**：
- 把手：根块底边 6px 带（`input.c:174` edge=6；方向默认 `RESIZE_R|RESIZE_B`，`input.c:173、179`）；
- HMP 序列（参照 `tests/mouse_regress.py:159-169` 的 `mouse_move dx dy` / `mouse_button mask`）：
  1. `mouse_move` 相对位移把光标移到窗口底边中点内侧 3–5px；
  2. `mouse_button 1` 按下；
  3. `mouse_move 0 +Δ`（向下 Δ，如 80）；
  4. `mouse_button 0` 抬起；
  5. 等待一帧布局落位后 `screendump`。
- 注意：PS/2 是相对协议，多次 `mouse_move` 累积有漂移；需先用 `mouse` 诊断行（`mouse_regress.py:67-73`）核对光标绝对坐标再按下。

### 4.3 断言项（修复前应失败 / 修复后应通过）

设根内容框底 `by1 = root.y + root.h - pad_b`；状态行 `s`（`y/h`），body `b`（`h`）。

| 编号 | 断言 | 判定口径 | 缺陷现状预期 | 修复后预期 |
|---|---|---|---|---|
| A1 贴底 | `by1 - (s.y + s.h) ≤ pad_b`（容差 ≤ 4px） | 状态行底缘与内容框底间距 | 差值 ≈ Δ（拉高量），FAIL | 差值 ≤ pad_b，PASS |
| A2 状态行随高下移 | `s.y(拉高后) - s.y(基线) ≈ Δ`（容差 ±4px） | 状态行 y 位移 | 位移 ≈ 0，FAIL | 位移 ≈ Δ，PASS |
| A3 内容区长高 | `b.h(拉高后) ≥ b.h(基线)`；flex 方案下 `b.h(后) - b.h(前) ≈ Δ`（状态行固定高） | body 高度 | `b.h` 不变，FAIL | body 吃掉剩余高，PASS |
| A4 无残影/无重叠 | 拉高后旧状态行位置不得残留旧底色/旧字形像素；body 与状态行矩形不相交 | PPM 旧位采样 + 矩形相交 | 待实机核 | 无残留、不相交 |
| A5 横向回归 | 标题条右缘仍贴内容框右边距（既有 XALN_STRETCH 行为不被破坏） | 标题条 `x+w` vs 内容框右缘 | — | 间距 ≤ pad_r |

- 抓帧点位：基线帧、拉高后帧各一张；状态行可在 PPM 上按角色底色（`ROLE_BAR`/面板色）与文字前景色做连通域 bbox；body 区域按自绘背景色框定。
- 其它 6 窗按第 2 节表逐窗重复 A1/A2（有中部块的加 A3）。

### 4.4 对照参考
- 已正确锚底的桌面骨架块可作为断言口径参照：`chrome.c:270、276-277、3092、3577`。
- 既有矩形导出/串口结果行口径：`settings.c:582-586`；探针结果行格式参照 `gui_drag_probe.py` 的 `result=1` 判定。

---

## 5. 本轮验证不到、需实机 / 主线确认的点

1. **未跑 QEMU**：所有像素级表现（状态行实际底色/字色、旧位残影、视口裁剪后可见像素）均未目检；断言 A1–A5 的阈值（4px 容差、Δ 取值）需在实帧上校准。
2. **shell 内打开各窗的确切命令**：本报告未核到记事本/文件管理器等在 shell 下的启动命令名与参数，复现脚本需沿用现有 GUI 探针的启动路径。
3. **业务窗口的 resize 约束**：grep 未见各窗显式设 `resize_min_w/h/max`；desc 默认 `resize_min_w/h=24`（`desc.c:52-53`）。真实能否拉到目标高度、是否被 `drag_bounds/BOUND_PARENT` 二次约束，待实测。
4. **自绘回调在 body 变高后的行为**：`np_render`（`notepad.c:189、304、329`）、`t_render`、列表刷新逻辑读 `b->h` 决定可视行数/滚动；body 长高后是否需要滚动条、光标/滚动位置是否正确保留，未实测。
5. **缩小方向**：窗口被拖矮时，FREE 方案（方案 A）下锚顶 body 与锚底状态行的重叠/裁剪行为未验证；COLUMN flex 方案在 `extra<0` 时的收缩口径也需实机确认。
6. **版本 diff**：工作树 HEAD=`561e5d7`，相对任务基线 `de0a617` 仅隔一个 docs 提交，且 `shell.c` 有未提交修改；本分析未逐文件比对两个提交的 GUI 源码差异。
7. **COLUMN 全量消费点清单**：第 3 节回归面中 `chrome.c` 及其余文件内的 `b_column` 使用点未做穷尽 grep 复核，方案 B 落地前需补一份完整调用清单。
8. **既有 14 门基线常量**：drag/stack/pixel 等样本的基线矩形与损伤面积常量（如 `gui_drag_probe.py` 内 `total/subtree/area`）本轮未逐一核对；方案 B 若触达通用语义，需先确认这些基线在未声明新语义时保持不变。
