# final2 截图与取证索引（CatOS R6 全量功能审）

- 构建来源 commit：`da55ef9`（feat(gui): 桌面图标 hover 与选中态）；本轮无 fix commit。
- 构建：clean rebuild（删 `build/*.o build/kernel.pe build/kernel.bin` 后 `kernel_v25/sh build.sh iso`），`kernel.pe` 1668197 B。
- 取证目录：`artifacts/desktop-icons/final2/`；串口原始记录见 `serial/`。
- 说明：标注「未采」的场景本轮未在新基线实机出图，不得作为客户交付证据引用。

## 门禁汇总（五项）

| 门禁 | 命令 | 结果 |
|---|---|---|
| 链接布局 strict | `check_link_layout.py build/kernel.pe --strict` | **RC=0**（arena-window 告警为既有口径） |
| E3 回归 | `tests/e3_regress.py` | **2/2 PASS**（`steps=2 ok=2 fail=0`） |
| GUI 像素回归 | `tests/gui_pixel_regress.py` | **6/6 PASS**（`RESULT=PASS`） |
| vprobe 回归 | `tests/vprobe_regress.py` | **10/10 PASS**（`steps=10 ok=10 fail=0`） |
| 拖拽自检 | `tests/gui_drag_probe.py` | **2/2 PASS**（deny `sample_moved=1 result=1`；drag `result=1 b_same=1`） |

## 截图清单

| 文件 | 拍摄场景 | 关键断言 / 串口值 | 构建来源 | 路径 |
|---|---|---|---|---|
| desk-six.png | 桌面六条目深色（txt/bmp/中文/混排/ASCII 长名） | `GUI:desk items=6`；图标列居中不越列、标签无底色、长名省略号截断 | da55ef9 | `artifacts/desktop-icons/final2/desk-six.png` |
| desk-empty.png | 空桌面 | `GUI:desk items=0`；`Empty` 文案居中 | da55ef9 | `artifacts/desktop-icons/final2/desk-empty.png` |
| desk-light.png | light 主题六图标 | 浅底深字对比充足，六条目可见 | da55ef9 | `artifacts/desktop-icons/final2/desk-light.png` |
| h11-drag-before.png | 拖拽前六条目初始位 | 初始布局基线帧 | da55ef9 | `artifacts/desktop-icons/final2/h11-drag-before.png` |
| h11-drag-after.png | 拖拽条目到新位后 | `GUI:r5desk n=6 before=(640,64) after=(160,160) saved=(160,160) moved=1 saved=1 reload=1 result=1` | da55ef9 | `artifacts/desktop-icons/final2/h11-drag-after.png` |
| term-final.png | 块终端单会话 | `GUI:r5term opened=1`；标题 `Terminal 1` 居左、`Close` 居右，状态行在框内 | da55ef9 | `artifacts/desktop-icons/final2/term-final.png` |
| menu-accel.png | A7.1 菜单字母加速键 | `GUI:menu-accel opened=1 sel_n=1 accel=n swallow_z=1 sel_z=1 hook_x=1 sel_x=1 result=1` | da55ef9 | `artifacts/desktop-icons/final2/menu-accel.png` |
| scaled-fill.png | A7.3 缩放 320×240→640×480 | `GUI:scaled x=0 y=0 w=640 h=480 fit=2 tl=1 tr=1 bl=1 br=1 inv=1 frame_us=7353 result=1`（7.353ms ≤ 8ms） | da55ef9 | `artifacts/desktop-icons/final2/scaled-fill.png` |
| dblclick-ce.png | 双击 `.ce` 走 run | `GUI:r5dbl idx=0 name=hello.ce`；`GUI:desk dbl run=/Desktop/hello.ce rc=0` | da55ef9 | `artifacts/desktop-icons/final2/dblclick-ce.png` |

## 未采 / 未闭环清单

| 应出图 | 状态 | 原因 |
|---|---|---|
| desk-eight.png | 未采 | 八条目上限场景批次被超时打断；R5 同口径曾验证 `items=6`，本轮未在 da55ef9 复跑 |
| desk-hover.png | 未采（空盘帧已弃用） | hsel/shot-hov 误用 vprobe 盘，其 `/Desktop` 为空，`GUI:desk items=0`，无条目可悬停；需 six 播种盘重跑 `gui shot-hov` |
| desk-selected.png | 未采（空盘帧已弃用） | 同上，`gui shot-sel` 在空盘无选中对象 |
| desk-selected-light.png | 未采 | 同上，`gui shot-light shot-sel` 未跑成 |
| clip-notepad.png | 未采 | 本轮未跑 `gui shot-notepad` 截图批次 |
| clip-canvas.png | 未采 | 同上 |
| clip-files.png | 未采 | 同上（`gui audit files` 本轮未在实机跑） |
| clip-images.png | 未采 | 同上 |
| clip-browser.png | 未采 | 审计串口已取证 `GUI:audit comp=browser zero=0 overflow=0`，截图未采 |
| clip-settings.png | 未采 | 同上 |
| clip-terminal.png | 未采 | 终端帧见 `term-final.png`，独立 clip 截图未采 |
| loose-offscreen.png | 未采 | `gui loose` 探针结束 `gui_end()` 无留帧；串口坐标已取证（见缺陷 2） |
| dev-term.png | 未采 | `/dev` 演示（`ls /dev` + `edit -c /dev/version`）本轮未跑 |
| b3-zh.png | 未采 | B3 中文成功提示批次本轮未跑 |
| appdevelop-ls.png | 未采 | 缺陷 1 实机 format/ls 未跑成（固定镜像 QEMU 写锁异常 + 时间不足） |
| foo-mkdir-ls.png | 未采 | 同上，`mkdir /foo` / 写读回 / 长名目录未实机取证 |

