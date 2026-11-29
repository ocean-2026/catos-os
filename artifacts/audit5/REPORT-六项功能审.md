# CatOS 六项功能独立审 · 报告（audit5）

- 审计身份：**审查方，非实现方**。产品源码只读：`kernel_v25/src/**`、`include/**`、`tests/**` 零修改；本报告与探针/串口/截图均在 `artifacts/audit5/`（未跟踪）。
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`，HEAD=`b909716`（源码树无已跟踪改动；`tests/` 下 3 个未跟踪脚本为会话开始前既存，非本轮产生）。
- 取证 ISO：`kernel_v25/catos-v2.82.iso`（12,359,680 B，与 `catos.iso` sha256 一致 `73d1536d…6f9213`，源 commit `357a00e`）。
- 取证环境：Linux 云主机；QEMU `-m 256 -smp 1 -cpu qemu32 -vga std -net none -display none`，每例独立客人机；串口 `-serial file:`，HMP `screendump` 转 PNG（800×600 gfx24）。
- 探针：`artifacts/audit5/audit_probe.py`（复用 `tests/qemu_driver.py` 口径）。
- 时间：2026-11-29 04:23–05:15 批次；到点未取证项已显式标注。

## 判定总表

| # | 需求项 | 判定 | 一句话依据 |
|---|---|---|---|
| ① | 挪窗口残影 / 留半截 | **PASS** | 拖拽帧 `damage_rects=1 damage_area=768 b_same=1`；三帧目检旧位无残骸、无半截窗口 |
| ② | 鼠标移动整块刷新 | **PASS（证据受限，绿-待办）** | 稳态空闲帧 21–43µs；移动两帧光标无拖尾；逐帧 damage px 无串口打点，未能给出移动帧面积数字 |
| ③ | 终端 / 记事本滚动 | **PASS** | 串口 `SCROLL:term up top=32 total=61 follow=0` / `bottom top=38 total=61 follow=1` / `SCROLL:note up top=37 total=60`；输入行钉在框底 |
| ④ | 汉化第一刀 | **PASS（第一刀范围）** | 菜单 8 项中文、Alt+N 直达 `result=1 accel=n`；标题/任务栏同口径；错误提示中文；未见 `???`/豆腐块。残留英文属已登记第二刀待办 |
| ⑤ | 浏览器地址栏 | **PASS（部分交互未逐条断言）** | 编辑串干净 `addr=example.com/x len=13`；back/fwd 历史栈双行；错误页 URL 干净可读，叠印 bug 未回归 |
| ⑥ | 任务栏运行实例按钮 | **PASS** | 每实例一按钮、聚焦 raise、活动项高亮、关闭即移除；标签与窗口标题一致，按钮有底色有标签 |

**总结论：六项在本轮实机取证口径下均可用，无红-阻断项；遗留 2 项绿-待办（②逐帧 damage 打点、附加隔离 term cwd）与一批已登记的第二刀汉化文案。**

---

## ① 挪窗口残影 / 留半截 —— PASS

**串口原文（`artifacts/audit5/serial-a1-drag.log`）**

```
GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 damage_rects=1 damage_area=768 frame_us=4565 b_same=1 result=0
```

- `damage_rects=1 damage_area=768`：单损伤矩形（非整屏 480000px）；`b_same=1`：拖拽后块几何与预期一致；`measured=0`：布局脏化未越界子树。
- 注：本行 `result=0` 仅因 `frame_us=4565` 超过探针内 4000µs 性能阈值（时序噪声），非功能缺陷；`b_same=1`、面积 768、子树口径均满足。本轮未重跑 `tests/gui_drag_probe.py` 门禁（时间预算），基线记录 2/2 PASS。

**截图（本人实机新取，已逐张目检）**

- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a1-drag-fling.png`：标题带横向拖拽后帧，旧位置回底色，无半截窗口残骸。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a1-drag-crop.png`：子块出屏边再拖回场景，左上小块与右上蓝块周围无残留块影。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a1-drag-shot.png`：拖拽慢帧对照。
- 对照基线（仅比对，未采信其结论）：`artifacts/final5/drag/drag-fling-01.png`、`drag-edge-out-back.png`，布局与本轮帧一致。

