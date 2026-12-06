# CatOS 浏览器只读能力审计 — browser.c

- 审计对象：`/home/user/work/catos-os/kernel_v25/src/gui/browser.c`（1454 行，全文已读）
- 辅助核对：`gui_int.h`、`include/gui/block.h`、`desc.c`、`decl.c`、`btable.c`、`layout.c`、`paint.c`、`sb.c`、`input.c`、`registry.c`、`netstack.c`、`net.c`、`include/net.h`、`include/gui/tokens.h`
- 审计方式：只读静态阅读 + grep；未运行 QEMU / 门禁，未改源码，未做任何 git 操作。
- 分支 / 工作树状态：未确认（本次未读 git 状态，按任务要求不触碰）。
- 行号口径：`browser.c:行号`；跨文件证据标注 `文件:行号`。无法确认处明确写"未确认"。

---

## 1. 窗口构造

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| BR_VP_W 视口宽 | browser.c:41 | `#define BR_VP_W 560`，内容视口宽 560px | 全文件宽度基准；按钮/地址栏/状态行均挂在 560 宽的行内 |
| BR_VP_H 视口高 | browser.c:42 | `#define BR_VP_H 300`，内容视口高 300px | 超出视口的内容只裁剪、不滚动（见 §7） |
| BR_MAX_PAGES | browser.c:34 | HTML 缓冲帧池上限 72 页 | 与 BR_HTML_CAP 联动 |
| BR_HTML_CAP | browser.c:35 | HTML 缓冲上限 72×4096 = 288 KiB | 超限由 sink 返回 -1（browser.c:201），转 netstack -10 |
| BR_POOL | browser.c:36 | 持久文本池 4096 字节（块文本引用） | 池满时 `pool_put` 截断串长（browser.c:221），无报错 |
| BR_URL_MAX | browser.c:37 | URL / 地址栏缓冲 160 字节 | 地址栏插入、历史栈、属性值共用此上限 |
| BR_STATUS_MAX | browser.c:38 | 状态行 / 错误文案缓冲 160 字节 | 长错误文案被截断 |
| BR_HIST_MAX | browser.c:39 | 历史栈深度 8 | 见 §4 |
| BR_RUN_MAX | browser.c:40 | 词法 run 缓冲 256 字节 | 超长文本在 run_flush 前被 run_push 静默丢弃（browser.c:467） |
| BR_IMG_MAX_PAGES | browser.c:43 | 解码图片帧池上限 400 页 | 图片分配超限返回 -1（browser.c:551） |
| BR_MAX | browser.c:44-47 | 实例池上限 2（两个浏览器窗口/上下文） | 见 §10 |
| 根窗尺寸 | browser.c:929 | 根块 `req_w = BR_VP_W+16`（576）、`req_h = BR_VP_H+86`（386），border 1 | 86px 纵向预算 = 标题条 20 + 工具条 22 + 状态行 16 + 内边距/间隙 |
| 根窗内边距/间隙 | browser.c:930-931 | pad_l/r/t/b = 8，gap = 4，focusable = 1 | 根容器是 BLK_COLUMN（browser.c:935） |
| 根窗位置/圆角/拖动 | browser.c:937-938, 932, 933 | 落位 (112,48)；`corner_radius = 16`；`drag_mode = DRAG_TITLE`；`on_click = br_root_click` | 圆角走令牌/形状档；拖动只认标题带 |
| 标题条 | browser.c:943-952 | 规格 `BR_VP_W × 20`（browser.c:945），经 `gui_tbar_build` 生成标签 + 方形关闭钮；标题文本块存 `b->title_blk` | 必须是根首个子块：registry 靠它切聚焦 accent（注释 browser.c:942） |
| 工具条 | browser.c:955-957 | `BR_VP_W × 22` 的 BLK_ROW，gap = 4 | 内含 4 按钮 + 地址栏（见 §2、§3） |
| 内容区（视口） | browser.c:982-984 | `BR_VP_W × BR_VP_H` 的 BLK_COLUMN，gap 3，pad_l/r/t/b = 4 | 未显式设 `overflow`，取默认 OVF_CLIP（block.h:46） |
| 状态行 | browser.c:986-987 | `BR_VP_W × 16` 的 BLK_TEXT | 见 §11 |
| 拼装用 BLK_* | browser.c:935, 957, 970, 979, 984, 987 | 根/内容 = `b_column`；工具条/错误页行 = `b_row`；按钮 = `b_button`；地址栏/状态行 = `b_text`；图片 = 直接 `btable_alloc(BLK_CANVAS)`（browser.c:637） | 构造函数定义在 desc.c:155-160, 186, 208；未使用 BLK_INPUT |

