# 2026-12-10 01:45 → 01:5x 工具应用线 A 类 Markdown 返修 + 绘图残影（源码轮）

## 本轮已完成（本地门禁绿，已 commit 未 push）
- 提交：`989baab`（分支 `feat/apps-overnight`，工作树 `/home/user/work/catos-apps`）。
- 门禁：`sh build.sh iso` RC=0（ISO 12,660,736 B）；`check_link_layout.py --strict` RC=0（`_bss_end=0x01a1c4f8 < 0x02000000`）。
- 改动文件：`kernel_v25/src/gui/browser.c`、`kernel_v25/src/gui/canvas.c`。

## A 类叠印根因（结论）
- **排除块重复追加**：`br_navigate` 每次先 `br_close_subtree`（`b_remove(root)` 整棵移除旧树）再 `br_build_ui`，`br_md_parse` 每行只追加一次；`close_subtree` 未留旧块挂树。
- **判定为② 行距/度量不符**：叠印只出现在 `scale=2/3` 的标题上；同窗 scale=1 的正文/列表行无重影。`draw_line` 只为 `sc==2` 做了 2×2 复制路径，`sc==3` 落到 `draw_glyph` 用已缩放的 tx/ty 去采原生 16/24/32px 字模（越界取色），保留的块高与实际墨高不一致；`wrap_lines=0` 长标题不折行，兄弟块按错误纵向间距堆叠 → 标题逐行重影。
- 修法：标题弃用 `scale>1`，改 `font_size` 档（H1 24 / H2 16 / H3 16 / H4 8）+ bold + accent 色 + 上下留白（H1 8/8、H2 6/6、H3·H4 4/4），行内段开 `wrap_lines=255` 让度量与绘制同口径。

## 逐条改动
1. **行内标记剥离**：重写 `br_md_inline`；`**bold**`/`*italic*`/`` `code` ``/`[text](href)` 真剥离；未闭合开标记一并丢弃，不吐 `**`/`*`/反引号；反引号围栏按连续长度匹配（兼容 syntax.md 的双反引号）。
2. **列表符号**：无序改 accent 6×6 小方块（`•` 无字形，旧回退渲染成引号）；有序保留 ASCII 序号并支持 ≥10；引用 `>` 新增左侧 2px accent 竖线行；不再用 `"` 或 `——` 充符号。
3. **标题层级**：见上，字号/字重/留白/accent 分层，一眼可辨。
4. **围栏/水平线**：围栏开关行不渲染；`---`/`***` 每条只建一个 `b_divider`（旧"双线"实为相邻段叠印，非真画两次）。
5. **代码块**：保留换行缩进、不折行，面板底纹 + 等宽数字。
6. **绘图残影**：工具/调色板/动作拆三行，按钮收进 PW 内容宽，杜绝溢出子块落到窗口外的灰块；底层像素原语仍走块内裁剪（`px`/`cv_pixel` 越界返回）。

## 待 02:30 后 QEMU 窗口验证（本轮未跑，禁止虚报）
- 重拍 `/docs/welcome.md`、`/docs/syntax.md` 全屏帧落 `artifacts/apps-overnight/20261210/`；逐张写判据：无 `**`/`#`/反引号原文、无重影、标题层级有字号/留白差。
- 复核绘图窗口外灰块/竖条残影是否消除。
- Quick Look 真机一次：`gui preview|ql <path>`，图片走查看器、文本走记事本外壳、Esc 关；只读锁定/目录摘要仍 v2。
- `/docs/*.md` 正常启动可读性：三份文档已在 `builtin_apps.inc` 清单（welcome 741 / guide 664 / syntax 559 字节），`ce_install_builtins()` 开机兜底补装缺失内置；需真机确认未手动 format/stage 的空卷能否直接 `gui browser /docs/welcome.md`。

## Quick Look 接 filemgr 空格的具体依赖点（给 GUI 线，非笼统跨线）
- 活跃实例：`inst_active()->focus_ud` 即 `fm_inst_t*`（filemgr.c:86-89 现成 helper 口径）。
- 选中态字段：`f->sel`（序号）、`f->n`（条目数）、`f->names[f->sel]`（文件名）、`f->cwd`（当前目录）。
- 空格触发：拼 `cwd + names[sel]` 后调 `gui_preview_open(path)`；目录条目不进预览。

## 未验证项（明确标注）
- 所有 Markdown 渲染效果、绘图残影消除、Quick Look 通路、`/docs` 空卷可读：**均待 02:30 后 QEMU 真机帧/串口回验**，本轮只完成源码返修 + 本地编译/链接门禁。
