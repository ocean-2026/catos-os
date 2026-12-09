# 2026-12-10 跨夜工具应用 · 真机取证结果（apps-overnight 线）

- 工作树：`/home/user/work/catos-apps`，分支 `feat/apps-overnight`。
- 时间锁：22:00–06:00 只 commit 不 push。
- 本地门禁（本轮复核）：`sh build.sh iso` RC=0；`check_link_layout.py --strict` RC=0（`_bss_end=0x01a1c4f8 < 0x02000000`，layout OK）；ISO 12,660,736 B。
- 真机口径：QEMU 默认 vga / gfx24 起机，64MB IDE 种子盘首客 format 并回写种子（内置文档是复制到可写卷的覆盖层，空卷读不到 `/docs/*.md`）。
- 截图全部 1280×1024，落本目录；串口日志落 `artifacts/gui-overnight/20261210/`。

## 逐张证据与判据

| 截图 | 证明的判据 | 串口关键行（原文） | 真机判定 |
|---|---|---|---|
| `tm-open.png` | 任务管理器开窗：进程主表（PID/NAME/STATE/CPU%/MEM(K)）+ CPU/MEM/DSK 三条资源水位区，非空窗 | `TM:open nr=1 sel=0` | 🟡 窗体与主表/水位条画出来了；但仅枚举到 1 个任务（shell），DSK 行只有 `64MB` 文本无水位条，见 T-2026-12-10-09 |
| `tm-select.png` | 方向键选中行 + 底部状态提示 | （同一 `TM:open` 会话） | 🔴 仅 1 行时 `down` 为空操作；初始 `sel=0` 未回填状态（仍 `select a process`），选中高亮对比度不足，见 T-2026-12-10-09 |
| `paint-open.png` | 绘图开窗：画布渐变 + 棋盘格 + 工具行 + 状态 `Pen w=3 undo=0/24`；pixel 门禁种子几何保留 | `GUI:canvas w=200 h=160 active=1 result=1` | 🟡 窗体/画布/工具栏渲染；画布与窗口偏小，见 T-2026-12-10-10 |
| `paint-stroke.png` | 拖拽一笔后的画面 | （同一 `GUI:canvas` 会话） | 🔴 HMP 相对鼠标未落到画布（`undo=0/24` 不变）；窗口外约 (400,285) 出现灰色方块残影（未裁剪残留），见 T-2026-12-10-05 |
| `paint-save.png` | 保存动作后画面 | 无 `PAINT:save` 行 | 🔴 Ctrl+S 钩子（code 19）未到达，落盘未真机证实；窗口外残影仍在，见 T-2026-12-10-04 / -05 |
| `md-welcome.png` | 浏览器打开 `/docs/welcome.md`：中文/标题/列表/粗体/蓝色链接可见 | `BROWSER:nav idx=0 url=/docs/welcome.md`；`GUI:br bytes=741 nodes=0 blocks=25 ms=0 status=200 active=1 result=1` | 🟡 导航与渲染通路成立；但标题区叠印、行内标记未完全剥离、bullet 字形异常、标题层级无差异，见 T-2026-12-10-06/07/08 |

## 串口日志对应

- `tm.log`：`TM:open nr=1 sel=0`
- `paint.log`：`GUI:canvas w=200 h=160 active=1 result=1`（无 `PAINT:save`）
- `md-welcome.log`：`BROWSER:nav idx=0 url=/docs/welcome.md`、`BROWSER:hist idx=0 len=1`、`GUI:br bytes=741 nodes=0 blocks=25 ms=0 status=200 active=1 result=1`、`BROWSER:open idx=0`

## 已知限制（不冒充通过）

- 内核只内置 PNG 解码器、无 PNG 编码器；绘图落盘为 24bpp BMP（架构 defer，T-2026-12-10-03）。
- 斜体无独立字形，以 accent 色区分。
- 任务管理器 CPU% 为 1s tick 差分估算；无历史趋势曲线；表格不分页；未接任务栏 registry 投影。
- Quick Look v1 仅落地独立入口 `gui preview|ql <path>`（文本走记事本外壳、图片走图片查看器），**未做真机帧验证**；未做锁定只读缓冲、目录摘要、filemgr 空格触发。
- Markdown 段落缓冲 256 字符超长截断；有序列表序号只取个位（T-2026-12-10-02）。
- `gui browser <path.md>` 路径已验证；文件管理器双击 `.md` 路径未在真机驱动（filemgr 手势探针不可达）。

## 本轮未闭环、留待下一 QEMU 窗口

按优先级 A（Markdown 返修）> C4（绘图裁剪残影）> B1（TM 占位符/水位条）> C1/C2（绘图窗口尺寸/工具标签），见 `docs/developer/90-待办/全局待办总表.md` 本轮新登记条目。
