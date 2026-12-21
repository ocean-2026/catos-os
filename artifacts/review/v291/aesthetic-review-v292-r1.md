# CatOS v2.92 审美复审报告 · 第 1 轮（只读审阅）

- 评审日期：2026-12-21（UTC+8，夜）
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`，评审基线 HEAD `293d9df9`
- 评审性质：**只读审美复审**。未修改任何 `kernel_v25/src/**` 源码，未 `git add/commit/push`，未跑全量门禁，未起 QEMU（评审开始时 `tools/qemu_lease.sh status` 显示租约由 `e-r2` 持有，剩余约 440s，按 brief 协议排队不等待）。
- 证据口径：本轮结论均来自现有实机 PNG（`artifacts/skin-292-r2/`、`skin-292-r3/`、`skin-292-click/`、`review/v291/shots/`）+ Python/PIL 像素采样与 `tokens.c / settings.c / chrome.c / titlebar.c / font8.c / icons.c` 源码核对；裁剪证据存 `artifacts/review/v291/audit-crops/`。
- 不引用旧轮结论：`artifacts/review/aesthetic-review-1..4.md` 为 v2.82（2026-11-30）评审，本轮仅参考其评审维度，不作为本轮判定依据。
- 已知未闭合 P0 #243（偶发花屏/崩溃）不在本轮审美复审范围，按 overnight-brief 记录为「已知未闭合」。

---

## 1. 结论先行

**VERDICT：PASS-WITH-MINOR**

一句话总评：三套主题分区清晰、配色各自成体系、点击切主题链路实测可用，整体达到「可交付的三档皮肤」水准；但上游主题的伪粗位图字在时钟/菜单标签/标题条上笔画残缺，小清新与经典主题的卡片描述文字对比度不足，非经典主题下「明暗模式/强调色」未置灰——均为可在下一轮修复的 P1/P2，**本轮无 P0 级阻塞性审美事故**。

本轮未在帧中看到的界面（classic 开始菜单/文件管理器/记事本/终端、hover/按压态、1024×768、浅色经典档、浏览器/图片/计算器/任务管理器窗口）列入 §6 补拍清单，不据此下结论。

---

## 2. 评审帧清单（本轮实际查看）

| 帧 | 路径 | 屏上内容 | 采样要点 |
|---|---|---|---|
| classic 桌面 | `artifacts/skin-292-r2/classic-desktop.png`（r3 同名帧一致） | 深色石板桌面 + 底部任务栏 | 桌面 bg `#1E1E26`，任务栏 `#3A3A48`/`#343441`，Start 药丸 + 猫头图标，右时钟白字 |
| classic 设置·个性化 | `artifacts/skin-292-r2/classic-settings-p.png` | 三主题预览卡 + 外观微调 | 侧栏 `#3A3A48`，纸面 `#2A2A34`，选中条 `#4C8DFF`，卡标题蓝 accent |
| fresh 桌面 | `artifacts/skin-292-r2/fresh-desktop.png` | 薄荷渐变 + 波点/云/星壁纸 | 顶部 `#DDF4EC`→底部 `#C4EAF4`，任务栏薄荷绿，Start 青渐变药丸 |
| fresh 开始菜单 | `artifacts/skin-292-r2/fresh-menu.png` | 圆角浮层 + 搜索 + 应用列表 + 重启/关机 | 菜单底 `#F3FBF8`，选中 `#BCE8DA`，条目首列 16×16 位图 |
| fresh 文件管理器 | `artifacts/skin-292-r2/fresh-files.png` | 空态文件窗 | 奶油纸面 `#FAFDFB`，侧栏 `#EAF7F2`，圆角窗 |
| fresh 记事本 | `artifacts/skin-292-r2/fresh-notepad.png` | 空记事本 | 纸面 `#FFFDF4`，状态栏文件名被左边界裁切 |
| fresh 设置·个性化 | `artifacts/skin-292-r2/fresh-settings-p.png` | 三主题预览卡 + 外观微调 | 侧栏 `#C8EADD`，纸面 `#FAFDFB`，选中 `#3DB89D` |
| upstream 桌面 | `artifacts/skin-292-r2/upstream-desktop.png` | 深蓝渐变桌面 + 蓝任务栏 | 桌面 `#14318C`→`#08142B`，任务栏 `#2E4B76`，Start 四格色块 |
| upstream 开始菜单 | `artifacts/skin-292-r2/upstream-menu.png`（r3 终版 `skin-292-r3/upstream-menu.png`） | 两栏经典菜单 | 左栏白底 `#FFFFFF`，右栏钢蓝 `#265786` 白字，向日葵头像，关机红钮 |
| upstream 文件管理器 | `artifacts/skin-292-r2/upstream-files.png` | 空态文件窗 | 灰栏 `#9CA3AF` + 白纸，3D 边框，方块窗控 |
| upstream 记事本 | `artifacts/skin-292-r2/upstream-notepad.png` | 空记事本 | 白纸 + 蓝渐变标题条 |
| upstream 终端 | `artifacts/skin-292-r2/upstream-term.png` | 终端窗 | 白纸黑字，标题条左上标题笔画残缺，intro 行右边界裁切 |
| upstream 设置·个性化 | `artifacts/skin-292-r2/upstream-settings-p.png`（r3 同名帧一致） | 三主题预览卡 + 外观微调 | 灰侧栏 + 白纸，选中深蓝 `#265786`，方块窗控 |
| 点击切主题四连 | `artifacts/skin-292-click/0-start-classic.png`、`1-fresh.png`、`2-upstream.png`、`3-classic-again.png` | 鼠标点击卡片切主题 | 串口 `SETTINGS:skin=fresh,upstream,classic`；帧间差异 96.3%/75.0%/96.3%，回环 0.037%（探针 REPORT 实测） |
| 命令行 skin | `artifacts/skin-292-r3/skin-cmd.png` | 终端 `skin` 命令四连 | 文本态 CJK 显示 `?` 为既有文本模式限制，非 GUI 问题 |

裁剪放大证据：`artifacts/review/v291/audit-crops/`（`classic/fresh/upstream-taskbar.png`、`up-clock.png`、`fresh-clock.png`、`up-avatar.png`、`fresh-rows.png`、`fresh-menu-zoom.png`、`fresh-note.png`、`up-term.png`、`upstream-menu-zoom.png` 等）。

---

## 3. 三主题观感与评分

评分口径：5 分制；维度为视觉层级、配色和谐与对比、组件一致性、间距与排版、图标、可读性。CR 为 WCAG 相对亮度对比度（正文门槛 AA 4.5，大字号 3.0）。

### 3.1 classic（原本 / 深色石板）

| 维度 | 评分 | 观察与证据 |
|---|---|---|
| 视觉层级 | 3.5/5 | 卡片标题蓝 accent、选中条蓝、正文白，层级可辨；但标题与正文同为 16px 位图档，设置页卡片标题/正文层级差弱（`settings.c:910-913` 标题 `font_size=0`，正文 `font_size=1`，字号差仅一档）。 |
| 配色和谐与对比 | 3.5/5 | 正文 `fg #E8E8EC` on `panel #2A2A34` CR **11.62**（达标）；卡片描述走 `ROLE_LINE` `#555A66` on `#2A2A34` CR **2.06**（不达标，见 P1-2）；相邻灰阶档距偏浅（panel/bg 1.17，旧轮已记录的既有问题）。 |
| 组件一致性 | 4/5 | 圆点窗控、深色窗身、任务栏药丸在设置/文件/记事本/菜单同令牌；三主题切换后 classic 回环仅 0.037% 漂移（`skin-292-click/REPORT.txt`），零像素漂移基线保持。 |
| 间距与排版 | 4/5 | 8px 栅格一致，空态图标+两行说明居中（`fresh-files/upstream-files` 空态同构），窗口 pad/段距符合设计系统 §3。 |
| 图标 | 3/5 | 16×16 内置位图（`icons.c:18-119`），目录/文件/图片/应用各有专槽；1x 缩放下细节偏糊，无桌面图标样例帧可评排布。 |
| 可读性 | 3.5/5 | 正文达标；卡片描述、次级说明文字偏弱；选中导航条白字 on `#4C8DFF` CR ≈ **3.01**（白字 16px 正文，低于 AA 4.5）。 |

### 3.2 fresh（小清新 / 薄荷浅色）

| 维度 | 评分 | 观察与证据 |
|---|---|---|
| 视觉层级 | 3.5/5 | 青绿色标题 + 深绿正文 + 奶油纸面，层级柔和；卡片标题 accent `#3DB89D` on `#FAFDFB` CR **2.40**，标题辨识度偏弱。 |
| 配色和谐与对比 | 3/5 | 薄荷/奶油/淡天蓝色相和谐，波点+云+星壁纸克制；但卡片描述 `ROLE_LINE #B6DDD2` on `#FAFDFB` CR **1.44**（严重不足，见 P1-2）；正文 `#27473F` on `#FAFDFB` CR **9.96**（达标）。 |
| 组件一致性 | 4/5 | r16 圆角、渐变标题条/任务栏、奶油纸面贯穿菜单/文件/记事本/设置；Start 青渐变药丸与整体色板统一；`tokens.c:94-120` fresh 令牌成体系。 |
| 间距与排版 | 3.5/5 | 圆角内缩合规（菜单 pad 6，对应 r16 弧内缩，`chrome.c:2686-2699`）；菜单条目 24px 行高 + 6px gap，密度偏松。 |
| 图标 | 3/5 | 同套 16×16 位图；`icon_file #6A9389` 偏浅，浅色纸面上辨识一般；菜单首列图标 1x 缩小后轮廓含糊（见 P2-5）。 |
| 可读性 | 3/5 | 正文达标；卡片描述、标题 accent、选中条上文字（采样 CR ≈ **1.90**，浅 mint on `#3DB89D`）均偏弱；时钟 `#27473F` on 薄荷绿清晰（`audit-crops/fresh-clock.png`）。 |

### 3.3 upstream（上游 / 深蓝经典）

| 维度 | 评分 | 观察与证据 |
|---|---|---|
| 视觉层级 | 3.5/5 | 蓝渐变标题条白字、灰栏白纸、3D 斜面边框、两栏菜单，经典桌面语汇复刻到位；层级靠明度对比而非字号。 |
| 配色和谐与对比 | 3.5/5 | 白纸黑字 CR **21.00**；菜单右栏白字 on `#265786` CR **7.53**；灰侧栏 `#9CA3AF` 上黑字可读；左栏白底黑字达标。 |
| 组件一致性 | 3/5 | 方块窗控、两栏 Start、蓝渐变任务栏、3D 斜面贯穿一致；但**伪粗字体在时钟、菜单右栏标签、标题条上笔画残缺**（见 P1-1），是三主题中一致性短板。 |
| 间距与排版 | 3.5/5 | 经典密度：菜单右栏行高 26、左栏功能行 42、搜索行 30（`chrome.c:2502-2592`）；左栏选中行浅蓝 `#CFE7FA`；对齐整齐。 |
| 图标 | 3/5 | 右栏向日葵头像为 8 瓣黄块 + 棕盘 + 绿叶的像素块（`chrome.c:2442-2459`），质感偏粗；左栏 16×16 小图标辨识度一般。 |
| 可读性 | 2.5/5 | 正文/纸面达标；**任务栏时钟数字笔画残缺**（`audit-crops/up-clock.png`，数字糊成残缺白块）、菜单右栏 `root` 标签糊成横条（`audit-crops/up-avatar.png`）、终端/记事本标题条左上标题残缺（`audit-crops/up-term.png`）——伪粗位图字在 8px 档的可读性问题。 |

### 3.4 三主题横向小结

- **成体系度**：fresh ≈ classic > upstream（upstream 被伪粗字问题拖累）。
- **配色完成度**：fresh 色相最统一；classic 灰阶档距偏浅是既有问题；upstream 复刻经典桌面但 3D 斜面与头像偏粗。
- **最弱环节**：upstream 的粗体位图字；fresh/classic 的次级描述文字对比。

---

## 4. 同类系统对比

对照基准：Windows 11、macOS、GNOME、KDE（现代主流桌面），Haiku、SerenityOS、KolibriOS（小型/自研/复古桌面），以及上游复刻对象 CDE / Windows 9x 经典。评级「高于 / 等于 / 低于」，差距写明具体维度。

| 维度 | CatOS v2.92 实测 | vs Win11 | vs macOS | vs GNOME | vs KDE | vs Haiku | vs SerenityOS | vs KolibriOS | vs CDE/Win9x 经典 |
|---|---|---|---|---|---|---|---|---|---|
| 窗口 chrome（标题条/控件/边界） | 三主题：classic/fresh 圆点窗控，upstream 方块窗控；1px 细边框或 3D 斜面；无阴影（elevation=0） | 低于：Win11 圆角+半透明云母+清晰控件态 | 低于：mac 标签式标题条、控件分组与材质层次 | 低于：GNOME 标题条简洁但边界/控件态明确 | 低于：KDE 窗控可选组、边框层次更完整 | 低于：Haiku 标签式标题条、白身细框、控件独立钮面 | 低于：Serenity 灰条+右控件组+1px 深边框圈窗 | 等于：同位图风，CatOS 三档皮肤体系更完整 | 接近：upstream 方块控件/蓝标题条形似，3D 斜面与边框粗细偏粗 |
| 配色与层级 | 三主题各自成体系；灰阶/薄荷/深蓝分级；次级文字对比偏弱 | 低于：现代桌面 accent 分层与 hover/选中态对比完整 | 低于 | 低于 | 低于 | 等于/略低：Haiku 面板与桌面明度差更明确 | 等于/略低 | 等于 | 低于：CDE 灰阶面板与白纸分区比 upstream 截图更干净 |
| 字体与排版 | 8×16 位图字，无抗锯齿；伪粗为行复制+右移 1px 膨胀；字号仅 4 档（8/16/24/32），标题/正文层级弱 | 低于：矢量平滑字形 + 清晰字重层级 | 低于 | 低于 | 低于 | 低于：Haiku 矢量字形可读 | 低于：Serenity 位图但字模整齐、层级清楚 | 等于：同位图字模 | 低于：经典桌面标题粗字在当时字体下更清楚 |
| 组件一致性 | 同令牌驱动三主题；菜单/任务栏/文件/记事本/设置换装一致；upstream 粗体渲染出错 | 低于 | 低于 | 低于 | 低于 | 低于 | 等于/略低 | 高于：Kolibri 单皮肤，CatOS 三主题可切换 | 等于：upstream 复刻语汇覆盖较全 |
| 图标体系 | 16×16 内置单色位图 20 槽；1x 缩放细节糊；无桌面图标样例帧 | 低于 | 低于 | 低于 | 低于 | 低于：Haiku 成套矢量/位图标 | 低于：Serenity 成套小图标语义清楚 | 等于：同位图小图标 | 低于 |
| 密度与留白 | 8px 栅格，列表行 24–32，空态居中；菜单密度 fresh 偏松、upstream 经典偏紧 | 低于：现代留白节奏 | 低于 | 低于 | 等于/略低 | 等于 | 等于 | 等于 | 等于 |
| 桌面壁纸与个性化 | fresh 波点/云/星壁纸；classic 纯色石板；upstream 深蓝渐变；三主题可点击切换并持久化 | 低于 | 低于 | 低于 | 低于 | 等于/略高 | 等于/略高 | 高于：Kolibri 无皮肤体系 | 高于：经典 CDE 仅纯色壁纸 |

**总判断**：与现代主流桌面（Win11/macOS/GNOME/KDE）相比，CatOS 在字体平滑度、材质层次、图标成套度、控件状态反馈上全面低于；与同体量复古/自研桌面（Haiku/Serenity/Kolibri）相比，整体处于「等于 Kolibri、略低于 Haiku/Serenity」的区间，三主题可切换是相对 Kolibri 的加分项；upstream 对 CDE/Win9x 的复刻形似而细节（3D 斜面、头像、粗体字）偏粗。

---

## 5. 问题清单（按分级）

### P0（阻塞认可）

无。

### P1（应修）

#### P1-1　上游主题伪粗位图字笔画残缺：时钟 / 菜单标签 / 标题条标题不可读
- **现象**：
  - 任务栏时钟数字糊成残缺白块（`artifacts/skin-292-r2/upstream-desktop.png` 右下角；裁剪 `audit-crops/up-clock.png`，对照 `audit-crops/fresh-clock.png` 数字清晰）。
  - 开始菜单右栏 `root` 标签糊成一条横杠（`artifacts/skin-292-r3/upstream-menu.png` 头像行；裁剪 `audit-crops/up-avatar.png`）。
  - 终端/记事本标题条左上白色标题笔画残缺（`artifacts/skin-292-r2/upstream-term.png`、`upstream-notepad.png`；裁剪 `audit-crops/up-term.png`）。
- **源码证据**：
  - 时钟：`kernel_v25/src/gui/chrome.c:1739-1743`——`bold_title` 置位后 `clock_text_blk->font_bold = 1`。
  - 标题条：`kernel_v25/src/gui/titlebar.c:459-461`——`bold_title` 时标题 `font_bold = 1`。
  - 伪粗实现：`kernel_v25/src/gui/font8.c:38-45`——`f8_ascii_bold()` 把 8×8 源模右移 1px 叠加、行复制撑到 16 行；在 8px 位图字模上膨胀/复制导致相邻笔画粘连、残缺。
  - 上游令牌 `tokens.c:139` `.bold_title = 1`。
- **建议**：
  1. 8px 档伪粗先回退为非粗（时钟、菜单标签、标题条在 upstream 下不叠 bold），保证可读性优先；或
  2. 修 `f8_ascii_bold()` 字模（横向膨胀改为列保边复制，避免右移丢列）；中文/粗体标题在 16px 档另走字模。
- **下轮验证**：补拍 upstream 任务栏时钟、菜单右栏标签、文件/记事本/终端标题条放大帧，确认数字/汉字笔画完整。

#### P1-2　卡片描述文字对比度不足：fresh CR 1.44、classic CR 2.06，低于 WCAG AA
- **现象**：
  - fresh 卡片描述「薄荷奶油配色、圆角与波点壁纸」等在奶油纸面上几乎不可见（`artifacts/skin-292-r2/fresh-settings-p.png` 卡片行；裁剪 `audit-crops/fresh-cards` 同区域）。
  - classic 卡片描述「经典深色界面，保持原有观感」在深灰面板上偏暗（`artifacts/skin-292-r2/classic-settings-p.png`）。
- **像素/令牌证据**：
  - 描述行取 `ROLE_LINE`：`kernel_v25/src/gui/settings.c:918-920`（`ds.role_fg = ROLE_LINE`）。
  - CR 实测（令牌值计算）：fresh `line #B6DDD2` on `paper #FAFDFB` = **1.44**；classic `line #555A66` on `panel #2A2A34` = **2.06**；对照可用档：fresh `muted #4F7C71` on 纸面 = **4.60**，classic `muted #9A9AA8` on 面板 = **5.11**，upstream `line #4B5563` on 白纸 = **7.56**。
- **建议**：描述行 `role_fg` 由 `ROLE_LINE` 改为 `ROLE_MUTED`（`settings.c:919`）；三主题 muted 档均达 AA，line 令牌继续只用于分隔线/描边。
- **下轮验证**：fresh/classic 设置页卡片描述行放大帧，CR 达 4.5 以上。

### P2（可选优化）

#### P2-1　非经典主题下「明暗模式 / 强调色」控件未置灰，仍呈可操作态
- **现象**：fresh/upstream 设置页「外观微调」两行（下拉框 + 4 色块）外观与可操作态一致，但代码注释与文案明确「仅原本主题生效」（`settings.c:926-935`）。用户可能误点无反馈的控件。
- **源码证据**：`settings.c:926-935` 两行未传 disabled；`st_row`/toggle 已支持 inert 置灰路径（`settings.c:397`、`settings.c:507-512`）。
- **建议**：`skin_sel != FLAVOR_CLASSIC` 时把这两行置 `inert`（灰化 + 禁止点击），文案保留「仅原本主题」说明。

#### P2-2　菜单首列 16×16 位图图标 1x 缩小后轮廓含糊
- **现象**：fresh 开始菜单条目首列图标（图片/计算器/任务管理器等）在 16px 内细节糊成一团，远看像单个符号；裁剪 `audit-crops/fresh-rows.png`、`fresh-menu-zoom.png`。
- **源码证据**：`icons.c:18-119` 16×16 位图表；菜单行图标槽 `chrome.c:2411-2413`（16×16）。
- **建议**：菜单图标槽升到 20–24px 走 `icon_fit` 缩放路径，或补齐 16×16 专槽字模（图片/计算器/任务管理器）。

#### P2-3　强调色板仍是经典三蓝一红，与 fresh/upstream 色板不协调
- **现象**：三主题设置页强调色板均为 `#4C8DFF / #1E90FF / #3B82F6 / #F85149`（`settings.c:330-332`），fresh 薄荷、upstream 蓝灰下违和；虽非 classic 时不生效，但视觉上仍是干扰。
- **建议**：非 classic 档色板随主题换色（fresh 薄荷系、upstream 钢蓝系），或置灰隐藏。

#### P2-4　中英混排与状态栏裁切（既有问题，非 v2.92 新增）
- **现象**：文件管理器状态栏英文残留「0 items / 0 selected / Free – / Name ^ / Icon view」（`fresh-files.png`、`upstream-files.png`）；记事本状态栏文件名被窗口左边界裁切（`fresh-notepad.png`，裁剪 `audit-crops/fresh-note.png`）；终端 intro 行右边界裁切（`upstream-term.png`）。
- **建议**：状态栏文案走 i18n 字典；修状态栏文本左 pad 与长名省略；终端窗宽随内容/可滚动。

#### P2-5　upstream 向日葵头像像素粗糙
- **现象**：右栏头像 8 瓣黄块 + 棕盘 + 绿叶（`chrome.c:2442-2459`），在 40×40 槽内边缘锯齿明显，与经典 CDE 头像质感有差距；裁剪 `audit-crops/up-avatar.png`。
- **建议**：换 16×16 矢量感小头像（用户/终端轮廓），或细化花瓣形状。

#### P2-6　标题/正文字号层级偏弱
- **现象**：三主题均沿用 `font_body=16 / font_title=24`，设置页卡片标题与正文同档，开始菜单分组标题「所有应用」与条目字号差小；设计系统 §3 的层级目标未在 GUI 完全落地。
- **源码证据**：`tokens.c:102-103`（fresh）与 `tokens.h:38-42` 字号档；`settings.c:910-913` 标题 `font_size=0`、描述 `font_size=1`。
- **建议**：卡片/分区标题走 title 档或加粗，正文 body 档，说明 small 档；三主题令牌同步。

#### P2-7　桌面空态与壁纸样例不足
- **现象**：本轮帧桌面均为空目录（探针环境），无桌面图标排布/选中态可评；fresh 壁纸云/星元素偏简笔，classic 纯色石板无层次。
- **建议**：补拍带桌面快捷方式的帧；下轮可丰富 classic 壁纸渐变与 fresh 云的层次。

---

## 6. 下轮需补拍 / 复核清单

> 本轮 QEMU 租约被 `e-r2` 持有，未起新实例；以下帧留待下一轮租约空闲时补拍（单实例 ≤10 分钟，两把锁排队）。

1. **classic 主题缺失帧**：开始菜单弹出、文件管理器、记事本、终端（r2/r3 均只有 classic 桌面与设置页）。
2. **classic 浅色档**：`theme light` 下设置页/文件管理器（现有帧全为深色 classic）。
3. **状态帧**：菜单条目 hover/按压/选中、任务栏按钮 active/inactive、主题卡片选中/hover、输入框聚焦态。
4. **upstream 复核帧**：任务栏时钟、菜单右栏标签、文件/记事本/终端标题条，放大确认 P1-1 修复后笔画完整。
5. **其余应用窗口**：浏览器、图片查看器、计算器、任务管理器在三主题下各一帧（本轮未在帧中看到）。
6. **分辨率复核**：1024×768 下三主题布局（设计系统 §7 要求双分辨率帧）。
7. **fresh 菜单 r3 终版**：现有 `fresh-menu.png` 为 r2 构建，需在终版 ISO 下复拍确认与 r3 upstream 菜单同口径。

---

## 7. 本轮未做 / 未决事项

- 未跑全量门禁（`gate_all.sh`），未改动任何源码，未提交/推送 git。
- 未在实机复核 P1-1 根因（伪粗字模 vs 渲染路径）；报告基于位图字模源码与帧证据定位，修复方案以下轮实机为准。
- #243 偶发花屏/崩溃为已知未闭合 P0，不在本轮审美复审结论内。
- 旧轮 v2.82 评审（`aesthetic-review-1..4.md`）的问题清单未逐条回归，本轮只对 v2.92 三主题新帧负责。
