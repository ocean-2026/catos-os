# CatOS 内置浏览器 · 「浏览器能渲染的我们也能」差距清单

- 基线 worktree：`/home/user/work/wt-1211-browser`，分支 `feat/browser-1211`，基线提交 `4cc4769`
- 盘点日期：2026-12-11
- 盘点范围：浏览器内容渲染链路（`kernel_v25/src/gui/browser.c`）+ 块化 GUI 绘制/布局/动画基础（`layout.c / textlayout.c / paint.c / compose.c / anim.c / canvas.c / images.c / svg.c`）
- 口径说明：每项按「标准/上游怎么做 → 我们现在到哪（带 file:line）→ 差距 → 实现代价（行数量级 + 依赖）→ 建议」五段写。「上游」指 W3C CSS/HTML 标准与官方版 Next（`docs/developer/91-上游学习/`）；本仓库当前浏览器是「瘦 HTML tokenizer → 块树」，不是通用 CSS 引擎（browser.c:4-11）。

---

## 1. 布局（盒模型 / 流式 / 换行 / 行高、flex 等价、绝对定位）

### 标准/上游怎么做
CSS 盒模型：每个元素有 content / padding / border / margin，宽度按 `content-box` 或 `border-box` 解析；块级元素纵向堆叠、行内元素在同一行内流式排布并在容器边界折行；行高由 `line-height` 决定（可继承、可倍数）。Flex 布局：容器 `display:flex`，子项按 `flex-grow / flex-shrink / flex-basis` 分配主轴空间，`align-items / justify-content` 控制两轴对齐，容器可换行（flex-wrap）。绝对定位：`position:absolute` 相对最近的定位包含块偏移，脱离常规流。

### 我们现在到哪（现状）
- **盒模型字段**：块声明有 `req_w/req_h`、`pad_t/r/b/l`、`gap`、外边距 `m_t/r/b/l`（`kernel_v25/include/gui/block.h:122-124,152`）；子框由 `child_box()`/`place_child()` 按 padding 内缩摆放（`kernel_v25/src/gui/layout.c:131-151`）。浏览器层的极简内联样式只映射 fg/bg/pad/border/align/req 宽高（`browser.c:160-168,630-644`）。
- **流式排布**：容器只有 `BLK_COLUMN / BLK_ROW / BLK_STACK / BLK_FREE` 四种（`block.h:24-35`）；文本在浏览器解析期按 run 切段、段 flush 成独立文本块（`browser.c:613-648`），显式换行靠 `br_new_row()` 开 ROW（`browser.c:651-656`）。**没有行内格式化上下文**：行内片段不参与同一行的自然接续与宽度竞争，折行由文本块自己的 `wrap_lines` 决定。
- **换行/行高**：文本折行结果由 `textlayout.c` 统一度量；`wrap_lines=0` 单行、1..6 固定行、255 自动（≤6 行）（`textlayout.c:157`，字段 `block.h:168`）；行高 `line_h>0` 走显式 px，否则回退令牌默认（`textlayout.c:267-270`，字段 `block.h:173`）。
- **flex 等价物**：只有主轴权重 `grow`（`block.h:205`），COLUMN/ROW 内 grow>0 子块按权重吸收剩余空间（`layout.c:181-236` 列向、`layout.c:281-324` 行向）；两轴对齐有 `align_main / align_cross / align_self` 与 START/CENTER/END/SPACE_BETWEEN 枚举（`block.h:85-98,125`）。**没有** flex-basis、flex-shrink、flex-wrap、min/max 之外的弹性约束（min/max 字段存在 `block.h:151`，消费点在 layout）。
- **绝对定位**：`BLK_FREE` 容器 + `anchor`（ANC_L/R/T/B/HCENTER/VCENTER 位掩码）+ `pct_x/pct_y/pct_w/pct_h`（千分比）+ `px_x/px_y` 偏移（`block.h:147-150`），求解在 `layout_free_child()`（`layout.c:349-404`）；COLUMN 内也消费 ANC_B/ANC_VCENTER（`layout.c:253-255`）。

