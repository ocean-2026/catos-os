# 03 · CatOS 块化 GUI 内核契约审计（浏览器 v2 四项新渲染能力成本）

- 审计对象：`/home/user/work/catos-os`（worktree，分支 gui4-fix，工作树脏；未 checkout / commit / stash）
- 内核源码根：`kernel_v25/src/`；GUI 目录：`kernel_v25/src/gui/`
- 审计时间：2026-12-06（只读；未跑 QEMU、未跑门禁、未改源码、未做 git 操作）
- 行号均为本次实际读取文件所得；无法确认处标注「未确认」。

> 说明：仓库内不存在 `render_font.c` 于 `gui/` 目录；真实路径为 `kernel_v25/src/render_font.c`。
> 不存在独立 `style.c / border.c / radius.c`；边框/圆角/阴影分别落在 `paint.c`、`shadows.c`。

---

## 1. 块类型全枚举

枚举定义：`kernel_v25/include/gui/block.h:23-42`，共 **17 种** `BLK_*`：

| # | kind | 定义行（block.h） | 归类 |
|---|------|------|------|
| 0 | BLK_ROOT | 24 | 容器（layout_stack 口径，见 layout.c:314） |
| 1 | BLK_COLUMN | 25 | 容器（纵向主轴） |
| 2 | BLK_ROW | 26 | 容器（横向主轴） |
| 3 | BLK_STACK | 27 | 容器（层叠） |
| 4 | BLK_TEXT | 28 | 叶子 |
| 5 | BLK_RECT | 29 | 叶子（可铺底/描边） |
| 6 | BLK_IMAGE | 30 | 叶子（位图 blit） |
| 7 | BLK_SURFACE | 31 | 叶子（位图 blit，见 §2） |
| 8 | BLK_SPACER | 32 | 叶子 |
| 9 | BLK_DIVIDER | 33 | 叶子 |
| 10 | BLK_CANVAS | 34 | 叶子（运行时缓冲） |
| 11 | BLK_FREE | 35 | 容器（自由布局，锚点/百分比） |
| 12 | BLK_BUTTON | 36 | 叶子（按钮） |
| 13 | BLK_INPUT | 37 | 叶子（单行输入） |
| 14 | BLK_TERM | 38 | 叶子（块内终端） |
| 15 | BLK_POPOVER | 40 | 容器语义由 popover.c 专项布局（layout.c:490） |
| 16 | BLK_ICON | 41 | 叶子（内置单色图标） |

### 容器判定落点（两处独立判定，口径必须一致）

- **measure 聚合判定**：`gui/layout.c:101-102` —— 仅 `BLK_COLUMN / BLK_ROW / BLK_STACK / BLK_FREE` 进入子树自然宽高聚合；其余 kind 走叶子分支 `layout.c:123-126`。
- **layout 分发判定**：`gui/layout.c:310-317`
  - `BLK_COLUMN` → `layout_column`（311）
  - `BLK_ROW` → `layout_row`（312）
  - `BLK_STACK` / `BLK_ROOT` → `layout_stack`（313-314）
  - `BLK_FREE` → `layout_free`（315）
  - `default: break;`（316）：其余 kind 不在 switch 内做子树布局。
- **叶子回退路径**：`gui/layout.c:320-332` —— 非上述五种容器的块，其子块被逐个放到父内容框左上角 `(lx, ly)`，不做 row/column 流排；`BLK_POPOVER` 的几何由 `pop_walk → pop_layout` 第二趟处理（`layout.c:488-491`）。

### 现有浏览器 v1 的标签→块映射

`gui/browser.c:447-456` 标签表只收录：`h1/h2/h3/p/ul/ol/li/br/table/tr/td/th/a/b/strong/em/img/script/style/head/body/title/meta/link`。
**`div`、`span` 不在表内**，落到 `TK_OTHER`；解析 switch `default: break;`（`browser.c:779`），闭合标签同样 `default: break;`（`browser.c:788`）——既不推容器栈，也不换行。

---

## 2. `BLK_SURFACE` 是不是容器

**结论：不是容器，是叶子位图块。**

证据链：