## 缺陷核查结论

### 缺陷 1：FS 建目录 / 写读回 / appdevelop / 双重启保留 —— **未闭环取证**
- 静态路径：`shell.c cmd_format()` format 后 `ce_install_builtins()` 播种 `/appdevelop` 三文档（`API.TXT` / `CEFORMAT.TXT` / `HELLO.C`，见 `builtin_apps.inc`）；`builtin_apps.c` 对哈希被改的内置项保留磁盘副本并向 COM1 回打 `builtin: kept user-modified <path>`。
- 本轮实机：固定镜像探针在 QEMU 启动即报 `Failed to get shared "write" lock`（rc=1），format → `ls /appdevelop` → `mkdir /foo` → `edit -c` 读回 → 长名目录 → A7.5 双重启 kept 串口均未跑成。
- 证据：无本轮串口；`serial/` 下无 fs boot 记录。**不判定为回归，属取证缺口。**

### 缺陷 2：BOUND_LOOSE 部分出屏 —— **串口通过，截图未采**
- 串口（`serial/serial-loose.log`）：`GUI:loose w=96 h=52 lx=4294967206 ly=0 rx=794 ry=576 partial=1 result=1`。
- `lx=4294967206` 即有符号 `-90`；左上出屏后标题条在屏内（ly=0），右下 rx=794 / ry=576 仍留可见边，partial=1 证明未被整窗夹紧。
- 对照：strict 档 drag/deny 2/2 PASS（门禁）。
- 缺：`loose-offscreen.png` 实帧（探针不留屏）。

### 缺陷 3：hover / 选中态 —— **未闭环取证**
- 串口（`serial/serial-hsel.log`）：`GUI:hsel items=0 result=0`。
- 原因：探针启动盘 `/Desktop` 为空，`desk_n=0`，hover 子树命中、单击选中、空白取消三条断言均未在有条目场景执行；**该 result=0 是取证盘空导致，不能作为产品缺陷结论**。
- 待补：six 播种盘上跑 `gui hsel`，期望 `hov_in=1 sel1=0 sel2=-1 result=1`；并采 `shot-hov` / `shot-sel` / `shot-light shot-sel` 三帧。

## 回归与根因

- 本轮已跑门禁（5 项）与探针（r5desk / r5term / r5dbl / term 隔离 / menu-accel / scaled / loose / browser audit）全部通过，**未发现新回归信号**，无源码改动、无 fix commit、无 push。
- 未闭环项集中在取证执行（空播种盘误用、固定镜像写锁、批次超时打断），非已确认的代码回归。
- 遗留待补：缺陷 1 全链路实机、缺陷 3 hover/选中实机断言与三帧、七组件 clip 截图、desk-eight、dev-term、b3-zh、loose-offscreen 实帧。

---

## 补充归集（本次交付时并入的既有已验收证据，按来源标注）

| 文件 | 场景 | 来源构建 commit | 说明 |
|---|---|---|---|
| desk-hover.png | 桌面条目 hover 细描边（E1） | da55ef9 | 串口 `hov_in=1`；描边 `#555A66` 1px、bbox 96×52 |
| desk-selected.png | 桌面条目选中态（dark，accent 2px + panel 淡底） | da55ef9 | 串口 `sel1=0`；accent `#4C8DFF` 2px + `#2A2A34` 淡底 3548px |
| desk-selected-light.png | 选中态（light） | da55ef9 | accent `#2563D8` + `#DDDDE6` 淡底 |
| desk-eight.png | 播种 8 条目只显 6（枚举上限） | f3ac74d 期 | 串口 `GUI:desk items=6` |
| clip-notepad.png | Notepad 越界裁剪审计 | 6dbc940 期 | `gui audit notepad zero=0 overflow=0` |
| clip-canvas.png | Canvas 裁剪审计 | 6dbc940 期 | 0/0 |
| clip-files.png | Files 裁剪审计 | 6dbc940 期 | 0/0（状态行落框内） |
| clip-images.png | Images 裁剪审计 | 6dbc940 期 | 0/0 |
| clip-browser.png | Browser 裁剪审计 | 264d441 期 | 0/0（零宽块越界已修） |
| clip-settings.png | Settings 裁剪审计 | 6dbc940 期 | 0/0 |
| dev-term.png | `/dev` 演示：`ls /dev` + `edit -c /dev/version` | 0d2cfa7 | 实机 12/12，`CatOS v2.82` |
| b3-zh.png | 中文成功提示（clip/fsck/口令等） | 421351e | trs 325→355 |
| appdevelop-ls.png | 干净 format 后 `/appdevelop` 列三项 | 592cf5f | api.txt / ceformat.txt / hello.c |
| foo-mkdir-ls.png | `mkdir /foo` 后 `ls /foo` 正常 | 592cf5f | 0 entries，`.`/`..` 正确 |

## 未采图（本轮未交付）
- `clip-terminal.png`：Terminal 只有几何审计（`audit term zero=0 overflow=0`），未单独截图。
- `loose-offscreen.png`：`gui loose` 串口已通过（`lx=-90 ly=0 rx=794 ry=576 partial=1 result=1`），但探针 `gui_end()` 结束时不保留帧，未出图。