## 2. 工具条

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| 按钮数量 | browser.c:964-972 | 循环 4 个按钮：Back / Fwd / Refresh / Stop | 按钮块存 `b->btn[4]`（browser.c:77） |
| 按钮尺寸/边框 | browser.c:965-967 | 56×20，`border_w = 1`，`align_cross = XALN_CENTER` | 宽度固定 56，不随文案伸缩 |
| 按钮文案（英/中） | browser.c:959-960 | 英文 `Back/Fwd/Refresh/Stop`；中文 `后退/前进/刷新/停止`；经 `trs()` 双语切换 | 语言同步重写见 browser.c:1350-1355 |
| 点击回调绑定 | browser.c:961-963, 968 | 回调表 `br_click_back / br_click_fwd / br_click_refresh / br_click_stop`；`usr = b` | 回调定义 browser.c:1140-1170 |
| Back 动作 | browser.c:1140-1147 | 先 `br_focus`；若 `hist_cur > 0` 则 `hist_cur--` 并以历史 URL 调 `br_navigate(..., push_hist=0)` | 后退不压栈；栈顶不可退时按钮无动作 |
| Fwd 动作 | browser.c:1148-1155 | 先 `br_focus`；若 `hist_cur < hist_n-1` 则 `hist_cur++` 并导航 | 前进分支被新导航截断后不可达（见 §4） |
| Refresh 动作 | browser.c:1156-1163 | 先 `br_focus`；以当前 `b->url` 调 `br_navigate(..., push_hist=0)` | 整树重建后重新取页；不压历史 |
| Stop 动作 | browser.c:1164-1170 | **无异步中止**：仅 `br_set_status` 写"停止：v0 单请求" | 注释明示 v0 单条阻塞连接，Stop 位只记录状态（browser.c:1168）；网络调用期间 UI 仍被阻塞 |
| 关闭钮（标题条，非工具条） | browser.c:1132-1138 | `br_click_close` → `br_close_inst(slot, 1)` | 与工具条四钮同语汇 |

## 3. 地址栏

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| 控件类型 | browser.c:974-979 | **不是 BLK_INPUT**：用 `b_text`（BLK_TEXT）建块，挂自定义 `render = br_addr_render`；`on_click = br_addr_click` | 复用文本块 + 自绘光标，未走 inputbox/BLK_INPUT 路径 |
| 自绘函数 | browser.c:899-912 | `br_addr_render`：在块内偏移处 `gui_draw_text` 画 `b->addr`；聚焦时按 `addr_pos*8` 画 2×16 竖线光标 | 字符宽按 8px 估算（browser.c:909），非等宽字体口径 |
| 编辑缓冲/光标态 | browser.c:65-67 | `addr[160]`、`addr_len`、`addr_pos`、`addr_focused` | 全部挂在实例结构上，每实例独立 |
| 键盘插入/退格/移动 | browser.c:1247-1260, 1288-1291 | `br_addr_insert`（光标处插字符）、`br_addr_backspace`、左右/Home/End 移动光标 | 仅 ASCII 可见字符 0x20–0x7E 可入（browser.c:1293）；无 IME/中文输入法路径 |
| 焦点切换 | browser.c:1172-1189 | 点地址栏 → `br_focus`；遍历 BR_MAX 实例，仅本实例 `addr_focused=1`，其余清 0；随后 `br_addr_clear` 全选旧 URL | 首次键入为替换而非追加（browser.c:1241-1245 注释 1240） |
| 提交 | browser.c:1262-1276 | `br_submit`：先 `br_normalize`；空串则回填当前 URL、不导航；否则 `br_navigate(norm, push_hist=1)` | Enter 键触发（browser.c:1286） |
| URL 规范化函数 | browser.c:387-406 | `br_normalize`：去首尾空白；前 12 字符内未发现 `://` 则补 `http://` 前缀；空串留空 | 不做小写化、不剥路径、不校验主机 |
| 协议前缀支持 | browser.c:395-396, 400-403, 1025-1028 | 识别 `://` 即视为带 scheme（不做白名单）；无 scheme 补 `http://`；`sample://...` 被 `br_is_sample_url` 特判为离线样本页 | `https://` 原样保留并透传给 netstack，随后被 -7 阻断（见 §9）；无 file:// 等其他 scheme 处理 |
| 键盘钩子入口 | browser.c:1369, registry.c:163 | `gui_br_key_fn()` 返回 `br_key`；registry 的 BR 行键钩子 = `gui_br_key_fn`，滚轮钩子 = 0 | 钩子由 `gui_focus_set` 切到活跃实例（registry.c:203 起；职责注释 registry.c:197-201；切钩在 registry.c:235-236） |

