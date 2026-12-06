# 浏览器 v2 设计规格（2026-12-06）

> **本文是阶段 0 的交付物：把设计定死，再动 `browser.c`。** 写代码前不得偏离本文的目标/非目标。
> 现行实现：`kernel_v25/src/gui/browser.c`（1454 行，v0/`feat/browser`）。目标分支：`feat/browser-v2`（待开）。
> 口径：每条断言落到 `文件:行号`；**"能力已有但没接线"与"能力不存在"必须分开写**——本文复核出 3 处评估文档把它们混为一谈了（见 §11.2）。
> 证据附件（本轮四份只读审计 + 一份宿主验证）：
> - `artifacts/browser-20261206/01-browser-c-audit.md`（browser.c 逐行能力/缺陷）
> - `artifacts/browser-20261206/02-netstack-audit.md`（HTTP/TLS/阻塞模型）
> - `artifacts/browser-20261206/03-gui-contract-audit.md`（块契约/布局/绘制/字形/图片）
> - `artifacts/browser-20261206/04/host-proto-recon.md` + `browser-window-frame.png`（宿主可跑原型，23 块 `validate` FAIL=0）

---

## 0. 一句话

v2 = **一个窗口三个标签、页面能滚、div 能当卡片、链接能点、PNG 能显示、https 老实说不支持**；不加任何 BLK kind，不动布局/绘制契约，全部落在 `browser.c` 内。

---

## 1. 现状基线（复核后的事实）

### 1.1 已经有的（别重写）

| 能力 | 证据 | 语义 |
|---|---|---|
| 真实 HTTP 取页（流式 sink） | `browser.c:836-876`；`netstack.c:1431-1591` | `net_http_download_stream` 回调分块，HTML 按需 `frame_alloc` 扩页（`browser.c:186-213`） |
| URL 规范化 | `browser.c:387-406` | 去空白；12 字符内无 `://` 补 `http://`；`sample://` 走内嵌离线页（`browser.c:1025-1028`） |
| 每实例历史栈 | `browser.c:370-384`，深 8（`browser.c:39`） | 新导航截断前进分支；栈满丢最旧 |
| 整窗骨架 | `browser.c:927-988` | 标题条 20 + 工具条 22 + 视口 560×300 + 状态行 16，root `corner_radius=16` |
| 本地 BMP/PPM 解码 | `browser.c:564-634` | 24/32bpp 无压缩，≤800×600，逐行 `fs_read_at` 进 24bpp RGB |
| 错误页 | `browser.c:1031-1047` | 标题 + 文案 + URL + Back/Reload |
| 双实例 | `browser.c:44-47`, `1302-1324` | 每实例独立 URL/地址/历史/HTML 池/文本池，堆分配 |
| 统一标题栏 | `browser.c:943-952` → `titlebar.c:132-190` | 已有 `-`(min) / `[]`(full) / icon7(close)，全 ASCII+图标，不要自造 |
| 滚动的**底层**能力 | `block.h:46-49,155`；`paint.c:1366-1378`；`sb.c:44,99-120`；`input.c:274-277` | `OVF_SCROLL` + `scroll_x/y` 平移栈 + 滚动条 + 滚轮父链查找，**全局已实现并有 sb-wheel 探针**（`cap2p_interact.c:505-538`） |
| 圆角的**底层**能力 | `block.h:162`；`paint.c:885-914,928` | 逐角 `corner_tl/tr/br/bl`（0..63，128=pill，255=auto），量化档 `{4,8,12,16,24,32,48,64}` |
| PNG 解码器 | `build.sh:170,188`；`png.h:55-62`；`images.c:215-228` | `png_decode` 逐行 sink 出 RGB，**已编进内核**，唯一调用方是图片查看器 |

### 1.2 真正的硬限制（v2 绕不过去，只能设计成"诚实的降级"）

