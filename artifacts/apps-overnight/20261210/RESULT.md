# 2026-12-10 跨夜工具应用 · 真机取证结果（apps-overnight 线）

- 工作树：`/home/user/work/catos-apps`，分支 `feat/apps-overnight`。
- 时间锁：22:00–06:00 只 commit 不 push。
- 本轮源码改动：`browser.c`（内联解析器 off-by-one 修正 + 标题走内联剥离）、`canvas.c`（画布 400×300、窗口 ~720×480、按钮缩写、状态行单行缩写、控件收进 client 区）。
- 门禁 RC（03:16 复跑）：`sh build.sh iso` **RC=0**（ISO 12,660,736 B）；`check_link_layout.py --strict` **RC=0**（`_bss_end=0x01a1c4f8 < 0x02000000`，layout OK）。
- 取证镜像来源：本分支工作树本地构建，**未合并主线 `6e980a6`**；不含 `f87242d` S7a..S7e 打点。产品回归判定须另用主线 ISO `6e980a6`（载荷 `ab92b73f`，14/14 GREEN）对照。
- 截图 1280×1024 落本目录；串口落 `artifacts/gui-overnight/20261210/`。

## 逐张证据与判据

| 截图 | 证明的判据 | 串口关键行（原文） | 真机判定 |
|---|---|---|---|
| `md-welcome.png` | 浏览器 `/docs/welcome.md` 全屏帧；判据：无 `**`/`*`/反引号原文、无叠字、标题两档字号/留白差 | `BROWSER:nav idx=0 url=/docs/welcome.md`；`GUI:br bytes=741 nodes=0 blocks=26 ms=0 status=200 active=1 result=1` | 🟡 **部分达验收**。已改善：列表/正文 `*`/`**`/反引号标记已剥离（不再出现 `*` 与乱码），粗体/斜体以 bold/accent 区分；bullet 方块、分隔线单线、引用左竖线在。残留：① H1 顶部仍有轻微重影；② 标题字号档受内核 CJK 固定字模限制（中文不随 slot 放大），层级主要靠字重/颜色/留白区分，肉眼字号差有限；③ intro 段与「混排样式」段未在视口出现（疑似段落掉帧/折叠，待定位）。代码 span 演示内容 `#`/`####` 作为正文上屏（非标记泄漏）。 |
| `paint-open.png` | 开窗帧；判窗外灰块/竖条残影、控件叠字、画布尺寸 | `GUI:canvas w=400 h=300 active=1 result=1` | 🟢 画布 400×300、窗口 ~720×480；按钮缩写 Pen/Era/Lin/Rct/Ell/Pck、动作 Und/Rdo/Clr/Sav，无截断；状态行 `w=3 u=0/24` 单行不叠字；窗外桌面干净，无灰块/竖条。 |
| `paint-stroke.png` | 拖拽帧；判窗外残影是否消除 | （同一 `GUI:canvas` 会话；无 `PAINT:save`） | 🟡 窗外无残留：原窗外灰块/竖条已收进画布 client 区内（画布内浅灰块 + 右边缘细条，均在 400×300 缓冲内）；拖拽仍未干净命中画布（`u=0/24` 不变，未提交笔触），坐标映射/探针落点待下一轮复核。 |
| `paint-save.png` | 保存动作后画面 | 无 `PAINT:save` 行 | 🔴 Ctrl+S 落盘未真机证实。 |

## 串口日志对应

- `md-welcome.log`：`BROWSER:nav idx=0 url=/docs/welcome.md`、`GUI:br bytes=741 nodes=0 blocks=26 ms=0 status=200 active=1 result=1`；启动段 `S8 autostart done`(400ms) → `S9 shell prompt ready`。
- `paint.log`：`GUI:canvas w=400 h=300 active=1 result=1`（无 `PAINT:save`）。

## 根因与本轮改动（逐条）

- **行内标记泄漏**：根因为 `br_md_inline` 拷贝循环 off-by-one（`line[++i]` 取到标记位/错位字符），未闭合开标记也按闭合处理。改为显式下标按 `i+k`/`i+2`/`i+1` 拷贝，未闭合时吞掉开标记、标记不吐屏；标题文本同样过内联解析，不再直出原文。
- **标题层级**：标题走段列表渲染，按 H1/H2/H3/H4 套字号档 + bold + accent + 上下留白（H1 8/8、H2 6/6）。中文实际字号受内核 CJK 固定字模限制（见上残留②）。
- **绘图残影/叠字/尺寸**：画布 200×160→400×300，窗口放大 ~720×480；工具/动作按钮改 2–3 字母缩写，状态行改 `w=… u=…` 单行缩写；底层原语仍按 PW×PH 裁剪，溢出子块收进 client 区。

## 已知限制（不冒充通过）

- 内核只内置 PNG 解码器、无 PNG 编码器；绘图落盘为 24bpp BMP（T-2026-12-10-03）。
- CJK 字模为固定位图，不随 `font_size` slot 放大；标题层级在中文上主要靠字重/颜色/留白区分。
- 斜体无独立字形，以 accent 色区分。
- Quick Look v1 仅落地独立入口 `gui preview|ql <path>`，**本轮未做真机帧验证**；锁定只读缓冲、目录摘要、filemgr 空格触发留 v2（空格联动归 GUI 线）。
- `/docs/*.md` 在已格式化种子卷可读；未单独在未格式化空卷验证。
- 有序列表序号只取个位（T-2026-12-10-02）。

## 顺延到下一 QEMU 窗口