### 差距
1. 无行内流式上下文：`<p>文字 <b>粗</b> 文字</p>` 这类行内混排靠解析期切段拼块，段间不做行宽竞争与自然折行，长行只能在文本块内部折。
2. flex 只有 grow 单参数：无 basis（初始主尺寸）、无 shrink（收缩优先级）、无 wrap（容器换行成多行）；`align-self` 字段在但消费口径未与标准对齐。
3. 盒模型无 `box-sizing` 概念；外边距在布局中的合并（margin collapse）不存在；浏览器层 CSS 解析只覆盖最小集（`browser.c:438-503`）。
4. 绝对定位只在 FREE 容器内完整生效；定位包含块的判定（祖先谁是 positioned）没有抽象。

### 实现代价
- 行内格式化上下文（行片段接续 + 行盒折行）：约 300–500 行，依赖 textlayout.c 度量接口复用；风险在长文本折行与门禁像素回归。
- flex 补全（basis/shrink/wrap）：约 150–250 行，改动 layout.c 主轴分配。
- box-sizing / margin collapse：约 100 行，属语义细化，可后置。
- 依赖：`layout.c` 分配器、`textlayout.c` 度量；不需要新 ABI。

### 建议
- **做（本轮之后）**：先补 flex 缺的 basis/shrink/wrap 与行内片段行宽竞争——这是真实页面（列表、卡片、表单）排版的主要卡点。
- **不做（本轮）**：完整 CSS 盒模型对齐（box-sizing、margin collapse、定位包含块抽象），投入产出比低，等 HTML 子集规范（`tools/blkhtml/`）扩字段时再带。

---

## 2. 合成层（分层 / 隔离 / 透明度组）

### 标准/上游怎么做
浏览器合成期把页面切成若干合成层（stacking/compositing layer）：层可独立栅格化、缓存、位移与变换；`isolation:isolate` 强制一个元素形成独立组；`opacity<1` 元素及其子树先渲染进离屏组，再整体按 alpha 与背景混合（不会子元素逐个透叠到背景上）；transform/filter/opacity 都会创建层叠上下文。

### 我们现在到哪（现状）
- **分层**：只有 6 档离散层 `LAYER_BG/CONTENT/WORK/CHROME/OVERLAY/TOAST`（`block.h:101-108`），绘制序按 layer 升 → z 升 → 树先序排序（`compose.c:209-237`）。z 序是块级整数，无层叠上下文概念。
- **透明度**：块有 `alpha`（0=未声明≡255）与 `alpha_mode`（ordered16 抖动 / none）（`block.h:164-165`）；父→子 alpha 乘法继承在 `blk_alpha_of()`（`paint.c:838-845`）；填充/位图按覆盖率逐像素混合（`paint.c:1030-1072,127-171`）。
- **离屏组**：**不存在**。每个块直接画到当前损伤矩形的影子缓冲上；半透明父块的子元素逐个与背景透叠，没有「先组内压平再整体混合」的 pass。无 `isolation` 字段，无离屏 backing 分配（画布 backing 仅限 `BLK_CANVAS`，`canvas.c:53-99`）。

### 差距
1. 无合成层缓存：动画/位移时整子树重画，没有层位图可直接 blit。
2. 无透明度组：嵌套半透明元素的合成结果与标准不一致（子元素互相透叠，而非组内不透明压平）。
3. 层叠上下文缺失：z/定位/透明度/变换不会打包成一个作用域，浮层与原生层的遮挡关系只靠 layer 档 + 树序。

### 实现代价
- 离屏 backing 按层分配 + 组内压平 + 整体混合：约 600–1000 行，依赖帧分配页/堆内存、损伤收集改造、影子缓冲通路；内存与首帧成本高。
- `isolation` 标记与组边界判定：约 150 行，前提是离屏组通路存在。
- 风险：这是渲染架构级改动，pixel/stack-window 门禁大面积回归面。