## 4. 历史

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| 数据结构 | browser.c:106-108 | 实例内 `char (*hist)[BR_URL_MAX]`（8×160）、`hist_n`、`hist_cur` | 每实例独立（browser.c:105 注释）；堆分配于 `br_inst_alloc`（browser.c:1200） |
| 栈深 | browser.c:39 | `BR_HIST_MAX = 8` | 见下条超限行为 |
| 压栈 | browser.c:370-384 | `br_hist_push`：空 URL 不入；先截断前进分支；栈满则整体前移一格丢最早条目；追加后 `hist_cur = hist_n-1` | 仅 `push_hist=1` 时压栈：地址栏提交 browser.c:1275；打开实例 browser.c:1312；Back/Fwd/Refresh/Reload 均传 0 |
| 前进/后退语义 | browser.c:1146, 1154, 1439, 1446 | 后退 `hist_cur--`；前进 `hist_cur++`；导航走 `br_navigate(...,0)` 不压栈 | 历史指针与页面对应；刷新不改栈 |
| 截断前进分支 | browser.c:372-375 | 若当前不在栈尾（`hist_cur < hist_n-1`），压新页前 `hist_n = hist_cur+1`，丢弃后续前进记录 | 标准浏览器"新导航裁掉前进链"语义 |
| 栈满截断 | browser.c:376-380 | 满 8 条时整体左移一格，丢栈底最旧条目 | 环形缓冲未实现，用 memmove 式前移 |
| 打开新页面是否清空 | browser.c:1049-1055, 1055 | **不清空整栈**：`br_navigate` 只在 `push_hist` 时压栈；新顶层导航在现有栈上追加并裁前进分支 | 新开第二个实例不影响第一实例历史（实例隔离，browser.c:1193-1209） |
| 探针查询 | browser.c:1395-1398 | `gui_br_hist_len(slot)` 对外暴露栈长 | 只读探针口径，不进 CE ABI |

## 5. 页面解析

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| 词法方式 | browser.c:4-6, 794-832 | 瘦流式 tokenizer，**不建树**；字符流在 `run` 缓冲与标签间切换 | 块树是解析过程中顺手挂上去的（见 §6），非先建 AST |
| 标签白名单（tk_name 表） | browser.c:446-464 | 识别 24 个标签：h1/h2/h3/p/ul/ol/li/br/table/tr/td/th/a/b/strong/em/img/script/style/head/body/title/meta/link；其余归 `TK_OTHER` | 大小写不敏感比较（browser.c:460）；**无 div、无 span** |
| 标签枚举 | browser.c:436-442 | `TK_OTHER … TK_META, TK_LINK` | 仅内部词法编号 |
| br_css 支持字段全集 | browser.c:50-58, 315-347 | 结构字段：`fg, bg, pad_l/r/t/b, border_w, align, req_w, req_h, req_w_pct, req_h_pct, max_w`；`css_set_prop` 识别属性：`color`、`background-color`/`background`、`padding`/`margin`、`padding-*-*`/`margin-*`、`border`、`text-align`、`width`、`height`、`max-width` | **无 border-radius、无 border-color、无 font-*、无 display、无 position**；padding 与 margin 共用同一组 pad 槽位（browser.c:321-329） |
| 颜色解析 | browser.c:263-286 | 支持 `#RRGGBB` 与 9 个命名色（black/white/red/green/blue/gray/grey/yellow/silver）；其余 `INHERIT_COLOR` | 不支持 #RGB、rgb()、hsl() |
| 尺寸解析 | browser.c:288-302 | px 整数与 `%` 百分比；百分比宽度按 `BR_VP_W-16` 折算，高度按 `BR_VP_H` 折算（browser.c:505, 508） | 高度百分比以视口高为基准，非父容器高 |
| 内联样式解析入口 | browser.c:349-366 | `css_parse`：按 `;` 切声明、`:` 切键值；每次开标签前 `css_reset`（browser.c:350, 743） | 无 `<style>` 块级样式表；script/style 正文被 RCDATA 跳过（browser.c:763-778） |
| 嵌套层级上限 | browser.c:60-115, 794-832 | **解析器无深度计数器**，实例结构无 depth 字段；未发现任何嵌套上限判定（grep depth/nest/level 零命中） | 嵌套只受全局块表容量间接约束：`GUI_MAX_BLOCKS = 256`（btable.c:12）；浏览器侧未统计/拦截超深嵌套 |
| BR_HTML_CAP 生效点 | browser.c:201, 1071 | 流式 sink 按 `off >= BR_HTML_CAP` 截断；样本页拷贝同样按 `BR_HTML_CAP-1` 截断 | 超限行为：sink 返回 -1 → netstack 返回 -10（netstack.c:1408, 1550）→ 浏览器走默认抓取失败文案 |
| BR_MAX_PAGES 生效点 | browser.c:186-194, 197-213 | `br_alloc_html` 先占 1 帧；sink 按 `off>>12` 按需 `frame_alloc` 扩页 | 帧分配失败返回 -1（browser.c:189, 205） |
| 超限行为（截断/报错） | browser.c:201, 221, 467, 849-871 | HTML 超长：截断并转错误页；文本池满：截断串；run 满：丢字符；均无专门"容量超限"错误码 | -10 未在 switch 列名，落 default 文案（browser.c:862） |
| 实体转义 | browser.c:470-477 | 仅支持 `&amp; &lt; &gt; &quot; &#39; &nbsp;` | 其他实体原样丢弃 |
| 注释/声明/PI | browser.c:802-813 | `<!-- -->` 跳过；`<!` `<?` 跳到 `>` | 未确认条件注释等边界 |
| 属性解析 | browser.c:712-738 | 只取 `src`（img）与 `style`；href 被解析进 `src` 同槽（browser.c:735 按首字母 s/r、s/t 匹配），未单独存 href | 无属性表，局部数组收集 |

