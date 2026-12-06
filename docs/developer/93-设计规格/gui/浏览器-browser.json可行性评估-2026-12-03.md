# browser.json 在 CatOS 中的可行性评估（2026-12-03）

评估对象：`C:\Users\Admin\Downloads\browser.json`（800×600 根树 + 640×480 浏览器 `stack`，8.2 KB）。
评估口径：**逐条落到真实内核契约**（`blk_kind` 17 种、布局/合成/字形/图标/主题的真实实现），不按"看起来像"打分。
原型工具：`docs/临时废弃/CatOS-UI原型工坊-2026-12-02.html`（模板 `浏览器 v0（现状可落地）` 即本文的可落地对照稿）。

---

## 1. 结论速览

| 结论 | 内容 |
|---|---|
| **骨架能画** | 窗口 `stack` + 标题条 `row` + 工具条 `row` + 内容 `column` + 状态行 `text`，这五层在真机上都能一一对应到 `browser.c` 的实际结构 |
| **6 处卡片容器必须改** | `surface` 在内核里是**叶子块**（`layout.c:296-317` 只有 COLUMN/ROW/STACK/ROOT/FREE 进容器分支，`BLK_SURFACE` 落 `default: break`），多子块卡片会全部叠在父内容原点 → 卡死。卡片一律用 `column` |
| **全部图标语义错** | 内核只有 9 个 16×16 位图字形（`icons.c:16`），`0 menu / 1 search / 2 settings / 3 file / 4 folder / 5 warn / 6 info / 7 close / 8 catos`。稿里的 `2/8/5/7/3` 想表达的是文档/猫头/主题/导出/PDF，全是另一回事 |
| **全部符号字形缺失** | 字体只有 8×16 ASCII（0x20..0x7E）+ Unifont 汉字（`render_font.c`）。`‹ › ⟳ ★ ⋯ × − □` 一个都不在表里 → 真机一律 `?`。窗口按钮 `− □ ×`、工具条 `‹ › ⟳`、`★ ⋯ +` 全部要换 ASCII 或内置图标 |
| **中文没问题** | `textlayout.c` 有 UTF-8 解码 + 宽字路径 + 汉字 2×2 覆盖率降档，16px 汉字正常 |
| **圆角会被量化** | `resolve_corner` 收真实 px，但渲染走 `cap2_bucket` → `CAP2_RADII{4,8,12,16,24,32,48,64}`。`radius:6` 落 4/8，`radius:4` 准 |
| **紧凑 chrome 在 calm 档会变形** | `grid_snap`（`layout.c:51`）把 pad/gap 归到 {4,8,12,16,24}、>24 一律 24，但**只在 `style_calm==1` 时生效**（`settings.c:39/51-59`，默认 0）。默认档 16/20/22px 原样；切到 "Calm & soft" 后会被抬到 ≥24 |
| **标签页做不到** | `browser.c` 全文无 tab strip；多开靠 `BR_MAX=2` 两个实例，没有"新标签/关标签/激活切换/每标签历史" |
| **页面内卡片做不到（v0）** | `browser.c:436-464` 的 `tk_name` 只有 h1/h2/h3/p/ul/ol/li/br/table/tr/td/th/a/b/strong/em/img/script/style/head/body/title/meta/link，**没有 div/span**；`br_css` 只有 fg/bg/pad/border_w/align/req_w/req_h/max_w，**没有 border-radius** → 稿里"圆角卡片 + 三列卡"的页面内容会退化成纯文本流 |
| **窗口尺寸不对** | 现状 `BR_VP_W=560 / BR_VP_H=300`，整窗 560×358（20+22+300+16）。稿用 640×480 |

**一句话**：把 browser.json 当**目标设计稿**是好的——它把"标签页 + 圆角卡片 + 图标化工具条"讲清楚了；但直接当**可运行 UI 树**塞进内核不行，需要一次口径翻译（surface→column、符号→ASCII、图标语义重选、圆角改 4/8、尺寸改 560×358）。

