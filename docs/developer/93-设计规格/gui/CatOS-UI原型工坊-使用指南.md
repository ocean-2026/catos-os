# CatOS UI 原型工坊 · 使用指南

> 工具文件：`docs/临时废弃/CatOS-UI原型工坊-2026-12-02.html`（单文件、零依赖，双击即开）
> 线上地址：见交付卡片（应用 `app_17k6pn9z6t5`）
> 契约来源：`kernel_v25/include/gui/block.h`（`blk_kind` 与 `blk_spec`）、`kernel_v25/src/gui/tokens.c`（三主题令牌）
> 版式规范：`docs/developer/93-设计规格/gui/HTML原型-开发规范-v3.html`（`data-*` 命名）

---

## 1. 它是什么

一个**块树渲染器**，不是一张画好的图。

输入是一棵 JSON 块树，输出是 800×600×24bpp 的 CatOS 画面。渲染用到的 kind 枚举、属性名、取值档位、主题令牌全部照抄内核契约，所以：

**原型里画得出来的，就是内核能摆出来的。**

三件事它都能做：

1. **看**：内置 7 套模板（桌面现状 / 全 kind 画廊 / 应用窗口 / Settings / 锚定浮层 / 浏览器 v0 / 空白根），对照真机核对。
2. **改**：右侧 JSON 编辑器，`Ctrl+Enter` 重渲染，错在哪写在状态条里。
3. **移交**：导出 JSON 存档，或导出 `data-blk` HTML 片段给别的页面 / 规范文档互操作。

---

## 2. 三种打开方式

| 方式 | 做法 | 适用 |
|---|---|---|
| 线上 | 打开交付链接 | 快速看、发给别人评审 |
| 本地 | 双击 `.html`，浏览器直接打开 | 离线改、随仓库走 |
| 带参 | `...?tpl=settings&theme=hc&look=g2&tab=guide` | 截图核对、直接落到某一屏 |

**URL 参数**

| 参数 | 取值 | 作用 |
|---|---|---|
| `tpl` | `desktop` / `gallery` / `appwindow` / `settings` / `popover` / `browser` / `empty` | 载入哪套模板 |
| `theme` | `dark` / `light` / `hc` | 主题，对应 `tokens.c` 三套令牌 |
| `look` | `flat` / `g2` | 现状绘制 / 目标绘制（圆角、阴影、透明度） |
| `tab` | `edit` / `gallery` / `guide` | 右侧初始面板 |
| `outline` | 任意值 | 打开块轮廓，点块可高亮 |

---

## 3. 三步上手

**第 1 步 · 认块**
右侧「块画廊」把 17 种 kind 各摆一遍，点卡片会往根节点塞一个实例，直接在画布上看到它长什么样、占多大。

**第 2 步 · 写树**
切到「编辑」，改 JSON，`Ctrl+Enter` 重渲染。也可以把 `.json` 文件直接拖进页面，或点「导入 JSON」选文件。

**第 3 步 · 交出**
- 「导出 JSON」：存成 `.json`，下次拖回来即恢复。
- 「导出 HTML」：生成用 `data-blk` / `data-x/y/w/h` 标注的 HTML 片段，贴进规范文档或别的原型页。

---

## 4. 树结构：两种容器语义

根节点必须是：

```json
{ "kind": "root", "w": 800, "h": 600, "color": { "bg": "bg" }, "children": [] }
```

子块的排布方式由**父容器**决定，这是最容易踩错的一条：

| 父容器 | 子块怎么定位 | 典型用途 |
|---|---|---|
| `root` / `free` | **绝对**：必须写 `place:[x,y]`（或 `pct`） | 桌面、任意摆位 |
| `column` / `row` | **流式**：按 `gap` 与 `pad` 依次排，写 `w`/`h` 控制自身 | 表单、列表、工具栏 |
| `surface` | **叶子块**：内核 `layout.c` 不把它当容器，子块全部叠在父内容原点 → **卡片请用 `column`** | 一块带底的承载面，最多放 1 个装饰子块 |
| `popover` | **流式**（纵向），按 `anchor` 锚定 | 菜单、浮层 |
| `stack` | **层叠**：子块写 `place` 叠放，后写的在上 | 应用窗口子树 |

> 绝对容器里忘了写 `place`，块会全部堆在 `(0,0)`，校验条会提示。
> `surface` 带 2 个以上子块会亮黄警告：这不是"卡片不够用"，是内核里它真的是叶子块（`BLK_SURFACE` 落 `layout.c` 的 `default: break`）。

**锚定浮层**：`{ "kind":"popover", "anchor":"start" }` 会贴到 `id="start"` 那块的上沿；锚点找不到就回退到自己的 `place`。

---

## 5. 常用字段