| 限制 | 证据 | 后果 |
|---|---|---|
| 单条阻塞 TCP，忙轮询，**无重传** | `netstack.c:216-233`（客户端 TCP 单例）、`:6`（无重传） | 同刻只能一个请求在飞；丢包不可恢复 |
| 等待是裸迭代计数，不是 tick 超时 | 握手 3M（`netstack.c:1232`）、流式 40M（`:1499`）、DNS 3×1.5M（`:899-902`） | 极端网络下"卡多久"不可承诺 |
| ring0 不被 tick 抢占，让步有门槛 | `task.c:474-478`、`:431-438`（60000 次） | 取页期间**不能中途出帧**，进度条做不出来 |
| 无 inline 布局 | `textlayout.c:57-67`（atom 不带样式）、`:465-466`（整行共用一套 font/bold/fg） | `span` 级混排 = 契约级改造 |
| 字形只有 ASCII + GB2312 子集 | `render_font.c:30-31,37`；`font_hz.inc:11-13`（6763 字） | 符号一律 ASCII；汉字是**子集**不是全 Unihan，错误页禁用生僻字 |
| 9 个图标语义固定 | `icons.c:16`（0 menu/1 search/2 settings/3 file/4 folder/5 warn/6 info/7 close/8 catos） | 不能"借"图标表达返新语义 |
| 全局块表 256 槽 | `btable.c:12` | 多标签不能同时挂树 |
| 图片解码上限 800×600、无 alpha、无预缩放 | `png.c:24-25`；`browser.c:43,548-551`（400 页 ≈1.6 MB） | 一页 = 一张解码图 |
| 流式通路 https 直接 -7，**连 TCP 都不发** | `netstack.c:1446-1448`；判定 `:1133-1137` | 见 §7 |
| TLS 即使走非流式入口也**不校验证书/主机名** | `tls.h:12-16`；`tls.c:724-758`（RSA SKE 签名跳过、ECDSA 仅告警） | "加密"≠"安全" |

### 1.3 v0 的实现缺陷（v2 顺手修，不单独立项）

1. **样式泄漏**：`css_cur` 没有样式栈，只在开标签时 `css_reset`（`browser.c:350,743`），闭标签不恢复上层样式 → 一旦上 `div` 嵌套，子块样式会污染后续所有块。
2. **链接不可点**：`TK_A` 只置 accent 色（`browser.c:757,787`）；属性解析只认 `src`/`style` 两个键（`browser.c:735-737`），**`href` 连槽位都没有**，读到的 href 直接丢弃，且没有任何点击回调。
3. **错误码没列全**：`-1/-6/-10/-12` 落 default 文案（`browser.c:853-862`），其中 -10 是"HTML 超 288 KiB"，用户看到的是"抓取失败"。
4. **Stop 是假的**：只写状态行（`browser.c:1164-1170`）。
5. **无嵌套深度上限**：解析器无深度计数，只被 256 槽块表间接挡住（`browser.c:794-832`）。

---

## 2. 目标形态

### 2.1 窗口与区域（尺寸算术，两档分辨率都要放得下）

| 区域 | 高 | 说明 |
|---|---:|---|
| 标题条 | 20 | `gui_tbar_build`（`titlebar.c:132-190`）：标题 + `-`(最小化) + `[]`(全屏) + icon7(关闭)，**已是 ASCII + 图标，不是 `−□×`** |
| **标签条** | 24 | 新；ROW，标签高 20、gap 4，末尾 `[+]` |
| 工具条 | 22 | `[Back][Fwd][Reload]` 各 48×20 + 地址栏（flex，TEXT 自绘）+ 可选 `[icon:4]` |
| 内容视口 | **420** | COLUMN + `OVF_SCROLL` |
| 状态行 | 18 | ROW 两段：左状态短语 / 右统计（`font_tabular`） |

- 视口宽 **720**（v0 560）。窗宽 = 720+16 = **736**；窗高 = 20+24+22+420+18+16(pad)+4×4(gap) = **536**。
- 落位 (24,40)：`24+736=760 ≤ 800`、`40+536=576 ≤ 600` → **800×600 档也放得下**；1024×768 更宽松。
- 换行宽度口径：8 px/字符 → 720 宽约 **90 字符**（中文 45 字）。v0 是 70/35。

### 2.2 交互语汇（红线：不许改图标/字形语义）

- 按钮一律 **ASCII 文字按钮**（`b_button`），不用符号字形：`Back` `Fwd` `Reload` `+` `x` `Go`。
- 图标可为**可选装饰**，只允许语义对得上的：`1 search`（地址栏左）、`4 folder`（本地文件）、`7 close`（标签关闭）。禁止用 `8 catos`/`2 settings` 当"主页/设置"。
- 标签关闭钮 = 12×12 方形 `x`（与各窗口 `x` 同语汇）；`+` = 新建标签。
- 禁止字符集：`‹ › ⟳ ★ ⋯ × − □ …`（一律 `?`）。省略号手写 `..`。

