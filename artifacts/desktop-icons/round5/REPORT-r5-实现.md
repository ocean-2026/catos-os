# CatOS v2.82 R5 实现 + 缺陷清收 · 收尾报告（未完成项诚实标注）

- 基线 HEAD：`955b385`（term.c t_render 动态输入行逻辑，未回退）
- 报告时点 HEAD：**仍为 `955b385`**——本轮改动均未 commit（见末尾「提交状态」）。
- 内核 PE：`kernel_v25/build/kernel.pe`；ISO：`kernel_v25/catos.iso`。
- 四项门禁（最近一次全绿，见说明）：strict RC=0、e3 2/2、像素 6/6 RESULT=PASS、vprobe 10/10。

## 〇、第二批收尾结论（H11 / B / C / D2，HEAD `264d441`，已 push main）

### 提交记录
| commit | 条目 |
|---|---|
| `a7fea69` | H11：拖动窗口/滚动条只标脏被拖块与旧矩形，旧位由损伤矩形底色补齐 |
| `264d441` | 修复扩展名识别跳过点号本身（.ce/.exe/.txt/.bmp 分类） |
| `8d1cddc` | B 拖拽+持久层、C on_dblclick 接线、D1 空桌面居中（第一批） |
| `24de306` | D3 browser 文本池游标 n+1（第一批） |
| `e1d3e5f` | R5 探针 tests/desk_r5_probe.py（第一批） |

### 门禁（最终干净重建后复跑，全绿）
strict RC=0；e3 2/2；像素 6/6 RESULT=PASS；vprobe 10/10。

### H11 拖动损伤收窄 — 完成，H12 未做
- 改动：`input.c` 窗口拖动与滚动条 thumb 两处，由「整树标脏根块」收窄为只标脏被拖块子树；旧矩形由 compose 第一遍按 `has_old` 回推并入 damage，`dmg_add_pad` 已含阴影外扩；损伤矩形内先填底色再重绘相交节点。
- 验收：`gui_drag_probe.py` 2/2 PASS；像素 regress drag 组 old-rect 断言 PASS（6/6）；内核 `gui drag` 探针 `damage_area=768`（120×80 面板 旧∪新 量级），`b_same=1`。
- 证据：`artifacts/desktop-icons/round5/h11/drag-before.png`、`h11/drag-after.png`。
- H12（影子缓冲）：**未做**。H11 后逐帧与 old-rect 像素断言未见拖出残影/背景先出中间态，判定 H11 已足够；未上 1.44MB 影子缓冲。
- 备注：真实桌面拖动帧的 damage area 探针仅在首帧/每 30 帧打点，未抓到拖动中途帧的全屏面积对比；合成探针面积已落在窗口量级。

### B 跨重启持久化 — 客内往返通过；固定镜像两次开机位置保持，已闭环（探针层修正）
- 根因（此前「重开回兜底列」的假象）：测试驱动 `qemu_driver._stage_image` 每次开机把 raw 镜像复制到 per-process `/tmp` 暂存目录，进程退出时 atexit 删除；第二次开机重新从原始种子镜像拷贝，写入从未跨暂存保留。与内核落盘链路无关。
- 验证：改用固定 `/tmp/persist-six.img`、两次开机之间 QEMU monitor `quit` 优雅收尾。第一趟 `gui r5desk`：`before=(640,64) after=(160,160) saved=(160,160) reload=1 result=1`；宿主镜像内可搜到布局行 `docs/ 160 160`；第二趟同一镜像重开，docs 脱离兜底右列、落在保留位置（`desk-persist-reopen.png`）。
- 证据：`desk-persist-reopen.png`、`serial-persist-1.log`、`serial-persist-2.log`。
- 持久层：单文件 `/etc/desktop.layout`，行格式 `name x y`；容量 FS_DATA_MAX=4096B，6 条目远低于上限；追加满则本条位置不落盘、保留内存几何降级。`create_path` 不递归建父目录，`/etc` 由种子盘预置。

