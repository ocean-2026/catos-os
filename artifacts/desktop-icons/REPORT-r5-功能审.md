# CatOS R5 全量功能审报告

- 基线 HEAD：`d286a12`（main，已 push）
- 构建：clean rebuild（删 `build/*.o build/kernel.pe build/kernel.bin` 后 `cd kernel_v25 && sh build.sh iso`），产出 `kernel_v25/build/kernel.pe`（1618326 B）、`catos.iso`
- 环境：`export PATH=/home/user/bin:$PATH`；QEMU `/home/user/bin/qemu-system-i386`，`-vga vmware`；gfx24 下 `force_text(s, settle=10)` 后 `wait_for_prompt`
- 取证目录：`artifacts/desktop-icons/final/`（截图 + `serial/` 串口原始记录）
- 审得时间：2026-11-28

## 1. 五门禁复跑

| 检查项 | 方法 | 证据（原文） | 结论 | 是否回归 |
|---|---|---|---|---|
| 链接布局护栏 | `python3 kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict` | `LAYOUT_RC=0`；`[link] _bss_end = 0x02146bb8 arena window = [0x02000000, 0x02800000)`；其余 `[link][warn]` 为既有 arena 镜像审计提示（R4 基线同口径） | PASS，RC=0 | 否 |
| E3 系统调用回归 | `python3 tests/e3_regress.py` | `PASS badptr verdict PASS`；`PASS conc verdict PASS`；`steps=2 ok=2 fail=0` | PASS，2/2 | 否 |
| GUI 像素回归 | `python3 tests/gui_pixel_regress.py` | `frame=800x600 group=dark bg=(30,30,38)`；`== 6/6 checks passed ==`；`RESULT=PASS` | PASS，6/6 | 否 |
| vprobe 回归 | `python3 tests/vprobe_regress.py` | 10 条 `PASS`（format / bin-has-vprobe / fr / cat / hw / str / strcpy / wr / fw / pw）；`steps=10 ok=10 fail=0` | PASS，10/10 | 否 |
| 拖拽确定性自检 | `python3 tests/gui_drag_probe.py` | `GUI:deny denied=3 denied_moved=0 sample_moved=1 result=1`；`GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 damage_rects=1 damage_area=768 frame_us=3701 b_same=1 result=1`；`SUMMARY 2/2 PASS` | PASS，2/2 | 否 |

## 2. 桌面图标视觉/几何

| 检查项 | 方法 | 证据 | 结论 | 是否回归 |
|---|---|---|---|---|
| 六条目居中不越列 | 宿主侧 FAT/LFN 播种 six 场景，`gui` 进桌面，截图 | `final/desk-final.png`：图标列居右列，图标墨迹在 104px 列宽内居中，未越列；标签无底色块 | 合格 | 否 |
| 标签长名截断（中文/混排/ASCII） | 同 six 场景，含 CN_LONG / MIX_LONG / ASCII_LONG | `desk-final.png`：`项目验收…`、`报告v2-Fi…`、`readme-ab…` 均以省略号收尾，未压到列左缘；R4 修的 UTF-8 续字节重复计宽结论保持 | 合格 | 否 |
| 空桌面 `Empty` 居中 | empty 场景播种 | `final/desk-empty.png`：`Empty` 文案水平居中于桌面 | 合格（R4 遗留的左对齐已在 d286a12 基线修复） | 否 |
| light 主题对比 | `gui shot-light` | `final/desk-light.png`：浅底深字，图标/标签对比充足，六条目可见 | 合格 | 否 |
| >6 条目仍只显 6 | eight 场景播种 8 条目（含 1 未知扩展名 `.bin`） | `final/serial-eight.log`：`GUI:desk items=6`；`final/desk-eight.png`：屏上仅 6 图标，第 7/8 条未越界覆盖 | 合格，枚举上限 6 生效 | 否 |

## 3. 交互分流与命中