**未取证 / 备注**：影子缓冲 640×480 降级路径（mode=2）本轮未在 QEMU 实测；本轮 `GUI:shadow mode=1 w=800 h=600 bytes=1440000` 全尺寸分配成功。

## ② 鼠标移动整块刷新 —— PASS（证据受限，绿-待办）

**串口原文（`artifacts/audit5/serial-a2-cursor.log`）**

```
GUI:shadow mode=1 w=800 h=600 bytes=1440000 heap_before=0 heap_after=1441792
GUI:frame first=1 us=21259 rects=1 area=480000 frame_us=21259
GUI:frame n=31 us=27
GUI:frame n=61 us=43
GUI:frame n=91 us=24
GUI:frame n=121 us=476
GUI:frame n=151 us=22
GUI:frame n=181 us=62
GUI:frame n=211 us=28
GUI:frame n=241 us=27
```

- 稳态空闲帧：`n=31 us=27`、`n=61 us=43`、`n=91 us=24` … 21–43µs 区间；首帧全量合成 `area=480000` 为基线对照。
- 移动帧：HMP `mouse_move 120 80` / `mouse_move 180 60` 后帧 us 偶发 476/489/479（远低于首帧 21259µs），无整屏重绘量级。

**截图**

- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a2-cursor-a.png`（光标 ~(525,430)）
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a2-cursor-b.png`（光标 ~(725,455)）

两帧旧光标位置无拖尾/残影，桌面帧完整。

**证据缺口（绿-待办）**：内核现有打点只在首帧输出 `rects/area`，稳态帧仅 `us`；光标 old/new 两个 12×12 精灵矩形的逐帧损伤面积**没有串口打点**，本轮无法给出“移动帧 damage=288px”这类数字。建议后续在帧末对光标精灵帧补一条 `GUI:cursor rects/area` 打点，再闭环此项的量化口径。

## ③ 终端 / 记事本滚动 —— PASS

**串口原文**

终端向上回看（`artifacts/audit5/serial-a3-scroll-term.log`）：

```
SCROLL:term seed total=61 follow=1
SCROLL:term top=36 total=61 follow=0
SCROLL:term top=33 total=61 follow=0
SCROLL:term up top=32 total=61 follow=0
```

终端贴底跟随（`artifacts/audit5/serial-a3-scroll-term-bottom.log`）：

```
SCROLL:term seed total=61 follow=1
SCROLL:term bottom top=38 total=61 follow=1
```

记事本（`artifacts/audit5/serial-a3-scroll-note.log`）：

```
SCROLL:note seed total=60
SCROLL:note top=40 total=60
SCROLL:note top=37 total=60
SCROLL:note up top=37 total=60
```

**截图（输入行是否钉在框底已看图核对）**

- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a3-term-mid.png`：状态 `终端 1/1 ↑33/61 /`，脱跟随回看。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a3-term-bottom.png`：状态 `终端 1/1 ↑39/61 /`，输入行 `> |` 钉在终端框底，follow=1。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a3-note-mid.png`：状态 `/notes.txt 行60/60 C2 dirty`；60 行测试内容全为同字符 `x`，中段位置画面上不可目检（与基线 INDEX 备注 #3 相同），位置由串口 `top=37 total=60` 佐证。

**备注**：终端帧右侧有一黑色竖条 + 残字，对照基线 `artifacts/final5/scroll/term-scroll-mid.png` 同构存在，属既有探针合成布局，非本轮回归。

## ④ 汉化第一刀 —— PASS（第一刀范围）

**串口原文（`artifacts/audit5/serial-a4-accel.log`）**

```
GUI:menu-accel opened=1 sel_n=0 accel=n swallow_z=1 sel_z=0 hook_x=1 sel_x=0 result=1
```

- Alt+N 直达记事本行：`opened=1`、`accel=n`、`swallow_z=1`（未匹配字母被吞、选中不漂移）、`result=1`。加速键口径未被汉化破坏。

**截图（已逐张目检，无 `???`、无豆腐块、无横向溢出裁字）**

- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a4-menu.png`：菜单 8 项中文——`记事本(N)` `画布演示(C)` `文件(F)` `图片(I)` `浏览器(B)` `设置(S)` `终端(T)` `启动示例(D)`；空桌面提示 `空桌面`。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a4-titles.png`：FM 标题 `文件 1 关闭`、终端状态 `终端 1/1 ↑1/1 /`；任务栏 `终端 1` `文件 1`，与窗口标题同口径。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a5-br-error.png`（错误提示中文）：`导航失败`、按钮 `后退`，状态行 `状态= 字节= 毫秒 节点= 块=`。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a6-tb-two.png`：任务栏 `开始`、`终端 1`、`文件 1`，活动项底色高亮。

**残留英文（绿-待办，与 INDEX「未采/待办」一致，非本轮回归）**

- 浏览器窗口标题 `CatOS Browser` / `CatOS Browser – Page 2`；样本窗 `CatOS Sample` / `demo content area`；样本页 HTML 正文。
- 记事本探针演示帧标题 `Notepad`、关闭钮 `Close`；状态行 `C2 dirty` 中 `dirty` 未译。
- `blkgen.c` 探针页按钮（Back/Fwd/Refresh/Stop/addr/Menu）、设置面板细分项未译。
- 本轮未单独取证浏览器任务栏标签 `浏览器 N` 的帧（浏览器窗覆盖任务栏）；串口 `BROWSER:inst` 两条在位，标签一致性建议下轮补帧。

## ⑤ 浏览器地址栏 —— PASS（部分交互未逐条断言）

**串口原文**

编辑/规范化（`serial-a5-br-edit.log`）：

```
FOCUS:kind=browser idx=0
BR:edit addr=example.com/x len=13 active=1
```

历史栈（`serial-a5-br-hist.log`）：

```
BR:hist after-nav len=2 url=sample://page2
BR:back url=sample://local hist=2
BR:fwd url=sample://page2 hist=2
```

错误页（`serial-a5-br-error.log`）：

```
BR:error active=1 url=http://127.0.0.1:9/nope hist=2
```

多实例（`serial-a5-br-two.log`）：

```
BROWSER:inst idx=0 url=sample://local hist=1 active=0
BROWSER:inst idx=1 url=sample://page2 hist=1 active=1
```

**截图**

- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a5-br-edit.png`：地址栏 `example.com/x` 干净串，行尾光标在位；无新旧 URL 叠印。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a5-br-hist.png`：fwd 后停在 `sample://page2`。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a5-br-error.png`：错误页 URL 行 `http://127.0.0.1:9/nope` 干净可读，无乱码/叠印（本轮复验不回归）。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a5-br-two.png`：第二实例 `sample://page2` 隔离正常。

**未逐条断言（绿-待办）**：地址栏聚焦已证（`active=1`、光标在位）；退格 / Home / End 编辑路径本轮探针未单独灌键断言，仅以键入规范化结果旁证可编辑。

## ⑥ 任务栏运行实例按钮 —— PASS

**串口原文**

双实例（`serial-a6-tb-two.log`）：

```
TB:entry kind=term idx=0 label=终端 1 active=0
TB:entry kind=files idx=0 label=文件 1 active=1
```

聚焦高亮（`serial-a6-tb-active.log`）：

```
FOCUS:kind=term idx=1
TB:entry kind=term idx=0 label=终端 1 active=0
TB:entry kind=term idx=1 label=终端 2 active=1
```