### 2.3 视觉（不许"为了好看"越界）

- 窗口 `corner_radius=16`（沿用 `browser.c:938`）；标签活动态用 accent 底，非活动态用 panel 底 + 1px 边框。
- 页面卡片：COLUMN + `bg` + `border_w=1` + 逐角半径 8（见 §4.4）。**绝不用 `BLK_SURFACE` 当卡片**（它是叶子，`layout.c:310-317` 落 `default: break`；`paint.c:1240-1247` 只 blit）。
- 页面正文颜色一律走令牌角色（`ROLE_FG/ROLE_ACCENT`），不写死 RGB；`style` 里的 `color/background-color` 属页面自带样式，允许写死（现状 `browser.c:497-498` 已有先例）。
- 阴影：页面内容不投阴影（`elevation=0`）；只有窗口用令牌默认。

---

## 3. 标签页

### 3.1 数据模型（`br_win_t` + `br_tab_t` 两层）

```
struct br_tab {                 /* 一个标签 = 一份独立文档上下文 */
  char   url[160];  char title[40];
  char (*hist)[160]; int hist_n, hist_cur;      /* 每标签独立历史，深 8 */
  uint32_t *phys[24];  int pages;               /* 该标签 HTML 帧页，≤96 KiB */
  uint8_t *html; int bytes;                     /* 字节保留：切回标签不重新取页 */
  int16_t scroll_y;                             /* int16（block.h:155）*/
  int    ok, status_code, error;
  block_id root;                                /* 挂树时非 0，隐藏时 0 */
};
struct br_win {                 /* 一个窗口 = 一个 registry 实例（不动 registry） */
  int in_use, slot;
  br_tab_t tab[3];  int n_tabs, active;         /* BR_TAB_MAX = 3 */
  char addr[160]; int addr_len, addr_pos, addr_focused;
  block_id root, addr_blk, status_left, status_right;
  int    busy;                                  /* 单请求在飞 */
};
```

**关键决定：标签不是 registry 实例。** 一个窗口仍只 `inst_register` 一次（现状 `browser.c:1321`），标签纯属窗口内部状态 → registry 的归属模型、焦点模型、任务栏投影全不用改。

**块表纪律（256 槽，`btable.c:12`）**：同一时刻**只有 active 标签挂树**。切标签 = 卸下旧标签子树（`b_remove`，保 HTML 缓冲）+ 按缓冲重新 `br_parse_html` 挂新树。判据：3 标签 × 每页 ~40 块 ≈ 120 块，若同时挂树会顶到 256 槽；只挂一个后峰值 ≈ 40+骨架。

### 3.2 每标签历史

- 沿用 `br_hist_push` 语义（`browser.c:370-384`）：新导航截断前进分支；满 8 丢最旧。
- Back/Fwd 只改本标签 `hist_cur` 并 `br_navigate(..., push=0)`，**不压栈、不串标签**。
- 判据：标签 A 走 3 页、标签 B 走 1 页，切回 A 后 Back 两次落到 A 的第 1 页，B 的历史长度不变。

### 3.3 键鼠路径（全部要有明确落点）

| 动作 | 路径 | 实现点 |
|---|---|---|
| 新建标签 `[+]` | 点 `+` → `br_tab_new(win)`：取空槽（上限 3，满则把最左非活动标签回收）→ 初始化 hist/缓冲 → `sample://local` 或 `about:blank` | 新函数，`br_build_ui` 里建 `+` 按钮 |
| 切换标签 | 点标签头 → `br_tab_activate(win, i)`：卸旧子树 → 新树 → 恢复 `scroll_y` → 状态行重算 | 标签块 `on_click`，`usr` 传 `{win, tab}` |
| 关闭标签 | 点标签上的 `x` → `br_tab_close(win, i)`：回收帧/池 → 若关的是活动标签则激活右邻（无则左邻，无则关窗） | 同上；关最后一个标签 = 关窗（`br_close_inst`） |
| 关闭窗口 | `[-][□][x]` 里的 `x`（现状 `browser.c:1132-1138`） | 不动 |
| 地址栏聚焦 | 点地址栏（`browser.c:1172-1189`），聚焦即清空旧 URL（现状语义保留） | 不动 |
| 键盘 | Enter 提交 / Backspace / ←→ Home End / Esc 关窗（现状 `browser.c:1278-1300`） | 不动 |
| 快捷键 Ctrl+L/R/T/W | **P3，待确认**：`br_key` 只拿到 `code`，未确认修饰位是否随 code 编码（`keyboard.h:36-41` 定义了 `KB_CTRL_*`，registry 只传 code，`registry.c:163`） | 先不做，不吹 |

