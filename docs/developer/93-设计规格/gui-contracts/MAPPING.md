# GUI 稳定性重构 —— 契约总表与缺陷归因（P0 收口）

> 目的：把「四处散着改」变成「四份契约 + 五刀实施」。本文只做索引与归因，条款正文在
> 同目录 01–04 四份文档；任何后续改动必须先在这里查到它落在哪条条款，否则视为无主改动。
>
> 基线 commit：`ce3e250`（工作树干净）。版本常量 `CATOS_VERSION="2.82"` 不动。

## 0. 四份契约

| 文档 | 一句话职责 | 唯一权威 | 条款前缀 |
|---|---|---|---|
| `01-rect-authority.md` | 谁写 rect：layout 写，paint/input 只读；生效区一次算出 | `layout.c` | R1–R7 |
| `02-layering-opacity.md` | 谁盖谁：z 显式、(layer,z,id) 排序、容器不画不透明底 | `compose.c` / `paint.c` | 02-C1–C6 |
| `03-dirty-marking.md` | 谁标脏：两入口、块级传播、脏区集、光标独立平面、关闭必标 | `compose.c` | D1–D8 |
| `04-focus-instance.md` | 谁归谁：registry、`gui_focus_set` 单点、任务栏订阅、owner | 新增 `inst.c` + `gui_int.h` | 04-C2–C6 |

## 1. 四条稳定性缺陷 → 契约归因（验收硬指标）

| 缺陷（用户可见症状） | 根因 | 缺失条款 | 现状证据 / 症状级补丁 | 修复阶段 |
|---|---|---|---|---|
| 任务栏运行实例按钮被父容器底色盖住 | z 隐式递增：静态子树被 `reorder_z()` 按先序赋 0..n-1，后挂按钮仍是 z=0，排在父容器前，父不透明底后画 | 02-C2.1 / 02-C2.3 / 02-C6.1(R1) | `compose.c:491-501`（reorder_z 全量重赋）、`compose.c:167-181`（平局靠先序）、**补丁** `chrome.c:1274-1283`（按钮 z 跟随父容器） | P2 |
| 半出屏行为三处各自钳制、结果不一致 | 几何收缩在 layout、像素丢弃在 paint、命中限制在 input 各写一份，口径无单一权威 | R3.1 / R3.3 | `layout.c:18-30` `clamp_child`（调用 `layout.c:180/211/231/319`）、`paint.c:65-74` `clip_rect`、`input.c:110-117` `hit_allowed` | P1 |
| close 帧与光标区残留 | 手写 mark_dirty 漏标 + 光标每帧直接画、旧光标矩形未进 damage | D1.1 / D5.1 / D4.1 | 鼠标 `compose.c:385-395`；菜单关闭 `chrome.c:1652-1659` 无并集；`b_remove` `desc.c:213-231` 只标父子树 | P3 |
| 静态实例池 + focus 归属反查 | `terms[4]` 静态 `.bss` 池 + 各组件私有 active 下标 + 单键盘钩子按指针反查 | 04-C2.1 / 04-C3.1 / 04-C3.3 | `term.c:27` `TERM_MAX 4`、`term.c:61` `terms[TERM_MAX]`、`term.c:62` `active`、`term.c:304-353` 反查；`filemgr.c:273-311`、`browser.c:1050-1169`、`notepad.c:212-239` 各一份 | P4 |

**判定**：四条缺陷全部可归因到具体条款编号，P0 通过。

## 2. 实施刀口 ↔ 条款 ↔ 门禁

| 刀口 | 动的地方 | 对应条款 | 收口门禁 |
|---|---|---|---|
| P1 几何单一权威 | `layout.c` 删 clamp、新增 `gui_eff_clip()`；`paint.c`/`input.c` 改读生效区；拖拽/缩放改 setter | R1–R4 | 五门禁 + 半出屏新增断言 |
| 门禁扩组 | `tests/gui_pixel_assert.py` 加「层叠组」「区域组」；`gui_pixel_regress.py` / `gui_drag_probe.py` 参数化 `-vga` | 02-C5.3 / D6 | 新断言在基线上先绿 |
| P2 层叠显式化 | `block.h` 的 z 语义、`compose.c` 排序与 reorder、`chrome.c` 删补丁、容器底规则 | 02-C2 / C4 / C6 | 层叠组断言 |
| P3 区域与合成 | damage 脏区集、块级传播、光标平面、close 必标、clip 栈去上限 | D1–D6 | 区域组断言 + 关窗/光标对照图 |
| P4 实例与所有权 | `inst.c` registry、`gui_focus_set`、任务栏订阅、`terms[]` 迁堆 | 04-C2–C6 | 任务栏按钮/多实例/`MW:term iso=0` |
| P5 ABI 与门禁单一来源 | CE 记录结构单点生成/校验（append-only）、探针 `-vga` 参数化 | 02 §9.4 + `docs/developer/93-设计规格/gui/块化GUI-画布通道ABI.md` | 五门禁 + ABI 偏移自检 |