| 检查项 | 方法 | 证据 | 结论 | 是否回归 |
|---|---|---|---|---|
| 单击三路分流（静态分派） | 复核 `chrome.c desk_open_entry()` | 目录（尾部 `/`）→ `gui_filemgr_open`；`.txt` → `gui_notepad_open`；`.bmp`/`.ppm` → `gui_images_open`；其余扩展名函数内无任何 open 调用，落空气路无副作用 | 分派逻辑正确；未知扩展名无副作用 | 否（本基线无注入单击各类型的实机探针，三路分别由组件打开探针与下文 .ce 双击旁证） |
| A7.2 松开命中 | `gui clickup` 内核探针（正常点按 / 按下移出松手 / 拖窗后松手） | `serial/serial-clickup.log`：`GUI:clickup normal=1 closed=1 out=0 result=1` | 合格：正常点按触发；移出松手不触发（out=0）；拖窗后松手不误触按钮（closed=1） | 否 |
| A7.1 菜单字母加速键 | `gui menu-accel` 内核探针：Alt+N 开菜单直达首项；未匹配 `z` 吞键；菜单态普通字母经钩子吞键 | `serial/serial-menu-accel.log`：`GUI:menu-accel opened=1 sel_n=1 accel=n swallow_z=1 sel_z=1 hook_x=1 sel_x=1 result=1`；`final/menu-accel.png`：菜单项下划线加速键可见（N/C/F/I/B/S/T/D） | 合格 | 否 |
| 双击 `.ce` 走 run | `gui r5dbl`：把 `/Desktop/hello.ce` 播到桌面，双击图标 | `serial/serial-r5dbl.log`：`GUI:r5dbl idx=0 name=hello.ce`；`GUI:desk dbl run=/Desktop/hello.ce rc=0` | 合格，双击真运行 rc=0，未被后续提交改坏 | 否 |

## 4. 拖拽 + 持久化

| 检查项 | 方法 | 证据 | 结论 | 是否回归 |
|---|---|---|---|---|
| 拖拽位移 + 落持久层 | `gui r5desk`：内核注入拖拽条目到新位，写回持久层后同会话重载 | `serial/serial-r5desk.log`：`GUI:r5desk n=6 before=(640,64) after=(160,160) saved=(160,160) moved=1 saved=1 reload=1 result=1`；`final/desk-drag-after.png` | 合格：moved=1、saved=1、reload=1，松手位置 (160,160) 与持久层一致 | 否 |
| 跨重启位置保持 | 固定镜像二次启动，`gui` 回桌面 | `serial/serial-r5desk.log.reopen`：`GUI:desk items=6`（二次启动枚举正常）；持久化判定以内核探针 `saved=1 reload=1 result=1` 为准 | 合格（本轮二次启动帧截图未采到，持久层回读证据以内核探针为准） | 否 |
| 不越桌面父块 | `gui drag` 自检 + 审计探针 | `GUI:drag ... b_same=1 result=1`；七组件/桌面审计 `overflow=0`（见第 5 节） | 合格，拖拽与子块均未越父框 | 否 |

## 5. 裁剪硬约束（`gui audit` 七组件）

| 组件 | 串口证据 | 结论 | 是否回归 |
|---|---|---|---|
| Notepad | `audit-notepad.log`：`GUI:audit comp=notepad zero=0 overflow=0` | 合格；`final/clip-notepad.png` 状态行 `/notes.txt R1 C1 saved` 完整在框内 | 否（R4 状态行被压塌问题保持修复） |
| Canvas | `audit-canvas.log`：`zero=0 overflow=0`；`clip-canvas.png` 棋盘格+渐变在框内 | 合格 | 否 |
| Files | `audit-files.log`：`zero=0 overflow=0`；`clip-files.png` 路径行/工具行/列表/状态行均在框内 | 合格（R4 Files 根高漏算 padding 问题保持修复） | 否 |
| Images | `audit-images.log`：`zero=0 overflow=0`；`clip-images.png` 状态区在框内 | 合格 | 否 |
| Browser | `audit-browser.log`：`zero=0 overflow=0`；`clip-browser.png` 工具栏/URL/状态行完整 | 合格；R4 残留的 id=40 零宽文本块越界 2px **本轮不复现** | 否（R4 遗留项已消除） |
| Settings | `audit-settings.log`：`zero=0 overflow=0`；`clip-settings.png` 两组选项在框内 | 合格 | 否 |
| Terminal | `audit-term.log`：`zero=0 overflow=0`；`final/term-final.png` | 合格 | 否 |

- D2 左下 `???` 残块：本轮七组件审计 `zero=0 overflow=0`，未复现残块；无未决越界块可反查。

## 6. 块终端

| 检查项 | 方法 | 证据 | 结论 | 是否回归 |
|---|---|---|---|---|
| 标题 `Terminal n` 居左 / `Close` 居右且右缘 ≤T_PAD | `gui r5term` 打开终端，截图 | `final/term-final.png`：`Terminal 1` 居左，`Close` 居右贴标题栏内缘；`serial/serial-r5term.log`：`GUI:r5term opened=1` | 合格 | 否 |
| 状态行完整在框内 | 同上截图 | 底部状态行 `Terminal 1/1 /` 在终端框下沿之内 | 合格 | 否 |
| Ctrl+N 两会话 cwd 隔离 | `gui term` 探针：开两会话，会话 1 `cd /work` | `serial/serial-term-isolate.log`：`GUI:term count=2 cwd0=/ cwd1=/work iso=1 help=1 lang=1 result=1` | 合格；**R4 遗留 `iso=0` 已修复**（本轮 iso=1，cwd0=/、cwd1=/work 正确隔离） | 否（R4 缺陷已闭环） |
| 输入行跟随输出 | 截图 | `term-final.png`：提示符 `>` + 光标位于首行，正文 `CatOS block terminal (...)` 在框内 | 合格 | 否 |