### 建议
- **不做（本轮及近期）**：离屏合成层与透明度组。当前损伤矩形合成（`compose.c:469-524`）对内核体量够用；列入 `GUI-进阶-路线图-v1.md` 式远期项，待层缓存指标（整屏重合成耗时）成为瓶颈再立项。
- 可做的小前置：把 `alpha` 继承口径在规范文档里钉死（现状乘法继承已在线，见 `paint.c:838-845`），避免后续实现走偏。

---

## 3. 动画时间线 + 缓动（关键帧、easing、时长/延迟、可中断）

### 标准/上游怎么做
CSS 动画：`@keyframes` 定义多段关键帧（0%→50%→100% 多属性），`animation-duration / delay / timing-function / fill-mode / iteration-count`；easing 有 linear/ease/ease-in/ease-out/ease-in-out/cubic-bezier/step；动画可被新目标中断（from 当前值），结束后可保持终态（fill forwards），并触发动画事件。JS `requestAnimationFrame` 提供与刷新对齐的逐帧时间线。

### 我们现在到哪（现状）
- **缓动表**：7 种曲线（linear/in/out/inout/out-back/in-back/step）启动期一次性预生成 19 帧千分比表（`anim.c:43-61`）；`anim_ease` 枚举 0..7（`block.h:175`）。
- **时长**：5 档 48/96/144/192/288 ms（`block.h:174`，注释口径 FROZEN.md §6.1）；无 delay 字段。
- **可插值属性**：`anim_mask` 6 位——x/y/w/h/alpha/elevation（`block.h:176`，消费 `anim.c:141-152`）；elevation 整档切换不插值。
- **可中断**：`anim_kick()` 建档时起点取当前帧值，新目标接管不从半途卡死；到点精确落目标、无残帧（`anim.c:83-101,135-139`）；`anim_reduced()` 全局减弱动效（`anim.c:158-164`）。
- **节拍**：`anim_tick(16)` 在布局前推进，`anim_apply_walk` 布局后回写几何（`compose.c:455-457`）；帧表按 16ms tick 累积 `elapsed`（`anim.c:103-111`）。

### 差距
1. **无延迟**：`anim_ms` 只有时长，没有 delay 字段；延迟期内元素保持原值的语义未实现。
2. **无多关键帧**：单一 start→target 两段插值；`@keyframes` 式 0%/50%/100% 多段轨迹（含中间停留、反向）不支持。
3. **无 fill-mode / 迭代次数**：动画结束即归档，不保留终态；无 infinite 循环、无 alternate 往返。
4. **无动画事件回调**：开始/结束/中断不通知 CE 或浏览器内容；时间线对象不对外暴露，浏览器页内不能声明自己的动画序列。
5. 时钟源是 tick 累加（16ms 档），不是独立毫秒时间轴；掉帧时按累计 elapsed 追平，无逐帧时间戳。

### 实现代价
- delay + fill-mode + 迭代/往返：约 150–250 行，改 anim.c 槽结构与 apply 判定。
- 多关键帧表（每动画 2..4 个关键帧）：约 250–400 行，槽内存 keyframe 数组与分段插值。
- 事件回调注册：约 50–80 行，挂在 anim 归档/建档点。
- 依赖：`anim.c` 槽表（当前 16 槽，`anim.c:20`）；不碰布局。

### 建议
- **做（第二批）**：先补 delay、fill forwards、infinite/alternate 与结束事件回调——桌面转场、浮层进出最常用；多关键帧排其后。
- **不做（本轮）**：cubic-bezier 自定义曲线、动画事件总线对外暴露给 CE 内容。

---

## 4. transform（translate / rotate / scale）及其与布局/命中的关系

### 标准/上游怎么做
CSS `transform: translate()/rotate()/scale()/matrix()` 作用于元素的布局盒，按 `transform-origin` 做变换后再光栅化；变换不改变常规流布局位置（不重排兄弟），但命中测试按变换后的盒计算；变换元素创建层叠上下文；2D 变换可用 3×2 矩阵复合。