- 构造 API：`gui/desc.c:160` `b_surface(...)`。
- 自然宽高按位图取：`gui/layout.c:41-43`（宽 = `pix_w`）、`layout.c:83-85`（高 = `pix_h`），与 `BLK_IMAGE / BLK_CANVAS` 同口径；不聚合子树。
- 布局：不在 `layout.c:310-317` 容器分发内；若挂了子块，子块走 `layout.c:320-332` 叶子回退，全部堆在内容框左上角，无流排、无换行。
- 绘制：`gui/paint.c:1240-1247`，`BLK_IMAGE` 与 `BLK_SURFACE` 共用同一分支——按 `b->pix` blit（`FIT_FILL` 拉伸 1242-1244，否则 1:1 `gui_blit24` 1246）；**该分支不调 `body_fill`、不调 `body_border`、不走阴影描边**（对比 RECT `paint.c:1227-1231`、容器 `paint.c:1307-1317`）。

**拿 SURFACE 当卡片会发生什么：**

1. 卡片底色/描边/圆角阴影画不出来：绘制分支只 blit 位图，背景必须由父块或兄弟块承担。
2. 卡片内文字/子元素不会排成流：全部叠在左上角 `pad` 偏移处（`layout.c:323-327`）。
3. 自然尺寸跟随位图 `pix_w/pix_h`（`layout.c:41-43, 83-85`）；未显式 `req_w/req_h` 时，空 `pix` 的 SURFACE 自然宽高为 0。
4. 若确需「卡片」语义，现有正确落点是 `BLK_RECT`（`paint.c:1227-1231`，可铺底 + 描边 + 圆角 + 阴影）或 `BLK_COLUMN/ROW/STACK/FREE`（`paint.c:1307-1317`）。

---

## 3. 布局能力矩阵

| 能力 | 现状 | 证据（文件:行号） | 浏览器 v2 需要 | 门槛/成本 |
|------|------|------|------|------|
| pad 内边距 | 已实现；8pt 网格归整到 {4,8,12,16,24} | `layout.c:303-306`（内容框扣 pad）；`layout.c:51-57`（`grid_snap`）；字段 `block.h:118` | CSS padding | 无新契约；解析期写入 `pad_t/r/b/l` 即可 |
| gap 间距 | 已实现（主轴间距，网格归整） | `layout.c:109, 162, 193`；字段 `block.h:119` | CSS gap | 无新契约 |
| align 主轴对齐 | 已实现：START / CENTER / END / SPACE_BETWEEN | 枚举 `block.h:85-90`；COLUMN `layout.c:167-175`；ROW `layout.c:197-206` | text-align / justify-start/end/center | 无 space-around / space-evenly；需要时只能近似 |
| align 交叉轴对齐 | 已实现：START / CENTER / END / STRETCH | 枚举 `block.h:93-98`；`layout.c:145-152` | align-items | 无新契约 |
| align_self | 字段已镜像，**无消费者**（死字段） | 镜像 `desc.c:34`；`layout.c` 全文无 `align_self` 读取 | 子项独立对齐 | 若 CSS `align-self` 要落地，需在 `place_child`（`layout.c:139-154`）补读取逻辑；属小改 |
| justify（分布） | 仅 `ALN_SPACE_BETWEEN` 一种分布 | `block.h:89`；`layout.c:172-175, 203-206` | space-between / around / evenly | around/evenly 未实现；改内核增量小 |
| grow（弹性放大） | **未实现**：spec/block 无 grow/flex 字段 | `block.h:116-196` 全字段无 grow；`layout.c` measure/place 无 flex 分配 | flex-grow / 撑满剩余空间 | 缺整套弹性分配算法；ROW/COLUMN 剩余空间当前只被 `SPACE_BETWEEN` 消耗 |
| shrink（弹性收缩） | **未实现**：无 shrink 字段；内容超框靠 clamp/clip | 无对应字段；几何收缩见 `layout.c:19-31` `clamp_child` | flex-shrink | 同 grow，缺弹性收缩 |
| min / max 尺寸 | 字段存在；**仅 FREE 子块在 `layout_free_child` 内强制**；COLUMN/ROW 不消费 | 字段 `block.h:146`；消费 `layout.c:256-259`（仅 `layout_free` 路径） | min-width / max-width | 流式容器内 min/max 不生效；要落地需在 measure/place 补约束 |
| overflow 表达 | 已实现三态：CLIP / VISIBLE / SCROLL | 枚举 `block.h:45-49`；几何收缩 `layout.c:19-31`；生效裁剪 `layout.c:367-407`；绘制裁剪 `paint.c:1354-1360` | overflow: hidden / visible / scroll | 三态齐全 |
| scroll 页内滚动 | 已实现：`OVF_SCROLL` + `scroll_x/y` 平移栈 + 标准滚动条 + 滚轮 | 字段 `block.h:155`；平移栈 `paint.c:1366-1367, 1376`；滚动条 `sb.c` 全文；滚轮 `sb.c:99-120`；沿父链找可滚块 `input.c:274-277`；内容 extent `sb.c:16-25` | 页面滚动 | 机制可复用；见 §8(c) |
| 「内容超出视口」表达方式 | 有：子块绝对几何可越界，视觉/命中按 overflow 对齐；`OVF_SCROLL` 不改子树几何，只按 `scroll_x/y` 平移绘制 | `block.h:47-48` 注释；`layout.c:16-18`；`paint.c:1366-1367` | 长页面 > 视口 | 无「内容自然高 vs 视口高」的显式比对 API；滚动上限由 `content_extent` 现算（`sb.c:16-25, 105-118`） |