---

## 4. HTML 子集升级

### 4.1 标签白名单 v2（在 `tk_name`，`browser.c:446-464` 上追加）

- **新增块级**：`div section main article header footer nav aside hr pre`（→ 容器/分隔线/等宽段）
- **新增行内（只吃文本，不产生块）**：`span small u i code` —— 样式**不生效**（§4.3）
- **保留 v0**：`h1 h2 h3 p ul ol li br table tr td th a b strong em img head body title meta link script style`
- 闭合处理：块级标签走统一"弹栈"（§4.2），`table/tr` 沿用 `browser.c:786` 的清行语义。

### 4.2 容器栈 + 样式栈（为 div 服务的两样最小改造）

```
struct br_open { uint8_t kind; block_id box; struct br_css css; };  /* 深度上限 8 */
```
- 遇块级开标签：`push{css_cur}` → `css_reset` → 解 style → 若 `div` 类则 `b_column(当前容器, …)` 并把 `box` 记为子容器；否则 `box=0`（不建容器，只切样式）。
- 遇对应闭标签：`box` 非 0 则回退父容器；**`css_cur = pop().css`（这才是修掉 §1.3-1 样式泄漏的地方）**。
- 深度 > 8：忽略该层（只切样式不建容器），串口记 `br: depth-limit`，不报错、不崩。
- 每层容器是一次 `b_column` + `blk_spec`（bg/border/pad/gap/radius），**无新 kind、无 desc 改动**。

### 4.3 div / span 取舍（为什么 div 上、span 不上）

| | 结论 | 理由（代码级） |
|---|---|---|
| **div**（及语义兄弟） | **上，v2 必做** | 块级容器在契约里现成（`layout.c:310-317` COLUMN 是真容器，含 pad/gap/align/border/radius/bg）。爬 HTML 时映射即可，**零契约改动**。没有 div，"卡片/分栏"全部退化成文本流——这是 v0 最难看的地方。 |
| **span**（inline 混排） | **不上，明确非目标** | 内核**没有 inline 布局**：文本 atom 不带样式（`textlayout.c:57-67`），整行共用一套 `font_size/font_bold/fg`（`:465-466`）。要支持"一句话里两种颜色"必须给文本块加 run 属性表 + 按段测量 + 段间折行，属**契约级**改造（`blk_spec` 追加 + `textlayout`/`paint` 双改 + CE 白名单核对 `decl.c:180,230-235`），收益（8×16 位图字体下伪粗/换色）远小于风险。 |
| **span 实际行为** | 解析、并入当前 run、样式丢弃 | `<span style="color:red">` 不报错、不显示乱码，只是没效果。文档与状态行都不承诺它有效。 |
| **`b/strong/em`** | 块级生效、行内不生效 | `font_bold`（`block.h` cap2 区，伪粗 1px 膨胀）可作用于**整块**；同一段里加粗只有前 4 个字不行。 |

### 4.4 border-radius（页面内）

- CSS 新增一条：`border-radius: N`（`css_set_prop`，`browser.c:315-347` 追加分支）。
- 映射：`blk_spec.corner_tl=corner_tr=corner_br=corner_bl = quantize(N)`，档位 `{4,8,12,16,24,32,48,64}`（`paint.c:807-808,928`），`N<4` 记 0（直角），`N>=128` 记 128（pill）。
- 只对**容器块**（div 类卡片/面板）生效；文本块圆角无意义（`01` 审计注：叶子是否消费半径未逐层确认，v2 不依赖）。
- HC 主题下强制直角（`tokens.h` `radius_hc_zero`），接受：卡片在 HC 变方，不特殊处理。
- 判据：卡片四角像素在半径弧外为底色（像素断言），`radius:6` 落到 4、`radius:20` 落到 16。

### 4.5 不做的（这轮写死）

CSS 选择器 / `<style>` 样式表（`script/style` 正文仍整体跳过，`browser.c:763-778`）/ `display` / `position` / `float` / 表格列宽与合并单元格 / 表单提交 / `iframe`。

---

## 5. 滚动与重绘