## 3. 现状散点规模（P0 盘点结果，作为 P1/P3 的删除清单）

| 类别 | 条数 | 主要出处 |
|---|---|---|
| 绕过 layout 直写几何 | 8 组 | `input.c:420-449`、`compose.c:456`、`notepad.c:269`、`browser.c:915`、`settings.c:169`、`chrome.c:1150` |
| paint 侧重复压父框 | 3 处 | `paint.c:1076`、`1114`、`1136` |
| 命中侧自算父框 | 1 处 | `input.c:111-115` |
| 绕过标脏入口直写脏位 | 24 条 | 组件散点，见 03 文档 D8 表（term/browser/filemgr/chrome/notepad/settings/images/canvas/anim/popover/sak） |
| 关闭路径漏并集标脏 | 8 条 | `notepad.c:231`、`term.c:352`、`filemgr.c:310`、`browser.c:869/1163`、`settings.c:154`、`images.c:256`、`canvas.c:259` |
| 隐式 z 分配点 | 4 处 | `term.c:381`、`notepad.c:271`、`filemgr.c:377`、`browser.c:906-913`（浏览器缺这一手） |
| 私有实例池 / active 反查 | 4 组件 | term / filemgr / browser / notepad |

## 4. 红线（贯穿全部刀口）

- `CATOS_VERSION` 不改；CE ABI 只整理来源、不改语义、append-only。
- 不引 GPL/AGPL；大数组不进 `.bss`；8KB 内核栈是硬限。
- `ISO`/`bin` 不入库；不碰 `/home/user/work/catos-iso-build`。
- 每刀独立 commit、可单独回滚、不混功能，收口必附修复前后截图。
- 六项已修功能不得回归：拖动残影、光标刷新、终端/记事本滚动、汉化第一刀、浏览器地址栏、任务栏运行实例按钮。

## 6. 契约冲突裁决顺序（A7.1 追加，2026-11-29）

> 适用：一个缺陷同时挂两条及以上契约时（例：任务栏按钮既涉及 z 序，又涉及容器不透明底把按钮盖住）。本节只规定裁决与拆刀顺序，不改 §1–§5 既有表格。

### 6.1 跨阶段总优先级

**先 P1 几何 → 再 P2 层叠 → 再 P3 脏区。**

- 一刀只消一条线：同一 commit 不允许同时改几何写点（R1）、层叠规则（02-C2/C4）、脏区标脏（D1）三类中的两类及以上代码。
- 拆刀顺序：先落几何权威（坐标/裁剪正确），再图层叠顺序（谁压谁），最后脏区口径（重画哪些矩形）。前一刀未验收不进后一刀。
- 反例（禁止）：看到「按钮被父容器底色盖住」就同时改按钮 z、改容器底色透明、改标脏矩形——三条线混在一刀，无法单独回滚。

### 6.2 P2 内部优先级

**z 序 > 容器底规则。**

1. 先裁决 z 序归属（02-C2：同层绘制序 = layer → z → 树先序，z 由权威入口分配）；
2. z 序明确后，再裁决容器不透明底规则（02-C4：根/桌面/面板/浮层/任务栏五类底色与 padding 例外）。
3. 若同一现象根因在 z 分配错误，不得先靠调底色透明度掩盖（即 `chrome.c:1274-1283` 症状级补丁一类做法）；底色规则让位给 z 序收口。

### 6.3 焦点/实例/ABI 不与上述混刀

- S4 焦点、S5 实例所有权归 P4，S6 ABI 记录归 P5；跨类缺陷按 §6.1 先归 P1/P2/P3 几何与层叠/脏区线，P4/P5 条目单独成刀。
- 不可逆效应（关窗销毁、spawn、写盘、回滚缓冲截断）按 `A7.1-unique-writer-audit.md` §6 清单标注，不与可逆重画状态混在同一收口刀内。