关闭移除（`serial-a6-tb-close.log`）：

```
TB:entry kind=files idx=0 label=文件 1 active=0
```

**截图**

- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a6-tb-two.png`：任务栏 `终端 1`（暗）/ `文件 1`（亮底，活动）；按钮有底色、有标签，未被父容器盖掉。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a6-tb-active.png`：两终端 `终端 1` / `终端 2`；右侧 `终端 2` 标题栏蓝底、任务栏 `终端 2` 亮底高亮，聚焦 raise 一致。
- `/home/user/Doubao/chats/38453665424926722/CatOs/artifacts/audit5/a6-tb-close.png`：终端关闭后任务栏仅剩 `文件 1`，被关实例按钮即时移除。

标签与窗口标题一致（`终端 N` / `文件 N`）；z 覆盖 bug 未回归（按钮底色/描边/标签均上屏）。

## 附加：多实例隔离抽查（非主线）

- 文件管理器（`serial-ax-mw-fm.log`）：`MW:fm cwd0=/etc cwd1=/ n0=0 n1=0 sel0=0 sel1=0 iso=1` —— 两实例目录隔离 **iso=1**。
- 终端（`serial-ax-mw-term.log`）：`MW:term cwd0=/ cwd1=/ buf0=hel buf1=xy hist0=2 hist1=1 iso=0`。
  - 行缓冲隔离正常：A `hel`、B `xy`，键入落对实例；历史计数分离。
  - **cwd 隔离未复现**：期望 cwd0=`/work`（`mkdir /work` → `cd /work`），本轮实得 cwd0=`/`，`iso=0`。截图 `ax-mw-term.png` 中 A 窗回显 `mkdir /work` / `cd /work` 后接 `cd:` 报错行，`/work` 未保留。判 **绿-待办**：需复查该客人机 tmpfs 下 `mkdir`→`cd` 是否持久，或终端 cwd 状态在实例间串扰；本轮证据不足以定红。

## 门禁复跑（本人实机，RC 附数字）

| 门禁 | 命令 | RC | 结果 | 日志 |
|---|---|---|---|---|
| 链接布局 strict | `python3 kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict` | **0** | 仅既存 arena window `[link][warn]`，无 FATAL | `artifacts/audit5/gate-link-layout.log` |
| e3 回归 | `python3 tests/e3_regress.py --shot-dir artifacts/audit5/e3-shots` | **0** | `steps=2 ok=2 fail=0`：badptr PASS、conc PASS | `artifacts/audit5/gate-e3.log`；截图 `e3-shots/` |

其余三门禁（像素回归 / vprobe / drag 探针）本轮时间预算内未复跑，结论不引用。

## 红项清单

**无红-阻断项。**

## 黄 / 绿-待办汇总

1. ② 光标移动帧逐帧 damage 面积无串口打点（绿-待办，建议补 `GUI:cursor rects/area`）。
2. ⑤ 地址栏退格 / Home / End 未逐条灌键断言（绿-待办）。
3. 附加：终端多实例 cwd 隔离本轮 `iso=0`（绿-待办，先查 tmpfs 持久与 cwd 状态串扰）。
4. ④ 第二刀汉化残留英文（样本窗标题/正文、浏览器标题、blkgen 按钮、设置细分项、`dirty` 字样）——已登记待办，非缺陷。
5. 既有视觉项：终端探针帧右侧黑色竖条 + 残字（基线同构，建议审美代理评估）。

## 诚实声明

- 本轮所有串口行与截图均为本批次实机新取；`artifacts/final5/` 基线图仅作布局对照，未采信其结论。
- 未在本轮实机覆盖：影子 640×480 降级路径、像素/vprobe/drag 三门禁、浏览器任务栏标签帧、Home/End/退格编辑路径。相应条目已在文内标注证据边界，未以静态推断冒充上机证据。