- 浏览器：H1 残余重影定位；正文 intro/混排两段掉帧/折叠定位；代码 span 演示符号是否需上屏的口径确认。
- 绘图：拖拽命中/坐标映射复核；Ctrl+S 落盘真机证实。
- `syntax.md` 全屏帧、Quick Look 真机帧（`gui preview|ql <path>`）；主线 ISO `6e980a6` 同探针对照。

## P0-1 图片查看器（2026-12-10 14:37 取证，`feat/apps-overnight` 合并 `bada984` 后）

- 根因：仓库此前**没有任何地方创建 `/samples/` 或样例文件**，`im_pick_default` 兜底到不存在的 `/samples/desktop.bmp`，三个解码器全败后统一落笼统「不支持的格式」；错误码未区分（文件不存在 / 扩展名不在白名单 / RLE / 位深 / PNG 深度）。
- 改动：
  - `tools/gen_samples.py`（纯 Python，无图片库）构建期生成 `extapp/samples/desktop.bmp`（24bpp BGR bottom-up，stride 4 对齐）、`photo32.bmp`（32bpp BGRA）、`demo.png`（8 位索引色 ct3 + PLTE）；`gen_builtin.py` 注册 `/samples/*`，`build.sh` 在 gen_builtin 前挂生成器，`ce_install_builtins()` 落盘。
  - `images.c`：`im_decode_bmp/ppm/png` 返回可区分错误码；`im_pick_default` 空目录给「未找到示例图片」独立提示；状态行按类给具体原因（不存在 / 扩展白名单 / RLE / 位深 / PNG probe·decode rc）；失败时 w/h 清零，不残留上一张图尺寸。
  - 解码链 bmp→ppm→png 三者都试，任一成功即显示；失败保留最具体的非 open-fail 原因。

### 逐张证据（串口 `images.log`）

| 截图 | 判据 | 串口关键行（原文） | 真机判定 |
|---|---|---|---|
| `img-bmp24.png` | 24bpp BMP 真能显示 | `GUI:img file=desktop.bmp w=64 h=48 ok=1 result=1 reason=` | 🟢 显示蓝/青渐变 + 红/绿块，状态栏 `desktop.bmp 64x48`。 |
| `img-bmp32.png` | 32bpp BMP 真能显示 | `GUI:img file=photo32.bmp w=64 h=48 ok=1 result=1 reason=` | 🟢 显示同图案，`photo32.bmp 64x48`。 |
| `img-png8.png` | PNG 8 位索引色真能显示 | `GUI:img file=demo.png w=64 h=48 ok=1 result=1 reason=` | 🟢 显示同图案，`demo.png 64x48`（ct3 PLTE 调色板解码）。 |
| `img-gif.png` | 非支持格式分类拒绝，不笼统 | `GUI:img file=evil.gif w=0 h=0 ok=0 result=0 reason=` | 🟢 状态栏 `格式 GIF 不支持（支持 BMP/PPM/PNG）`；w=0 h=0，无残留尺寸。 |

### 门禁（本轮复跑）

- `sh build.sh iso` **RC=0**（ISO 12,689,408 B）；`check_link_layout.py --strict` **RC=0**（`_bss_end=0x01a23978 < 0x02000000`，layout OK）。
- 单文件语法：`images.c` / `chrome.c` 均 `-Wall -O2 -std=c99` RC=0（仅既有缩进/丢弃限定符告警）。

## P0-2 Markdown 正文段落掉帧（2026-12-10 14:50 取证，`feat/apps-overnight`）

- 根因（两处叠加，均在 `browser.c` MD 解析链）：
  1. **空行丢弃段落（主因）**：`br_md_parse` 遇到空行直接 `pn=0`，把已折入 `para` 缓冲的段落文本**丢弃**而不 flush。welcome.md 的 intro 两段、「一段说明」两段后面各跟一个空行，于是整段正文掉帧（列表/标题/引用是块级元素、遇前已 flush，不受影响）。修法：空行先 `br_md_paragraph()` flush 再清空缓冲。
  2. **段落并入单行折行被裁**：`br_md_paragraph` 把整段多行并入一条 ROW；本渲染器 ROW 只做横向排布、不跨行折行，多行文本压成单行高。修法：按源行拆成多条 ROW（每行内联片段各自成行），行高与列表/标题口径一致。
- 改动：
  - `br_md_parse` 空行分支先 flush 挂起段落；普通段落缓冲源行用 `\n` 分隔。
  - 新增 `br_md_para_line()`，`br_md_paragraph()` 按 `\n` 拆行逐行渲染。
- 真机证据（`md-welcome.png`，串口 `md-welcome.log`）：`GUI:br bytes=741 nodes=0 blocks=40 ms=0 status=200 active=1 result=1`，`BROWSER:nav idx=0 url=/docs/welcome.md`。帧内可见 intro 两行、「一段说明」两行正文、四条列表、链接、引用；**粗体/斜体/行内代码/链接样式正确，无 `**`/`*`/反引号直出**。
- 门禁：`sh build.sh iso` **RC=0**（ISO 12,693,504 B）；`check_link_layout.py --strict` **RC=0**（`_bss_end=0x01a24978`，layout OK）。
- **残留未闭环**：H1（24px，`fs=3`）标题仍有轻微横向叠印/重影，两段正文已恢复；H1 字形双绘根因待下一轮定位（见 T-2026-12-10-23）。
- 回归复核：`md-syntax.png`，`GUI:br bytes=559 blocks=38 status=200 active=1 result=1`，标题层级/段落/粗斜体/代码/链接/有序列表渲染正常，无解析回归（有序序号仍取个位、H4 小字轻微裁剪为既有项）。