## 6. 渲染路径

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| 导航主流程 | browser.c:1049-1108 | `br_navigate`：拷贝 URL/地址栏 → `br_close_subtree` 整树拆除 → `br_build_ui` 重建骨架 → 取页（样本或 `br_fetch`）→ 成功 `br_parse_html`，失败 `br_build_error_page` → `br_compose_status` → `layout_run()` | **每次导航整树重建**，无增量更新 |
| 整树拆除 | browser.c:880-888 | `br_close_subtree`：取根窗旧几何 → `b_remove(root)` → 清空各块句柄 → `br_free_img` → 旧矩形整区标脏 | HTML 缓冲不在此释放（`br_free_html` 在关闭实例 browser.c:1220） |
| 块树生成函数 | browser.c:479-515, 517-522, 524-531, 636-652 | 文本 run → `run_flush` 挂 BLK_TEXT 到 `cur_row` 或 content；`br_new_row` 建 BLK_ROW；`br_add_text_block` 直挂 content；图片 → `br_img_embed` 挂 BLK_CANVAS | 父级回退：`cur_row ? cur_row : content`（browser.c:511, 639） |
| 布局调用点 | browser.c:1106 | 流程末尾 `layout_run()` 一次 | 浏览器自身不做逐项 measure；布局复用全局 layout.c 脏位遍历（layout.c:335-355） |
| 绘制调用点 | browser.c: 未发现 paint 直接调用 | 浏览器不直接调 paint；块树挂入后由全局 paint 循环遍历绘制 | 绘制口径见 paint.c:18-31 裁剪栈 |
| viewport 裁剪 | browser.c:982-984（未设 overflow）；block.h:46；paint.c:77-82, 111 | 内容列默认 OVF_CLIP；绘制层 `clip_rect` 把超出裁剪口的矩形收窄，`clip_putpx` 越界不写 VRAM | 裁剪只画不滚；浏览器代码内无任何 scroll_x/scroll_y 赋值 |
| 文本折行 | browser.c:5-6, 479-515 | 折行在浏览器层按内容切段；文本块自身交给全局文本布局 | 浏览器层不做单词级换行测量（未确认 textlayout.c 介入口径） |

## 7. 滚动（"零滚动"取证）

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| 浏览器内无滚动偏移字段使用 | browser.c: 全文件 grep `scroll`/`scroll_x`/`scroll_y`/`OVF_SCROLL` 零命中 | 实例结构（browser.c:60-115）无滚动位；解析/导航/渲染路径未读写任何滚动偏移 | 块结构本身具备滚动字段：block.h:155 `scroll_x, scroll_y` |
| 内容容器 overflow | browser.c:982-984；block.h:46 | 未显式设 `overflow`，取默认 `OVF_CLIP = 0` | 不是 OVF_SCROLL（block.h:48） |
| 滚轮钩子未注册 | registry.c:163 | BR 行 `wheel_acc = 0`（对比 NP/NP 有 `gui_np_wheel_fn`） | 全局滚轮事件到 BR 窗口后不进浏览器回调 |
| 滚轮命中回退 | input.c:274-290 | `on_wheel` 先找 `OVF_SCROLL && sb_visible` 的祖先块；找不到再查 wheel_hook；BR 两条路都为空 | 浏览器窗口内滚轮被忽略，不产生滚动 |
| 滚动条能力（全局已具备，浏览器未用） | sb.c:44, 60, 99, 107-118；paint.c:1366-1378 | 全局已有 OVF_SCROLL 平移栈、滚动条绘制与 `sb_wheel` 步进 | 浏览器接入滚动只需在内容列设 overflow/scroll_y，无需新绘制引擎 |
| 零滚动体现在哪几行 | browser.c:982-984（未设 OVF_SCROLL）；browser.c:1164-1170（Stop 无中止/无滚动关联）；registry.c:163（滚轮钩子 0） | 页面超出 300px 视口时，底部内容被裁剪，用户无法滚动查看 | 历史注释亦载明"滚动整页重建"为 v0 砍项（browser.c:11） |