---

## 2. 逐项证据

### 2.1 布局与容器

- 容器判定：`kernel_v25/src/gui/layout.c:296-317`。`BLK_COLUMN/ROW/STACK/ROOT/FREE` 走 `layout_column/row/stack/free`，其余 kind（含 `SURFACE`、`TEXT`、`RECT`）落 `default: break`。
- `SURFACE` 未进容器分支时，子块继承父内容原点 `b->x + pad_l, b->y + pad_t`（同文件），所以"一张卡片里放三个块"会叠成一坨。`desc.c:145` 有 `b_surface()` 定义，但全仓库没有组件用它当容器。
- 结论：browser.json 里 6 处 `surface`（页面卡片、三列卡、双列说明卡）**全部改 `column`**；`surface` 只适合当"一块带底的承载面"，最多放 1 个装饰子块。

### 2.2 字形与图标

- `icons.c:16`：`ICON_GLYPH[9][16]`，9 个 16×16 位图，语义固定（见上表）。
- `icons.c:100-113`：`<16px` 走 `dw/dh` 缩放；`>=24px` 走 `scale=2`；20px 走 `scale=1` 居中；12px 缩放不裁切。
- `render_font.c`：ASCII 8×16（0x20..0x7E）+ `render_font_hz`（U+4E00..U+9FA0 的 Unifont 16×16）。
- 因此：`‹ › ⟳ ★ ⋯ × − □` 渲染成 `?`；`− □ ×` 这三个窗口按钮必须换 `x` / `_` / `[]` 或直接用 icon 7。

### 2.3 圆角、阴影、边框、层叠

- `paint.c:604` `CAP2_RADII{4,8,12,16,24,32,48,64}`；`resolve_corner`（681-710）收真实 px（`128=pill`、`255=auto` 走 `CALM_RADII{8,12,16,24}`），但 `cap2_corner_cov` 走 `cap2_bucket` 量化到上面 8 档。
- `shadows.c`：`elev` 0..5 是真实的 cap2 九宫阴影（6 档预生成）；HC 主题 shadow 全 0 改描边。稿里 `elev:2` 可用。
- `paint.c:810/836`：`border_sides` 已实现，cap2/plain 两路都支持。
- 层叠：`layer` 0/100/200/3000/4000/5000，`z` 在层内叠加；父子同层靠"先序父底先、子内容后"，不靠创建顺序。

### 2.4 字体与网格

- 字号四档：`font_size` 0=16 / 1=8 / 2=16 / 3=24 / 4=32。
- `grid_snap`（`layout.c:51-57`）只在 `gui_style_calm()==1` 时把 pad/gap 归到 {4,8,12,16,24}。`settings.c` 读 `/etc/style` 含 `calm` 才置 1，默认 0（App custom）。
- 影响：工具条 16/20/22px 的紧凑控件在默认档没问题；一旦用户切 "Calm & soft"，这些会被抬到 ≥24，工具条会变形。设计上要么接受，要么把工具条改成"图标 + 自适应宽"。

### 2.5 现状浏览器组件的真实结构

`kernel_v25/src/gui/browser.c`（54 KB，启动菜单 `ACT_BROWSER=5` → `chrome.c:150/1576`）：