### 我们现在到哪（现状）
- **无 transform 字段**：`blk_spec` 与 `block` 结构里没有 transform/translate/rotate/scale/transform-origin 任何字段（`block.h:121-206,219-318`）。
- **几何直用**：绘制直接读块 `x/y/w/h`（paint 路径以 `b->x,b->y,b->w,b->h` 为框）；命中测试 `inside()` 同样用未变换的 `x/y/w/h`（`kernel_v25/src/gui/input.c:106-109`），祖先裁剪经 `hit_allowed()`（`input.c:114-130`）。
- **部分等价物**：位移可由动画 x/y 掩码插值达成（`anim.c:141-142`）；尺寸变化走 w/h 插值（`anim.c:143-144`）；位图缩放只有 `fit` 档位（none/contain/fill，最近邻，`block.h:116-118,278`），矢量图走 `svg.c` 离线光栅化。**没有**渲染期独立于布局的变换矩阵，没有 rotate。

### 差距
1. 无声明式 transform：元素不能在不参与重排的前提下整体位移/缩放/旋转。
2. 变换与命中不同步：若后续只改绘制几何，命中仍按原盒，会出现「看得见点不到」。
3. 无 transform-origin、无矩阵复合、无变换层叠上下文。
4. 位图/矢量缩放质量固定最近邻，无平滑缩放档。

### 实现代价
- **translate + scale（整数定点，命中同步跟随）**：约 150–250 行——`block`/`spec` 加 `tx,ty,scale_q`（1/256 定点）字段；绘制路径在框计算时先平移再按定点缩放；命中 `inside()` 同步反算；损伤收集包变换后包围盒。依赖 `paint.c` 框计算点、`input.c` 命中、`compose.c` 损伤收集。
- **rotate**：再加 200–350 行——旋转后矩形包围盒重算、位图旋转采样、文本/矢量旋转光栅化；像素门禁风险显著上升。
- 矩阵复合 / transform-origin / 层叠上下文：约 150 行，随 transform 主线一起。

### 建议
- **做（本轮实现项之一，见 §实现记录）**：translate/scale 走整数定点，几何与命中共用同一套变换后矩形；rotate 明确排期到后续批。
- **不做（本轮）**：rotate 光栅化、3D 变换、透视、平滑位图缩放。

---

## 5. requestAnimationFrame 等价物（帧回调注册、与合成帧对齐、掉帧语义）

### 标准/上游怎么做
浏览器维护 rAF 回调队列：每次合成/present 帧之前，把本帧时间戳（DOMHighResTimeStamp）传给所有已注册回调；回调在绘制前执行；未注册的空闲帧不强制重绘；错过的帧在语义上即掉帧（回调不补调）；`cancelAnimationFrame` 可注销；多回调按注册序执行。

### 我们现在到哪（现状）
- **帧入口**：`gui_frame()` 是唯一合成帧入口；同 PIT tick 内重复进入被双提交门控判重（`compose.c:431-435`）；帧内顺序 collect→sort→anim_tick→layout→anim_apply→损伤收集→重合成→回拷（`compose.c:440-538`）。
- **驱动节拍**：桌面空闲循环 `gui_idle_step()` 每 3 tick（≈33fps）提交一帧，随后跑 cvchan/canvas/decl 的帧配额 tick（`kernel_v25/src/gui/chrome.c:4765-4778`）。
- **回调点**：块级 `render` 回调在默认绘制之后、块裁剪框内被调（`paint.c:1403`）；但它**只在该块被损伤矩形重画时才执行**，空闲静止帧没有回调机会；回调签名无帧号、无时间戳、无 dt；无全局帧回调注册表，无掉帧计数/漏帧统计对外暴露。
- **可观测性**：有整帧计数 `stat_frames()`、帧耗时 `stat_last_frame_us()`、双提交计数 `stat_double_commit()`（`compose.c:336-355`，声明 `gui.h:54-62`），但没有按回调的执行计数与掉帧计数。

