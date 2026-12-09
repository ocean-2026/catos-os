# 跨夜工具应用证据目录（2026-12-09 轮 / 实际 2026-12-10 00:05 起）

> **口径**：本轮项 1、项 2 仅完成源码 + 本地编译/链接门禁；**真机截图与串口证据尚未采集**（QEMU 单实例槽位待组织者排班）。在 QEMU 补图前，下列 PNG 不得被引用为「通过」证据。

## 已落地源码提交
| 项 | commit | 源码 |
|---|---|---|
| 1 绘图应用 | `0ec14b4` | `kernel_v25/src/gui/canvas.c` |
| 2 浏览器 Markdown | `f438f96` | `kernel_v25/src/gui/browser.c`、`kernel_v25/src/gui/chrome.c`、`kernel_v25/build/gen_builtin.py`、`extapp/docs/{welcome,guide,syntax}.md` |

## 本地门禁（已跑）
- `sh build.sh iso`：项 1 RC=0，项 2 RC=0，ISO 生成 `kernel_v25/catos.iso`。
- `check_link_layout.py --strict`：项 1 `_bss_end=0x01a17f18` RC=0；项 2 `_bss_end=0x01a19f18` RC=0。

## 待补截图（QEMU 槽位后采集，1024×768 全屏）
| 文件名 | 入口 | 应看到 / 应回读 |
|---|---|---|
| `paint-open.png` | `gui canvas`（或 `shot-canvas`） | 绘图窗：标题条 + 200×160 画布（种子棋盘/渐变/强调方块）+ 工具行 + 色板 + 笔宽 + 撤销/重做/清空/保存；串口 `GUI:canvas w=200 h=160 active=1` |
| `paint-stroke.png` | 上一步后拖笔画一笔/矩形/椭圆 | 画布上出现对应笔迹；脏区上屏；状态行显示工具/笔宽/undo 计数 |
| `paint-save.png` | 点保存（或 Ctrl+S） | 状态行 `已保存 /home/screenshots/draw-1.bmp`；`ls /home/screenshots` 可见 draw-*.bmp |
| `md-welcome.png` | `gui browser /docs/welcome.md` | h1 标题、混排粗/斜/代码、无序列表、两个链接、水平线 |
| `md-guide.png` | `gui browser /docs/guide.md` | 有序步骤、围栏代码块底纹、返回链接 |
| `md-syntax.png` | `gui browser /docs/syntax.md` | h1~h4、两类列表、代码块、水平线 |

## 未开工项（无截图，勿补占位）
- 项 3 Quick Look 预览：blocked·跨线依赖 filemgr 选中态 getter。
- 项 4 任务管理器：defer·数周级。