---

## 4. 绘制能力矩阵

| 能力 | 现状 | 证据（文件:行号） | 浏览器 v2 需要 | 门槛/成本 |
|------|------|------|------|------|
| 圆角 · calm 档位表 | 4 档：{8, 12, 16, 24} | `paint.c:398-399` `CALM_RADII` | — | 旧 calm 口径 |
| 圆角 · cap2 量化档位表 | 8 档：{4, 8, 12, 16, 24, 32, 48, 64}；声明值先 `cap2_bucket` 归桶再取桶值 | `paint.c:807-808` `CAP2_RADII`；归桶 `paint.c:825-828`；落地 `paint.c:928` | border-radius | 任意 px 半径会被量化到上述 8 档；<4px 清零（`paint.c:931`） |
| 圆角 · `resolve_corner` 接受值 | 逐角 `corner_tl/tr/br/bl`：0..63 px；**128 = pill**（短边/2，封顶 64）；**255 = auto**（跟 calm 档位 + 父半径内缩）；HC 强制清零 | 编码注释 `block.h:162`；解析 `paint.c:885-914`；父半径继承 `paint.c:871-883`；HC 清零 `paint.c:886, 842` | px / % / pill | 无百分比半径；`%` 需换算后映射到档位 |
| 圆角 · 形态 | ARC / SQUIRCLE 两种；SQUIRCLE 阶数仅认 0/45/50，其余钳 50 | `block.h:184-185`；`paint.c:496-507` | — | 与 CSS 圆角无直接对应，本轮可不暴露 |
| 边框 · 边侧掩码 | bit0 l / bit1 r / bit2 t / bit3 b；0 = 全边（旧行为） | 字段 `block.h:174`；镜像 `desc.c:80`；cap2 边侧绘制 `paint.c:1050`；plain 边侧 `paint.c:1076`；全边兜底 `paint.c:1140-1141` | border / 单边边框 | 无新契约；线宽走 `border_w`（`block.h:126`）/ `stroke`（`block.h:188`） |
| 阴影 · elev 档位 | 0..5：flat / raised / hover / float / overlay / modal；光源固定右下；焦点自动 +1 档封顶 5；HC 主题无阴影改描边 | 字段 `block.h:161`；档位剖面 `shadows.c:21-23`（`SH_PAD/SH_OX/SH_OY`）；clamp 与焦点 +1 `shadows.c:68, 71`；HC 回退 `shadows.c:74-79`；调用点 `paint.c:1224` | box-shadow | 档位离散，不能自定义偏移/模糊/颜色；强度取令牌 `shadow[el]`（`shadows.c:81`） |
| 文本裁剪 / 省略 | 已实现：`ellipsis` 0 无 / 1 字符级 "…" / 2 词边界；行数上限 6；超行末截断补 "..." | 字段 `block.h:163-164`；折行/截断 `textlayout.c:157, 184-201`；省略号绘制 `textlayout.c:436-442` | text-overflow | 无新契约；注意省略号用 ASCII 三连点（`textlayout.c:437-441`），非 Unicode `…` |
| 脏区（damage）标记 | 块级 `dirty_layout / dirty_paint / dirty_children`；帧级 damage 矩形上限 **16 个**，超出退化为整体包围盒 | 脏位 `block.h:224`；置脏 `desc.c:125-126`；damage 合并上限注释 `compose.c:5`；旧矩形缓存 `layout.c:444-450` | 局部重绘 | 长页面频繁标脏时可能撞 16 矩形上限，退化为大包围盒，面积统计见 `compose.c:329-348` |
| blit 粒度 | IMAGE/SURFACE：整图 1:1 或 `FIT_FILL` 拉伸；CANVAS：按子脏矩形 stride blit | `paint.c:1240-1247`；CANVAS 脏矩形 `paint.c:1248-1263`；原语 `gui_blit24` `paint.c:151-152`、`gui_blit24_stride` `paint.c:121-148`、缩放 `paint.c:158-161` | 图片贴矩形 | 无透明像素混合路径（`pix_opaque_only` `block.h:272`）；alpha 直通丢弃（见 §7） |