### C 双击 .ce/.exe — 扩展分类根因已修；双击走 run 路径 rc=0；CE 真启动输出未留证（部分闭环）
- 根因（本轮定位并修复）：`desk_ext_is` 取扩展名时 `e = name + dot` 把点号本身纳入比较，首字符 `.` 与扩展名首字母恒不匹配，导致 **所有** 扩展名判定失败（.ce/.exe/.txt/.bmp 均被误判为未知）。修为 `name + dot + 1`（commit `264d441`）。
- 实机：宿主侧把真实 `hello.ce`（CE01，312B）播种进 `/Desktop/hello.ce`，`gui r5dbl` 识别 `idx=0 name=hello.ce`，双击派发 `GUI:desk dbl run=/Desktop/hello.ce rc=0`。
- 证据：`desk-dblclick-ce.png`、`serial-r5dbl.log`。
- **未闭环**：串口未抓到 CE 的 `spawn/exited` 记录，`Hello from CE!` 输出未出现在串口（GUI 模式下 CE 控制台写未镜像到串口，或 spawn 静默失败，待核）；单击契约（txt→记事本、目录→FM）本轮未单独回归，由像素 regress files/notepad 组间接覆盖。
- 下一步：用一个自绘窗口的 GUI CE（如 gfxdemo/spinner）做视觉留证；在 `task_spawn_ce` 成功/失败路径补串口 spawn/exited 打点。

### D2 左下 (32,505) 灰底残块 — 未复现，根因未定
- files 场景全树转储 58 块（id/kind/parent/rect/layer/z/overflow/vis/text），审计 zero=0、overflow=0；无任何块落在 x≈32、y≈505。
- 唯一 16×16 小位图：`id=8 par=5 kind=6 x=68 y=125 w=16 h=16`，属「CatOS Sample」演示面板内置占位缩略图（合法，非游离残块）。
- 候选：旧 clip-audit/files.png 中的小方格即该演示占位图；(32,505) 残块可能来自更早构建或某未在 vprobe 盘复现的种子场景。
- 下一步假设：在出现残块的具体种子场景下复跑全树转储，按坐标反查；核对是否为未释放的临时位图块/画布残留。


## 一、逐项结论

### A. 终端标题栏 Close 靠右（声明式布局）— 代码完成，有截图
- 问题：标题栏 Close 未贴右边距，靠左随文本排列。
- 根因/位置：`kernel_v25/src/gui/term.c` `t_build()` 标题行（约 262–272 行）：原 `b_row` 未声明主轴分列，Close 块随文本自然排列。
- 修法：标题行 `title.align_main=ALN_SPACE_BETWEEN`、`align_cross=XALN_CENTER`；标题文本单独 spec（`role_bg=ROLE_NONE`），Close 保持固定 56 宽。无写死坐标，参照 settings.c 左标签+右 Close 分列写法。
- 证据：`artifacts/desktop-icons/round5/term-title-close.png`——"Terminal 1" 在左、"Close" 贴标题栏右缘。
- 串口：`GUI:r5term opened=1`（`serial-r5term.log`）。
- commit：未提交。

### B. 桌面图标自由拖拽 + 位置持久化 — 布局渲染完成；拖拽落盘持久化 **未打通（降级/未完成）**
- 已完成：
  - 桌面条目由旧「col_id 纵向列」改为根块下独立条目块；兜底几何显式 `x/y + moved=1`（根是 STACK 布局，只认 moved 绝对几何）。
  - 条目 `DRAG_FULL + BOUND_PARENT`，`on_click/on_dblclick/on_drag` 挂条目；持久层 `/etc/desktop.layout`，行格式 `name x y`，按名匹配（精确 + 大小写不敏感兜底），无记录走右侧纵向列兜底。
  - 渲染正常：`artifacts/desktop-icons/round5/desk-r5.png` 六图标+标签右列排布，条目无多余面板底框。
