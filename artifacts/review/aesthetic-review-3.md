# CatOS GUI 审美评审报告 · 第 3 轮（独立终审）

- 评审日期：2026-11-30（UTC+8）
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`，评审时 HEAD：`578b4c7`，工作树 0 脏。
- 评审性质：**只读审美评审**。未改任何源码、未起 QEMU、未拍新帧、未动已入库证据；全部像素结论由本地 800×600 PNG 采样得出（PIL 10.4.0）。
- 取证基线：12 帧位于 `artifacts/final-shots-r2/`，全部来自成品 payload `bb3adf2298a8e3ba26ebff9b9feef495036678ebafe9fdab211bcad6385c26a0`（整镜像 sha256 `33c7cb85…`，`RESULT=MATCH`）；单次全量门禁 `artifacts/gate/20261130-161858`：`logs verified = 14/14`，`RESULT = GREEN`，stamp 由脚本自带。
- **基线口径**：`artifacts/final-shots/`（早期目录）已作废，本轮未取用；整改前对照仅引用 R1/R2 文字结论，不拿旧帧。
- 不可放宽的下限断言：`INK_WINDOW_MIN=200 / INK_TITLE_MIN=8 / INK_BODY_MIN=20 / INK_STATUS_MIN=8`；本轮未触碰任何令牌与断言。
- 对照基准：Haiku OS（C1）、SerenityOS（C2）、KolibriOS（C3，体量最接近）、9front/rio（C4，朴素下限），另参考 MenuetOS。

---

## 1. 评审帧清单与取证有效性

| 帧 | 屏上内容（实测） | 取证有效性 |
|---|---|---|
| 03-desktop | demo 示例窗 + 空桌面 + Start；标题条左段 panel 色块、右段 bar；窗身与桌面之间无可见边框线 | 有效（夹具窗，非交付应用，见 N3） |
| 06-term | 双终端：term1（左，非活动）bar 标题条 + 方形 ×；term2（右，活动）accent 蓝标题条 + 方形 ×；底部状态行 | 有效 |
| 10-menu | 开始菜单弹出，8 行；根框单线；首字左起 x≈12；默认选中行带 1px 暗色上下框线，无整行填充 | 有效 |
| 11-notepad | 活动记事本：accent 贯通标题条 + 20×20 方形 ×；1px 外框；活动任务钮反色；状态行 | 有效 |
| 12-files | 活动文件管理器：accent 贯通标题条 + 方形 ×；1px 外框；`..` / `Refresh` 文字钮 | 有效 |
| 13-images | 活动图片查看器：accent 贯通标题条 + R2 整改补入的方形 ×；1px 外框；状态行 `unsupported format` | 有效 |
| 14-browser | 浏览器：顶部工具条 Back/Fwd/Refresh/Stop + 地址栏；**无标题条、无关闭钮**；1px 外框；状态行；任务栏 `Browser 1` | 有效 |
| 15-settings | 设置面板：bar 静态标题条 + 方形 ×；左栏 `Appearance` accent 字；两个单选；无任务栏钮 | 有效（特殊面板，见 N2） |
| 16-drag | 拖拽中探针帧：局部残片 + 指针，无完整窗口幽灵 | 探针帧，生产拖拽 UX 不可评（见 N7） |
| 17-light | Light 主题记事本：accent `0x2563D8` 标题条 + 方形 ×；结构与 dark 同构；活动任务钮反色 | 有效 |
| 18-hc | 高对比主题：黑底黄标题条/黄外框；黑色关闭钮面 + 白色 ×；结构同构 | 有效 |
| 19-desk2 | 控件集合页：卡片框 + `Button` b_button + 输入框，均 1px 描边 | 有效 |

---

## 2. 前两轮整改生效核验

核验方法：标题条取标题行水平 run 分解；关闭钮裁右上 20×20 区域逐行归类；外框扫周长边框像素；菜单按列扫行线并测首字 x；聚焦态比对活动/非活动窗标题角色色。

### 2.1 核验表

| # | R2 整改项 | 帧上证据（坐标 / 实测 RGB） | 判定 |
|---|---|---|---|
| F1 | 标题条整条贯通，不再被标签 panel 块割段（`b_text` 未显式声明底色时清空继承，desc.c） | 11-notepad y=70：accent `(76,141,255)` 连续 x146–635，仅右端关闭钮 x636–655 为 border 框，中间无 panel 断口；12-files y=16：accent x16–383 连续；13-images y=14：accent x8–547 连续；17-light y=70：accent `(37,99,216)` 连续；18-hc y=70：黄条 `(255,255,0)` 连续。**残留**：03-desktop y=68：panel `(42,42,52)` 块 x68–163 压在标题文字后，bar `(58,58,72)` x164–383，两段异色（夹具窗，见 N3） | **生效**（5 类真实窗）；**部分生效**（demo 夹具残留） |
| F2 | 窗口 1px 外框 | 11-notepad：边框行 y64/y391、边框列 x140/x659，周长边框像素 514；12-files：顶/底/左/右框线在（周长 376 边框像素）；14-browser：周长 695 边框像素；15-settings：317；17-light：514；18-hc：黄框 y64/y391、x140/x659。**残留**：03 示例窗周长扫描边框像素 = 0，窗身 panel 直接贴 bg（夹具窗，见 N3） | **生效**（真实窗）；**未生效**（demo 夹具） |
| F3 | Close 语汇统一为 20×20 方形 ×（notepad/settings/filemgr/images/browser） | 11 钮 x636–655：border 框 + panel 面 + × 对角 fg 像素（y77–83）；12 钮 x368–382：panel 面 + × fg（y22–26）；13 钮 x548–566：border 框 + panel 面 + × fg（y16–20）；15 钮 x438–452：border 框 y74 + panel 面 + × fg（y82）；06-term1 钮 x367–379、term2 钮 x764–783 同构。**未落地**：14-browser 工具条右端 x472–686 全空 panel 面（y60/66/72/78 四行采样无 border 框、无 × 字形），全窗无标题条；关闭路径仅 Esc（browser.c:1231），任务栏钮点击只 focus（chrome.c:1257） | **生效**（term/notepad/files/images/settings 5 类）；**未生效**（browser，见 P1-1） |
| F4 | 菜单行去双线 + 左内边距（chrome.c 行 `border_w=1→0`、`pad_l=8`） | 10-menu：根框单线（y0 顶边、x0 左边 border `(85,90,102)`）；行间无堆叠横线（列 x=20 扫描：bar 连续，行与行之间无 border 行）；首字 fg 起点 x=12（含 1px 边框，内 pad≈10px）；加速器首字母下划线在位。残留：默认选中行（row 0）上下各一条 1px 暗色线 `(51,51,64)`（y3 / y29），非整行填充；其余行无框 | **生效**（行框冗余消除）；选中反馈形态见 N1 |
| F5 | 聚焦窗口标题条切 accent，失焦回 bar（registry `reg_title_accent`，ROLE_BAR↔ROLE_ACCENT） | 06-term：term2 活动 accent x408–763，term1 非活动 bar x19–367；11/12/13 活动窗 accent；17-light 活动 accent `(37,99,216)`；18-hc 活动黄条。**部分落地**：15-settings 标题恒为 bar `(58,58,72)`（y72 x148–451）——settings 未登记 registry（settings.c 无 `inst_register` 调用），`reg_title_accent` 遍历不到其根；14-browser 无标题叶子，无角色可切（见 N2） | **生效**（已登记窗）；**部分生效**（settings 未接入；browser 无标题条） |

### 2.2 前两轮已修项复核（不重复提名，除非帧上仍可见）

- R1 `b_text` 继承底色割段：真实窗标题/正文未再见到 panel 块压字（11/12/13/15/17/18 采样通过）；仅 03 夹具残留（N3）。
- R2 Close 56px 英文文字块：notepad/settings/filemgr/images 均已改为方形 ×，帧上无 `Close` 文字块残留。
- R2 菜单双线卡片堆：已消除，现为扁平列表 + 根框单线。
- R2 标题聚焦仅 Files 一路：已扩到 term/notepad/images（活动态 accent 可辨）；settings/browser 见 F5/N2。

---

## 3. 同类基准（本轮独立复核的可观察语汇）

| # | 系统 | 可观察桌面语汇 |
|---|---|---|
| C1 | Haiku OS | 标签式标题条，标题/控件同条面；浅身 + 细边框；Deskbar 按钮有独立钮面；菜单扁平列表 + hover 高亮 |
| C2 | SerenityOS | 灰标题条 + 右侧统一控件组；每窗 1px 深边框；菜单条/正文分层明确；任务钮成组 |
| C3 | KolibriOS（体量最接近） | 整条亮蓝标题条 + 左标题 + 右 × 方钮；浅身 + 斜面边框；Start 与任务钮均有钮面；菜单项单行分隔、hover 反色 |
| C4 | 9front / rio | 无标题条，靠 1px 框线界定窗口；刻意朴素，作为"边界必须可见"的下限参照 |

---

## 4. 六维评分

对比度按 WCAG 相对亮度公式对令牌实测（dark：fg `0xE8E8EC` / bg `0x1E1E26` / panel `0x2A2A34` / bar `0x3A3A48` / border `0x555A66` / accent `0x4C8DFF`；light：fg `0x181820` / bg `0xECECF1` / panel `0xDDDDE6` / bar `0xC8C8D6` / border `0x8A8F9E` / accent `0x2563D8`；hc：fg 白 / bg 黑 `0x101010` / 黄 border+title）。

| # | 维度 | CatOS 实测（证据） | 同类位置 | 判定 |
|---|---|---|---|---|
| D1 | 窗口 chrome 一致性与控件可识别性 | 6 类窗中 5 类（term/notepad/files/images/settings）标题条贯通 + 20×20 方形 ×，语汇一致；**browser 既无标题条也无关闭钮**（14 工具条 x472–686 空面板，仅 Esc 可关）。已登记、进任务栏的窗口缺可见关闭入口，控件形态分裂一处 | C2/C3 每窗统一右控件组/× 方钮；C1 标题条内控件同条面；C4 无控件但有明确框线 | **低于同类**（browser 一路拉低；其余 5 类达 C2/C3 水平） |
| D2 | 窗口边界 / 阴影 / 层叠分离 | 真实窗 1px 外框齐全（11/12/13/14/15/17/18 周长边框像素实测，见 F2）；无阴影（`elevation=0`）。相邻档距：dark panel/bg **1.17:1**、bar/panel **1.27:1**、border/panel **2.06:1**；light panel/bg **1.15:1**、bar/panel **1.23:1**、border/panel **2.39:1**。窗身与桌面分离主要靠 1px 边框线，明度差本身很弱 | 达 C4 的 1px 框线下限；弱于 C1/C2 的浅阴影 + 明确明度分层、C3 的 3D 斜面 | **同类偏下** |
| D3 | 任务栏信息层级与钮态 | 活动任务钮反色可辨：11 钮面 y590–593 fg 底 + 深色字，14 `Browser 1` 反色，17/18 同构；Start 钮 panel 面 + 1px 边 + `Start` 文字干净（19 x8–71 采样）；时钟右锚（x760 区 bar 底）。非活动任务态、多钮并排本轮无帧佐证（N7） | 活动态清楚、钮面语汇与 C3 同向；非活动态层次未取证 | **同类水平** |
| D4 | 菜单 / popover 排版 | 行框冗余已消除（F4），根框单线、左内边距到位、加速器下划线在位；**选中/hover 反馈过弱**：8 行背景同为 bar `(58,58,72)`，默认选中行仅上下各一条 1px 暗色线 `(51,51,64)`（与 bar 对比 **1.11:1**），无整行填充、无反色、无 accent 淡底；选中态只由键盘 `pop_key`（Up/Down/Enter/首字母）驱动，指针进入行不更新选中（`popover.c:243-272` 无 pointer 路径） | C1/C2/C3 菜单均为扁平列表 + 单行分隔 + hover/选中高亮（反色或 accent 淡底）；当前列表骨架已对齐，反馈强度不足且无指针 hover | **同类偏下**（排版达标，反馈偏弱） |
| D5 | 字体层级（标题 / 正文 / 状态行） | 8×16 位图、无抗锯齿；标题、正文、状态行同一字号档：11 标题 `Notepad` 与状态行 `/notes.txt 行1/1 C1 saved` 同高；令牌 `font_title=24` 未被文本通路消费。菜单加速器下划线在位；混排 CJK/ASCII 可读 | 与 C3 同位图档、一致性可比；弱于 C1/C2 矢量平滑字形；标题层级弱于全部基准 | **同类偏下** |
| D6 | 色彩系统与三套主题一致性 | dark/light/hc 同一套令牌结构，17-light、18-hc 与 dark 布局/边框/钮态同构，无脏色偏色。可读性：dark fg/bg **13.54:1**、fg/panel **11.62:1**、fg/bar **9.15:1**；light fg/bg **14.98:1**、fg/panel **13.07:1**、fg/bar **10.66:1**；hc fg/body **19.03:1**、黄框/body **17.72:1**，正文与标签均达 AA 以上。注意：标题 accent 底上文字对比 dark **2.62:1**、light **3.24:1**（低于 AA 4.5，见 N5） | 三主题同源同语汇，一致性达同类；档距深度偏浅、accent 底字对比偏弱 | **同类水平** |

可读性底线复核：dark fg/bg 13.54:1、light fg/bg 14.98:1、hc 19.03:1，正文与标签均达 AA；**本轮无 P0 级可读性事故**。

---

## 5. 问题分级

### 5.1 P1（挡交付，本轮必修）

#### P1-1　浏览器窗无可见关闭控件，与其余 5 类窗方形 × 语汇分裂

- **证据**：
  - 14-browser 工具条行 y60/66/72/78：Back/Fwd/Refresh/Stop 四个文字盒 + 地址栏之后，x472–686 为整段空 panel 面，无 border 框按钮、无 × 字形；窗顶无标题条。
  - 关闭路径仅键盘 Esc：`browser.c:1231` `if (code == 27) { br_close_inst(...) }`；任务栏钮点击只做聚焦：`chrome.c:1257` `if (e->inst_id) gui_focus_set(e->inst_id);`，无关闭分支。
  - 对照同批帧：11/12/13/15/06 五类窗标题条右端均为 20×20 border 框 + panel 面 + × 对角 fg 像素（坐标见 F3）。
- **定位**：
  - `browser.c:939-960`：toolbar 行内仅 4 个 `b_row+b_text` 钮与地址栏，未声明 close 块；
  - `browser.c:1160-1177`：`br_close_inst` 关闭回调已存在，可直接挂接；
  - 对照已修路径 `images.c:323-326`：20×16 `iclose` + `border_w=1` + 点击回调。
- **改什么**：在工具条右端（地址栏弹性区之前或之后）补同款 20×20 `b_button` + `x`，回调 `br_close_inst(b->slot, 1)`；或为 browser 补一条与其余窗同构的标题条（标题 + 右 ×）。二选一，保持与 5 类窗同一关闭语汇。
- **为什么**：browser 已 `inst_register`（`browser.c:1270`）并出现在任务栏（帧 14 `Browser 1`），是正式一等窗口；关闭入口只藏在未提示的 Esc 键上，普通用户无法发现。同屏其余窗都有可见 ×，唯独 browser 没有，属"同一控件两种形态 + 控件完整性缺口"，低于 C1/C2/C3 每窗可见关闭控件的共同语汇。
- **风险**：低-中。新增命中区需复核 taskbar 登记、Esc 钩子与点击命中探针；钮面 + 边框像素只增不减，对 ink 下限是有利方向；**改后必须全量复跑 `gate_all.sh`，不得放宽 `INK_WINDOW_MIN / INK_TITLE_MIN / INK_BODY_MIN / INK_STATUS_MIN` 任何一条下限断言。**

### 5.2 不挡交付清单（P2 打磨 / 取证缺口 / 文档漂移，记录在案，不计阻塞）

- **N1　菜单选中/hover 反馈过弱、指针无 hover 路径**：选中行仅上下 1px 暗色线 `(51,51,64)`，与 bar `(58,58,72)` 对比 **1.11:1**，无整行反色或 accent 淡底（`popover.c:231-240` `pop_paint_sel` 置 `focused`，行样式落点偏弱）；`pop_sel` 只经键盘 `pop_key`（`popover.c:243-272`）更新，指针进入菜单项不置选中。建议后续接 pointer-move 置 `pop_sel`，并复用 focused 反色或 accent 淡底；不影响可读性，菜单骨架与分隔已达标。
- **N2　Settings 标题条未接聚焦 accent**：settings 为无键盘钩子、无任务栏钮的特殊面板，未 `inst_register`，`reg_title_accent` 遍历不到（`settings.c:175` 标题恒 `ROLE_BAR`；`st_root_click` 只 raise + 清钩子）。帧 15 中面板未经点击（串口无 `FOCUS:kind=settings`），bar 色可解释为非聚焦态；但若后续 settings 纳入多窗焦点模型，需补登记或明确其静态面板定位。
- **N3　03 demo 夹具窗两处残留**：① 标题文字后 panel 色块（`chrome.c:806-808` `title_txt = spec_panel(...)` 仍自带 ROLE_PANEL 底，对照 `term.c:425` `role_bg = ROLE_NONE`）；② 示例窗周长边框像素扫描为 0，`sample_spec.border_w=1`（`chrome.c:796`）在该夹具窗上未显现为可见框线。属探针夹具、非交付应用窗口；真实窗外框已达标（F2）。
- **N4　Browser 工具条按钮未走 `b_button` 语汇**：主工具条 Back/Fwd/Refresh/Stop 为 `b_row+b_text` 文字盒（`browser.c:950-951`），无聚焦反色；错误页 Back/Reload 已用 `b_button`（`browser.c:1004/1007`）。同屏两种按钮形态，建议后续统一。
- **N5　灰阶相邻档距偏浅 + accent 底字对比偏弱**：dark panel/bg 1.17、bar/panel 1.27；light 1.15、1.23（R2 P2-5，令牌级改动会漂移全帧 ink/DMG 基线，风险高，应单独一轮、不与 chrome 改动混批）。另：标题 accent 底上白字 dark 2.62:1、light 3.24:1，低于 AA 4.5；标题字号/伪粗档未提（N6）前暂记，不得靠放宽 ink 断言掩盖。
- **N6　字体层级弱**：标题/正文/状态行同 8px 档，`font_title=24` 未被 `b_text` 通路消费；位图字体无抗锯齿（体量与字体槽约束下与 KolibriOS 同类，矢量字形属范围外）。
- **N7　取证缺口**：多任务钮并排、按钮 hover/按压分态、生产态真实拖拽中窗口幽灵、菜单 hover 实时态均无帧；16-drag 为残影探针帧。纯取证项，建议后续单流补拍。
- **N8　缺窗口管理控件**：无最小化/最大化/缩放手柄；空桌面居中 `Empty` 文字。产品功能未实现，非纯审美缺陷，另立任务。
- **N9　证据文档漂移**：`artifacts/final-shots-r2/INDEX.md` 首行已更新为 payload `bb3adf22` / ISO `33c7cb85` / gate `161858`，但第 20 行"评审前提"段仍写旧 ISO `e65ebca2` / payload `4acef0d6` / commit `cd858f8`。建议同步该行文字；不影响帧与门禁证据本身（以 `sha.txt` / `SUMMARY.txt` 为准）。

---

## 6. 对照同类汇总

| 维度 | 对 Haiku | 对 SerenityOS | 对 KolibriOS | 对 9front/rio | 本轮判定 |
|---|---|---|---|---|---|
| D1 窗口 chrome | 低于（browser 无关闭钮/标题条） | 低于（控件组不统一一处） | 低于（缺 × 方钮一路） | 高于（其余 5 类有标题条+钮） | 低于同类 |
| D2 边界/阴影/层叠 | 低于（无阴影、档距浅） | 低于（明度分层弱） | 低于（无斜面） | 等于（1px 框线下限） | 同类偏下 |
| D3 任务栏层级 | 等于 | 等于 | 等于 | 高于 | 同类水平 |
| D4 菜单排版 | 低于（反馈弱） | 低于（反馈弱） | 低于（无 hover 反色） | 高于（扁平列表 + 单线根框） | 同类偏下 |
| D5 字体层级 | 低于 | 低于 | 等于（同位图档） | 等于 | 同类偏下 |
| D6 三主题一致性 | 等于 | 等于 | 等于 | 高于 | 同类水平 |

---

## 7. 结论

三套主题同源一致、正文可读性全部达 AA、真实窗 1px 外框齐全、5 类窗关闭钮与聚焦 accent 已落地；残留一项挡交付问题：**浏览器窗作为已登记、进任务栏的一等窗口，没有可见关闭控件，与其余 5 类窗的方形 × 语汇分裂（P1-1）**。其余条目均为 P2 打磨、取证缺口或文档漂移，列入第 5.2 节不挡交付清单。无 P0 可读性事故；本轮未放宽任何 INK_* 下限断言。

**VERDICT = REVISE**

（依据：仅 P1-1 一条阻塞项，定位到 `browser.c:939-960` 工具条装配路径，可复用现有 `br_close_inst` 回调与 images.c 同款 20×20 按钮规格；完成后须带构建全量 14 门复跑 `gate_all.sh` 全绿，再单流重拍 browser 帧复核。N1–N9 不在本轮阻塞范围。）