---

## 5. 文本能力

| 能力 | 现状 | 证据（文件:行号） |
|------|------|------|
| 字号档位 | 5 槽：font_size 0/1/2/3/4 → 字高 16/8/16/24/32 px；ASCII 步进 8/8/8/12/16，宽字符步进 16/8/16/24/32 | 槽位表 `textlayout.c:27-33`；槽位选择 `textlayout.c:35-43`；字段 `block.h:165` |
| ASCII 字形覆盖 | `0x20..0x7E`（95 字符），越界回落 `'?'` | `render_font.c:30-31`；位图 `font_ascii.inc`（`render_font.c:20`） |
| 汉字 / 宽字符覆盖 | 码段入口 `0x1100..0xFFFF`；实际为 GB2312 子集：6763 汉字 + CJK 标点/全角符号（Unifont 16.0.01 派生），二进制查表；未覆盖码点回落 `'?'` | 范围判定 `render_font.c:37`；查表 `render_font.c:38-47`；输入构成注释 `font_hz.inc:11-13`；表项数由 `HZ_FONT_COUNT` 宏算 `font_hz.inc:6987`、`render_font.c:49` 导出；宽字符判定 `textlayout.c:118` |
| 行高 | `line_h` 0 = 令牌默认；>0 显式 px；缺省 = 字高 ×1.5（16→24, 8→12, 24→36, 32→48） | `textlayout.c:267-273`；字段 `block.h:168` |
| 自动换行 | 已实现：UTF-8 解码 → atom 流 → 按 max_w 折行；含行首禁则闭合标点、词边界回退、孤字回收；行数 1..6 / auto≤6 | UTF-8 `textlayout.c:70-86`；atom 构建 `textlayout.c:105-137`；折行核心 `textlayout.c:145-227`；行数钳制 `textlayout.c:157` |
| 伪粗 / 等宽数字 | `font_bold`：8px 档用 8×16 伪粗位图，其余档 1px 横向膨胀；`font_tabular`：数字/冒号走等宽步进 | `textlayout.c:124, 378, 405`；字段 `block.h:166-167` |
| **span 级「同行不同样式」** | **不支持 inline 混排**。样式是块级字段：整行共用同一个 `font_size / font_bold / font_tabular / fg`；atom 结构只带码点/步进/宽/空格/禁则/加速键标记，**不带样式**；`draw_line` 对整行传同一组 bold/fg | atom 结构 `textlayout.c:57-67`；整行样式入参 `textlayout.c:465-466`；绘制循环 `textlayout.c:387-435`；块级样式字段 `block.h:246` |
| 浏览器 v1 的近似做法 | 把一段内联文本按 run 切成多个 `BLK_TEXT`，放进同一个 `BLK_ROW`（`cur_row`）；每个 TEXT 块单一底色/字色/粗体；ROW 不折行，长 run 不会在兄弟块之间回绕 | `browser.c:479-515`（`run_flush` 逐 run 建 TEXT）；`browser.c:517-522`（`br_new_row`）；父块选择 `browser.c:511` |

---

## 6. 图标

- 数量：**10 个内置单色图标**（icon 号 0..9；`b->icon ≥ 10` 回落 0）。
  表：`gui/icons.c:16-67`（`ICON_GLYPH[10][16]`）；越界回落 `icons.c:82`、`icons.c:173`。

| 号 | 语义 | 证据 |
|----|------|------|
| 0 | menu（三条横杠） | `icons.c:17-21` |
| 1 | search（圆 + 斜柄） | `icons.c:22-26` |
| 2 | settings（圆环 + 中心） | `icons.c:27-31` |
| 3 | file（文档轮廓） | `icons.c:32-36` |
| 4 | folder（文件夹） | `icons.c:37-41` |
| 5 | warn（三角 + 感叹号） | `icons.c:42-46` |
| 6 | info（圆 i） | `icons.c:47-51` |
| 7 | close（X） | `icons.c:52-56` |
| 8 | catos（猫头品牌 logo） | `icons.c:57-61` |
| 9 | image（画框 + 山形） | `icons.c:62-66` |