**结论：滚动不是"新能力"，是"接线"。** 契约侧全部现成：

| 需要 | 现成件 | 落点 |
|---|---|---|
| 视口可滚 | `block.overflow=OVF_SCROLL`、`scroll_axis=2`、`scrollbar=0(auto)`（`block.h:46-49,155,170-171`） | 内容 COLUMN 的 `blk_spec`（`browser.c:982-984`） |
| 平移绘制 + 裁剪 | 平移栈 `paint.c:1366-1367,1376`；裁剪 `paint.c:77-82,111` | 不用改 |
| 滚动条绘制/拖拽 | `sb.c:44,60,99-120`（可见三态、内容 extent、拇指） | 不用改 |
| 滚轮 | `input.c:274-277` 沿父链找"OVF_SCROLL 且滚动条可见"的祖先 | 不用注册 wheel 钩子（`registry.c:163` 的 `wheel_acc=0` 保持） |
| 滚动位持久 | `br_tab_t.scroll_y`（int16，上限 32767） | 新增字段 |

**重绘策略（明确写在前面，防"顺手做增量"）**：
1. **滚动不改几何**：只改 `scroll_y`，`paint` 平移栈出帧；不重建树、不重新解析。
2. **导航/切标签仍整树重建**：保持 `br_close_subtree` + `br_build_ui` + `br_parse_html`（`browser.c:1057-1079`）。**v2 不做块级 diff**，理由是核对过的：增量 diff 要同时改解析生成、拆除、脏区三处，风险与收益不成比例，且 256 槽块表下 diff 的收益被"每页只有 ~40 块"吃掉。
3. **脏区口径**：滚动/切页一次标整视口一个矩形（damage 上限 16 矩形 `compose.c:5`，一个矩形最省）。禁止逐块标脏刷 40 个矩形。
4. **判据**：3 屏长页，滚轮 5 格后 `scroll_y` 单调增且末屏末块可见（像素断言 + 串口 `BROWSER:scroll y=…`）；一帧内完成（帧日志 `dmg=1`）。

---

## 6. 图片解码

| 类型 | 结论 | 依据 |
|---|---|---|
| 本地 BMP / PPM | **保留**（已有） | `browser.c:564-634`，24/32bpp 无压缩 ≤800×600 |
| **PNG（本地）** | **接上，v2 做** | `png_decode` 已编进内核（`build.sh:170,188`），逐行 sink 出 RGB（`png.h:55-62`），唯一调用方是 `images.c:215-228`。浏览器只差一个"文件 → png_decode → 24bpp 缓冲 → `BLK_CANVAS`"的适配层（`br_img_embed`，`browser.c:636-652` 已有 buf/pix_w/pix_h 通路） |
| JPEG | **不做** | 内核无解码器；`stb_image` PNG/JPEG 档 24.53 KiB `.text` 已评估过（`浏览器-可行性.md §4.1`），但要过 `check_link_layout.py --strict` 的静态表窗口，属独立线 |
| 网络图片（http） | **不做** | 会发第二个请求 = 违反单连接（`netstack.c:216-233`），并把一次页面加载拉长到不可预测；占位框显示 `alt` 或 src 末段 |
| 多图 | **一页一张** | 400 页 ≈ 1.6 MB ≈ 一张 800×600（`browser.c:43,548-551`）。第 2 张起显示占位 `[img #2 128x96]`，状态行写 `img 1/3`。**这是显式预算，不是 bug** |
| 缩放 | 宽度超视口按比例缩（现状 `browser.c:642`），最近邻 | 不做解码前降采样 |

---

## 7. https 的现实结论

**事实（两条入口不一样，别混）**：
- 浏览器走的是**流式入口**：`is_https` 直接 `return -7`，**连 TCP 都不建**（`netstack.c:1446-1448`）。
- 非流式入口（`net_http_get/download`）会转 `tls_https_get` 真做 TLS 1.2（`netstack.c:1216-1218`、`tls.c:584-907`），但**不验证书链、不验主机名**，RSA SKE 签名跳过、ECDSA 仅告警（`tls.h:12-16`、`tls.c:724-758`）；实测真站点握手失败 -6（`浏览器-可行性.md §2`）。