- **未打通（核心遗留）**：拖拽结束回调 `desk_item_drag`（`chrome.c` 约 822 行，phase 2 落盘）在探针注入流程中**未被触发**。
  - 探针 `gui r5desk` 实测：`before=(640,64) after=(160,160) moved=1`（块在内存内被拖动成功），但 `saved=0 reload=0 result=0`；`/etc/desktop.layout` 未写入；重开桌面 `desk-drag-reopen.png` 条目回到兜底右列。
  - 探针块属性核验：`z=0 layer=200 dragmode=2 ondrag=1 onclick=1 ondbl=1 bleed=0`（回调指针已挂上、拖拽模式正确、未被硬禁拖）。
  - **已排除的假设**：
    1. 非 spec 未拷贝：desc.c 已镜像 `drag_mode/drag_bounds/on_drag/on_dblclick`，探针读出 ondrag=1。
    2. 非硬禁拖：layer=LAYER_WORK、bleed=0，无 `GUI:warn dragdeny`。
    3. 非内存拖拽失效：块几何确实从 (640,64) 移到 (160,160)。
  - **定位到的疑点（下一步）**：`input.c on_release()` 进入时 `drag_block` 为 0——临时在 release 入口加的 `GUI:rel id=.. ondrag=..` 探针行**未出现**，说明 `on_drag_move` 之后、`on_release` 之前 `drag_block` 被清空，或 release 路径拿到的拖拽句柄与 move 阶段不一致；phase-2 `on_drag` 回调因此拿不到块。需在 `on_press` 拖拽赋值、`on_drag_move`、`on_release` 三处核对 `drag_block` 生命周期（是否被滚动条 `sb_drag_target()`、双击配对或状态重置提前清掉）。
  - 持久层代码（`desk_layout_load/save/parse/lookup`）已就位，但在落盘链路打通前无法实机验证读回。
- 证据：`desk-r5.png`（兜底布局）、`desk-drag-after.png`（内存内拖到 160,160）、`desk-drag-reopen.png`（重开未保持，即缺陷现象）；串口 `serial-r5desk.log`。
- commit：未提交。

### C. 双击运行 .ce/.exe — 代码接线完成；**实机双击留证未做（未完成）**
- 修法/位置：
  - `input.c`：双击判定（DBLCLICK_MS=450，位移阈值 4，时间源 `uptime_ms()`；发生过超阈值拖拽的手势不参与配对；配对锚点取解析后的 on_dblclick 祖先，避免两次命中叶子分别是图标/标签导致配对失败）。
  - `block.h`（spec + struct）、`desc.c`（apply_spec 镜像）三处同序新增 `on_dblclick`。
  - `chrome.c desk_icon_dblclick`（约 790 行）：`.ce/.exe` 拼 `/Desktop/<name>` 走 `run <path>` 复用 `shell_ssh_exec_line`；目录→FM；其余类型双击等同单击。
- **未做成**：未在实机播种 `.ce` 双击留证；`gui r5dbl` 探针已写好但本轮未运行（预算耗尽前未跑）。单击契约（txt→记事本、bmp/ppm→看图、目录→FM、未知无副作用）本轮未回归。
- commit：未提交。

### D. 遗留缺陷清收

#### D1. 空桌面灰条裁剪 — 已修，有截图
- 根因：`chrome.c build_desktop_icons` `n==0` 分支原为 `spec_panel(96×16)` 带 ROLE_PANEL 底，被列宽裁剪成后 3 字母。
- 修法：纯文字块 `role_bg=ROLE_NONE`、`bg=INHERIT_COLOR`、自然宽，根 STACK 布局下走 `align_main=ALN_CENTER + align_cross=XALN_CENTER` 居中。
- 证据：`artifacts/desktop-icons/round5/desk-empty-r5.png`——"Empty" 居中、纯白无底条；像素门禁 check0 由 FAIL 转 PASS。

#### D2. 左下 ~(32,505) 12×16 灰底 ??? 半截残块 — **未定位（未完成）**
- 已排除假设：七组件 `gui audit` 几何审计 zero=0 / overflow=0，当前 harness 未复现游离块；非 clamp 放宽问题（clamp 未改动）。
- 线索/下一步：旧 `files` 场景左下角曾见一块游离深色矩形（`clip-audit/files.png`）；下一步可在 `audit_walk` 附近加临时全树转储，按坐标 (32,505) 反查块 id/kind/父子归属，定位后移除临时转储。