- 着色：`tint_role` 0=走 fg / 1=fg / 2=bg / 3=accent / 4=border；逐像素经 `blk_cov` 覆盖率混合。`icons.c:73-79`；字段 `block.h:180`。
- 尺寸缩放：源 16×16；块 ≥24×24 时整格 2× 放大到 32 档居中（`icons.c:122-125`）；`icon_fit=1` 时先扫源墨迹 bbox 再最近邻非整数映射撑满块框（`icons.c:85-119`，桌面条目专用）。按钮内另走 `icon_glyph_run`，scale 由调用方给（`icons.c:171-190`）。
- 条目扩展名→图标映射：目录=4；txt/md/log/cfg/conf=3；bmp/ppm/png/jpg=9；其余=3。`icons.c:148-169`。
- 另有 v3 SVG 光栅化路径（`svg.c`，`b->img` 路径 + `icon_sz` 16/24），按钮使用见 `paint.c:1286-1289`；**不属于**上述 10 个内置位图图标。

---

## 7. 图片：内核现成能力与编译归属

### 7.1 编译归属

- `src/png.c`、`src/inflate.c` **已编译进内核**：源文件列表 `kernel_v25/build.sh:170`，目标列表 `build.sh:188`（`inflate.o`、`png.o`）。
- 内核 PNG 解码接口（`include/png.h`）：
  - `png_probe(src, info)`：只读签名 + IHDR，做支持性/尺寸/CRC 校验，不解像素。`png.h:55-57`
  - `png_decode(src, info, sink, ctx)`：整图逐行回调，行序自顶向下。`png.h:59-62`
  - 支持面：8 位深；color type 0/2/3/6；不支持 16 位、Adam7、色彩管理；**alpha 直通丢弃，输出紧凑 RGB（w×3，无 padding）**。`png.c:5-11`；尺寸上限 W≤800、H≤600。`png.c:24-25`
  - 解压：`dfl_inflate`（`inflate.c:394`）。

### 7.2 「把一张图画到某个矩形」的现成路径

| 路径 | 载体 | 行为 | 证据 |
|------|------|------|------|
| `BLK_IMAGE` | `b->pix / pix_w / pix_h` | 1:1 blit 贴块框左上；`FIT_FILL` 最近邻拉伸铺满；无 contain | `paint.c:1240-1247`；缩放原语 `paint.c:158-161` |
| `BLK_CANVAS` | `b->buf`（运行时帧分配 24bpp RGB） | 按子脏矩形 stride blit；`FIT_FILL` 整块拉伸 | `paint.c:1248-1263`；缓冲句柄 `canvas.c:122-124`；写缓冲 `cv_blit24` `canvas.c:161-178` |
| 帧缓冲原语 | `gfx24_blit / gfx24_blit_stride` | 内核级 24bpp blit，越界由裁剪栈钳制 | `include/gfx24.h:58, 62`；封装 `paint.c:121-152` |
| 现成解码→缓冲链路（图片查看器） | BMP BI_RGB 24/32bpp、PPM P6、PNG；回落链 bmp→ppm→png；帧分页分配，不整文件入内存 | `images.c:4-9`；BMP `images.c:157-196`；PPM `images.c:121-155`；PNG `images.c:215-228`；缓冲分配 `images.c:97-110` |
| 浏览器 v1 解码链路 | **只接 BMP/PPM 本地 FS 路径；PNG/JPEG 直接打占位文本**，未调 `png_decode` | `browser.c:564`（BMP）；`browser.c:669-691`（分流）；PNG/JPEG 占位 `browser.c:679-682`；嵌入 CANVAS `browser.c:639-655` |

### 7.3 缺口与最短路

- **缺口 1**：浏览器 v1 没接内核已编进的 PNG 解码器（`browser.c:679-682` 把 `.png` 判为 unsupported）；图片查看器 `images.c:215-228` 是唯一 `png_decode` 调用方。
- **缺口 2**：无「内存字节流 → RGBA surface → 贴任意矩形」的一站式 API；现有两条链路都从 FS 路径 `fs_read_at` 随机读起（`images.c:202-204`、`browser.c:564` 起）。
- **最短路（BMP 裸解 → 一块 RGB surface 的 blit）**：
  1. 复用 `images.c` / `browser.c` 同款 BMP 24/32bpp 裸解（头 34 字节、stride 4 字节对齐、bottom-up/top-down、RLE/调色板拒绝）；或直接接 `png_probe + png_decode` 逐行 sink 写缓冲。
  2. `frame_alloc` 分页分配 `w*h*3` 缓冲（口径 `images.c:97-110`；浏览器侧 `browser.c:543-558`，上限 `BR_IMG_MAX_PAGES=400` 页 ≈ 1.6 MB，`browser.c:43, 551`）。
  3. 挂 `BLK_CANVAS`（或 `BLK_IMAGE`），`buf/pix_w/pix_h` 落块；绘制走 `paint.c:1248-1263`。