| 字段 | 取值 | 说明 |
|---|---|---|
| `place` | `[x,y]` 或 `{pct:[x,y]}` | 只对绝对容器生效；`pct` 是父尺寸百分比 |
| `w` / `h` | 数字或 `"50%"` | 不写则按内容撑开 |
| `pad` / `gap` / `margin` | 数字或 `[上,右,下,左]` | 按 8px 栅格取值 |
| `color` | `{bg,fg}` | 写令牌名 `bg/panel/bar/line/fg/accent`，或 `#RRGGBB` |
| `border` | `{w, sides:"trbl", color}` | `sides` 省略 = 四边 |
| `radius` | `0..63` / `"pill"` / `"auto"` / `[tl,tr,br,bl]` | HC 主题下强制 0 |
| `shape` | `arc` / `squircle` | `squircle` 不允许逐角混用（R-7.5-03） |
| `alpha` | `0..255` | 默认 `ordered16` 量化到 16 档 |
| `elev` | `0..5` | 只有 `look=g2` 才有阴影 |
| `layer` | `0/100/200/3000/4000/5000` | BG / CONTENT / WORK / CHROME / OVERLAY / TOAST |
| `font` | `{size:8\|16\|24\|32, bold, lineH, tabular}` | 四档字号，行高默认 16 |
| `overflow` | `clip` / `visible` / `scroll` | `scroll` 出滚动条 |
| `align` | `[主轴, 交叉轴]` | 流式容器用，`between` 可用 |
| `wrap` / `ellipsis` | 布尔 | 文本换行 / 截断加省略号 |

**主题令牌**（`tokens.c` 原值）

| 主题 | fg | bg | panel | bar | line | accent |
|---|---|---|---|---|---|---|
| dark | `#E8E8EC` | `#1E1E26` | `#2A2A34` | `#3A3A48` | `#555A66` | `#4C8DFF` |
| light | `#181820` | `#ECECF1` | `#DDDDE6` | `#C8C8D6` | `#8A8F9E` | `#2563D8` |
| hc | `#FFFFFF` | `#000000` | `#101010` | `#202020` | `#FFFF00` | `#FFFF00` |

HC 主题额外规则：边框 2px、圆角全 0。

---

## 6. 17 种 kind 怎么用

| kind | 一句话 | 备注 |
|---|---|---|
| `root` | 整屏根 | 必有，且 `w/h` 默认 800×600 |
| `column` | 纵向流式 | 表单、设置项 |
| `row` | 横向流式 | 工具栏、按钮组 |
| `stack` | 层叠容器 | 应用窗口子树，子块绝对叠放 |
| `text` | 文本 | `wrap` 换行、`ellipsis` 截断 |
| `rect` | 纯色矩形 | 底色、色块 |
| `image` | 位图 | 原型里无 `img` 时画占位框 |
| `surface` | 承载面（**叶子块**） | 自带 `pad` 与底色；卡片请用 `column` |
| `spacer` | 占位 | 流式容器里顶开距离 |
| `divider` | 分隔线 | 默认 1px，色取 `line` |
| `canvas` | 24bpp 画布 | 原型里画网格表示 |
| `free` | 自由容器 | 子块绝对定位 |
| `button` | 按钮 | `text` 是文案 |
| `input` | 单行输入 | 画成带边框的行 |
| `term` | 块内终端 | `lines` 数组给行文本 |
| `popover` | 锚定浮层 | `anchor` 指向块 `id`，自动贴上方 |
| `icon` | 内置单色图标 | `icon` 数字 0..15，`tint` 取令牌 |

---

## 7. 校验在查什么

状态条会直接报错并**拒绝渲染**（红）或**照渲但提醒**（黄）。

- 硬错误：根不是 `root`、未知 `kind`、`id` 重复、`alpha` 越界、`elev` 越界、`shape` 非法、`squircle` 逐角混用。
- 软提醒：字号不在 8/16/24/32、`image` 没给 `img`、绝对容器里的子块没写 `place`、`popover` 的 `anchor` 找不到目标、**`surface` 超过 1 个子块**、**字符不在字形表**、**`icon` 越界**、**`radius` 不在量化桶**。

校验**只管契约合法性，不管视觉重叠**——两块压在一起它不会吭声，这是有意的：真机也不会拦。

---

## 8. 设计限制（硬约束，违反即返工）

这一节是 2026-12-03 评估 `browser.json` 时踩到的真实问题，逐条落到内核实现。**下不为例**：先过这张表再动手画，校验条已内置左边四类检查。