#### D3. browser 零宽文本越界 — 已修，审计清零
- 根因：`browser.c pool_put`（约 147–157 行）写入串尾 NUL 后游标按 `n` 推进（漏 +1），下一次追加覆盖上一条 NUL，块文本读出累计尾巴、度量口径错乱（实测 id=40 父 (124,181,552,16) 子 (678,181,0,16) 右越 2px）。
- 修法：游标按 `n+1` 推进，每条串独立 NUL 终止；容量上限同步改为 `n+1`。
- 证据：串口 `GUI:audit comp=browser zero=0 overflow=0`（`serial-audit-browser.log`）。

#### D4. 终端两会话 cwd·缓冲隔离 — 核实为非结构体共享；注释对齐
- 探针 `gui term`：`count=2 cwd0=/ cwd1=/work iso=1 help=1 lang=1 result=1`（`serial-term-isolate.log`）。cwd/行缓冲/历史/输入行每槽独立，`t_exec` 写槽位正确。
- 此前只读 ROM 种子盘（disk=None）上看到 cwd1=/，是 FS 只读导致 `mkdir/cd /work` 失败，非会话共享。
- 唯一真问题：头注释与 close 注释原写「缓冲跨关闭保留，重开续上」，与实际（重开清空 ring/hist/line，仅保留 cwd）不符；已改注释对齐实际行为（`term.c` 约 9 行、约 322 行）。

## 二、门禁记录

| 门禁 | 命令 | 结果（最近一次全绿） |
|---|---|---|
| strict 链接布局 | `python3 tools/check_link_layout.py build/kernel.pe --strict` | RC=0（仅有既存 arena-window 告警，非错误） |
| E3 回归 | `python3 tests/e3_regress.py` | 2/2 PASS（`steps=2 ok=2 fail=0`） |
| 像素回归 | `python3 tests/gui_pixel_regress.py` | 6/6 `RESULT=PASS` |
| vprobe | `python3 tests/vprobe_regress.py` | 10/10 PASS（`steps=10 ok=10 fail=0`） |

> 注意：上述全绿是在**加入 r5desk/r5dbl/r5term 探针与临时调试串口打印之前**的构建上跑的。探针化之后的最新 ISO 仅完成编译（`OK -> catos.iso`），**未重跑四项门禁**；收尾提交前必须在干净构建上重跑全部门禁。
> 门禁日志：`artifacts/desktop-icons/round5/gates/{e3-r5.log, gui-pixel-r5.log, vprobe-r5.log}`。

## 三、截图与串口绝对路径

- `artifacts/desktop-icons/round5/term-title-close.png`（A）
- `artifacts/desktop-icons/round5/desk-r5.png`（B 兜底六图标布局）
- `artifacts/desktop-icons/round5/desk-drag-after.png`（B 内存内拖拽后，未持久化）
- `artifacts/desktop-icons/round5/desk-drag-reopen.png`（B 重开未保持，缺陷现象）
- `artifacts/desktop-icons/round5/desk-empty-r5.png`（D1）
- `artifacts/desktop-icons/round5/desk-dblclick-ce.png`（C，**未生成**——r5dbl 未跑）
- 串口：`serial-r5term.log`、`serial-r5desk.log`、`serial-r5desk.log.reopen`、`serial-audit-browser.log`、`serial-term-isolate.log`、`serial-six.log`、`serial-empty.log`（同目录）

## 四、未做成 / 降级 / 下一步