- **风险**：
  - 尺寸上限 800×600（`png.c:24-25`、`images.c:140, 171, 174`、`browser.c` 解码同口径）；超限拒解。
  - alpha 丢弃，按不透明处理（`images.c:5-6`、`png.c:10-11`）。
  - 无 JPEG 解码；无解码前下采样，大图只能靠 `FIT_FILL` 最近邻拉伸（`paint.c:158-161`），无双线性。
  - 缓冲峰值 = `w*h*3` 帧页；多图并发需逐张归还（`images.c:92-95`、`browser.c:543-546`）。

---

## 8. 四项能力的成本判定（核心）

### (a) div / span 盒模型

**div：不改内核契约，可在 HTML 爬取层映射到现有 `COLUMN / ROW`。**
- 现有容器四种 + 层叠栈，足以表达块级堆叠与横向排列；`browser.c` 已经在用 `b_column / b_row`（`browser.c:520, 935, 984`）。
- 不改契约路径：`<div>` → `BLK_COLUMN`（默认纵向），行内块 → `BLK_ROW`；padding/gap/对齐/边框/圆角走已有 spec 字段（§3、§4）。
- 残留缺口：无 `flex-grow/shrink`、无 min/max 在流式容器内的约束（§3），`align_self` 是死字段；CSS 弹性布局与流式 min/max 若必须保真，才需要改内核。

**span：需要 inline 布局能力，属于新增能力，不能只靠爬 HTML 映射现有 kind 解决。**
- 不改契约的近似：把 span 切成兄弟 `BLK_TEXT` 塞进 `BLK_ROW`（`browser.c:511-522` 现有做法）。代价：ROW 不折行；一个长段落被切成多个 TEXT 块后，换行只能在块边界发生，块内按 `textlayout.c:145-227` 独立折行，**跨行回绕、同行混排粗细/字色/字号都做不到**（§5 证据：atom 不带样式，整行单一样式）。
- 改契约路径（两条可选）：
  1. **块内 inline run 表**：`BLK_TEXT` 增加一段「样式区间」数组（偏移/长度/fg/bold/size），`textlayout.c` 的 atom 构建与 `draw_line` 按区间取样式；改动集中在文本层，不动布局树。
  2. **新增 `BLK_SPAN` inline kind**：但现有布局引擎没有 inline 流式排版（ROW 不折行、COLUMN 纵向），等于要在布局层补一套 inline 排版算法，成本远高于方案 1。

| 路线 | div 成本 | span 成本 |
|------|----------|-----------|
| 不改内核 | 低：解析层映射 COLUMN/ROW，复用现有字段 | 高（保真度低）：只能 ROW 内多 TEXT，不折行、不混排 |
| 改内核 | 仅在要 flex/min-max 保真时补布局约束 | 中–高：方案 1 文本层 run 样式表；方案 2 新增 inline 排版 |

### (b) border-radius

**门槛低：契约字段已存在，不需要新增 radius 字段。**
- 逐角半径字段 `corner_tl/tr/br/bl` 早已在 spec/block 镜像（`block.h:162`；`desc.c:67-68`；`block.h:245`），解析管线 `resolve_corner → cap2_resolve` 完整（`paint.c:885-935`）。
- 真实门槛：
  1. **量化档位**：cap2 路径声明值归桶到 {4,8,12,16,24,32,48,64}（`paint.c:807-808, 825-828, 928`）；非档位半径被吸附，<4px 清零（`paint.c:931`）。
  2. **取值编码**：0..63 px / 128 pill / 255 auto（`block.h:162`、`paint.c:890-910`）；CSS 百分比半径需在解析层换算成 px 后落档。
  3. 贴边降档：与父半径/pad 联动内缩、短边直边段保护（`paint.c:703-708, 897-909`）；HC 主题强制半径 0（`paint.c:886, 842`）。
- 结论：页面内块用圆角**不需要扩契约**；主要工作在 CSS 解析层把 `border-radius` 四角/百分比映射到现有编码，并接受 8 档量化。

### (c) 页内滚动

**现有可复用机制完整，不需要新建滚动子系统；浏览器 v1 只是没接线。**
- 机制：`OVF_SCROLL` 溢出态（`block.h:47-49`）+ 绘制平移栈 `paint_trans_push/pop`（`paint.c:1366-1367, 1376`）+ 标准滚动条 `sb.c`（track/thumb/滚轮/拖Thumb）+ 沿父链找最近可滚块（`input.c:274-277`）。
- 参照落地组件：
  - 浮层内部滚动：`popover.c:159-163`（`OVF_SCROLL` + `scroll_axis=2` + 滚动上限钳制）。
  - 窗口内容超高转滚动：`chrome.c:1843`（超 `max_h` 置 `OVF_SCROLL`、`scroll_y=0`）、`chrome.c:1915-1918`（滚动上限收敛）。
  - 探针样例：`cap2p_render.c:344-345`、`cap2p_interact.c:478-479`。