**结论：保留阻断，并把它做成产品级的"明确不支持"页。** 三条理由：
1. 不校验证书的 TLS 是**假安全**——用户看到锁以为安全，实际可被任意 MITM；这比明文更糟。
2. 真站点普遍握手失败（-6），做了也用不了；把失败包装成"网络错误"是骗用户。
3. 真 TLS 的缺口是**证书信任链/主机名/可信时间/强熵源**（`crypto.c:833-851` RNG 为 rdtsc+xorshift 演示级），量级是千行级新代码 + 互通回归，属既有 D2b 线（待办总表 §1 第 13 项），不在浏览器线内做。

**规格**：
- `br_normalize` 之后识别 scheme：`https://` → **不发请求**，直接渲染"HTTPS 不支持"页（见 §8.1），状态行 `https blocked`。
- `-7`（跳转目标为 https，`netstack.c:1330-1345`）与 `-6`（握手失败）都进同一页，文案区分原因。
- **不提供"实验性 TLS"开关**。要试 TLS 的人去 D2b 线，不从浏览器开后门。

**判据**：输入 `https://example.com/` 后串口无 SYN/握手计数增长（证明真的没发），页面出现"本站需要 HTTPS / CatOS 浏览器不支持 / 建议：http 镜像或本地文件"，Back 可用。

---

## 8. 错误页与状态行

### 8.1 错误页（一类一页，不再"抓取失败 (n)"）

| 分类 | 触发 | 文案要点（中文，常用字） |
|---|---|---|
| 网络未就绪 | `!net_up()`（`browser.c:840`） | 网络未连接；提示 `netcfg dhcp` |
| DNS 失败 | -2 | 找不到这个域名 |
| 连接失败 | -3 / -5 | 连不上；服务器没响应 |
| 超时/截断 | -11 / -13 | 传到一半断了；重试 |
| **HTTPS 不支持** | 预判 scheme / -6 / -7 | 本站需要加密连接；本浏览器不做 HTTPS；建议 http 镜像或本地文件 |
| **页面过大** | -10（HTML > 288 KiB，`browser.c:201`） | 页面超过 288 KB 上限 |
| 对端复位 | -12 | 连接被对方关闭 |
| 内存不足 | 帧分配失败（`browser.c:838`） | 内存不足；关掉其他窗口再试 |

版式：`标题`（16px）→ `一句人话` → `URL`（8px，灰）→ `错误码`（8px，灰）→ 动作行 `[Reload][Back]`（有历史才出 Back，沿用 `browser.c:1039-1045` 语义）。
禁止：图标 5(warn) 之外的表情化图标；生僻字；`…` 符号。

### 8.2 状态行（两段，不假装有进度）

- 结构：ROW + `justify=SPACE_BETWEEN`（`block.h:89`），左 TEXT + 右 TEXT（`font_tabular=1` 防抖动）。
- 左：`Ready` / `Loading` / `https blocked` / `Error -3` / `Busy`（8px）。
- 右：`12.3 KB · 340 ms · 42 blk`（8px）。
- **不做进度条、不做百分比**：取页期间 ring0 不被 tick 抢占（`task.c:474-478`），除 60000 次让步门槛（`:431-438`）外没有出帧点 → 百分比只能是假的。唯一让步：导航前先 `br_set_status("Loading")` + `layout_run()`，让"Loading"在阻塞前上屏（可能刷 1-2 帧，但不承诺）。
- 语言同步：`br_lang_sync`（`browser.c:1340-1358`）扩到标签条/两段状态行。

---

## 9. 单连接阻塞下的并发边界（把"不能"写清楚）

硬边界：**1 个在飞请求**（TCP 单例 `netstack.c:216-233`）+ **无 TCP 重传**（`:6`）。

v2 因此规定：

1. **导航串行、队列深度 0**：`br_win.busy` 置位期间的第二次导航请求**直接拒绝**，状态行 `Busy`，不排队、不重试。
2. **子资源不并发**：图片只走本地/内存（§6），网页里的 `<img src="http://…">` 一律占位 → 一页永远只有一个请求。
3. **Stop 按钮移除**（现状是假的，`browser.c:1164-1170`），工具条改 `[Back][Fwd][Reload]`。真中止需要 netstack 提供 abort 钩子（不在本期，登记为后续项）。
4. **超时由网络层决定**，浏览器不自造计时器：握手 3M 迭代（`netstack.c:1232`）、流式 40M（`:1499`）；HTML 上限从 288 KiB **降到 96 KiB/标签**（§3.1），把最坏传输时间压到 1/3。
5. **导航期间输入堆积是已知行为**：鼠标/键盘事件在阻塞结束后才被处理（无抢占），不做"预输入缓冲"。
6. **多窗口（BR_MAX=2）之间也串行**：两个窗口先后导航时后者的点击发生在事件循环里，天然排队；不引入跨窗口请求队列。