1. **B 持久化未打通**（最高优先）：`on_release` 时 `drag_block` 为 0，phase-2 落盘回调未触发。下一步核对 `drag_block` 在 press→move→release 间的生命周期，排查是否被滚动条拖拽目标、双击配对状态或 `gui_input_reset` 提前清空。打通后重跑 `gui r5desk`，要求 `saved=1 reload=1 result=1`，并补真实重启重开截图。
2. **C 双击未实机留证**：播种 `/Desktop/hello.ce`，跑 `gui r5dbl`，串口应见 `GUI:desk dbl run=/Desktop/hello.ce rc=..`；补 `desk-dblclick-ce.png`；回归单击契约。
3. **D2 残块未定位**：七组件审计干净；下一步 files 场景全树转储按坐标反查。
4. **探针/调试打印待清理**：`chrome.c` 的 `GUI:desk drag-end`、`GUI:desk layout save rc=`、`GUI:r5desk dbg`，`input.c` 的 `GUI:rel id=` 均为临时诊断输出，落盘前移除；`tests/desk_r5_probe.py` 为新增取证脚本。
5. **提交纪律待执行**：A/B/C/D 应各自独立中文 type commit 并 push `origin refs/heads/main:refs/heads/main`；当前全部改动未提交。`artifacts/`、ISO、bin 不得入库。B 在持久化打通前不宜作为完整功能提交。

## 五、改动源码（均未 commit）

- `kernel_v25/include/gui/block.h`（on_dblclick 三处同步之一）
- `kernel_v25/src/gui/desc.c`（apply_spec 镜像 on_dblclick）
- `kernel_v25/src/gui/input.c`（双击判定 + 临时 release 诊断）
- `kernel_v25/src/gui/chrome.c`（B 布局/拖拽/持久层、C 双击、D1 空桌面、r5 探针族 + 临时诊断）
- `kernel_v25/src/gui/browser.c`（D3 pool_put NUL 游标）
- `kernel_v25/src/gui/term.c`（A 标题分列、D4 注释对齐）
- `tests/desk_r5_probe.py`（新增取证探针）

---

## 六、R5 桌面审美 P0 修复（2026-11-28，commit d286a12）

### 6.1 改动
- **P0-1r 标签去底色条**：`chrome.c` 桌面条目标签块 `lb` 补 `role_bg=ROLE_NONE; bg=INHERIT_COLOR`（照抄空态块写法），标签不再带 `ROLE_PANEL` 横条。
- **P0-2 图标墨迹撑框**：`block` 新增内部标志 `icon_fit`（`block.h` 字段 + `desc.c create_block` 默认 0，不入 blk_spec / CE ABI）。`icons.c icon_draw`：标志=1 时先扫源 16×16 墨迹 bbox，再按块 w/h 最近邻非整数映射撑满块框；标志=0 保持旧整格 2× 居中路径不变（标题栏/菜单/对话框图标 0/1/2/5/6/7 复用同绘制，像素未动）。仅桌面条目 `b_icon` 后置 `icon_fit=1`。
- **P1-2 间距收紧**：`item.gap` 4→1；图标墨迹底→标签墨迹顶实测 2–4px。
- **P1-3 空态文案**：`Empty` 保持英文。文本后端把非 ASCII 降级为 `?`（B3 已实测记录，p13 #117），改中文会显示 `???`；**文案语言受文本后端 CJK 限制，维持英文，已登记为设计约束**，本轮未硬改中文。

### 6.2 取证数字（PIL 解析 screendump PPM，右列 x≥600）
深色 `desk-final.ppm`（bg 30,30,38 / 图标 accent 76,141,255 / 标签 232,232,236）：

| 条目 | 图标 bbox | 墨迹像素 | 墨迹占 bbox | 图标-标签间距 |
|---|---|---|---|---|
| docs(目录) | 32×32 | 376 | 36.7% | 4px |
| notes.txt | 32×32 | 416 | 40.6% | 4px |
| photo.bmp | 32×32 | 416 | 40.6% | 4px |
| 项目验收… | 32×32 | 416 | 40.6% | 2px |
| 报告v2-Fi… | 32×32 | 416 | 40.6% | 2px |
| readme-ab… | 32×32 | 416 | 40.6% | 4px |