| 部位 | 现状 | 与 browser.json 的差 |
|---|---|---|
| 标题条 | 20px，`Browser`/`浏览器` + 20×16 `x` 关闭钮 | 稿里还有 `− □ ×` 三钮 → 内核只有关闭 |
| 工具条 | 22px，Back/Fwd/Refresh/Stop 四个 **56×20 文字按钮** + 地址栏 | 稿用符号按钮 + 428px 地址栏；地址栏在现状是 **TEXT + `br_addr_render` 自绘**，不是 `BLK_INPUT` |
| 内容区 | `BLK_COLUMN` 560×300，超出的由裁剪栈裁掉 | 稿 638×390 + 卡片 |
| 状态行 | 16px 纯文本 | 稿有路径/渲染器/百分比三段 |
| 实例 | `BR_MAX=2`，`BR_HTML_CAP=288KiB`，`BR_MAX_PAGES=72`，`BR_URL_MAX=160`，`BR_HIST_MAX=8` | 稿的 2 个标签页靠"开两个窗口"近似，不是真标签 |
| 滚动 | grep `scroll|OVF_` 在 browser.c **0 命中** | v0 明确砍掉"滚动整页重建" |
| 地址输入 | `inputbox.c` 头注释写明 "v1 单实例" | 若改用 `BLK_INPUT` 会与 `BR_MAX=2` 多开冲突 |

### 2.6 还有一条硬缺口：没有 JSON 直读入口

`decl.c` 只吃 C 侧 `blk_spec`，没有 `data-blk`/JSON 解析器。所以原型工坊导出的 JSON / `data-blk` HTML **需要一层翻译**（工具侧生成 C 数组，或加一个 `gui_tree_from_json`）才能进内核。这一步不做，任何"上传 UI 树"都停在工具里。

---

## 3. 三档落地方案

### A. 现状可落地（今天就能画出来）

工具里选模板 `浏览器 v0（现状可落地）`，要点：

1. 窗口 `stack` 560×358（不是 640×480），`radius:8`、`elev:2`；
2. 标题条 20px：`text 'Browser'` + `button 20×16 'x'`；
3. 工具条 22px：4 个 56×20 文字按钮（字号 8）+ 300px 地址 `surface`（里面一个 `text`）；
4. 视口 `column` 556×286，`pad:4 gap:8`；页面卡片一律 `column`（`radius:8`、`border:1 line`、`pad:12`）；
5. 状态行 `text` 16px，`ready · 0 B · 块树渲染器 100%`；
6. 图标只用 `icon:1 search / 3 file / 4 folder`，按钮只用 ASCII。

### B. 小改可落地（1 刀内核改动）

- 工具条按钮改图标按钮（用 `icon` 7 close、5 warn 当 stop），窗口加 `−`/`□` 需要新字形或新 icon 槽；
- `radius:6 → 4|8`；页面卡片改用 `surface + 单子块` 或继续 `column`；
- 加 `align:['between','center']` 到标题条，右侧放 `x`（现状已是）。

### C. 目标版（需要新能力，不在本轮）

| 需求 | 需要补 |
|---|---|
| 标签页条 | `browser.c` 加 tab strip：每标签独立历史/地址/滚动位；`BR_MAX` 从"实例数"改成"标签数"，或引入 `BLK_TABSTRIP` kind（ABI append-only） |
| 页面卡片/圆角 | `br_css` 扩 `border-radius` + `div/section` 白名单；或走 `catos://blocks` 声明式页面（直接吃块树 JSON，绕开 HTML 解析） |
| 滚动 | 视口加 `OVF_` + 滚动条组件（`scroll` 已有原型语义） |
| UI 树上传 | `gui_tree_from_json`（或工具生成 C 数组）+ 校验器（复用原型工坊的 `validate` 规则） |

---

## 4. 把 browser.json 翻成可运行树的对照表

| browser.json | 现状内核 | 处置 |
|---|---|---|
| `surface` 当卡片（6 处） | 叶子块，子块叠一点 | → `column` |
| `icon 2/8/5/7/3` | 2=settings、8=catos、5=warn、7=close、3=file | 重选：搜索 1、文件 3/4、关闭 7 |
| `‹ › ⟳` `★ ⋯ +` `− □ ×` | AsciiOnly 8×16，汉字另表 | 换 ASCII 或 icon |
| `radius:6` | 量化到 4/8 | 改 4 或 8 |
| 640×480 | 560×358（BR_VP 560×300） | 改尺寸 |
| 标签页 2 个 + 右侧 `−□×` | 无 tab strip，只有 1 个关闭钮 | 目标版；现状用两实例近似 |
| 页面内三列卡片 | HTML v0 无 div/span/圆角 | 目标版；现状退化为文本流 |
| 状态行三段 | 现状单行文本 | 可保留单行，分段需自绘 |