- 现状缺口：浏览器内容视口是普通 `b_column`，**未置 `OVF_SCROLL`**，超出由裁剪栈裁掉（`browser.c:982-984` 注释与代码）；无滚轮接线到该视口。
- 接线工作量：视口块置 `overflow=OVF_SCROLL`、`scroll_axis=2`（y）、`scrollbar` auto；内容自然高由 `content_extent` 现算（`sb.c:16-25`），滚轮走 `sb_wheel`（`sb.c:99-120`）。
- 注意点：
  - `scroll_x/scroll_y` 为 `int16_t`（`block.h:155, 239`），超大页面滚动量程受限。
  - `OVF_SCROLL` **不改子树几何**，只平移绘制（`block.h:48` 注释、`layout.c:16-18`）；不存在「内容随视口重排」的 CSS 回流。
  - 内容 extent 只看直属子块的绝对坐标极值（`sb.c:17-23`），深层嵌套需子块几何已落位。

### (d) 图片

**最短路工作量小，但受解码面与内存峰值约束；不需要新 blit 原语。**
- 可复用：BMP/PPM 裸解 + 已编译进内核的 PNG 解码器（§7）；CANVAS/IMAGE blit 路径现成。
- 最短路：FS 路径解码 → 帧分页 RGB 缓冲 → 挂 CANVAS（照搬 `images.c:326-381` 或 `browser.c:639-655`）；浏览器侧补接 `png_decode` 即可让本地 PNG 出图。
- 风险与成本：
  - 内存峰值 `w*h*3`，浏览器侧上限 400 页 ≈ 1.6 MB（`browser.c:43, 546-558`）；多图需并发记账与归还。
  - 800×600 上限、alpha 丢弃、无 JPEG、无解码前缩放、缩放仅最近邻 `FIT_FILL`（§7.3）。
  - 网络图片本轮无内存解码路径（`browser.c:683-691` 占位）。

---

## 9. 新增 ABI 最小增量清单（若必须扩契约）

原则：append-only；0/NULL = 未声明 ≡ 旧行为（既有口径见 `block.h:157-195`、`desc.c:58` 注释）。CE 侧校验白名单：旧记录 `decl.c:180`（kind ∈ COLUMN..CANVAS）；rec2 `decl.c:230-235`（补 BUTTON/INPUT/TERM/POPOVER/ICON）。

| # | 建议增量 | 类型 | 默认值 | 谁来读 | 必要性 |
|---|----------|------|--------|--------|--------|
| 1 | （div 映射）**不新增 kind**；复用 `BLK_COLUMN/ROW/STACK/FREE` | — | — | 布局 `layout.c:310-317` | 不需要 |
| 2 | （圆角）**不新增字段**；复用 `corner_tl/tr/br/bl` + 128/255 编码 | — | 0 | `paint.c:885-914` | 不需要 |
| 3 | （滚动）**不新增字段**；复用 `overflow/scroll_axis/scrollbar/scroll_x/y` | — | OVF_CLIP / auto | `sb.c`、`paint.c:1366` | 不需要 |
| 4 | （span inline 样式）`text` 块追加 run 样式表：`{uint16_t off; uint16_t len; uint8_t fg_role; uint8_t bold; uint8_t font_size;}` 数组句柄（长度 + 指针，append-only 尾挂） | 指针 + 计数 | NULL/0 = 整块单一样式（旧行为） | `textlayout.c:build_atoms` / `draw_line` | 仅当要求同行混排保真时 |
| 5 | （flex，可选）`flex_grow`、`flex_shrink`、`flex_basis`（uint8/int16） | 数值 | 0 | `layout.c:measure_node / layout_column / layout_row` | 仅当 CSS 弹性布局必须保真；当前 R4 无消费点 |
| 6 | （流式 min/max，可选）把现有 `min_w/min_h/max_w/max_h` 消费点从 FREE 扩到 COLUMN/ROW 子项 | 无新字段，改读取 | 0 = 不设 | `layout.c:101-126, 139-216` | 仅当流式 min/max 要生效 |
| 7 | （新 kind，若走 `BLK_SPAN` 方案）枚举尾挂 `BLK_SPAN`；同步 `decl.c:180` 范围与 `kind_allowed_rec2`（`decl.c:230-235`）、探针 kind 表 | 枚举尾值 | — | 布局/绘制/校验三处 | 不推荐；优先 #4 文本层方案 |
| 8 | （图片内存入参，可选）CE 记录追加图片资源句柄槽（现有 `BLK_IMAGE` 走 `img_find` 资源归属，`decl.c:219-220`；内联像素指针/宽高当前拒绝，`decl.c:186-187`） | 资源句柄 | -1 | `decl.c` 资源校验 | 仅当 CE 应用要贴图；浏览器内核内耗可走 CANVAS 缓冲，不入 ABI |