- 图标 bbox 宽高均 32px（≥28px 达标）；bbox 占满 32×32 块框（100%）。墨迹为线性轮廓笔画，像素填充率 36.7–40.6%（轮廓字形固有稀疏，非整块实心）。
- 标签行底色残留：六条目标签带内除背景 (30,30,38) 与标签墨色 (232,232,236) 外，**非背景非墨色像素 = 0**；旧 `#2A2A34` 横条已不可见。
- light `desk-final-light.ppm`（bg 236,236,241 / accent 37,99,216 / 文字 24,24,32）：图标 bbox/墨迹数/间距与深色逐项一致（墨迹总数 2456 两主题相同），标签同样零底色残留。

### 6.3 门禁（clean 重建后）
- `check_link_layout.py --strict` RC=0；E3 2/2；`gui_pixel_regress` 6/6 PASS；vprobe 10/10；`gui_drag_probe` 2/2 PASS。
- 像素回归 6/6 是旧整格 2× 图标路径未回归的隔离证据。

### 6.4 产物
- `artifacts/desktop-icons/round5/desk-final.png`（六条目：目录/txt/bmp/纯中文长名/中英混排/ASCII 长名）
- `artifacts/desktop-icons/round5/desk-final-empty.png`（空态 "Empty" 居中）
- `artifacts/desktop-icons/round5/desk-final-light.png`（light 令牌同屏）
- 探针：`tests/desk_r5_final.py`；串口 `serial-final-six.log` / `serial-final-empty.log` / `serial-final-light.log`

### 6.5 本轮未做（记入下一轮）
- **P1-1 hover/选中态**：复审判断 ≥30 分钟且命中叶子问题需改 `input.c` 命中链，本轮时间不足，顺延下一轮。
- 图标轮廓笔画填充率 37–41%：若审美仍要求更高实心占比，需换更粗/实心的内置字形位图（改 ICON_GLYPH，属素材层，非本轮几何改动）。

---

## 7. A7.6 BOUND_LOOSE 宽松出屏档 + P1-1 桌面 hover/选中态

基线 HEAD=`e61e8aa`；两段独立 commit。CE ABI / blk_spec 未动；artifacts/ISO/bin 不入库。

### 7.1 A7.6 `BOUND_LOOSE` 宽松出屏档

- **枚举**：`block.h` 拖拽绑定枚举新增 `BOUND_LOOSE=3`（与 FREE/PARENT/SCREEN 同枚举，内部字段，不入 ABI）。
- **夹紧语义**（`input.c on_drag_move`，插在 `BOUND_SCREEN` 分支之后）：标题条高 `th=min(h,24)` 必须在屏内（`ny≥0`、`ny+th≤GFX24_H`）；水平至少留 6px 可见（`nx≥-(w-6)`、`nx≤GFX24_W-6`）；块其余部分允许出屏。`BOUND_SCREEN` 整窗夹紧、`BOUND_PARENT` 父框夹紧与默认路径代码一字未改。
- **声明面**：仅桌面条目容器（`chrome.c build_desktop_icons`）由 `BOUND_PARENT` 改为 `BOUND_LOOSE`；示例窗口/面板保持 strict。
- **验收（探针 `gui loose`，自建 96×52 loose 块，串口 `serial-loose.log`）**：
  - 左上拖出屏：`lx=-90`（=-(96-6)，左缘出屏、留 6px）、`ly=0`（标题条贴顶在屏内）；
  - 右下拖出屏：`rx=794`（=800-6，留 6px）、`ry=576`（=600-24，标题条底边在屏内）；
  - `partial=1`（左缘为负，确实部分出屏，非整窗夹紧），`result=1`。
  - 注：`lx` 经 `ser_dec` 按无符号打印，`4294967206` 即 `-90`。
- **strict 对照**：`gui drag` / `gui deny` 探针 2/2 PASS，整窗夹紧行为与改动前一致。
- 探针：`tests/gui_loose_probe.py`。

### 7.2 P1-1 桌面图标 hover + 选中态