---

## 5. 勘误（2026-12-06 复核，以代码为准）

> 触发：浏览器 v2 设计（`browser-v2.md`）逐条核码后发现本文有 3 条结论被当成"硬约束"引用，实际是**"browser.c 没接线"**而不是"内核没能力"。原文不改（保留 2026-12-03 的认知），在此订正口径。

| 原文位置 | 原文结论 | 复核结论（证据） |
|---|---|---|
| §1 结论速览「标签页做不到」 | 无 tab strip、`BR_MAX=2` 只能开两窗 | **可做，且不需要新 kind**：标签条 = 窗口内 `b_row`；每标签独立 URL/历史/HTML 帧页/滚动位；仍只 `inst_register` 一次（`browser.c:1321`），registry 归属模型不动。见 `browser-v2.md §3` |
| §1 / §2.5「滚动 0 命中」 | v0 明确砍掉滚动，滚动要`OVF_` + 滚动条组件 | **契约已具备**：`block.h:46-49`（`OVF_SCROLL`）、`block.h:155`（`scroll_x/y`）、`paint.c:1366-1378`（平移栈 + 滚动条）、`sb.c:44,99-120`、`input.c:274-277`（滚轮父链）；且 `sb-wheel` 有生产路径探针 `cap2p_interact.c:505-538`。缺的只是 `browser.c:982-984` 没设 `overflow=OVF_SCROLL` |
| §2.5「图片」 | v0 砍掉内联图片网络拉取、stb_image 留待下一版 | **本地 BMP/PPM 已解**（`browser.c:564-634`）；**PNG 解码器已编进内核**（`build.sh:170,188`，唯一调用方 `images.c:215-228`，接口 `png.h:55-62`），只差浏览器适配层。仍不做的：网络图片（违反单连接）、JPEG（需 stb） |

**另外两条补充（不推翻原文，只是把话说准）**：
- §2.3「圆角会被量化」成立（`paint.c:807-808,928`），但**逐角字段 `corner_tl/tr/br/bl` 已在契约**（`block.h:162`），页面内圆角不需要新字段、不需要新 kind。
- §2.4「calm 档 grid_snap 抬 pad」成立（`layout.c:51-57`），仅 `style_calm==1` 生效；v2 用显式像素规避，变形记为已知限制。

---

## 5. 使用原型自检

```powershell
# 打开工坊，选模板「浏览器 v0（现状可落地）」
Start-Process 'D:\CatOs\docs\临时废弃\CatOS-UI原型工坊-2026-12-02.html'
```

- 模板下拉 = `浏览器 v0`；编辑器里就是第 3 节 A 档的树；
- 点「渲染」后看 `校验` 面板：`surface` 多子块会亮黄警告（新增规则）；
- 点「导出 JSON」得到可直接改的树；点「导出 HTML」得到带 `data-blk` 的静态页（给设计评审用）。

## 6. 不做的事

- 不把 browser.json 当"内核可直接吃的树"提交；
- 不为它新增 `blk_kind`（标签条等留到目标版单独立项）；
- 不动 `tls.c` / `tls_aes.c`（网络线既有约束）；
- 不改 `BR_MAX`/`BR_HTML_CAP` 等既有常量来"凑"设计稿尺寸。

---

## 变更记录

- 2026-12-03：首版。依据 `browser.json`（8.2 KB）+ `block.h`/`layout.c`/`paint.c`/`icons.c`/`textlayout.c`/`render_font.c`/`browser.c`/`settings.c` 实读结论；同步在原型工坊新增 `浏览器 v0（现状可落地）` 模板与 `surface 多子块` 校验告警。
