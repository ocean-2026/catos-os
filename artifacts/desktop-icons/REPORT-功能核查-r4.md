# CatOS v2.82 R4 功能/正确性核查报告

- 基线 commit：`f3ac74d`（fix(gui): 块终端真正可用 + 溢出硬约束）
- clean rebuild：2026-11-27 18:52:04 → 18:52:41；组件尺寸修复后重建 19:22:xx
- kernel.pe：`kernel_v25/build/kernel.pe`（1637186 字节，2026-11-27 19:22）
- ISO：`kernel_v25/catos.iso`（2026-11-27 19:22）
- 探针：`tests/desk_r4_probe.py`（桌面四场景）、`tests/desk_r4_audit.py`（七组件几何/截图）
- 范围：桌面图标化复核 + 块终端验收 + 七组件越界裁剪审计；审美类改动按分工本轮不动。

## 一、四项门禁结果

| 门禁 | 命令 | 结果 | 证据 |
|---|---|---|---|
| 布局护栏 strict | `python3 tools/check_link_layout.py build/kernel.pe --strict` | **RC=0 通过** | `gate-layout-r4.log` |
| E3 系统调用回归 | `python3 tests/e3_regress.py` | **2/2 通过**（badptr / conc） | `gate-e3-r4.log` |
| GUI 像素回归 | `python3 tests/gui_pixel_regress.py` | **6/6 通过** RESULT=PASS | `gate-pixel-r4.log` |
| vprobe 回归 | `python3 tests/vprobe_regress.py` | **10/10 通过** | `gate-vprobe-r4.log` |

## 二、桌面图标化逐项核查（R3 实现复核）

| # | 检查项 | 方法/命令 | 证据 | 结论 | 是否已修 |
|---|---|---|---|---|---|
| 1 | 枚举上限（≥8 条目只显 6，不越界） | 播种 8 条目盘 `desk-eight.img`，`gui` 后读串口 | `serial-eight.log`：`GUI:desk items=6`；`chrome.c:721` 计数钳位 `if (n > DESK_MAX_ITEMS) n = DESK_MAX_ITEMS;` | 通过 | 钳位已在基线内（本轮复核确认） |
| 2 | >6 条目视觉表现（溢出/覆盖/索引错位） | 实机截图 `desk-eight-r4.png` | 第 6 条底部 ≈ y416，未越列底、未压示例窗；`desk_icon_click` 有 `i >= desk_n` 守卫（`chrome.c`） | 通过 | — |
| 3 | 空桌面文案（居中/换行/语言一致） | 空盘 `desk-empty-r4.png`；串口 `items=0` | 文案基线已缩短为 `Empty`（英文，与其余 GUI 一致）；**标签左对齐未居中**（空态块未设 `align_cross=XALN_CENTER`） | 风险（小瑕疵，归审美轮，本轮按分工未改） | 否 |
| 4 | 长文件名截断三型 | `desk-r4.png`：纯中文 `项目验收清单文档.txt`、中英混排 `报告v2-final-长名字.txt`、纯 ASCII `readme-abcdefgh.txt` | 中文显 `项目验收...`（4 字+...）、混排 `报告v2-fi...`、ASCII `readme-ab...`，均在 96px 列内不换行错位；截断按 UTF-8 码点计宽（`chrome.c:687 desk_u8_len` / `701 desk_label`） | 通过 | 码点计宽修复已在基线内 |
| 5 | 点击三路分流（目录→文件管理器 / txt→记事本 / bmp→图片查看器；未知扩展名无副作用） | 代码复核 `desk_open_entry`；未知扩展名分支落空不打开 | `chrome.c` desk_open_entry：目录 `gui_filemgr_open`、txt `gui_notepad_open`、bmp/ppm `gui_images_open`；未知扩展名不触发任何 open。实机鼠标点选本轮未逐项驱动（预算限制） | 风险（代码路径正确，缺实机点击留证） | — |
| 6 | 单击/双击语义 | 代码复核 `input.c` | 无双击检测（无 click 计时/计数）；图标块 `DRAG_NONE`，不会因拖拽误触发；单击即打开为项目既有交互 | 通过（设计取舍，非缺陷） | — |
| 7 | Esc 退出与重建后索引 | 四场景退出后 `read_screen` 回控制台；`input.c:424` Esc 优先级（SAK→浮层→菜单→退出）；`chrome.c` gui_end 复位 `exit_requested` | 四场景 `back-to-console after Esc: True`；重开桌面重新枚举，`desk_n` 同步刷新 | 通过 | — |
| 8 | light 主题对比度/令牌/居中 | `desk-light-r4.png`；`tokens.c:27` 亮档 fg=0x181820 / bg=0xECECF1 / accent=0x2563D8 | 深字浅底对比充足，图标走 accent 令牌；图标/标签在列内居中 | 通过 | — |
| 9 | 重绘残影（反复开关/切主题/移动窗口） | 像素回归 6/6；未做专项反复开关压测 | `gate-pixel-r4.log` 全绿；专项残影压测未覆盖 | 风险（未专项） | — |
| 10 | 代码级：z 顺序 / 静态缓冲 / 指针安全 / desk_n 同步 | 静态复核 `chrome.c` `desc.c` `layout.c` | 父子同 z（`chrome.c:753`），稳定排序父先序不被底色盖住；`desk_labels` 静态常驻；b_text 只存指针指向静态缓冲；`desk_n` 仅在 `build_desktop_icons` 赋值，关闭窗口不清桌面树，索引不错位 | 通过 | — |
| 11 | 复跑四项门禁 | 见上表 | 见 `gate-*-r4.log` | 通过 | — |

## 三、块终端（菜单第 7 项 Terminal）验收