- **根因**：命中解析返回最深叶子（图标/标签），叶子无 `drag_mode`，`paint.c` 既有 `(resize_dir || drag_mode==DRAG_FULL)` hover 描边不成立；且缺选中索引字段。
- **实现（不改命中链、不改单击打开契约、不引入新 ABI）**：
  - 内部运行时状态 `desk_sel`（-1=无选中，`chrome.c` 静态变量，不入 blk_spec/CE ABI）。
  - 条目容器挂 `render` 自绘回调 `desk_item_render`：回调内用 `gui_hover_target()` 沿父链判定 hover 是否落在本子树，用 `desk_sel` 判选中；命中仍走既有 leaf。
  - **hover**：`ROLE_BORDER` 令牌 1px 细描边；**选中**：`ROLE_ACCENT` 令牌 2px 描边 + `ROLE_PANEL` 淡底。颜色全部取活动令牌，dark/light 对版，无硬编码 RGB。
  - 单击切换选中：再点同一条目取消、点其它条目改选；随后仍走原有 `desk_open_entry`，单击打开契约不变。点桌面空白（背景块 `on_click=desk_blank_click`）取消选中，不触发任何打开动作。
  - hover 目标切换时，在 `input.c` hover 更新处给旧/新目标及其祖先（到根的直接子层为止）补 `dirty_paint` 损伤标记——只补脏位，不改命中链；A7.2 armed/阈值拖拽判定保持原样，拖拽不误判为点击。
- **功能验收（探针 `gui hsel`，串口 `serial-hsel.log`）**：`hov_in=1`（hover 命中落在条目 0 子树内）、`sel1=0`（单击后选中索引 0）、`sel2=-1`（点空白后取消；无符号回绕 `4294967295`）、`result=1`。
- **像素自测（PIL，右列条目区 580..800 / 0..200）**：

  | 截图 | 角色 | 令牌 RGB | 像素数 | 包围盒 |
  |---|---|---|---|---|
  | desk-hover.png（dark） | hover 细描边 | `0x555A66`(border) | 282 | [640,64,735,115]（条目 96×52） |
  | desk-selected.png（dark） | 选中淡底 | `0x2A2A34`(panel) | 3548 | [642,66,733,113] |
  | desk-selected.png（dark） | 选中描边 | `0x4C8DFF`(accent) | 1588（含图标墨迹） | [640,64,735,199] |
  | desk-selected-light.png（light） | 选中淡底 | `0xDDDDE6`(panel) | 3548 | [642,66,733,113] |
  | desk-selected-light.png（light） | 选中描边 | `0x2563D8`(accent) | 1588（含图标墨迹） | [640,64,735,199] |

  - hover 条目无 panel 淡底残留；选中条目同时具备 accent 粗描边与 panel 淡底，与 hover 细灰描边可区分。
- **门禁（clean 重建后）**：`check_link_layout.py --strict` RC=0；E3 2/2；`gui_pixel_regress` 6/6 PASS；vprobe 10/10；`gui_drag_probe` 2/2 PASS。像素回归 6/6 证明既有标题栏/菜单/对话框图标绘制路径未受影响。
- **产物**：`desk-hover.png`、`desk-selected.png`、`desk-selected-light.png`；探针 `tests/desk_hsel_probe.py`（功能自检）、`tests/desk_hsel_shot.py`（截图）。

### 7.3 已排除假设 / 未做（记入下一轮）

- 未改 leaf 命中解析链；未动 `blk_spec` / CE ABI；未改 `icons.c` 全局图标默认；未改桌面/窗口结构。
- hover 描边取 border 令牌，深色下对比偏弱但可辨；若审美要求更强 hover 反馈，下一轮可改 `ROLE_LINE` 或叠加淡提亮底。
- 可选 A7.3 `fit=contain` letterbox（等比缩放 + 居中偏移）本轮未做。
- 空态文案维持英文 `"Empty"`：文本后端把非 ASCII 降级为 `?`（B3 已实测记录），改中文会显示 `???`——**文案语言受文本后端 CJK 限制，维持英文，已登记为设计约束**。
- 点空白取消选中依赖背景块 `on_click`；若后续桌面背景层改为 inert 或被其它全出血层覆盖，需复核空白命中归属。
