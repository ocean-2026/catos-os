# 2026-12-10 跨夜工具应用 · 真机取证结果（apps-overnight 线）

- 工作树：`/home/user/work/catos-apps`，分支 `feat/apps-overnight`，HEAD `8dba6ab`。
- 时间锁：22:00–06:00 只 commit 不 push。
- 取证镜像来源（点名）：本轮取证 ISO 由**本分支**工作树本地 `sh build.sh iso` 重建（03:06，12,660,736 B），含源码返修 commit `989baab`（browser.c / canvas.c）；**未合并主线 `6e980a6`**。串口日志不含 GUI 线 `f87242d` 的 S7a..S7e / S7c1 调试打点（该 commit 不在本分支历史）。
- 门禁 RC（本轮 03:06 复跑）：`sh build.sh iso` **RC=0**；`python3 kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict` **RC=0**（`_bss_end=0x01a1c4f8 < 0x02000000`，layout OK）。
- 真机口径：QEMU 默认 vga / gfx24 起机，64MB IDE 种子盘（首客已 format 并回写种子）；截图全部 1280×1024 落本目录，串口日志落 `artifacts/gui-overnight/20261210/`。
- 回归对照口径：本分支帧**不能**代表主线产品；若要判产品是否回归，须另用主线 ISO `kernel_v25/catos.iso`（HEAD `6e980a6`，载荷 `ab92b73f`，14/14 GREEN）跑同一探针。

## 逐张证据与判据

| 截图 | 证明的判据 | 串口关键行（原文） | 真机判定 |
|---|---|---|---|
| `md-welcome.png` | 浏览器打开 `/docs/welcome.md` 全屏帧；判据：无 `**`/`#`/反引号原文、无重影、标题层级有字号/留白差 | `BROWSER:nav idx=0 url=/docs/welcome.md`；`GUI:br bytes=741 nodes=0 blocks=26 ms=0 status=200 active=1 result=1` | 🔴 **A 类未达验收**。残留：① 标题叠印重影仍在——顶部 H1「欢迎使用 CatOS」与下行 H2「功能一览」叠成模糊重影；② 行内 `**粗体**`/`*斜体*` 未剥离干净，列表项残留一个 `*` 与乱码 `??`；③ 行内代码 span 演示的 `#`/`####` 符号仍显示在画面；④ 正文两段（intro 段、「列表项可以包含混排样式」段）未在视口出现。已改善：bullet 为方块（非旧引号）、`**`/反引号字面量基本剥离、分隔线单线、引用块左侧竖线在。 |
| `paint-open.png` | 绘图开窗帧；判窗外是否有灰块/竖条残影 | `GUI:canvas w=200 h=160 active=1 result=1` | 🟡 开窗帧窗外桌面干净，无灰块/竖条；窗体/画布/工具栏渲染，但内部控件三行仍拥挤、标签与状态行叠压，画布与窗口偏小。 |
| `paint-stroke.png` | 开窗后画一笔的画面；判窗外灰块/竖条残影是否消除 | （同一 `GUI:canvas` 会话；无拖拽落画布回读，`undo=0/24` 不变） | 🔴 **残影未消除**。拖拽帧窗外约 (410,285) 仍有浅灰方块（约 60×55），其右侧约 (485,300) 有一条竖条状残留；HMP 相对鼠标未命中画布（`undo=0/24`），块/条为拖拽时溢出窗体外的残留。 |
| `paint-save.png` | 保存动作后画面 | 无 `PAINT:save` 行 | 🔴 Ctrl+S 落盘未真机证实；窗外残影仍在。 |

## 串口日志对应

- `md-welcome.log`：`BROWSER:nav idx=0 url=/docs/welcome.md`、`GUI:br bytes=741 nodes=0 blocks=26 ms=0 status=200 active=1 result=1`；启动段 `[btime] 650ms S7 pkg repo seeded` → `[btime] 670ms S8 autostart done` → `[btime] 670ms S9 shell prompt ready`。
- `paint.log`：`GUI:canvas w=200 h=160 active=1 result=1`（无 `PAINT:save`）。

## Autostart 事实更正（按主线对照结论回填）

- 主线 ISO（HEAD `6e980a6`，载荷 `ab92b73f`）带盘启动实测 `[btime] 790ms S8 autostart done`，autostart 正常、**无回归**。
- 本分支启动日志同样跑到 `S8 autostart done`（670ms）并出现 `S9 shell prompt ready`；此前「S9 标记未出现」的说法**不成立**。本套标记名为 `S7 pkg repo seeded` / `S8 autostart done`，`S9 shell prompt ready` 亦存在。
- 本分支未带 `f87242d` 的 S7a..S7e 调试打点；上述 autostart 结论仅基于本分支启动段，主线回归判定以主线 ISO 对照为准。

## 已知限制（不冒充通过）

- 内核只内置 PNG 解码器、无 PNG 编码器；绘图落盘为 24bpp BMP（架构 defer，T-2026-12-10-03）。
- 斜体无独立字形，以 accent 色区分。
- Markdown 段落缓冲 256 字符超长截断；有序列表序号只取个位（T-2026-12-10-02）。
- Quick Look v1 仅落地独立入口 `gui preview|ql <path>`（文本走记事本外壳、图片走图片查看器），**本轮未做真机帧验证**；未做锁定只读缓冲、目录摘要、filemgr 空格触发（空格联动归 GUI 线，留 v2）。
- `/docs/*.md` 本轮在已格式化并回写的种子卷上可读（welcome.md bytes=741 status=200）；**未单独**在未格式化空卷上验证启动后可读。
- `gui browser <path.md>` 路径已验证；文件管理器双击 `.md` 手势探针不可达（filemgr 归 GUI 线）。

## 本轮未闭环、顺延到下一 QEMU 窗口

- Markdown A 类残留（标题叠印、行内标记泄漏、代码 span 符号上屏、正文段落丢失）——源码返修已锁定，下一轮先按本帧定位再决定是否二次返修。
- 绘图窗外灰块/竖条残影拖拽帧仍在；控件三行拥挤叠压。
- `syntax.md` 全屏帧、Quick Look 真机帧（`gui preview|ql <path>`，图片查看器 / 记事本外壳 / Esc 关）顺延。
- 主线 ISO `6e980a6` 同探针对照取证，用于区分本分支缺陷与主线产品状态。