| 限制 | 内核真相（文件:位置） | 违规后果与正确做法 |
|---|---|---|
| `surface` 是叶子块 | `layout.c:296-317` 只有 COLUMN/ROW/STACK/ROOT/FREE 进容器分支，`BLK_SURFACE` 落 `default: break` | 多子块全部叠在父内容原点 → **卡片一律用 `column`**，`surface` 最多放 1 个装饰子块 |
| 图标只有 9 个 | `icons.c:16` `ICON_GLYPH[9][16]`：0 menu / 1 search / 2 settings / 3 file / 4 folder / 5 warn / 6 info / 7 close / 8 catos | 拿 2 当"文档"、8 当"猫头 logo"是错的 → 按语义选，不要按编号占位 |
| 字形只有 ASCII + 汉字 | `render_font.c`：8×16 ASCII(0x20..0x7E) + Unifont 汉字(U+4E00..U+9FA0) | `‹ › ⟳ ★ ⋯ × − □` 全部渲染成 `?` → 换 ASCII 或内置图标 |
| 圆角会被量化 | `paint.c:604` `CAP2_RADII{4,8,12,16,24,32,48,64}` + `cap2_bucket` | `radius:6` 落 4/8 → 写 4 或 8；`auto` 走 `CALM_RADII{8,12,16,24}` |
| 栅格只在 calm 档 | `layout.c:51-57` `grid_snap` 归到 {4,8,12,16,24}，仅 `style_calm==1`（默认 0，见 `settings.c`） | 切 "Calm & soft" 后 16/20/22px 紧凑工具条被抬到 ≥24 → 设计紧凑 chrome 要留余量 |
| 字号四档 | `font_size` 0=16 / 1=8 / 2=16 / 3=24 / 4=32 | 13px、18px 不存在 |
| 尺寸按现状，不按设计稿 | `browser.c` `BR_VP_W=560` / `BR_VP_H=300`，整窗 560×358 | 照 640×480 画 → 真机装不下；先查 `BR_*` 常量再定窗 |
| 现状浏览器没有的能力 | 无 tab strip、无视口滚动、`tk_name` 无 `div/span`、`br_css` 无 `border-radius` | 画进"现状"稿就是假需求 → 单独立项（见评估文档 §3-C） |

---

## 9. 边界：它不是全能

**近似实现**

- `ordered16` 抖动被简化成 16 档不透明度，不是真抖动图案。
- `squircle` 依赖浏览器 `corner-shape`；不支持的浏览器（含当前 Edge/Chrome 多数版本）会退化成普通圆角。
- `canvas` 只画网格示意，不解码真位图。

**没有实现**

- 真位图解码、真终端行环与滚动回看
- 滚动惯性、键盘焦点链、拖拽重排
- `stroke`（E 轮描边）、`anim_*` 动画、`hc_force` 强制高对比、按钮 `img/icon_sz/icon_pos`
- 多块命中测试与真实事件路由（点块只做轮廓高亮）

**不负责**

- 不生成内核代码，不做 ABI 检查，不替代门禁
- 不保证与真机 1:1 像素对齐，只保证契约一致、结构一致

---

## 10. 与实机的关系

| 概念 | 原型 | 实机 |
|---|---|---|
| 几何 | `place` / 流式排布 | 只有 `layout.c` 写 `block.x/y/w/h` |
| 置脏 | 每次重渲染整棵树 | `compose.c` 的 `mark_subtree_paint` |
| 像素 | CSS 盒子 | 只有画布通道 `cvchan.c` |
| 主题 | 三套 CSS 变量 | `tokens.c` 三套令牌 |
| 外观 | `flat` / `g2` 开关 | `flat` 是现状，`g2` 是目标绘制能力，**内核尚未全实现** |

默认 `flat`：直角、无阴影、不透明。切到 `g2` 只是预览目标能力，别把 g2 截图当成"已实现"的证据。

---

## 11. 常见问题

**画布全黑 / 只有底色**
根 `rect` 或 `root` 的 `color.bg` 写错，或子块落在了 `place` 外面。

**块挤成一堆**
父容器是 `root`/`free`，子块没写 `place`。要么补 `place`，要么换成 `column`/`row`。

**文字被裁一半**
`h` 小于行高。16px 字行高 16，写 `h:16` 刚好；24/32 字号要么给足高度，要么显式写 `font.lineH`。

**浮层跑到屏幕外**
`anchor` 指向的块不存在，回退到了 `place:[8,8]` 附近的默认位。检查 `id` 拼写。

**导出的 HTML 贴过去样式不对**
导出的片段只用 `data-*` 标注与内联几何，主题色依赖宿主页面的 CSS 变量。要么一并带走 `<style>` 里的令牌定义，要么只当结构参考。

---

## 12. 变更记录

- 2026-12-02 首版：17 kind 渲染器 + JSON 编辑器 + 6 模板 + 三主题 + flat/g2 + 导出 JSON/HTML + 内嵌指南。已核对桌面、画廊、应用窗口、Settings、浮层、HC/light/g2 六个视图。
- 2026-12-03：新增第 8 节「设计限制（硬约束，违反即返工）」——把 browser.json 评估踩到的 8 类问题（surface 叶子块 / 9 图标槽位 / 字形表 / 圆角桶 / calm 栅格 / 字号四档 / 窗尺寸 / v0 缺失能力）写成表；校验器新增字形表、图标越界、圆角桶三类检查。
- 2026-12-03：`surface` 口径修正为"叶子块"（子块在内容原点叠放，与 `layout.c` 一致），画廊容器改 `column`，校验新增 `surface 多子块` 告警；新增模板 `浏览器 v0（现状可落地）`（560×358，对齐 `browser.c`）。