### 差距
1. 无可注册的帧回调队列：CE/浏览器内容不能挂「每合成帧执行一次」的逻辑。
2. 回调不与合成帧显式对齐：现有 `render` 回调依附于绘制损伤，不是帧节拍。
3. 无帧时间戳 / dt 传参；无掉帧计数（错过几个 tick 可观测）；无注销 API。
4. 浏览器内容层（解析出的块树）与帧节拍之间没有桥：动画只能靠内核 anim 槽声明，页内不能自驱逐帧逻辑。

### 实现代价
- 小型注册表（8 槽：回调 + usr + 帧号 + dt + frames 计数 + drops 计数 + last_tick），挂在 `gui_frame()` 门控之后、布局之前；注销/复位/探针导出：约 120–200 行。
- 对 CE ABI 暴露一个注册/注销槽：约 60–100 行（thunk + 门禁）；本轮可只做内核内 API，CE 槽后置。
- 依赖：`compose.c` 帧调度；`timer_ticks` 时钟；不碰布局绘制。

### 建议
- **做（本轮实现项之一，见 §实现记录）**：内核内帧回调注册表 + 帧号/dt + 掉帧计数 + 复位；浏览器演示页挂回调驱动位移动画与计数器。CE ABI 槽留下一批。
- **不做（本轮）**：高精度时间戳（us 级时钟源）、回调优先级/取消令牌、rAF 节流到显示刷新率的策略配置。

---

## 6. canvas（2D 路径/填充/绘制文本最小集合）

### 标准/上游怎么做
HTML `<canvas>` 2D 上下文：路径 API（`moveTo/lineTo/arc/bezierCurveTo/quadraticCurveTo`）、`fill/stroke`（ nonzero/evenodd）、`fillRect/strokeRect`、`fillText/strokeText` 与文本度量、渐变/图案、`save/restore` 状态栈、`drawImage`、变换栈；位图在 backing store 上逐像素操作，present 时上屏。

### 我们现在到哪（现状）
- **画布块**：`BLK_CANVAS` 持 24bpp 运行时缓冲（`block.h:301`，分配 `canvas.c:53-99`）。
- **已有绘制原语**：`cv_pixel / cv_hline / cv_vline / cv_fill_rect / cv_blit24`（`canvas.c:160-207`）；脏子矩形跟踪 `cv_dirty/cv_dirty_rect/cv_dirty_clear`（`canvas.c:207-222`）。
- **CE 通道**：槽 69/70/71 建画布/present 脏矩形/销毁，应用拿到 arena 匿名缓冲直写，present 时拷入内核 backing（`docs/developer/93-设计规格/gui/块化GUI-画布通道ABI.md` §1-2）。
- **浏览器图片通路**：BMP/PPM 解码后嵌成图像块（`browser.c:1081-1184`）；PNG 走 `png.c` 逐行 sink（`browser.c:25`）。
- **缺口**：无路径累加器（无 moveTo/lineTo/arc 状态）、无 fill/stroke 规则、无 `fillText`/文本度量上画布、无渐变/图案、无 save/restore 状态栈、无 `drawImage`。画板应用（canvas.c 内笔触感）的线段/椭圆轮廓是应用私有重放逻辑（`canvas.c:327-397`），不是可复用的 2D 上下文 API。

### 差距
1. 没有 2D 上下文对象：路径 → 填充/描边的标准流程不成立。
2. 画布上不能画文本；文本只走块级 `BLK_TEXT` 路径。
3. 无状态栈与变换栈，复杂图形无法嵌套保存/恢复。