---

## 10. 非目标（写死，避免下一轮又讨论一遍）

1. CSS 选择器 / `<style>` / `display` / `position` / `float` / 表格列宽。
2. **inline 混排**（span 级样式、词级加粗/换色）。
3. JavaScript、表单提交、POST、Cookie。
4. HTTPS / 证书 / 任何"看起来安全"的加密（真 TLS 属 D2b 线）。
5. 网络图片、JPEG、GIF、动画。
6. 多进程 / 渲染进程隔离 / 沙箱。
7. 进度条、下载管理、书签、密码、并发标签加载。
8. 块级增量 diff（导航仍整树重建）。
9. 文本选择/复制、页内查找、缩放（Ctrl+滚轮）。
10. 新 BLK kind、新图标、新字形——这三样是红线。

---

## 11. 与 2026-12-03 评估文档的对齐（冲突以代码为准）

### 11.1 逐条对齐表

| # | 评估文档的说法 | 本轮复核 | 处置 |
|---|---|---|---|
| 1 | `surface` 是叶子块，多子块卡片会叠死 | **确认**：`layout.c:310-317` 落 `default: break`；`paint.c:1240-1247` 只 blit | 卡片一律 COLUMN（`allow` 用 RECT 铺底 + 子块另挂） |
| 2 | 只有 9 个图标，语义固定 | **确认**：`icons.c:16` | 只用 1/4/7 且语义对得上；其余一律 ASCII |
| 3 | 字形只有 ASCII + 汉字，符号全缺 | **确认且更严**：ASCII `0x20-0x7E`（`render_font.c:30-31`）+ GB2312 子集 6763 字（`font_hz.inc:11-13`） | 禁符号；错误页禁生僻字（子集外回落 `?`） |
| 4 | 圆角会被量化到 `{4,8,12,16,24,32,48,64}` | **确认**（`paint.c:807-808,928`），**但补充**：逐角字段 `corner_tl/tr/br/bl` 已在契约（`block.h:162`），不需要新字段 | CSS 半径就近取档；HC 下强制直角 |
| 5 | calm 档 `grid_snap` 把 pad/gap 抬到 ≥24，工具条会变形 | **确认**（`layout.c:51-57`，仅 `style_calm==1`） | 标签条/工具条显式声明像素；calm 档变形记为"已知限制"，不做自适应 |
| 6 | 现状 560×358，稿子 640×480 不对 | **确认**（`browser.c:41-42,929`） | v2 定 736×536（视口 720×420），两档分辨率都放得下（§2.1） |
| 7 | **"标签页做不到"** | **推翻**：标签条 = 窗口内 ROW + 每标签独立缓冲，**不需要 `BLK_TABSTRIP` 新 kind**，也不需要动 registry | 见 §3（这是本轮最大的口径修正） |
| 8 | **"滚动 0 命中 → v0 砍掉滚动"** | **部分推翻**：`browser.c` 内确实 0 命中，但**契约已有全套**：`OVF_SCROLL`（`block.h:46-49`）+ 平移栈（`paint.c:1366-1378`）+ 滚动条（`sb.c`）+ 滚轮父链（`input.c:274-277`），且 `sb-wheel` 有生产路径探针（`cap2p_interact.c:505-538`） | 滚动是**接线**不是**新能力**，v2 必做（§5） |
| 9 | 图片不解码 | **部分推翻**：本地 BMP/PPM 已解（`browser.c:564-634`）；**PNG 解码器已在核内**（`build.sh:170,188`），只是浏览器没接 | v2 接 PNG（§6） |

### 11.2 三处必须回改评估文档的地方

已按本节在 `浏览器-browser.json可行性评估-2026-12-03.md` 末尾追加"勘误"节（不改原文结论，只标明订正点）：第 7 条（标签做不到）、第 8 条（滚动）、第 9 条（图片）。
理由：这三条被后续读者当成"硬约束"引用，会直接掐掉 v2 的需求。

---

## 12. 阶段与验收口径（每阶段不达标不许进下一阶段）

