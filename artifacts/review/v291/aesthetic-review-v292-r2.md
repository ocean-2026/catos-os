# CatOS v2.92.1 审美复审报告 · 第 2 轮（只读审阅）

- 评审日期：2026-12-22（UTC+8，凌晨）
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`，HEAD `293d9df9`
- 评审性质：**只读审美复审**。未修改任何 `kernel_v25/**` 源码，未 `git add/commit/push`，未重建内核；QEMU 全程经 `tools/qemu_window.sh` 的 flock 闸门排队（`aes-r2-s1` / `aes-r2-s2`），未绕过锁、未 pkill 门禁进程。
- 候选 ISO：`kernel_v25/catos.iso`（= `artifacts/delivery/catos-v2.91.3.iso`）
  - 大小 12,847,104 B；ISO sha256 `f98405ffb25fb6b999922c3b307d7875303d30d4267bb1e5937a55f285056222`（与任务口径一致）
  - `kernel_v25/build/kernel.bin` sha256 `6598c9d1cbe13513e84a90027176d9b0810ea04655ec88ce125b1c8583e6e7b3`（与任务口径一致）
- 取证工具：`tests/skin_292_probe.py`（每场景独立起停 QEMU，boot→prompt→`gui shot-*`→HMP screendump→PNG）；帧存 `artifacts/skin-292-r4/`，放大裁剪证据存 `artifacts/review/v291/audit-crops-r2/`。
- 对照基线：r1 报告 `artifacts/review/v291/aesthetic-review-v292-r1.md`，r1 裁剪 `artifacts/review/v291/audit-crops/`。
- 已知未闭合 P0 #243（偶发花屏/崩溃）不在本轮审美复审范围。

---

## 1. 结论先行

**VERDICT：PASS-WITH-MINOR**

- **P1-2（设置页卡片描述文字对比度）：本轮修复认可，已闭合。** fresh / classic 描述行令牌改为 `ROLE_MUTED`，令牌口径 WCAG CR 分别 **4.60 / 5.11**，均达 AA 4.5；实机帧中三句卡片描述清晰可读（r1 为 1.44 / 2.06，几乎不可见）。
- **P1-1（上游主题伪粗位图字笔画残缺）：大部分修复，但残留 1 处源码级 P1。**
  - 任务栏时钟：**已修复**，`00:32:04` 数字笔画完整、可辨（r1 糊成残缺白块）。
  - 终端 / 记事本标题条：**改善**，标题不再叠伪粗，白字 on 蓝渐变 CR 5.18–6.24；CJK 位图字本身的降采样粘连仍在（属三主题共性问题，非本轮回退引入）。
  - **开始菜单右栏 `root` 标签：未修复（残留 P1）。** `chrome.c:2624` 在令牌之外**硬编码** `font_bold = 1`，绕过了 `bold_title = 0` 的回退；实机帧中该标签仍糊成一条白横杠（证据 `audit-crops-r2/up-avatar.png`）。同一硬编码还作用于右栏底部「关机」标签（`chrome.c:2667`，证据 `up-shutdown.png`）。
- 本轮未发现新的 P0；除上述残留外无新 P1。

> 一句话：两个 r1 P1 中，对比度项已彻底闭合；伪粗字项在时钟/标题条上闭合，仅菜单右栏两处标签因硬编码 bold 未随令牌回退，属一行级修复。

---

## 2. 复核帧清单（本轮实机采集，8 场景）

| 帧 | 路径 | 屏上内容 | 采样要点 |
|---|---|---|---|
| upstream 桌面 | `artifacts/skin-292-r4/upstream-desktop.png` | 深蓝渐变桌面 + 蓝渐变任务栏 | 右下角时钟 `00:32:04`；任务栏 `#3F689E` 系 |
| upstream 开始菜单 | `artifacts/skin-292-r4/upstream-menu.png` | 两栏经典菜单 | 左栏白底黑字；右栏钢蓝 `#265786` 白字；向日葵头像；`root` 标签；关机钮 |
| upstream 记事本 | `artifacts/skin-292-r4/upstream-notepad.png` | 空记事本 | 蓝渐变标题条白字「记事本」；白纸；状态栏文件名左裁切（既有） |
| upstream 终端 | `artifacts/skin-292-r4/upstream-term.png` | 终端窗 | 标题条「终端 N」；白纸黑字；intro 行右边界裁切（既有） |
| fresh 设置·个性化 | `artifacts/skin-292-r4/fresh-settings-p.png` | 三主题预览卡 + 外观微调 | 奶油纸面 `#FAFDFB`；卡片描述 muted 绿灰；侧栏 `#EAF7F2`；选中 `#3DB89D` |
| classic 设置·个性化 | `artifacts/skin-292-r4/classic-settings-p.png` | 三主题预览卡 + 外观微调 | 深灰面板 `#2A2A34`；卡片描述 muted 灰；选中条 `#4C8DFF` |
| fresh 开始菜单 | `artifacts/skin-292-r4/fresh-menu.png` | 圆角浮层 + 应用列表 + 重启/关机 | 菜单底 `#F3FBF8`；条目 16×16 位图；首列图标偏糊（P2-2） |
| classic 桌面 | `artifacts/skin-292-r4/classic-desktop.png` | 深色石板桌面 + 底部任务栏 | 桌面 `#1E1E26`；Start 药丸 + 猫头；右时钟白字 |

所有 `.serial.log` 经 grep 无 `PANIC / TRIPLE / CRASH / GUARD-CLOBBER`；探针 REPORT `bad=-`。

---

## 3. P1-1 逐条实测（上游伪粗位图字）

### 3.1 任务栏时钟 —— 已修复

- **r1 证据**：`audit-crops/up-clock.png`，数字糊成残缺白块，相邻笔画粘连。
- **r2 证据**：`audit-crops-r2/up-clock.png`（裁剪 `upstream-desktop.png` 右下角，6× 最近邻放大）。
- **实测**：帧内时钟字符串 `00:32:04`；逐位可辨 —— `0 0 : 3 2 : 0 4`，每位笔画封闭、无缺笔、无横连带。
- **源码核对**：时钟块的 bold 由令牌 `tok->bold_title` 控制；`kernel_v25/src/gui/tokens.c:139` upstream `.bold_title = 0`（v2.92.1 注释），`kernel_v25/src/gui/titlebar.c:459`、`kernel_v25/src/gui/term.c:448` 均以 `gui_active_style()->bold_title` 为闸，令牌为 0 时不再置 `font_bold`。
- **协调度**：回退非粗后时钟白字在蓝任务栏上不显细弱，字重与 classic/fresh 时钟一致，观感协调。

### 3.2 终端 / 记事本标题条 —— 改善（共性残留，非本轮回退引入）

- **r1 证据**：`audit-crops/up-term.png`，标题条左上白字残缺成碎片块。
- **r2 证据**：`audit-crops-r2/up-term.png`（终端）、`up-note-title.png`（记事本标题条，10× 放大）。
- **实测**：
  - 终端标题「终端 N」：汉字笔画已出现，数字 `1` 独立完整；汉字整体偏淡（见下）。
  - 记事本标题「记事本」：记 / 本可辨，「事」中部笔画与相邻笔画轻度粘连。
  - 标题白字 on 标题条蓝渐变：采样 `title_a #496F9F` CR **5.18**、`title_b #3B6295` CR **6.24**，均 ≥ AA 4.5。
- **残留性质**：汉字粘连来自 16×16 字模 2×2 覆盖率加权降采样（`font8.c` 头注、`textlayout.c`），是三主题、所有 CJK 文本的共性渲染特性，不是伪粗膨胀造成的残缺；本轮回退非粗后未见新的糊字回归。
- **建议（下一轮可选）**：CJK 字模在 16px 档关闭降采样直接铺 16×16，或为常用标题汉字补专槽字模；属 P2 优化，不阻塞本轮。

### 3.3 菜单右栏 `root` 标签 —— 未修复（残留 P1，源码定位）

- **r1 证据**：`audit-crops/up-avatar.png`，标签糊成一条横杠。
- **r2 证据**：`audit-crops-r2/up-avatar.png`（裁剪 `upstream-menu.png` 头像行，8× 放大）。
- **实测**：标签仍渲染为白色横条 + 少量竖向残笔，**无法读作 `root`**；与 r1 目视无实质改善。
- **源码定位（只读，未改动）**：
  - `kernel_v25/src/gui/chrome.c:2618-2625` —— 头像行 `ut` 文本块创建后，**无条件** `utb->font_bold = 1;`，未像标题条/终端那样以 `tok->bold_title` 为闸。
  - 该硬编码绕过令牌回退：`font_bold=1` 时 `textlayout.c:522` 把块字体标志直接传入绘制路径，`f8_ascii_bold()`（`font8.c:38-45`）对 8×8 源模右移 1px 叠加、行复制撑 16 行，ASCII `root` 相邻笔画膨胀粘连 → 横条。
- **同一缺陷的第二处**：`kernel_v25/src/gui/chrome.c:2660-2668` —— 右栏底部「关机」标签同样**无条件** `font_bold = 1`；证据 `audit-crops-r2/up-shutdown.png`，四字糊成一块。
- **修复建议**：两处改为与 `titlebar.c:459` 相同的闸门写法 —— `if (gui_active_style()->bold_title) tb->font_bold = 1;`；或在 upstream 令牌 `bold_title = 0` 下直接去掉这两行硬编码。改后需复拍菜单帧确认 `root` / 关机标签可读。

---

## 4. P1-2 实测（设置页卡片描述文字对比度）—— 已修复

### 4.1 源码核对

- `kernel_v25/src/gui/settings.c:919`：卡片描述 `ds.role_fg = ROLE_MUTED`（v2.92.1 注释：P1-2 描述行改 muted 档 AA≥4.5）。
- `kernel_v25/include/gui/tokens.h:49` 新增 `uint32_t muted;`；`:157` 枚举 `ROLE_MUTED`。
- `kernel_v25/src/gui/paint.c:375`：`case ROLE_MUTED: return tok->muted;`。
- 三主题 muted 令牌值（`tokens.c`）：classic `#9A9AA8`、fresh `#4F7C71`、upstream `#4B5563`。

### 4.2 令牌口径 WCAG 对比度（相对亮度，AA 正文门槛 4.5）

| 主题 | 描述 fg（muted） | 纸面 bg | 令牌 CR | r1（ROLE_LINE） | 判定 |
|---|---|---|---|---|---|
| fresh | `#4F7C71` | `#FAFDFB` | **4.60** | 1.44（`#B6DDD2`） | 达 AA（边际达标） |
| classic | `#9A9AA8` | `#2A2A34` | **5.11** | 2.06（`#555A66`） | 达 AA |
| upstream | `#4B5563` | `#FFFFFF` | **7.56** | 7.56（`#4B5563`，原本即达标） | 达 AA |

### 4.3 实机像素采样

- 采样区：fresh / classic 设置页三卡片描述行带（`y≈255-259`，卡片内 `x≈510-950`）。
- 结果：描述行内出现 muted 标称色像素 —— fresh `(79,124,113)=#4F7C71`、classic `(154,154,168)=#9A9AA8`，证实描述行已走 muted 角色而非旧 line 令牌。
- 像素口径说明：CJK 16×16 字模 2×2 加权降采样使笔画存在部分覆盖（50% 混合）像素；按混合色计 CR 偏低（fresh 50% 混合 `#A4BCB6` on 纸面 1.96、classic 50% 混合 `#61616D` on 面板 2.32）。该混合为全 CJK 文本共有渲染特性，r1 正文文字同口径未单列；WCAG 名义对比度以 4.2 令牌口径为准，结论不变。
- **目视**：`audit-crops-r2/fresh-cards-r2.png`、`classic-cards-r2.png` 三句描述（「经典深色界面，保持原有观感」「薄荷奶油配色、圆角与波点壁纸」「复刻上游灰蓝经典窗格与开始菜单」）在纸面上均可读，较 r1 几乎不可见有实质改善。

### 4.4 未改动的相邻项（记录，不算本轮回归）

- `settings.c:893` 卡片上方引导段（「选择个性化主题：点击即刻生效…」）仍用 `ROLE_LINE`；本轮未单独测其 CR，属次级说明文字，留待下一轮一并复核。
- `settings.c:501 / 1122 / 1199` 等其余 `ROLE_LINE` 用法为侧栏/状态/标签行，未在本轮改动范围。

---

## 5. 协调度复核（bold_title 回退非粗后是否显弱）

- **时钟**：upstream 时钟回退非粗后，白字在蓝任务栏上笔画完整、对比充足（标题条/任务栏白字 CR 5.18–6.24），不显细弱；与 classic/fresh 时钟字重一致。
- **标题条**：终端 / 记事本标题非粗后，白字 on 蓝渐变层级仍清楚；未见因变细导致标题与正文混淆。
- **菜单右栏标签**：残留的 `root` / 关机标签仍叠伪粗（见 §3.3）；修复后建议一并确认其字重与右栏列表行（文档/计算机/…）协调。

---

## 6. 残留 P2 与新发现

### 6.1 r1 P2 项状态（本轮帧内可见部分）

| 编号 | 事项 | r2 状态 | 证据 / 备注 |
|---|---|---|---|
| P2-1 | 非 classic 主题下「明暗模式 / 强调色」未置灰，仍呈可操作态 | **未改** | `fresh-settings-p.png`：跟随系统下拉 + 4 色块仍为可操作外观；`settings.c:926-935` 两行未传 disabled。 |
| P2-2 | 菜单首列 16×16 位图图标 1x 缩小后轮廓含糊 | **未改** | `fresh-menu.png`：浏览器/计算器/图片/记事本等图标细节糊成一团；`icons.c:18-119`、`chrome.c:2411-2413`。 |
| P2-3 | 强调色板仍是经典三蓝一红，与 fresh/upstream 色板不协调 | **未改** | 设置页色板 `#4C8DFF / #1E90FF / #3B82F6 / #F85149`（`settings.c:330-332`）；非 classic 时不生效，视觉干扰仍在。 |
| P2-4 | 状态栏中英混排 / 文件名与 intro 行裁切 | **未改** | `upstream-term.png` intro 行右边界裁切；`upstream-notepad.png` 状态栏文件名左裁切；既有问题。 |
| P2-5 | upstream 向日葵头像像素粗糙 | **未改** | `up-avatar.png`：8 瓣黄块 + 棕盘 + 绿叶，边缘锯齿明显；`chrome.c:2442-2459`。 |
| P2-6 | 标题 / 正文字号层级偏弱 | **未改** | 卡片标题与正文同档（`settings.c:910-913`）；菜单分组标题与条目字号差小。 |
| P2-7 | 桌面空态与壁纸样例不足 | **未改** | 本轮帧桌面仍为空目录，无图标排布/选中态可评。 |

### 6.2 新发现

- 无 P0 / P1 级新问题。
- 观察项（不分级）：fresh 设置页卡片描述「薄荷奶油配色、圆角与波点壁纸」名义 CR 4.60 为边际达标，若后续压低纸面明度或提高 muted 灰度，需复测该档不跌破 4.5。

---

## 7. 同类系统对比（一句话）

与 Win11 / macOS / GNOME / KDE 等现代桌面相比，CatOS 在字体平滑度、材质层次、成套图标与控件状态反馈上仍全面低于；与 Haiku / SerenityOS / KolibriOS 等复古自研桌面相比，整体处于「等于 Kolibri、略低于 Haiku/Serenity」区间，三主题可点击切换是相对 Kolibri 的加分项；本轮修复后 upstream 的时钟/标题条可读性追上 r1 fresh/classic 水平，菜单右栏两处标签是唯一仍拖后腿的上游细节。

---

## 8. 本轮未做 / 未决事项

- 未跑全量门禁（`tools/run_g18.sh` / `gate_all.sh`）；本轮 QEMU 仅按探针场景起停，门禁在另一分片自行排队。
- 未修改任何源码；`kernel_v25/**` 的工作区改动均为本轮评审前主代理已落盘的 v2.92.1 修复。
- 未复拍 r1 §6 补拍清单中的 classic 菜单/文件/记事本/终端、浅色 classic、hover/按压态、1024×768、浏览器/图片/计算器/任务管理器窗口；本轮结论只对 §2 帧内可见内容负责。
- #243 偶发花屏/崩溃为已知未闭合 P0，不在本轮审美复审结论内。
