# CatOS GUI 审美评审报告 · 第 2 轮（独立评审员）

- 评审日期：2026-11-30（UTC+8）
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`，评审时 HEAD：`cc8cb76`
- 评审性质：**只读审美评审**。未改任何源码、未起 QEMU、未拍新帧；全部像素结论由本地 800×600 PNG 采样得出（PIL 10.4.0）。
- 评审口径：对照 Haiku、SerenityOS、KolibriOS、9front/rio（另参考 MenuetOS），不拿 macOS/Win11 当基准。每条判断指到具体帧、屏幕坐标区域、实测像素或对比度比值；源码定位到 `kernel_v25/src/gui/` 文件:行号。
- 门禁基线（改动风险对照用，本轮未触碰）：`tests/gui_stack_gate.py` `INK_WINDOW_MIN=200 / INK_TITLE_MIN=8 / INK_BODY_MIN=20 / INK_STATUS_MIN=8` 下限断言；本轮绿构建 `artifacts/gate/20261130-140059` 14/14 GREEN。**任何整改不得放宽这些下限。**
- 取证对象：成品 ISO `catos-v2.82.iso`（sha256 `171264e23059cc9a3e03da42368ff71bc4abca4f71704ed4ee628d933b28afae`，payload `f70025c7…`）。

---

## 1. 评审帧清单与取证有效性

| 帧 | 路径 | 屏上内容 | 采样结论 | 取证有效性 |
|---|---|---|---|---|
| 03-desktop | `final-shots-r2/03-desktop.png` | 示例窗 + 空桌面 + 任务栏 | 示例窗周长 **0 个边框像素**；Start 钮框外露 `.t` 残字（x48–70 钮面、x54–55 残字像素）；标题文字后仍有 panel 色块 | **陈旧帧**（见 P1-4）：mtime 13:57，早于 `b06e262`(13:58:14) / `340c39f`(14:18)，不代表当前二进制 |
| 06-term | `final-shots-r2/06-term.png` | 与 03 同构（示例窗，非真实终端） | 同 03：无外框、Start 残字；**未拍到 term.c 修复后的 × 按钮路径** | **陈旧帧 + 场景不符**（见 P1-4） |
| 10-menu | `final-shots-r2/10-menu.png` | 开始菜单弹出，8 项 | 每行独立 1px 边框盒；无 hover/选中填充；菜单边框像素 3539 | 有效 |
| 11-notepad | `final-shots-r2/11-notepad.png` | 记事本窗 + 活动任务钮 | 窗缘 1px 描边（x145,y64 = border）；标题条 bar 底贯通；Close 为 56px 文字块；活动任务钮反色 | 有效 |
| 12-files | `final-shots-r2/12-files.png` | 文件管理器（活动） | 标题条 accent 蓝填充（x16–327）；Close panel 深色块切断蓝条；窗缘有描边 | 有效 |
| 13-images | `final-shots-r2/13-images.png` | 图片查看器 | 标题条 bar 底；**无 Close 控件**；body 占屏大半；状态行 `unsupported format` | 有效 |
| 14-browser | `final-shots-r2/14-browser.png` | 浏览器 + 工具条 + 任务钮 | **无标题条、无 Close**；工具条 4 个文字钮 + 地址栏；状态行底部 | 有效 |
| 15-settings | `final-shots-r2/15-settings.png` | 设置面板 | 标题条 panel 底；Close 文字块；左栏 `Appearance` accent 字；两个复选框 | 有效 |
| 16-drag | `final-shots-r2/16-drag.png` | 拖拽中探针帧 | 仅见局部残片（左上标题/图标碎块、中部残块 + 指针），无完整窗口轮廓/幽灵 | 探针帧，生产拖拽 UX 不可评（见 P2-8） |
| 17-light | `final-shots-r2/17-light.png` | Light 主题记事本 | 结构与 dark 同构；fg 0x181820 / panel 0xDDDDE6；Close 文字钮 | 有效 |
| 18-hc | `final-shots-r2/18-hc.png` | 高对比主题记事本 | 黑底黄框白字；Close/Start/活动钮均黄框；结构同构 | 有效 |
| 19-desk2 | `final-shots-r2/19-desk2.png` | 控件集合页 | 卡片框 + `Button` b_button + 输入框，均 1px 描边 | 有效 |

整改前对照：`final-shots/03-desktop.png`（第 1 轮 e213985 态）。

## 2. 同类基准（本轮独立复核的可观察语汇）

| # | 系统 | 可观察的桌面语汇 |
|---|---|---|
| C1 | Haiku OS | 标签式标题条，标题/控件同条面；浅身 + 细边框；Deskbar 按钮有独立钮面；菜单为扁平列表 + hover 高亮 |
| C2 | SerenityOS | 灰标题条 + 右侧统一控件组；每窗 1px 深边框；菜单条/正文分层明确；任务钮成组 |
| C3 | KolibriOS（体量最接近） | 整条亮蓝标题条 + 左标题 + 右 × 方钮；浅身 + 斜面边框；Start 与任务钮均有钮面；菜单项单行分隔、hover 反色 |
| C4 | 9front / rio | 无标题条，靠 1px 框线界定窗口；刻意朴素，作为"边界必须可见"的下限参照 |
| C5 | MenuetOS（参考） | 扁平窗 + 标题条右侧小控件；位图字体；控件形态全窗统一 |

## 3. 逐维度评分

对比度按 WCAG 相对亮度公式对令牌实测（dark：fg `0xE8E8EC` / bg `0x1E1E26` / panel `0x2A2A34` / bar `0x3A3A48` / border `0x555A66` / accent `0x4C8DFF`；light：fg `0x181820` / bg `0xECECF1` / panel `0xDDDDE6` / bar `0xC8C8D6` / border `0x8A8F9E`；hc：fg 白 / bg 黑 / panel `0x101010` / bar `0x202020` / border 黄）。

| # | 维度 | CatOS 实测（证据） | 同类位置 | 判定 |
|---|---|---|---|---|
| D1 | 窗口 chrome 一致性与控件可识别性 | 6 类窗口 3 种形态：① term 已改 20×20 `b_button`+`x`（term.c:427-432，**本轮无帧佐证**）；② notepad/settings/filemgr 为 56px 边框文字块 `Close`（11 x585–644 panel 底 + 白字；12 x328–380 panel 块切断 accent 蓝条；15 x405–455 同构）；③ images 无关闭钮（13 标题条右端 x540 空）、browser 无标题条也无关闭钮（14 顶部仅工具条）。对照 C3 每窗统一 × 方钮、C2 统一右控件组 | 控件形态不统一、两窗缺钮，可识别性低于 C2/C3；仅达 C4"有框即可"的下限 | **低于同类** |
| D2 | 窗口边界 / 阴影 / 层叠分离 | 真实窗 1px 描边已在：11 左缘 x145 y64 = border `(85,90,102)`；12 顶缘 y8 = border；15/17/18 周长有框。无阴影：`elevation=0`（tokens.c:13），shadows 九宫未被抬档。相邻档距：dark panel/bg **1.17:1**、bar/panel **1.27:1**、border/panel **2.06:1**；light panel/bg **1.15:1**、bar/panel **1.23:1**、border/panel **2.39:1**。窗身与桌面的分离主要靠 1px 边框线，明度差本身很弱 | 已达 C4 的 1px 框线下限；弱于 C1/C2 的浅阴影 + 明确明度分层、C3 的 3D 斜面 | **同类偏下** |
| D3 | 任务栏信息层级与钮态 | 活动任务钮反色：11 x363–419 fg 底 + 深色字（裁切复核 `r2-11-taskbtn.png`），活动态一眼可辨；Start 钮 panel 底 + 1px 边（11/12/13/14/15/17/18/19 x8–71）；时钟右锚。非活动任务钮**本轮无帧佐证**；03/06 的 Start 破损属陈旧帧（P1-4） | 活动态清楚、钮面语汇与 C3 同向；非活动态层次未取证 | **同类水平** |
| D4 | 菜单 / popover 排版（内边距、项高、分隔、hover/选中） | 10-menu：8 行 × 24px，gap 2，pad 4；**每行自带 1px 边框盒**（chrome.c:1608/1621/1632 `border=1`），行顶/行底双线堆叠（横线 y4/27、30/53、56/79…），菜单边框像素 3539；行底 bar `(58,58,72)`，菜单根 bar/bg 对比 **1.48:1**；**无 hover 填充、无选中反色**：鼠标 hover 路径 paint.c:1076-1078 只覆盖 drag/resize 块；选中态仅键盘驱动（popover.c:231-240）。加速器首字母下划线在位 | C1/C2/C3 菜单均为扁平列表 + 单行分隔 + hover/选中高亮；当前"一摞边框卡片 + 无反馈"明显低于该语汇 | **低于同类** |
| D5 | 字体层级（标题 / 正文 / 状态行） | 8×16 位图、无抗锯齿；标题、正文、状态行同一字号档：11 标题 `Notepad` 与状态行 `/notes.txt 行1/1 C1 saved` 同高；tokens.c:17 定义 `font_title=24` 但 `b_text` 路径未按角色取大字号；菜单加速器下划线在位；混排 CJK/ASCII 可读 | C3 同位图档、一致性可比；C1/C2 矢量字形更平滑；标题层级弱于全部基准 | **同类偏下** |
| D6 | 色彩系统与三套主题一致性 | dark/light/hc 同一套令牌结构（tokens.c:9-41），17-light、18-hc 与 dark 布局/边框/钮态同构，无脏色偏色。可读性：dark fg/panel **11.62:1**、fg/bar **9.15:1**；light fg/panel **13.07:1**、fg/bar **10.66:1**；hc fg/body **19.03:1**、border/body **17.72:1**，均达 AA 以上。问题在相邻灰阶档距浅（见 D2），不在色相 | 三主题同源同语汇，一致性达同类；档距深度偏浅 | **同类水平** |
| D7 | 留白与对齐 | 窗内 pad 4、gap 8；菜单 pad 4；任务栏侧 pad 8（chrome.c:1398）；19 卡片内按钮/输入框左对齐同列；帧内居中文本居中正确 | 同类 | **同类水平** |

可读性底线复核：dark fg/bg **13.54:1**、light fg/bg **14.98:1**，正文与标签均达 AA；**本轮无 P0 级可读性事故**。

## 4. 问题分级清单

### P0（明显业余 / 影响可读性）
无。

### P1（不一致影响观感，本轮必修）

#### P1-1　Close 控件语汇未统一：三窗仍是 56px 文字块，两窗缺关闭钮
- **证据**：
  - 11-notepad 右上 x585–644：panel `(42,42,52)` 矩形 + 白字 `Close`，无 × 字形、无独立图标位（裁切 `r2-11-close.png`）。
  - 12-files 右上 x328–380：panel 深色块压在 accent 蓝条上，切断标题条贯通（裁切 `r2-12-close.png`）。
  - 15-settings 右上同构文字块。
  - 13-images 标题条右端无任何控件；14-browser 无标题条、无关闭钮。
- **定位**：
  - `notepad.c:284-287`：`close = np_panel(...,56,...)` + `b_row` + `b_text("Close")`；
  - `settings.c:181-184`：同构 56px 文字块；
  - `filemgr.c:400-404`：同构 56px 文字块；
  - `images.c:315-317`：标题条仅 `b_text("Images")`，无 close 块；
  - `browser.c:937-951`：工具条行内无 close；
  - 对照已修路径 `term.c:427-432`：20×20 `b_button` + `border_w=1` + `x` 字形。
- **改什么**：notepad/settings/filemgr 的 close 统一改成 term.c 同款 20×20 `b_button` + × 字形；images/browser 标题条（browser 可在工具条右端）补同款关闭钮。
- **为什么**：56px 英文文字块读起来像第二段标签而非按钮（第 1 轮 P1-3 同一判断，当时只修了 term 一路）；两窗无关闭入口，控件完整性低于 C2/C3。
- **风险**：中。钮几何收窄/新增命中区，需复核 taskbar 登记、registry 与点击命中探针；钮面 + 边框像素只增不减，对 ink 下限是有利方向；**改后必须全量复跑 `gate_all.sh`，不得放宽 INK_* 下限断言**。

#### P1-2　菜单每行独立描边成"卡片堆"，且无 hover / 选中反馈
- **证据**：10-menu 每行顶/底各一条 border 横线（y4/27、30/53、56/79、82/105、108/131、134/157、160…），行与行之间双线堆叠；全部行 bar 底同色，无任何高亮行；鼠标悬停无变化。
- **定位**：
  - `chrome.c:1608`、`chrome.c:1621`、`chrome.c:1632`：菜单项 `spec_panel(...,1)` 第三参 `border=1`；
  - `paint.c:1076-1078`：hover 描边只对 `resize_dir || DRAG_FULL` 块生效，菜单行不命中；
  - `popover.c:231-240`：选中反色仅键盘 `pop_sel` 驱动，鼠标路径未接。
- **改什么**：菜单项 `border_w` 改 0，行间分隔改用单行 `BLK_DIVIDER` 或纯 gap；行 hover / 选中复用 `BLK_BUTTON` focused 反色（paint.c:1027）或 accent 淡底，鼠标进入行即置 `focused`。
- **为什么**：扁平列表 + 单行分隔 + hover 高亮是 C1/C2/C3 共同语汇；当前双边框卡片堆在 800×600 下位图界面里显得冗余，且不可发现可点。
- **风险**：中。菜单行高/DMG 面积基线变化；需复跑菜单探针（`menu_row_n`、dismiss 计数、键盘选择、斜向 bridge）；ink 下限有利方向。

#### P1-3　活动窗标题条高亮仅 Files 一路实现，其余窗无聚焦态区分
- **证据**：12-files 标题条 accent 蓝（x16–327 = `(76,141,255)`）；11-notepad 标题条静态 bar `(58,58,72)`；15-settings 静态 panel `(42,42,52)`；13-images 静态 bar；14-browser 无标题条。多窗叠放时无法从标题条判断焦点。
- **定位**：
  - `filemgr.c:258-266`：`fm_title_render` 自绘，活动 accent / 非活动 bar；
  - `notepad.c:276-281`、`settings.c:174-179`、`images.c:315-316`、`browser.c:937`：标题条静态角色色，无聚焦 render。
- **改什么**：把"活动 accent / 非活动 bar"抽成通用标题条 render（或由 root 聚焦态驱动标题角色色），notepad/settings/images/browser 复用；filemgr 现有自绘并入同一通路。
- **为什么**：焦点可见性是窗口 chrome 的基本职责；当前只有文件管理器遵循，同屏其他窗无法区分前后景。
- **风险**：中。title ink 有利方向；需复跑窗口聚焦切换、registry `REG:live` 与标题条探针。

#### P1-4　03-desktop / 06-term 为陈旧取证帧，两处修复在真实帧上尚未被复核
- **证据**：
  - 两帧 mtime 13:57–13:58，早于 `b06e262`(13:58:14) 与 `340c39f`(14:18)；其余 10 帧 mtime 14:15–14:21。
  - 03 示例窗周长边框像素 = 0（顶/底/左/右各扫 206–328 点，border `(85,90,102)` 命中 0）；当前源码 `chrome.c:796` 已置 `sample_spec.border_w=1`。
  - 03/06 Start 钮：钮面 x48–70、框外 x0–47 压 bar，x54–55 残留字形 `.t`；当前源码 `chrome.c:1413` 已改单文本 `b_button`，其余 10 帧 Start 均干净（x8–71 完整钮面）。
  - 06-term 屏上仍是示例窗，**term.c:427-432 的 × 按钮路径在本轮无帧佐证**。
- **定位**：取证问题，非源码缺陷；附带残留一处源码路径——`chrome.c:806-808` demo 标题叶子 `title_txt = spec_panel(...)` 仍自带 ROLE_PANEL 底（paint.c:994 条件成立即铺 panel），对照 `term.c:424` `ttxt.role_bg = ROLE_NONE`。
- **改什么**：用成品 ISO `171264e2` 单流重拍 03-desktop、06-term 替换入库；06 需拍到真实终端窗以验证 × 按钮；顺带把 `chrome.c:806` `title_txt` 置 `ROLE_NONE`（或去掉自声明底），消除示例窗标题后的 panel 色块。
- **风险**：低-中。重拍为取证动作；`title_txt` 去底色属文本绘制路径，随全量门禁复跑核对；不得放宽 ink 下限。

### P2（打磨项，可延后）

#### P2-5　灰阶相邻档距偏浅，深色/浅色分区发"糊"
- **数据**：dark panel/bg 1.17:1、bar/panel 1.27:1、border/bar 1.62:1；light panel/bg 1.15:1、bar/panel 1.23:1、border/bar 1.95:1。色相统一克制，问题是明度档距。
- **定位**：`tokens.c:10-11`（dark panel/bar/border）、`tokens.c:21-22`（light 同档）；HC 不受影响。
- **改什么**：可选 panel 提亮或 border 提亮，dark/light 联动复核。
- **风险**：高——令牌色一变全部帧 ink 与 DMG 面积基线漂移；建议单独一轮，不与本轮 chrome 改动混批。

#### P2-6　标题 / 正文 / 状态行同字号，字层级弱
- **证据**：11 标题与状态行同 8px 档；`tokens.c:17` `font_title=24` 未被 `b_text` 消费。
- **定位**：`paint.c:995` `txt_draw_block` 字号通路；`font8.c` 伪粗档已有。
- **改什么**：标题叶子先走伪粗 `font_bold`；字号提升涉及字形槽与截断探针，本轮不动。
- **风险**：低-中；字形宽度变化需复跑布局/截断探针。

#### P2-7　浏览器工具条按钮未走 BLK_BUTTON 语汇
- **证据**：14 Back/Fwd/Refresh/Stop 为边框文字盒，无按压反色；与 19-desk2 的 `b_button`（paint.c:1025-1038 聚焦反色）形态不一致。
- **定位**：`browser.c:947-951`：`b_row` + `b_text`。
- **改什么**：改 `b_button`，复用 focused 反色。
- **风险**：低-中；工具条 DMG 基线复跑。

#### P2-8　取证缺口：多任务钮并排、按钮 hover/按压态、生产态拖拽中帧未入库
- **证据**：12 帧内任务栏至多 Start + 1 个活动钮；按钮仅 19 idle 一帧；16-drag 为残影探针帧，只见局部残片，无完整窗口幽灵/轮廓；菜单 hover 态无帧。
- **改什么**：补拍双任务钮并排、按钮 hover/pressed 分态、一次真实 `DRAG_TITLE` 拖拽中帧；与 P1-4 重拍批次合并单流执行。
- **风险**：低；纯取证。

## 5. 整改清单（按性价比排序，共 8 条；★为本轮必修 P1）

| 序 | 级别 | 条目 | 修点（文件:行号） | 视觉收益 | 风险 / 门禁影响 |
|---|---|---|---|---|---|
| 1 | ★ P1 | Close 统一为方形 × 按钮；images/browser 补关闭钮 | notepad.c:284-287；settings.c:181-184；filemgr.c:400-404；images.c:315-317；browser.c:937-951；对照 term.c:427-432 | 高（控件可识别性，对齐 C2/C3） | 中：命中区/几何变化，复核 taskbar/registry 探针；ink 有利方向；全量复跑 gate_all |
| 2 | ★ P1 | 菜单去行框、补 hover/选中反馈 | chrome.c:1608/1621/1632；paint.c:1076-1078；popover.c:231-240 | 高（菜单语汇对齐同类，可发现性） | 中：菜单 DMG/行高基线；复跑菜单/dismiss/键盘选择探针 |
| 3 | ★ P1 | 标题条聚焦态统一（活动 accent / 非活动 bar） | filemgr.c:258-266 抽通用 render；notepad.c:276-281；settings.c:174-179；images.c:315-316；browser.c:937 | 中高（焦点可见性） | 中：title ink 有利方向；复跑聚焦切换/registry 探针 |
| 4 | ★ P1 | 重拍 03/06 陈旧帧；顺带修 demo 标题叶子 panel 底残留 | 取证重拍；chrome.c:806-808 `title_txt` 置 ROLE_NONE（对照 term.c:424） | 中（补齐证据链，消除残留色块） | 低-中：文本绘制路径随全量复跑；单 qemu 流 |
| 5 | P2 | 浏览器工具条按钮改 b_button 语汇 | browser.c:947-951 | 中（按钮态一致） | 低-中：工具条 DMG 复跑 |
| 6 | P2 | 标题文本走伪粗档，补字层级 | paint.c:995；font8.c 伪粗档；各标题叶子 spec | 中（标题层级） | 低-中：字形宽度对截断探针影响待复跑 |
| 7 | P2 | 拉大巴士灰阶档距（单独一轮） | tokens.c:10-11、21-22；light/hc 联动 | 中（分区清晰度） | 高：令牌级全帧基线漂移，不与本轮混批 |
| 8 | P2 | 补取证帧：双任务钮、按钮 hover/按压、生产拖拽中 | 取证批次，随序 4 合并 | 低（评审覆盖度） | 低：纯取证 |

## 6. 本轮接受但暂不修的瑕疵（若 PASS 才适用；本结论为 REVISE，列为已知边界）

- 无阴影 / `elevation=0`（tokens.c:13）：复古扁平语汇下可接受，C4 同样无阴影；待 P2-7 档距调整后再评估是否抬档。
- 位图字体无抗锯齿：体量与字体槽约束下与 KolibriOS 同类；矢量字形属范围外。
- 窗口缺最小化 / 最大化 / 缩放手柄：产品功能未实现，非纯审美缺陷，另立任务。
- 空桌面仅居中 `Empty` 文字：第 1 轮 P2-7，本轮帧上仍在（03/15 中部），低优先。

## 7. 结论

对照 Haiku / SerenityOS / KolibriOS / 9front（参考 MenuetOS）：三套主题同源一致、正文可读性全部达 AA、活动任务钮反色与 1px 窗缘已达标；但 **Close 控件语汇三窗分裂且两窗缺钮（D1）、菜单行框堆叠且无 hover 反馈（D4）、标题聚焦态仅一路实现（D1/D3）** 三项低于同类，且均定位到局部绘制路径，不改架构；另附两帧陈旧取证需重拍。无 P0 阻断项。

**VERDICT = REVISE**

（依据：序 1–4 为 P1，可在不放宽 INK_WINDOW_MIN / INK_TITLE_MIN / INK_BODY_MIN / INK_STATUS_MIN 下限断言的前提下微批次完成；完成后必须带构建全量 14 门复跑 `gate_all.sh` 全绿，再重拍 03/06 及 P2-8 缺口帧复核。）