### 实现代价
- 最小 2D 子集（路径累加 + 直线/矩形/圆/椭圆 + fill/stroke + fillText）：约 300–450 行，放在 canvas.c，复用现有 pixel/hline/vline/fill_rect；文本度量复用 textlayout.c。
- 渐变/贝塞尔/save-restore/drawImage：约 300–500 行，第二批。
- 依赖：`canvas.c` 缓冲与脏矩形；CE 通道已通，不必改 ABI 即可先在内核内用。

### 建议
- **做（第三批）**：最小路径 + 填充/描边 + fillText，先满足浏览器页内简单图表/图形绘制。
- **不做（本轮）**：渐变、贝塞尔曲线、图案填充、离屏 canvas 互绘、PDF 式路径裁剪。

---

## 实现记录（第二批落地范围）

### 已实现（本轮代码落点）

**1. rAF 等价物：合成帧回调注册表**
- 落点：`kernel_v25/src/gui/compose.c`（注册表 8 槽 + `gui_frame_cb_add/remove/reset/stats`，帧内回调挂在 `anim_apply_walk` 之后、损伤收集之前）；声明进 `kernel_v25/include/gui/gui.h`。
- 语义：回调签名 `(usr, frame_no, dt_ms)`；每提交一帧调一次；`dt_ms = elapsed ticks × 10ms`；掉帧计数按 3 tick 帧间隔基线估算，错过的帧不补调；会话复位随 `gui_reset_common` 清空。
- 演示页：`sample://anim`（`browser.c` `br_build_anim_demo`）挂回调驱动——一个方块做 translate（三角波 0..80px 往返）+ scale（宽 48..79 / 高 40..71 脉冲），另一个文本块逐帧刷新 `frame NNNN` 计数器。
- 探针：shell `gui brcase animshot`（留屏截图）/ `gui brcase anim`（串口短探针）；串口行 `BR:anim frames=… drops=… box=x,y,w,h counter=frame NNNN`。
- 实测证据（2026-12-11，QEMU 闸门 `browser-anim`，最新构建）：
  - `BR:anim frames=400 drops=1 box=164,130,64,56 counter=frame 0400`；
  - 两帧截图 `artifacts/browser-gap-1211/anim-frame1.png` / `anim-frame2.png`：计数器 `frame 0109` → `frame 0305`；方块边框像素 bbox 帧1 `x171 w67 h59`、帧2 `x161 w63 h55`，位置与尺寸随帧变化；
  - 探针脚本 `artifacts/browser-gap-1211/anim_probe.py`；串口日志 `artifacts/browser-gap-1211/serial-anim.log`。

**2. transform 子集：translate/scale 几何变换，命中同步跟随**
- 本轮以「几何变换后矩形」方式落地：位移/缩放直接写回块 `x/y/w/h`，绘制与命中共用同一几何——命中测试 `input.c:106-109 inside()` 不另设变换反算，天然跟随；旧矩形并入损伤区防残影（`browser.c` 回调内 `gui_mark_dirty_union`）。
- 配套修复：`compose.c` `mark_subtree_paint()` 同步置 `snap=1`，帧后标脏的块才会进本帧损伤收集（此前帧回调写回的几何/文本不被重合成）。

### NOT DONE 及原因
- **声明式 transform 矩阵 / rotate / transform-origin**：NOT DONE。渲染期独立矩阵要改绘制框计算、命中反算、损伤包围盒三处，rotate 还涉及位图/文本旋转光栅化，像素门禁回归面大；本轮先用「几何位移动画」闭环验证命中跟随，矩阵化留下一批。
- **合成层 / 透明度组（§2）**：NOT DONE。架构级离屏 backing 改造，体量与风险都超出本轮闭环范围。
- **动画 delay / 多关键帧 / 迭代（§3）**：NOT DONE。anim.c 槽结构改造，随第二批动画项一起做。
- **canvas 2D 上下文（§6）**：NOT DONE。路径/填充/文本子集约 300–450 行，本轮优先保证 rAF 闭环取证。
- **flex 补全 / 行内格式化上下文（§1）**：NOT DONE。布局分配器改动面大，排到排版专项。