| 用例 | 方法/证据 | 结论 |
|---|---|---|
| a) 菜单→Terminal→`ls`，输出含 bin/desktop/dev/etc/lib/pkg/sbin/usr 与 `--- 8 entries` | 代码复核：`term.c` 行编辑提交 `t_exec` → `shell_ssh_exec_line` 复用 shell 内置；旧截图 `term-ls.png`（修复前）曾见 8 条目；本轮未完成菜单鼠标驱动实机留证 | 风险（未实机留证；路径代码正确） |
| b) `help` 可滚动不越界 | `T_ROWS=30` 视口，`t_render` 只画 29 回看 + 1 输入行；`view_top` 字段在 | 通过（代码层）；未实机滚动留证 |
| c) Ctrl+N 第二会话，状态 1/2、2/2，缓冲不串 | `gui term` 探针串口：`GUI:term count=2 cwd0=/ cwd1=/ iso=0 help=1 lang=1 result=0` | **不通过（风险）**：两会话已建立（count=2），help/lang 命中；但 cwd0/cwd1 均为 `/`、末行相同，`iso=0`——第二会话的 `cd /work` 与 `ls` 输出未落到会话 1 缓冲，cwd/行隔离未生效。本轮预算内未定位根因，未改行为 |
| d) Esc 关闭后重开缓冲是否保留 | `term.c:312` 槽位缓冲保留于 `terms[]`，但 `gui_term_open`（288-290）重开时清空 ring/hist；**与头注释“缓冲跨关闭保留，重开续上”不一致** | 风险：实现为重开清空缓冲，注释/设计表述需对齐（记录为设计取舍/文档不一致，未改行为） |
| e) 标题栏无悬垂乱码、标题与 Close 不重叠 | 标题/状态走 `term_t` 持久缓冲 `title_buf/status_buf`（`term.c:48-49`）；标题行 `b_row` 分列 | 通过（代码层） |
| f) 状态行 `Terminal n/n` 完整落在边框内 | `term.c:32-33` T_BODY_W/H 含 T_PAD；根高 `24+488+16+pad*4`；审计 `gui audit term` zero=0 overflow=0 | 通过（几何审计 0/0） |

## 四、七组件越界裁剪审计（clip-audit/）

探针 `gui audit <comp>` 只读遍历块表：visible 且 w/h≤0 记 `audit-zero`；未声明溢出（非 OVF_VISIBLE/moved/bleed/高层浮层）越出父内容框记 `audit-over`。

| 组件 | 截图 | zero 塌陷 | overflow 越界 | 结论/处置 |
|---|---|---|---|---|
| Notepad | `clip-audit/notepad.png` | 修复前 1（状态行 h=0）→ **修复后 0** | 0 | **已修**：根高漏算 pad/gap，`notepad.c:213-216` 补 `NP_PAD*4`；截图底部状态行 `/notes.txt R1 C1 saved` 正常落框内 |
| Canvas | `clip-audit/canvas.png` | 0 | 0 | 通过 |
| Files | `clip-audit/files.png` | 修复前 1（状态行 h=0）→ **修复后 0** | 0 | **已修**：`filemgr.c:272-275` 根高按 标题16+路径16+工具20+列表280+状态16+pad16+gap16 重算；截图底部 `read failed` 状态行落框内 |
| Images | `clip-audit/images.png` | 0 | 0 | 通过 |
| Browser | `clip-audit/browser.png` | 1：id=40 kind=4 w=0 h=16，parent=38 | 1：child=(678,181,0,16)，父=(124,181,552,16)，右越 2px | **残留风险**：一个零宽文本块（地址/HTML 文本节点，空文本自然宽 0）被排到工具栏/状态行右侧；本轮预算内未定位到具体块，未放宽 clamp，留待下一轮按组件尺寸修 |
| Settings | `clip-audit/settings.png` | 0 | 0 | 通过 |
| Terminal | （无独立截图，几何探针 `audit term`） | 0 | 0 | 通过（几何层） |

补充回归：
- `clamp_child()`（`layout.c:18-30`）未把正常控件压成 0 尺寸；notepad/files 的 h=0 根因是组件根高度算错（漏 pad/gap），不是 clamp 误压，已按尺寸口径修复，未放宽 clamp。
- `clip_putpx()`（`paint.c:79` 起）接管文本/图标/阴影/覆盖率路径后：像素回归 6/6 全绿，未见丢字/错位/图标被裁（browser 残留零宽块除外）。

## 五、本轮代码改动（相对 f3ac74d）

| 文件 | 改动 | 行号 |
|---|---|---|
| `kernel_v25/src/gui/notepad.c` | 根高度补 pad/gap：`+ NP_PAD*4` | 213-216 |
| `kernel_v25/src/gui/filemgr.c` | 根高度按子块+pad+gap 显式求和 | 272-275 |
| `kernel_v25/src/gui/chrome.c` | 新增只读审计探针 `gui audit <comp>`：`audit_walk` 塌陷/越界遍历 + `gui_probe_audit` 七组件打开后遍历；不触碰 CE ABI 槽位 | audit_walk / gui_probe_audit；分派在 `term` 探针之后 |

未改：CE ABI 既有槽位、版本号、ISO/bin 入库策略；无 GPL/AGPL 引入；未动六份正文文档。

## 六、遗留风险与未覆盖项

1. 浏览器 id=40 零宽文本块越界 2px，待下一轮定位归属块并修宽度/拉伸口径。
2. 桌面图标三路分流未做实机鼠标点击留证（代码分支已复核）；反复开关残影未专项压测。
3. 块终端菜单驱动的 a/b/c 用例截图与串口 verdict 本轮预算内未完整采集；d 项注释与行为不一致需文档/行为对齐。
4. 空桌面 `Empty` 标签左对齐未居中，按分工留审美轮处理。