## 8. 图片

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| img 标签入口 | browser.c:758-762 | `TK_IMG`：先 `run_flush`，再 `br_img_handle(b, src)` | src 来自属性解析 browser.c:735 |
| 扩展名分流 | browser.c:669-672 | 判 `.bmp / .ppm / .png / .jpg(.jpeg)`（大小写不敏感） | 无 gif/webp 判定 |
| PNG/JPEG 失败显示 | browser.c:674-681 | 不解码；串口记 unsupported；插入占位文本 `[img: unsupported <src>]` | 注释 browser.c:533 明示 PNG/JPEG 浮点路径内核不支持 |
| 本地 BMP/PPM 解码 | browser.c:564-600, 602-634 | 仅本地 FS 路径（`src[0]=='/'`）：BMP 24/32bpp、无压缩、≤800×600；PPM P6 二进制；逐行 `fs_read_at` 拷进 24bpp RGB 缓冲 | RLE/调色板/压缩拒绝（browser.c:576-577）；宽高上限 800×600 |
| 解码缓冲 | browser.c:548-562, 543-546 | `br_img_alloc` 按 w*h*3 算页数，超 `BR_IMG_MAX_PAGES` 失败；`br_free_img` 回收 | 静态行缓冲 `row[3204]`（browser.c:586, 624） |
| 嵌入块 | browser.c:636-652 | `btable_alloc(BLK_CANVAS)`，挂到 `cur_row`/content；宽超视口按比例缩；`bl->buf = img_buf`，dirty_layout=1 | 直接操作 btable，未走 b_image 构造器（desc.c:194） |
| 网络图片 | browser.c:687-691 | http(s) 同源图片未接内存解码；统一占位文本 `[img: <src>]` | 不发起二次图片请求；注释 browser.c:687 |
| 失败兜底 | browser.c:668, 685-686, 691 | 空 src → `[img: ?]`；本地解码失败 → 落通用占位文本；无占位图绘制 | 图片缓冲在 `br_close_subtree` 释放（browser.c:886） |

## 9. 错误路径

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| 取页入口错误判定 | browser.c:836-876 | `br_fetch`：先 `br_alloc_html`（失败→"内存不足"返回 -1）；`net_up()` 假→"网络未就绪"；调 `net_http_download_stream`；`n<0` 进错误分支 | 计时 `elapsed_ms` 在取页前后记录（browser.c:842-847） |
| 错误码分支表 | browser.c:853-862 | 列名：-7 https 阻断、-2 DNS、-3 连接、-4 HTTP 状态、-5 无响应、-8 跳转循环、-11 正文截断、-13 需续传；其余落 default "抓取失败" | **未列名**：-1（坏参数/网卡）、-10（sink 拒绝/缓冲超限）、-12（对端复位）→ 均落 default |
| 错误文案装配 | browser.c:864-869 | 文案 = 双语 why + ` (-n)`；存 `b->err_msg`；`br_set_status` 上状态行；返回原负 rc | 错误文案上限 BR_STATUS_MAX |
| https -7 完整调用链（浏览器侧） | browser.c:1262-1275 → 1075 → 844-845 → 849-870 → 1081-1083 → 1031-1047 | 地址栏提交 `br_submit` → `br_navigate` → `br_fetch` → `net_http_download_stream`；返回 -7 后写状态行，`b->error=1`，建错误页（导航失败 + err_msg + URL + Back/Reload 钮） | 错误页按钮：有历史走 Back，否则 Reload（browser.c:1039-1045） |
| https -7 链路（netstack 侧，只读核对） | netstack.c:1133-1137（`http_parse_url` 判 `https://`，端口 443，置 `is_https`）；netstack.c:1444-1448（流式路径：`is_https` 直接 `return -7`，不走 TLS）；netstack.c:1167, 1337-1342（跳转 Location 为 https 时 `http_make_next` 返回 -7） | 流式下载通路未接 TLS；https 直连与 https 跳转目标均以 -7 上报 | 旧非流式路径 `http_fetch_once` 在 is_https 时转 `tls_https_get`（netstack.c:1216-1217），浏览器走的是流式接口，不经过该分支 |
| 错误页构造 | browser.c:1031-1047 | 三行文本（标题/err_msg/url）+ 一行按钮；挂在 content 列 | 错误页仍走 `br_compose_status` 刷状态行（browser.c:1084） |
| 内存不足分支 | browser.c:838, 1063 | HTML 帧分配失败：状态行"内存不足"；样本页路径另写 err_msg 并建错误页 | 图片/文本池分配失败在 `br_inst_alloc` 整体回滚（browser.c:1201-1205） |
| 网络未就绪 | browser.c:840 | `net_up()` 假（net.c:349 返回 `net_ready`）→ 状态行"网络未就绪"，不发起请求 | 未确认 net_ready 置位条件 |
| 未通路日志口径 | browser.c:1098-1103 | 取页失败不发 `GUI:br` 验收记录，只打 `br: fetch rc=`；门禁按 SKIP 归类 | 避免把未完成通路误判成像素/解析失败（注释 browser.c:1099-1100） |