| 阶段 | 环境 | 内容 | 判据（可复核） |
|---|---|---|---|
| **0 设计** | 零 QEMU | 本文 + 四份审计 + 宿主原型 | 本文入库；四份附件路径存在；`validate` FAIL=0（已完成） |
| **1 宿主原型** | 零 QEMU | html2blk → validate → preview.py 出帧；加事件循环做**可交互**（切标签/滚动/跳页） | 脚本可重跑出同帧；帧内 5 区齐；交互状态可复现（切标签后块树哈希变化、滚动后截图像素位移） |
| **2 内核集成（browser.c）** | 零 QEMU 可做**构建** | 标签/滚动/div/radius/PNG/链接/状态行/错误页；只改 `browser.c` | `build.sh` rc=0；`check_link_layout.py --strict` RC=0；`gcc -fsyntax-only` 无新 warning；**不跑门禁不许说通过** |
| **3 门禁** | 需 QEMU 窗口（单实例） | 一次构建 + **全量 14 门**，1024 与 800×600 各一轮 | 14/14 GREEN + payload sha 记录；vprobe 10/10；功能探针见下 |
| **4 真机复核** | 需窗口 | 像素断言 + 串口证据 | 见"功能判据" |

**功能判据（阶段 3/4 一起看，缺一不算完）**
1. 3 标签切换：各自 `hist_n` 独立（串口 `BROWSER:tab i n=`）。
2. 滚动：5 格滚轮 → `scroll_y` 单调增、末屏末块可见、`dmg=1`。
3. div 卡片：四角弧外为底色（像素断言）、`radius:20 → 16`。
4. PNG：本地 PNG 1:1 显示，`pix_w/pix_h` 与文件一致（串口 `GUI:br img …`）。
5. 链接：点 `<a href>` 后 `url` 变化且历史 +1。
6. https：无 TCP 发出（握手计数不变）+ 明确页 + Back 可用。
7. 页面过大（>96 KiB）：报 `-10` 并有"页面过大"页，不崩、不静默截断。

**纪律**
- 涉及 `layout.c`/`paint.c`/`btable`/`desc.c` 的任何改动：**单独一轮，不与浏览器改动混跑**（QEMU 单实例，排在待办清账线/自举线之后）。
- 失败允许原样重试一次；第二次仍失败按"策略错"处理，回退并记录。
- 22:00–06:00 只 commit 不 push，不动 `D:\CatOs`。

---

## 13. 风险清单（预判，不叫"待确认"，叫"已知风险 + 兜底"）

| 风险 | 兜底 |
|---|---|
| 标签切换重解析耗时 | 96 KiB 页 tokenizer 是单遍线性；超 1 帧（33 ms）则把解析拆成两帧（先挂前 16 块）。判据：串口 `BROWSER:parse ms=` |
| 256 槽块表被吃满 | 只挂 active 标签；每页块数上限 120，超了截断并状态行 `blocks capped` |
| 图片 1.6 MB 帧压力 | 一页一张；开第二张前先 `br_free_img`；失败降级占位，不报内存不足 |
| 滚动条与内容互相遮挡 | 滚动条宽由 `sb.c` 固定；视口宽度预算里预留 12 px（720 → 内容 708） |
| calm/HC 主题变形 | 显式像素 + HC 直角；变形记 §11.1-5 已知限制 |
| `scroll_y` int16 溢出 | 内容高上限 32767；超了截断内容并状态行提示 |
| 阻塞期间用户以为死机 | "Loading" 前置一帧 + 不给假进度；文档写清 |

---

## 14. 证据索引

| 文件 | 用途 |
|---|---|
| `artifacts/browser-20261206/01-browser-c-audit.md` | 12 节逐行证据 + 8 特性改动面 + 硬约束 Top10 |
| `artifacts/browser-20261206/02-netstack-audit.md` | HTTP API/阻塞/超时/-7 路径/TLS 缺口/能力边界一页纸 |
| `artifacts/browser-20261206/03-gui-contract-audit.md` | 17 kind/容器判定/布局绘制矩阵/字形/图片/改不改契约对照 |
| `artifacts/browser-20261206/04/host-proto-recon.md` | 三路径对照（A 走通）、失败记录、阶段 1 待补 |
| `artifacts/browser-20261206/04/browser-window-frame.png` | 宿主帧证据（800×600，5 区齐） |
| `artifacts/browser-20261206/04/render_browser_frame.py` | 可重跑脚本 |