## 7. A7.3 缩放

| 检查项 | 方法 | 证据 | 结论 | 是否回归 |
|---|---|---|---|---|
| 320×240→640×480 四角采样 | `gui scaled` 内核探针 | `serial/serial-scaled.log`：`GUI:scaled x=0 y=0 w=640 h=480 fit=2 tl=1 tr=1 bl=1 br=1 inv=1 frame_us=7740 result=1`；`final/scaled-fill.png`：四角定位标记（左上/右上/左下/右下）均在缩放后帧内 | 合格：四角采样全中，逆映射命中 inv=1 | 否 |
| 点击反算误差 | 探针 `inv=1` | 逆映射往返命中 | 合格，误差 0（探针口径） | 否 |
| 合成帧耗时 | 探针 `frame_us=7740` | 7.740ms ≤ 8ms 预算 | 合格 | 否 |

## 8. A7.4 `/dev` 虚拟字符设备

`artifacts/a74-dev/probe_a74.py` 在新基线复跑（12 步）：

| 检查项 | 证据（串口/屏幕原文摘要） | 结论 | 是否回归 |
|---|---|---|---|
| 节点枚举 | `ls /dev`：`console full meminfo null random uptime version zero --- 8 entries` | 合格，8 节点齐全 | 否 |
| `cat /dev/version` | `CatOS v2.82` | 合格 | 否 |
| `cat /dev/meminfo` | `disk : 272K used, 64223K free heap : 0 objs, 0K bytes` | 合格 | 否 |
| `cat /dev/uptime` | `60650 ms` | 合格 | 否 |
| `> /dev/null` | `echo > /dev/null silent, no disk entry err=False landed=False` | 合格，静默无盘上落点 | 否 |
| `> /dev/full` 报错 | `bash: /dev/full: no space left on device`（ENOSPC） | 合格 | 否 |
| `/dev/zero`、`/dev/random` 有界读 | `bounded, no hang`，提示符正常返回，无 fault | 合格 | 否 |
| 拒写三类：新建 / cp / rm | `edit /dev/foo: cannot create/open file`；`cp /bin/hello.ce /dev/foo: /dev: read-only virtual device`；`rm /dev/null: /dev: read-only virtual device`；`ls /dev` 无游离 `foo` 节点 | 合格，三类写均被拒 | 否 |

汇总：`steps=12 ok=12 fail=0`。

## 9. 遗留与未闭环项（如实标注）

1. **三路分流实机鼠标点击留证**：本基线无"注入单击 txt/bmp/目录/未知扩展名并回打开目标"的内核探针；分流结论来自 `desk_open_entry()` 静态分派复核 + 各组件打开探针 + `.ce` 双击 `rc=0` 旁证。未知扩展名落空气路由源码确认无 open 调用。
2. **拖拽跨重启二次启动帧**：本轮二次启动后 `gui` 帧截图未采到（探针在重开阶段被收尾打断）；跨重启持久化以 `r5desk saved=1 reload=1 result=1` 内核回读为准。
3. **`cat /version`（根目录版本文件）**：本轮只取证了 `/dev/version`；根目录 `/version` 未单独键入。
4. **空桌面文案居中**：已合格；标签/图标墨迹、hover、间距等审美项按分工不在本轮功能审范围。

## 10. 回归结论

本轮在 `d286a12` clean rebuild 后：五门禁全绿（layout RC=0、e3 2/2、pixel 6/6、vprobe 10/10、drag 2/2）；七组件审计 zero=0 / overflow=0；R4 两项遗留（终端会话隔离 iso=0、Browser 零宽块越界 2px）均已不复现；未发现新回归，本轮无需源码修复与提交。

## 附：交付截图清单（`artifacts/desktop-icons/final/`）

- `desk-final.png`（六条目深色）、`desk-empty.png`（空桌面居中）、`desk-light.png`（light 主题）、`desk-eight.png`（8 条目上限 6）
- `desk-drag-before.png`（拖拽前六条目）、`desk-drag-after.png`（拖拽后，`(160,160)`）
- `term-final.png`（终端标题/状态行/会话）
- `menu-accel.png`（菜单加速键下划线）
- `scaled-fill.png`（A7.3 缩放铺满四角标记）
- `clip-notepad.png`、`clip-canvas.png`、`clip-files.png`、`clip-images.png`、`clip-browser.png`、`clip-settings.png`、终端见 `term-final.png`
- `serial/`：上述各探针串口原始记录与七组件 `audit-*.log`