## 10. 多实例

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| BR_MAX=2 含义 | browser.c:44-47, 117, 1302-1306 | 2 个槽位；`pool[BR_MAX]` 指针池，整实例结构 `kvmalloc` 堆分配；语义上是两个独立浏览器窗口/上下文 | 注释 browser.c:13-15：每实例独立 URL/地址栏缓冲/历史栈/HTML 帧池/文本池；.bss 只留指针池与 active 索引 |
| 实例独立状态 | browser.c:60-115 | url/addr/status/err_msg、各块句柄、ok/bytes/nodes/blocks/status_code/elapsed/error、HTML 帧、图片帧、文本池、run、历史栈、解析态全部在 `br_inst_t` | 实例间无共享缓冲 |
| 共享部分 | browser.c:117, 120, 121；btable.c:12 | 共享全局块表（256 槽）、registry 焦点记录、全局令牌/主题；`br_inst_id[]`、`br_title[][]` 为静态数组 | 块表是全局唯一真源，不按实例分区 |
| 身份/焦点判定 | browser.c:166-172, 158-162 | 活跃槽唯一来源 = registry 的 active 记录（`inst_active()`，kind=INST_KIND_BR），`focus_ud` 即实例指针；无私有 active 第二真相源 | 注册表句柄 `br_inst_id[slot]`（browser.c:120） |
| 实例注册 | browser.c:1321, 1227 | `inst_register(INST_KIND_BR, root, title, b, 0)`；关闭时 `inst_unregister` | 标题串 `Browser 1/2`（browser.c:1315-1319） |
| 焦点/输入区分 | browser.c:1110-1129, 1179-1187 | `br_focus`：`gui_focus_set` 切钩子+置前+补脏；旧实例地址栏失焦清光标，新实例翻转光标；地址栏点击遍历实例只点亮本实例 | 键盘钩子以 `focus_ud` 传实例指针（registry.c:163 + gui_focus_set 切钩）；未聚焦实例按键被 `br_key` 前置检查挡下（browser.c:1280, 1283） |
| 到上限行为 | browser.c:1303-1306 | 槽位全满：不新建，把现有活跃槽 `br_focus` 拉前，不崩溃 | 无"开第三个窗口"提示 |
| 关闭移交 | browser.c:1211-1232 | 关闭后 `gui_focus_set(inst_focus_topmost())`，跨 kind 把焦点交给最靠前的在跑实例 | 不用同类补位（注释 browser.c:1229） |

## 11. 状态行

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| 显示内容 | browser.c:417-428 | 拼接：当前 URL + `状态=` + status_code + `字节=` + bytes + elapsed_ms + `毫秒` + `节点=` + nodes + `块=` + blocks | 无进度百分比、无 MIME 类型、无加载进度条 |
| 直接置文案 | browser.c:410-415 | `br_set_status`：拷贝 msg 到 status；块文本指过去；整行标脏 | 用于错误/停止等一次性文案 |
| 更新者 | browser.c:869, 1084, 1169, 1356 | 取页错误走 `br_set_status`；导航收尾走 `br_compose_status`；Stop 走 `br_set_status`；语言同步重刷 `br_compose_status` | 状态行块句柄 `b->status_blk`（browser.c:75） |
| 字节数/耗时 | browser.c:80, 84, 872-874, 1072 | `bytes`（响应体总长）、`elapsed_ms`（取页耗时）、`status_code`、`nodes/blocks` 均上条 | 样本页 status_code=0、elapsed=0（browser.c:1072） |
| 绘制口径 | browser.c:413-414, 429-431 | 文本变更整行标脏（固定 BR_VP_W×16 矩形容器，补旧尾底色） | 状态行是 BLK_TEXT，非分段控件 |

## 12. 键鼠路由

