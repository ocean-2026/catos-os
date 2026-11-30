# CatOS GUI 审美评审报告 · 第 1 轮

- 评审日期：2026-11-30（UTC+8）
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`，评审时 HEAD：`e213985`
- 评审性质：**只读审美评审**，未改任何源码、未起 QEMU、未拍新帧；像素结论均由本地 800×600 PNG 采样得出。
- 评审口径：对照小型自研/复古系统 GUI（Haiku、SerenityOS、KolibriOS、9front/rio），不拿 macOS/Win11 当基准。每条判断指到具体像素区域或具体常量/源码行。
- 门禁基线（改动风险对照用，本次未触碰）：`tests/gui_stack_gate.py:735-737` `INK_WINDOW_MIN=200 / INK_TITLE_MIN=8 / INK_BODY_MIN=20`（下限断言）；本轮绿构建 `artifacts/gate/20261130-130753` 14/14；window ink 实测 10015；DMG 按帧面积基线以该轮日志为准。

---

## 1. 评审帧清单（本地路径 + 实测）

| 帧 | 路径 | 屏上内容 | 采样结论 |
|---|---|---|---|
| 桌面/demo 窗 | `artifacts/final-shots/03-desktop.png` | demo 窗 bbox x64–383, y64–263；任务栏 y568–599；空态 "Empty" ≈ (395,310) | 窗身 panel(42,42,52)，桌面 bg(30,30,38)，任务栏 bar(58,58,72)；窗缘无 border 色行 |
| 终端（对照 06） | `artifacts/final-shots/06-term.png` | 与 03 同构，时钟 05:00:52 | 同 03，无第二任务钮 |
| Home（07） | `artifacts/final-shots/07-home.png` | 与 03 同构 | 同上 |
| 任务栏（04） | `artifacts/final-shots/04-taskbar.png` | Start 左、时钟右，无任务钮 | Start 为纯文字压 bar |
| demo 帧（09） | `artifacts/final-shots/09-demo.png` | 同 03 | 同上 |
| 修复后终端 | `artifacts/gui-p3c/window-ink.png` | 聚焦终端，ink=10015 | 标题条三段：bar 标签块 / accent 中段 / panel Close 钮；活动任务钮反色为 fg 底 |
| 修复前对照 | `artifacts/gui-p3b/product-term.png` | ink=0，窗身融于桌面 | 历史缺陷对照，非当前态 |
| 残影对照 | `artifacts/gui-p3a/region-pre.png` / `region-after.png` | 双终端并排 / 关窗后 | 非聚焦标题条全 bar；聚焦条同 window-ink 三段 |

未在帧中出现、本轮无法评审的界面：开始菜单弹出态、文件管理器、记事本、设置面板、浏览器、图片查看器、hover/按压态、Light/HC 主题帧（见 §6 取证缺口）。

## 2. 同类对照基准

| # | 系统 | 截图来源 | 可观察的桌面语汇 |
|---|---|---|---|
| C1 | Haiku OS（BeOS 后继） | https://aka.doubaocdn.com/l/E6BUWW86BP ；https://aka.doubaocdn.com/l/WAe7oq627t （页：makeuseof.com/haiku-beos-inspired-os-explained/） | 标签式标题条，标题/控件在同一条面；窗口白/浅身 + 明确细边框；Deskbar 按钮有独立钮面 |
| C2 | SerenityOS（Win9x/NT 复古自研） | https://aka.doubaocdn.com/l/8AWNVVlevU ；https://aka.doubaocdn.com/l/StqvErfc1O | 灰色标题条 + 右侧控件组，1px 深边框圈住每窗；菜单条与正文分层明确；任务栏按钮成组 |
| C3 | KolibriOS（i386 单软盘级自研，与 CatOS 体量最接近） | https://aka.doubaocdn.com/l/1kPWjeiqxc （800×600）；https://aka.doubaocdn.com/l/0KovinmmTt | 整条亮蓝标题条 + 左侧标题 + 右侧 × 方钮；浅身 + 3D 斜面边框；底部任务栏 Start 钮与任务钮均有钮面 |
| C4 | 9front / rio（极简文本窗口） | https://aka.doubaocdn.com/l/JQEruNf3pt ；https://aka.doubaocdn.com/l/FeyEcOgnNq | 无标题条，靠青色 1px 框线界定窗口；刻意朴素，作为"边界必须可见"的下限参照 |

## 3. 逐维度评分

对比度为按 WCAG 相对亮度公式对 `tokens.c:10-11` 深色令牌实测计算（fg=0xE8E8EC, bg=0x1E1E26, panel=0x2A2A34, bar=0x3A3A48, border=0x555A66, accent=0x4C8DFF）。

| 维度 | CatOS 实测 | 同类水平对照 | 判定 |
|---|---|---|---|
| 窗口 chrome：标题条对比/高度/按钮可识别性 | 条高 24px（term.c:40 `T_TITLE_H=24`）；聚焦条 accent 填充被文本叶子割成三段（见 P1-1）；Close 是 56px 文字块，无描边/图标/按压态（P1-3） | C3 整条蓝条 + × 方钮；C1 标签页 + 左控件；C2 灰条 + 右控件组；控件形态普遍可一眼识别 | **低于同类** |
| 层叠与阴影/边界分离 | 无阴影：`elevation=0`（tokens.c:13），shadows.c 九宫路径未被抬档；根容器分支不画 border（paint.c:1042-1048）；panel/bg 对比 **1.17:1**，border/panel **2.06:1** | C1/C2/C3 每窗都有 1px 边框或斜面；C1/C2 有浅阴影；C4 至少有 1px 青框 | **低于同类** |
| 任务栏密度与信息层级 | 栏高 32px（chrome.c:116）；Start 纯文字无钮面（P1-4）；非活动任务钮 panel/bar 对比 **1.27:1**；活动钮反色为 fg 底深色字（paint.c:1024），活动态可辨 | C3/C1 任务钮有独立钮面 + 描边，按压/活动态清楚；CatOS 活动态清楚、非活动态偏弱 | **同类水平偏下** |
| 字体与栅格一致性 | 8×16 位图（8×8 模纵向行复制，font8.c:20-30），无抗锯齿；窗内 pad=4、body gap=8、任务栏侧 pad=8，栅格一致；标题与正文同 8px 档，层级弱（P2-6） | C3 同位图档，一致性可比；C1/C2 矢量字形更平滑 | **同类水平** |
| 色彩系统：灰阶层次/通透度 | 四档灰阶相邻对比：panel/bg 1.17、bar/panel 1.27、bar/bg 1.48；accent 蓝 0x4C8DFF 仅作聚焦填充；无脏色/偏色，但相邻档差太浅，分区发"糊"（P2-5） | C2/C3 面板与桌面明度差更明确；CatOS 配色本身克制统一，问题在档距不在色相 | **同类水平（偏浅）** |
| 留白与对齐 | 标题文字左 pad 4；body 四周 pad 4、gap 8；任务栏 SPACE_BETWEEN 两端锚定（chrome.c:1403）；帧内居中文本居中正确 | 同类 | **同类水平** |

可读性底线复核：fg/panel **11.62:1**、fg/bar **9.15:1**、fg/bg **13.54:1**，正文与标签均达 AA；当前**没有** P0 级可读性事故。

## 4. 问题分级清单

### P0（明显业余 / 影响可读性）
无。

### P1（不一致但可忍，建议本轮修）

#### P1-1　标题条被文本叶子割成双色/三段，条面填充不贯通
- **证据**：
  - `window-ink.png` 标题条 y=16 逐段采样：x8–91 = bar `(58,58,72)`（压 "Terminal 1"），x92–331 = accent `(76,141,255)`，x332–383 = panel `(42,42,52)`（Close）。聚焦条本应整条 accent，结果标签区是灰块、中段才是蓝。
  - `03-desktop.png` 标题条 x68–160 = panel `(42,42,52)` 压 "CatOS Sample"，条面其余 = bar `(58,58,72)`；同一条上两种灰。
  - `region-pre.png` 非聚焦 T1 整条 bar，聚焦 T2 重复 window-ink 的三段结构。
- **成因假设**：`BLK_TEXT` 叶子在 `if (bg) body_fill(b, bg)` 时给自己铺不透明底（paint.c:990-993）；`resolve_color` 在自身角色缺省时沿父链回落到父 `role_bg`（paint.c:255-258, 265），于是标题文本叶子拿到 panel/bar 底色，盖住父条自己的填充。终端标题叶子虽置 `role_bg=ROLE_NONE`（term.c:424），bg 仍沿父链取到 bar；demo 标题叶子连 `ROLE_NONE` 都未置（chrome.c:805-807），直接取 panel。
- **修点**：
  - `kernel_v25/src/gui/paint.c:990-993`：为文本叶子增加"透明底"语义——`st.bg==INHERIT_COLOR && role_bg==ROLE_NONE` 时跳过 `body_fill`，只画字形。
  - 复核同类标题叶子：`term.c:423-425`、`chrome.c:805-807`、`settings.c:176`、`notepad.c:278`、`images.c:316`、`filemgr.c:389`，统一置透明底。
- **修复风险**：文本叶子去底色影响所有压在 panel/bar 上的文字块；门禁 title/body ink 是**下限**断言（`gui_stack_gate.py:735-737`），去掉的是面板底像素、不是字形像素，预计下限仍满足；但每帧 DMG 面积基线会变，必须全量复跑 `sh tools/gate_all.sh` 对照 `20261130-130753`。**不得为绿放宽断言。**

#### P1-2　顶层窗口无外框、无阴影，窗身与桌面仅靠 1.17:1 明度差分离
- **证据**：`03-desktop.png` 窗 bbox x64–383 / y64–263；左缘扫描 x63=bg `(30,30,38)`、x64=panel `(42,42,52)`，中间无 border 色行；窗内 border 色 `(85,90,102)` 共 200 像素，全部落在 y=116 的分隔线上（`BLK_DIVIDER`，paint.c:1019-1021），窗口周长上 0 个边框像素。`product-term.png`（ink=0）即这条边界缺失的历史态。
- **成因假设**：`BLK_COLUMN/ROW/STACK/FREE/ROOT` 绘制分支只 `body_fill`，不调 `body_border`（paint.c:1042-1048），spec 里的 `border_w=1` 被忽略；同时 `elevation=0`（tokens.c:13），shadows.c 的九宫阴影（shadows.c:21-23）没有任何块抬档触发。
- **修点**：推荐 (a) 顶层窗根块在容器分支补 1px `tok->border` 描边（paint.c:1042-1048 一带，复用 `body_border`/`gui_draw_border`）；备选 (b) 给顶层窗块 `elevation=1` 走 `sh_paint`（paint.c:982）。(a) 成本低、不引入覆盖率混合。
- **修复风险**：新增描边进入 `WIN_RECT`，win_ink 上升（对下限断言是有利方向）；但 DMG 矩形面积每帧变化，需全量门禁复跑；cap2 混合路径要回归 `region-after` 残影探针（P3a）。

#### P1-3　Close 按钮无可识别控件形态：56px 文字块，无描边、无图标、无按压态
- **证据**：`window-ink.png` x332–383, y8–27 = panel `(42,42,52)` 矩形 + "Close" fg 文字；块内无 border 色像素，无 hover/反色；宽 56px（term.c:426）。对照 C3 的 × 方钮、C2 右侧控件组，当前块读起来像第二段标签而不是按钮。
- **成因假设**：close 由 `b_row` 建成 `BLK_ROW`（desc.c:141；term.c:426-430），ROW 分支不画 border；按钮语汇（`BLK_BUTTON` 的描边 + focused 反色，paint.c:1022-1035）未被使用；以英文文字 "Close" 代替关闭字形。
- **修点**：`term.c:426-430`：close 改 `b_button`（BLK_BUTTON），几何缩到约 20×20 方形；标签换 × 字形（font8 已有标点集，或两条线段画叉）；hover/按压复用现有 `focused` 反色（paint.c:1024）。
- **修复风险**：按钮几何收窄不超出 WIN_RECT；product-term / window 探针裁的是整窗与 body，需复拍确认 body 区域不受影响；全量门禁复跑。

#### P1-4　任务栏 Start 无钮面；非活动任务钮与栏底层次偏弱
- **证据**：`03-desktop.png` 任务栏 y568–599，"Start" x4 直接压 bar `(58,58,72)`，无面板底、无描边；非活动任务钮 panel/bar 对比 **1.27:1**（`window-ink.png` 仅见活动钮反色态）。
- **成因假设**：start 用 `b_row` 且 `border=0`（chrome.c:1405-1413）；任务钮虽走 `b_button` + ROLE_PANEL（chrome.c:1271-1272），但 panel 与 bar 相邻档差太小（见 P2-5）。
- **修点**：Start 改 `b_button`，给 panel 底 + 1px border，与任务钮同一套语汇（chrome.c:1405-1413）；非活动钮层次若仍弱，再考虑令牌中间档（排到 P2-5 同轮）。
- **修复风险**：任务栏区域 DMG 基线变化；`TB:br` / `TB:entry` 探针复核活动/非活动判定不受钮面颜色影响。

### P2（打磨项）

#### P2-5　灰阶相邻档差偏浅，深色分区发"糊"
- **数据**：panel/bg 1.17:1、bar/panel 1.27:1、border/panel 2.06:1（tokens.c:10-11 实测）。色相本身统一克制，问题是明度档距。
- **修点**：可选 panel 提亮至 ≈0x32323E，或 border 提亮至 ≈0x6A7080；属令牌级调整，Light/HC 两套需联动复核。
- **修复风险**：高——令牌色一变全部帧 ink 与面积基线漂移；建议排在 P1 之后单独一轮，不与本轮 chrome 改动混批。

#### P2-6　位图字体无抗锯齿；标题与正文同字号，字层级弱
- **证据**：`03-desktop.png` 放大后斜笔画阶梯明显；`tokens.c:17` 定义了 `font_title=24` 等档位，但 `b_text` 路径未按角色取大字号；font8.c:20-30 为 8×8 模行复制成 8×16。
- **修点**：标题叶子先走伪粗档（`f8_ascii_bold`，font8.c:32 起已有）；字号提升涉及 cap2 字形槽，本轮不建议动。
- **修复风险**：字形宽度变化会影响文本截断与布局探针；低优先。

#### P2-7　空桌面仅有居中 "Empty" 文字，无图标/操作引导；指针与文字静帧重叠难辨
- **证据**：`03-desktop.png` ≈(395,310)；`chrome.c:1130-1141` 空态为纯文字块，无图标槽。
- **修点**：空态配一个 16×16 终端/桌面图标（icons.c 已有 mono 通路）+ 一行副提示；或将提示下移避开指针常落点。
- **修复风险**：低；不与桌面图标枚举探针（`DESK_MAX_ITEMS`）冲突。

#### P2-8　窗口缺最小化/最大化/缩放手柄，标题条无可拖视觉提示
- **证据**：demo 窗 `drag_mode=DRAG_TITLE`（chrome.c:795），但条面无抓手纹理；C1/C2/C3 标题条均有可见控件组。
- **注**：控件组属产品功能未实现，不是纯审美缺陷；记录为后续迭代项，本轮不要求修。

## 5. 整改清单（按性价比排序，共 8 条；一轮微批次可消化前 4 条）

| 序 | 条目 | 修点（文件:行号） | 视觉收益 | 风险 |
|---|---|---|---|---|
| 1 | P1-1 标题文本叶子透明底，条面填充贯通 | paint.c:990-993；term.c:423-425；chrome.c:805-807；settings.c:176；notepad.c:278；images.c:316；filemgr.c:389 | 高（三类窗口标题条一次理顺，三段拼接消失） | 中：文本绘制路径；需全量门禁复跑，核对 ink 下限与 DMG 面积 |
| 2 | P1-2 顶层窗补 1px border 描边 | paint.c:1042-1048（容器分支补 body_border）；tokens.c:11 border 色 | 高（窗口边界一眼可辨，对齐 C2/C3 下限） | 中：DMG 面积基线复跑；回归 P3a 残影探针 |
| 3 | P1-3 Close 改方形按钮 + × 字形 | term.c:426-430；desc.c:187 `b_button`；paint.c:1022-1035 | 中高（控件可识别性） | 低-中：钮几何收窄，复拍 product-term/window 探针 |
| 4 | P1-4 Start 改按钮语汇（panel 底 + 描边） | chrome.c:1405-1413 | 中（任务栏首尾平衡） | 低：任务栏 DMG 基线 + TB 探针复核 |
| 5 | P2-6 标题文本走伪粗档 | font8.c:32+；各标题叶子 spec 字号/粗体位 | 中（标题层级） | 低：字形宽度对布局探针影响待复跑 |
| 6 | P2-7 空态补图标 + 副提示 | chrome.c:1130-1141；icons.c:59 | 低 | 低 |
| 7 | P2-5 拉大巴士灰阶档距 | tokens.c:10-11（panel/border）；Light/HC 联动 | 中 | 高：令牌级全帧基线漂移，单独一轮 |
| 8 | P2-8 补最小化/最大化/缩放手柄 | 产品范围项，另立任务 | — | 范围外，本轮不评改 |

## 6. 取证缺口（请主代理统一拍帧后再复核）

当前样本以终端 + demo 窗为主，以下界面未在任何已入库帧中出现，本轮不给结论：
1. 开始菜单弹出态（popover 层、菜单项 hover/选中）；
2. 文件管理器、记事本、设置面板、浏览器、图片查看器窗口各至少一帧；
3. 两个以上任务钮并排的任务栏帧；
4. 按钮 hover 态、窗口拖拽中帧、聚焦切换前后对照；
5. `theme light` 与高对比主题帧；
6. 指针热点/形状单独特写（静帧中指针与 "Empty" 文字重叠，形状无法判读）。

## 7. 结论

对照 Haiku / SerenityOS / KolibriOS / 9front 四个同类：CatOS 的配色克制统一、栅格与对齐达同类水平、正文可读性达标；但窗口边界分离、标题条贯通性、关闭按钮可识别性三项**低于同类**，且均定位到局部绘制路径，不修架构。无 P0 阻断项。

**VERDICT = REVISE**

（依据：P1-1/P1-2/P1-3/P1-4 四条均可在不放宽门禁断言、不大范围重排的前提下一轮微批次完成；完成后需带构建全量复跑 `gate_all.sh`，并补拍 §6 缺口帧做第 2 轮复核。）