### 与「14 门门禁」的冲突点

> 注：`tools/gate_all.sh` 在本机 worktree 不存在（`docs/CatOS-P0-三项落地-2026-12-01.md:113-115`）；以下按既有探针/统计口径列冲突面，具体 14 道门清单**未确认**。

- **kinds 一致性门**：新增枚举 kind（#7）必须同步 CE 校验白名单（`decl.c:180, 230-235`）与探针 kind 表；漏一处即整批拒绝或探针不一致。
- **pixel / GFX:mode 门**：CANVAS/IMAGE 缓冲归属与像素指针口径受校验（`decl.c:186-187, 217-223`）；新增图片入参不得放松「内联像素指针拒绝」口径。
- **damage 面积 / 矩形数门**：帧级 damage 上限 16 矩形、超出退包围盒（`compose.c:5`）；长页面滚动 + 局部标脏会抬高 `stat_damage_rects/area`（`compose.c:329-348`），需回归安静桌面 `0/0`、首帧、拖拽三组基线。
- **double-commit 门**：同一 tick 重复 `gui_frame()` 计数须为 0（`docs/developer/03-gui-block-model.md:70`）；接线滚动/图片时不得在帧内重复提交。
- **e3 syscall / CE ABI 记录布局门**：rec2 结构尾部追加字段须保持旧记录槽位不动；具体 ABI 槽位偏移见 `include/ce_abi.h`（本次未逐字段核对，**未确认**）。
- **cap2 值域门**：elevation 0..5、corner 0..63/128/255、font_size 0..4 等在提交期 validate2 拒绝越界（`shadows.c:65-68` 注释；`decl.c:238` 起）；新增枚举值同样需补值域钳制与探针。

---

## 附：四项能力「改契约 / 不改契约」对照表

| 能力 | 不改契约（爬 HTML / 复用现有） | 改契约（扩内核） | 一句话结论 |
|------|-------------------------------|------------------|-----------|
| (a) div 盒模型 | `<div>` → COLUMN/ROW，复用 pad/gap/align/border/radius 字段；弹性布局降级为固定尺寸 + SPACE_BETWEEN | 仅当要保真 flex-grow/shrink、流式 min/max、align-self 时，补布局约束字段与分配算法 | **div 可不改契约**；块级堆叠与排列现有容器足够，弹性布局是唯一硬缺口 |
| (a) span 同行混排 | 切多个兄弟 TEXT 进 ROW；不折行、不混粗细/字色/字号，长文换行错位 | TEXT 块追加 inline run 样式表（推荐）；或新增 BLK_SPAN 并补 inline 排版（不推荐） | **span 必须改契约**；现有引擎无 inline 混排能力，近似方案保真度低 |
| (b) border-radius | 解析层把 CSS 四角/百分比映射到现有 `corner_*` 编码，接受 8 档量化与贴边降档 | 无必需增量；若要非档位连续半径/百分比原生支持，才需扩量化表与解析 | **不改契约**；字段与管线现成，门槛在量化档位与 CSS 换算 |
| (c) 页内滚动 | 视口块置 `OVF_SCROLL` + `scroll_axis=2`，复用 sb.c 滚动条/滚轮/平移栈；参照 popover/chrome 接线 | 仅当需要 int16 量程之外的大页面、或内容回流重排时，才扩滚动量程与回流模型 | **不改契约**；机制完整，浏览器 v1 只是没接线 |
| (d) 图片解码与贴矩形 | 复用 BMP/PPM 裸解 + 已编译的 png_decode → 帧分页 RGB 缓冲 → CANVAS/IMAGE blit；浏览器侧补接 PNG 调用 | 仅当要 JPEG、alpha 混合、解码前下采样/双线性、内存字节流一站式 API 时扩解码层 | **不改契约也能出图**；风险在 800×600 上限、alpha 丢弃、内存峰值与无缩放 |