| 项 | 证据（文件:行号） | 现状语义 | 备注/风险 |
|---|---|---|---|
| 键钩子 | browser.c:1278-1300, 1369 | `br_key(code, ud)`：前置校验实例在用；Esc(27) 直接关实例；未聚焦地址栏则返回 0 | 钩子经 registry 安装（registry.c:163） |
| 被吃掉的键 | browser.c:1286-1293 | Enter(10) 提交；Backspace(8) 退格；KB_LEFT/RIGHT/HOME/END 移动光标；0x20–0x7E 可打印字符插入；命中后返回 1（已消费） | 键码常量见 keyboard.h:12-15 |
| 未消费的键 | browser.c:1292-1294 | 其他键 default 返回 0（放行）；非可见 ASCII 不入缓冲 | 未发现 F 键、Tab、PageUp/Dn 处理 |
| Ctrl+L / 快捷键 | browser.c: 全文无 Ctrl 修饰判定，无 `KB_CTRL_*` 引用；keyboard.h:36-41 定义了 KB_CTRL_* 但浏览器未用 | **不存在 Ctrl+L 聚焦地址栏**，也无其他浏览器快捷键 | 聚焦地址栏只能鼠标点（browser.c:1172） |
| 鼠标点击路由 | browser.c:915-925, 1172-1189, 1132-1170 | 根窗点击 `br_root_click`→raise+失焦地址栏；地址栏点击聚焦；按钮各挂 on_click；关闭钮走 close | 命中判定由全局 input.c/btable 树完成 |
| 鼠标滚轮 | registry.c:163；input.c:274-300；browser.c: 无 wheel 回调 | BR 未注册滚轮钩子；窗口内滚轮无效果 | 见 §7 |
| 探针注入入口 | browser.c:1410-1428, 1435-1453 | `gui_br_type / gui_br_submit / gui_br_back / gui_br_fwd / gui_br_reload` 供探针/外部驱动 | 内部探针口径，不进 CE ABI |

---

## 改动面评估（8 个目标特性）

> 口径：①本文件内最小改动点（函数 + 行区间）；②是否必须动 layout.c / paint.c / btable(块类型表) / desc.c 契约。理由只基于本次只读证据。

| 目标特性 | ①本文件内最小改动点（函数 + 行区间） | ②跨文件是否必须动 | 理由/风险 |
|---|---|---|---|
| **标签页条**（每标签独立历史/地址/滚动位） | `br_build_ui` 927-988（根骨架上方加一条标签 ROW）；`br_open_instance` 1302-1324（实例/槽位与标签映射）；`br_inst_alloc` 1193-1209（现有每实例独立状态可直接复用为"每标签"状态）；`br_focus` 1110-1129（标签切换焦点） | layout.c：不动（ROW/COLUMN 现有排布可承载标签行）；paint.c：不动（BLK_BUTTON 现有绘制）；btable：**不动**（复用 BLK_BUTTON/TEXT，无需新 kind）；desc.c：**不动**（运行时建树，非 CE 描述符导入） | 风险：当前每个实例在 registry 独立登记一个窗口记录（browser.c:1321）；标签页若要"一个窗口多标签"，需要改 registry 归属模型，这部分超出 browser.c 本体；滚动位字段当前实例结构里还没有，需新增 |
| **页内滚动 + 脏区重绘** | 内容区规格 `br_build_ui` 982-984（设 `overflow=OVF_SCROLL`、补 scroll_y 字段）；实例结构 60-115（加 `scroll_y` 等状态）；`br_navigate` 1057-1058（避免每次整树重建，改增量更新）；`br_close_subtree` 880-888（拆除口径适配增量） | layout.c：**大概率不动**（OVF_SCROLL 收缩/平移口径已存在，layout.c:16）；paint.c：**不动**（平移栈 paint.c:1366-1378、滚动条 paint.c:1378 已具备）；btable：不动；desc.c：不动 | 风险：当前每次导航整树重建，"脏区重绘"若要做增量块更新，解析生成路径（479-531）与拆除路径（880-888）都要改；滚轮步进需在 registry.c:163 补 wheel 钩子 |
| **HTML 支持 div/span** | `tk_name` 446-464（白名单加 div/span 及枚举 436-442）；`br_parse_tag` 745-790（开/闭标签 switch：div 建块级行/列容器，span 保持 inline run）；`css_parse` 349-366 可不动 | layout.c：不动（COLUMN/ROW 容器现成）；paint.c：不动；btable：不动；desc.c：不动 | 风险：解析器无嵌套栈（§5），div 闭合时如何回退 `cur_row` 需要补一个轻量层级栈；span 不产生新块，只影响 run 属性 |
| **CSS 支持 border-radius** | `struct br_css` 50-58（加 radius 字段）；`css_set_prop` 315-347（解析 `border-radius`）；`run_flush` 496-510（把半径写进 blk_spec）；`br_panel` 232-243 | layout.c：不动（半径不参与 measure）；paint.c：**需核对**——根窗圆角走 `corner_radius`（browser.c:938），paint.c 有 corner_mask/parent_radius（paint.c:461, 871, 899），但文本叶子块是否消费半径未确认，可能要补叶子圆角绘制；btable：不动；desc.c：不动 | 风险：令牌侧 `radius4[]`/`corner_mode` 已在 block.h/tokens.h 预留；浏览器需把 css 半径映射到 `st.corner_radius/radius4`，注意 HC 主题强制直角口径（tokens.h radius_hc_zero） |
| **图片解码显示** | `br_img_handle` 667-692（PNG/JPEG 分流改解码）；`br_decode_bmp_path`/`br_decode_ppm_path` 564-634（新增解码器并列）；`br_img_embed` 636-652（缓冲挂载）；网络图片分支 687-691（接二次请求复用 `net_http_download_stream`） | layout.c：不动；paint.c：不动（BLK_CANVAS 缓冲绘制现成）；btable：不动；desc.c：不动 | 风险：解码器本身在浏览器层还是独立模块需定；PNG/JPEG 解压所需内存按 BR_IMG_MAX_PAGES 预算（browser.c:43, 551）；网络图片需异步/二次取页，与单连接阻塞模型冲突（见下条） |
| **https**（保留 -7 阻断 / 做明确"不支持"页） | `br_fetch` 849-871（-7 分支文案/图标）；`br_build_error_page` 1031-1047（专门"不支持 TLS"版式）；`br_normalize` 387-406（可选：识别 https 提前拦截） | layout.c：不动；paint.c：不动；btable：不动；desc.c：不动；**netstack.c 必须动**才能真正打通 TLS（netstack.c:1448 直接 return -7；TLS 客户端为既有 `tls_https_get` 路径 netstack.c:1217） | 若只做"明确不支持页"：浏览器侧即可闭环，不动 netstack；若要支持 https：属网络栈改造，浏览器 UI 只需展示状态，阻塞模型也要先解 |
| **状态行分段**（路径·渲染器·百分比） | `br_compose_status` 417-432（改分段文案/字段）；实例结构 69-85（如需新字段：渲染器名、进度百分比）；`br_set_status` 410-415 | layout.c：不动；paint.c：不动；btable：不动（除非要分段色块才需新块/新 kind）；desc.c：不动 | 风险：百分比依赖传输进度，当前 `net_http_download_stream` 只回总长与已收（browser.c:843, 872），无实时进度回调；状态行宽 BR_VP_W×16，分段多了会挤 |
| **单连接阻塞下的并发边界** | `br_fetch` 836-876（同步阻塞调用点）；`br_click_stop` 1164-1170（Stop 无中止）；`br_navigate` 1049-1108（导航期间 UI 阻塞）；实例结构 79-85（加请求态/中止标志） | layout.c/paint.c/btable/desc.c：**均不动**；**net.c/netstack.c 必须动**（异步请求表/中止位/并发上限），浏览器侧只补按钮态与排队提示 | 风险：注释明示 v0 单条阻塞连接、导航中只允许一个请求在飞（browser.c:7-8, 1168）；并发改造涉及 TCP 状态机与帧缓冲生命周期，超出 GUI 层；图片/子资源并发会放大连接数 |

---

## 代码级硬约束 Top 10

1. 每次导航都整树拆除重建：`br_close_subtree` 后 `br_build_ui` 再解析（browser.c:1057-1058），无增量块更新路径。
2. 浏览器零滚动：内容列默认 OVF_CLIP，未注册滚轮钩子，实例结构无滚动位（browser.c:982-984；registry.c:163；block.h:155）。
3. 地址栏是 BLK_TEXT 自绘，不是 BLK_INPUT；只收 ASCII 可见字符，无 IME 路径（browser.c:974-979, 1293）。
4. 解析器不建树、无嵌套深度计数器；嵌套只受全局块表 256 槽间接约束（browser.c:794-832；btable.c:12）。
5. HTML 缓冲硬上限 288 KiB，超限 sink 拒绝转 netstack -10，浏览器错误表未列名落 default 文案（browser.c:35, 201, 862；netstack.c:1550）。
6. 历史栈深 8，新导航截断前进分支，栈满丢最旧条目；Back/Fwd/Refresh 均不压栈（browser.c:370-384, 1146, 1154, 1162）。
7. 图片仅本地 BMP/PPM 直解码；PNG/JPEG 与所有网络图片只出占位文本（browser.c:674-691）。
8. https 在流式通路被 netstack 以 -7 直接阻断，浏览器无 TLS 客户端；Stop 按钮不能中止在飞请求（netstack.c:1448；browser.c:1164-1170）。
9. 多实例上限 2，每实例状态全堆上隔离，但共享全局 256 槽块表与 registry 焦点；身份唯一来源是 registry active，无私有 active（browser.c:44, 117, 166-172）。
10. 错误码 -1/-10/-12 未在浏览器分支表列名，统一落"抓取失败"默认文案（browser.c:853-862）。

---

### 未确认事项

- 工作树分支与脏文件清单：本次按要求未执行 git 命令，未核对。
- 文本折行是否经过 textlayout.c 全局测量：浏览器层只切段（browser.c:5-6），实际换行测量口径未在本次审计中逐层确认。
- 叶子文本块是否消费 `corner_radius` 做圆角绘制：paint.c 圆角能力主要见于窗口/容器路径，叶子块口径未确认。
- `net_ready` 置位与复位条件、`tls_https_get` 返回码表：本次只读了浏览器调用点与 -7 链路，未展开 TLS 客户端内部。
