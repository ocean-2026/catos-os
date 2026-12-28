# v298-browser 增量报告（书签 / 历史环表 / 表单评估 / 夹具巡检 / TTF 决策）

- 基线分支：`feat/v298-browser`，基线 HEAD `4bb37b9e`（已含 net/toolchain/storage 三分支）
- 日期：2026-12-28
- 模式：代码先行，宿主侧快验；**未跑 QEMU 全量门禁**（按批次集成纪律，留待集成分支统一验收）
- 范围：仅 `kernel_v25/src/gui/browser.c`、`include/gui/gui.h`、探针分发 `kernel_v25/src/gui/chrome.c`、夹具注释 `tests/drag_invariant.py`。未动 `netstack.c` / `task.c` / ABI 槽位 / 既有 ABI 语义。

## 1. 结论摘要

1. **书签**：已落地内存有界书签表（增 / 删 / 列出），每实例上限 16 条，串长沿用 `BR_URL_MAX=160`；去重入表、满员淘汰最旧；无持久化磁盘。
2. **浏览记录**：已落地独立于后退/前进导航栈的内存有界环表（24 条，最新在前）；相邻去重、满员环写覆盖最旧；仅成功加载页面入环。
3. **表单（input/Tab 聚焦）**：评估为**改动面跨解析器 + 控件模型 + 输入路由 + 渲染四条线，本线不补**，缺口与所需前提见 §4。通用 GUI Tab 遍历机制现成，未来字段块挂上即可复用。
4. **夹具巡检**：发现 5 类脆弱点（§5），其中 drag 常量漂移已补注释标注；期望值未改（宿主侧无法复核像素真值），其余登记后置。
5. **TTF**：决策记录见 §6。现状已有最小 sfnt/glyf 轮廓解析器（宿主单测），未接入内核构建；建议先走「构建期位图字形表」路径，真轮廓光栅化 P2 后置。本线未硬塞 TTF 解析器。
6. **快验结果**：`sh tools/fast_check.sh` **4/4 GREEN**；conformance **440/440 PASS / 0 FAIL**；内核 + extapp 编译 clean，无新增警告签名。

## 2. 改动清单

| 文件 | 改动 |
|---|---|
| `kernel_v25/src/gui/browser.c` | 书签表 / 历史环表结构与操作、探针导出、导航成功入环挂钩 |
| `kernel_v25/include/gui/gui.h` | 书签 / 环表探针接口声明（内部探针口径，不进 CE ABI） |
| `kernel_v25/src/gui/chrome.c` | `brcase bm` 探针：书签增删列出 + 环表列出取证（供后续门禁串口取证） |
| `tests/drag_invariant.py` | 仅注释：标注旧快照口径与同步来源；期望值、判定逻辑未改 |

未改动：`netstack.c`、`task.c`、`include/ce_abi.h`、既有 syscall 槽位、`BR_MAX` 等既有 MAX、栈尺寸、freestanding 约束、版本号、ISO / 打包。

### 2.1 书签表设计

- 常量：`BR_BM_MAX = 16`（条数上限）；串长 `BR_URL_MAX = 160`（沿用既有 URL 缓冲口径，不新抬串长）。
- 存储：挂在 `br_inst_t` 实例结构上，`kvmalloc(BR_BM_MAX * BR_URL_MAX, 16)` 堆分配，随实例 `br_close_inst` 一并 `kvmfree`；**不进 .bss 静态大数组**。
- 策略：
  - 入表前走既有 `br_normalize` 规范化（去空白、补 `http://`）；空串忽略。
  - 精确串相等（`br_streq`，kstring 未导出 strcmp，浏览器层自用小助手）；重复 URL 不二次入表，返回 0。
  - 表满时下标 0 滑出、其余前移（FIFO 淘汰最旧），再写入。
  - 删除：按下标 / 按 URL 两条路径；后继前移，尾槽清零。
- 接口（探针口径，与既有 `gui_br_*` 同族）：

| 接口 | 语义 |
|---|---|
| `gui_br_bm_count(slot)` | 当前书签条数 |
| `gui_br_bm_add(slot, url)` | 增书签；1 = 入表，0 = 重复 / 空 / 实例不存在 |
| `gui_br_bm_del(slot, url)` | 按 URL 删；1 = 删除，0 = 未收录 |
| `gui_br_bm_get(slot, i)` | 按序号取串；越界返回 `""` |

### 2.2 浏览记录环表设计（hist2，区别于导航栈 hist）

- 职责区分：
  - `hist`（既有）：后退/前进导航栈，支持前进分支截断；`hist_cur` 游标。
  - `hist2`（新增）：访问流水，只做「最近访问」列出，不参与后退/前进。
- 常量：`BR_HIST2_MAX = 24`；堆分配 `kvmalloc(BR_HIST2_MAX * BR_URL_MAX, 16)`，随实例释放。
- 去重 / 截断策略（写进源码注释）：
  - **相邻去重**：与最新一条同 URL 直接不入环（压地址栏重复提交、刷新造成的抖动）。
  - **不做全表去重**：回访同一站点允许重入流水。
  - **满员淘汰**：环写覆盖最旧条目（FIFO），`hist2_head` 指向下一个写入位；读取 `i=0` 为最新，`idx = (head - 1 - i + MAX) % MAX`。
- 入环挂钩：
  - v0 路径 `br_navigate`：仅 `rc == 0`（成功加载）入环；错误页不入。
  - v2 路径 `br2_nav`：`!b->error` 时入环，口径与 v0 一致。
- 接口：`gui_br_hist2_count(slot)`、`gui_br_hist2_get(slot, i)`（i=0 最新）。

### 2.3 探针取证路径

`gui brcase bm`（`chrome.c gui_probe_brcase`）：开样本页 → 加入当前页 + 两条固定 URL → 重复加一条（验证去重）→ 列出 count 与逐条 URL → 删一条 → 列出 count → 两次导航 → 列出环表 count 与逐条 URL。串口行前缀 `BR:bm[..]`、`BR:hist2[..]`。本线宿主侧不起 QEMU，该探针留待集成批次门禁取证。

## 3. 验证记录

### 3.1 fast_check（宿主，无 QEMU）

证据目录：`artifacts/review/v298-efficiency/fast_check/20261228-130216/`

| 项 | 结果 |
|---|---|
| conformance（`tests/cc_conformance/run.py`） | GREEN，440 用例，PASS 440 / FAIL 0 |
| bootstrap --host（CC2 == CC3 逐字节） | GREEN |
| Tier-0 Northstar（rc=91） | GREEN |
| 内核 + extapp 编译 clean + 无新增警告 | GREEN（既有警告签名 0 新增） |

汇总：`GREEN=4 RED=0`，`RESULT = GREEN（四项全过）`。

### 3.2 预算影响（BSS / 栈 / 堆）

- **BSS**：无新增静态数组；`pool[]` / `br_inst_id[]` / `br_title[]` 等既有静态表未动。
- **堆（每实例）**：书签 `16 × 160 = 2560 B`；环表 `24 × 160 = 3840 B`；合计 6400 B。`BR_MAX = 2` 实例峰值 ≈ 12.5 KiB，在 256 MiB 映像堆 / 帧预算内。
- **栈**：`br_bm_add` 局部 `norm[BR_URL_MAX]`（160 B），与既有 `br_submit` 的 `norm[BR_URL_MAX]` 同规格，未抬单帧栈预算；调用链为探针直调，不加深既有帧深度。
- **实例结构**：`br_inst_t` 增加 3 指针 + 3 整型（≈24 B），可忽略。

## 4. 表单 `<input>` / Tab 聚焦 —— 现状评估与缺口

### 4.1 现状（逐条证据）

1. **解析器无表单标签**：`tk_name` 表（`browser.c` tk 枚举与映射）只覆盖 h1/h2/h3/p/ul/ol/li/br/table/tr/td/th/a/b/strong/em/img/script/style/head/body/title/meta/link；`form`/`input`/`button` 全部落到 `TK_OTHER` 忽略。
2. **属性收集只取 a[href] / img[src] / style**（`br_parse_tag` 属性扫描段）；`input` 的 `name`/`type`/`placeholder`/`value` 均未捕获。
3. **页面块树无可编辑控件**：现有可编辑态只有地址栏 `addr` 缓冲 + 光标；正文块是纯文本 / 链接 / 图片 / 静态按钮，没有第二份字段缓冲与聚焦态。
4. **键盘路由**：`br_key` 仅在 `addr_focused` 为真时接受编辑；地址栏失焦时除 Esc 外直接返回 0，按键落全局钩子。
5. **通用 Tab 遍历现成**：`input.c` 已有 `gui_tab_focus_root` / `gui_tab_step`，在活动窗口可聚焦块间 Tab / Shift+Tab 循环；未来页面字段块只要 `focusable=1` 即可纳入，**不需要另写全局遍历**。

### 4.2 阻塞前提（要做最小表单聚焦需要先具备）

1. **解析层**：新增 `TK_INPUT/TK_FORM/TK_BUTTON` 枚举；属性段扩充 name/type/placeholder/value 捕获；`<input>` 自闭合与 `<form>` 包裹语义定口径。
2. **控件模型**：实例上挂有界字段表（字段缓冲条数 / 串长上限，沿用本线书签表的堆分配口径）；字段块需要 usr 反指回实例与字段序号；聚焦态在「地址栏 ↔ 页面字段」之间切换。
3. **输入路由**：`br_key` 增加目标字段分派；退格 / 左右 / Home/End / 键入按目标字段缓冲操作；Tab 在地址栏与字段间循环（复用 `gui_tab_step`）。
4. **渲染**：字段 caret 绘制（可复用地址栏 `br_addr_render` 的竖线口径）；空 placeholder 文字绘制。
5. **提交**：GET 查询串拼装（`application/x-www-form-urlencoded` 编码）；v0 单请求阻塞、无 POST 通路，POST 表单需另立前置。
6. **既有隐患（前置清理项）**：`KB_TAB` 与 `KB_F1` 同为 `0x110`（`keyboard.h`），scancode 层 0x0F / 0x3B 可区分，但下游只比对 code 值无法区分；接表单聚焦前建议先把 TAB 分到独立码值，避免 F1/Tab 串扰。

**结论**：改动面跨解析器、控件模型、输入路由、渲染四条线，且依赖 §4.2-6 的码值隐患清理；本线按「改动面不可控不硬补」口径登记为后置缺口。

## 5. GUI 夹具稳定性巡检

| # | 脆弱点 | 位置 | 性质 | 处置 |
|---|---|---|---|---|
| 1 | drag 场景常量双份漂移：host 不变量 `drag_invariant.py` 仍为旧快照（ax=0, ay=0, damage_area=768）；现行 QEMU 探针 `gui_drag_probe.py` 为 v2.91.1 后真值（ax=110, ay=100, damage_area=48216） | `tests/drag_invariant.py` EXACT；`tests/gui_drag_probe.py` DRAG_EXACT | 两份快照不同步，对 fresh 日志跑 host 不变量会误判 | 已在 `drag_invariant.py` 头部补注释：标明旧快照、现行真值以 `gui_drag_probe.py` 为准、复用前需同步；期望值未改（精确面积是布局派生，宿主无 QEMU 无法复核真值）。`precheck_geom.sh` 只跑 `--selftest` 历史红/绿行，当前不误报。 |
| 2 | drag 精确面积断言 `48216` 硬编码，布局/pad/字号微调会漂移；内核 gate 本身只断言 `area ≤ 120000` | `tests/gui_drag_probe.py` | 像素精确假设 | 后置：建议 host 不变量与 QEMU 探针都降级为结构性判据（`damage_rects=1`、`area ≤ cap`、`b_same=1`、`measured ≤ subtree+1`），面积精确值只作报告指标。 |
| 3 | pixel 默认三条断言坐标（65,65 / 150,70 / 200,120 / 400,585）绑定 M0 桌面初始窗口布局 | `tests/gui_pixel_assert.py` | 坐标假设 | 夹具注释已说明；窗口默认几何变动会失效，登记为已知假设，不在本线改。 |
| 4 | kinds 探针 `WANT_N=7` 硬编码 `INST_KIND_MAX - 1` | `tests/gui_kinds_probe.py` | 数量 / 顺序依赖 | 新增 `INST_KIND_*` 时需同步该常量；登记后置。 |
| 5 | pixel 回归外部 `PROBES_DIR` 默认 `/home/user/work/...` 路径假设 | `tests/gui_pixel_regress.py` | 环境路径假设 | 已有 `HERE` 优先、fallback 脚本兜底；登记说明。 |

状态残留核对：drag 探针每轮 boot 新 guest、运行前删 serial 文件；未见跨轮状态残留。`drag_invariant.py --selftest` 改注释后复跑 rc=0（RED 历史行仍判红、GREEN 历史行仍判绿）。

## 6. TTF 接入可行性决策记录

### 6.1 现状盘点

- 已存在：`kernel_v25/src/ttf.c`（472 行）+ `kernel_v25/include/ttf.h`（77 行），最小 TrueType sfnt/glyf 解析：
  - sfnt 目录 / head / hhea / maxp / hmtx / loca / glyf / cmap 必需表；
  - cmap format 4（BMP）Unicode → gid；
  - 简单轮廓（含 REPEAT 标志）+ 复合字形（F2Dot14 定点变换，深度上限 8）；
  - advance width / unitsPerEm 度量；全部读取对 `f->size` 做边界检查，畸形输入返回 `TTF_ERR_*` 不越界。
- 宿主单测：`tests/ttf_host_test.c` + `tests/ttf_expect.h`（fontTools 基准逐点比对），参考字体 `kernel_v25/fonts/{DejaVu-subset,LiberationSans-subset}.ttf`，许可全文在 `legal/DEJAVU-LICENSE.txt`、`legal/LIBERATION-LICENSE.txt`。
- **未接入内核构建**：`ttf.c` 不在 `build.sh` 源码清单与 `KERNEL_OBJS`；内核运行期不读取 `.ttf`。
- 内核现行字体路径全位图：
  - `render_font.c`：ASCII 8×16（`font_ascii.inc`）+ GB2312 16×16（`font_hz.inc`，Unifont 派生）；
  - `font8.c`：8px 档由 8×16 竖向 OR 压缩派生；CJK 16×16 由 `textlayout.c` 2×2 覆盖率降采样；
  - 消费者 `textlayout.c` 直接按位掩码读 8/16 字节字形。
- 仓内既有 backlog：J19「字体配置化 + TTF 按需读表」P2，口径为学上游「字体 = 配置项 + 独立 app 切换 + 按表按需读」，不抄栅格细节。

### 6.2 缺口（从解析到上屏还缺什么）

1. **轮廓 → 位图光栅化**：二次贝塞尔扁平化、扫描线跨距填充、覆盖掩码（抗锯齿）；现树内无任何扫描转换代码。
2. **字体字节来源**：现有路径无文件 mmap；需走 FS 打开 → 读入堆缓冲（`fs_open_file` 等），缓冲生命周期与字体缓存管理尚未定义。
3. **消费者接口对齐**：现行接口吐 8/16 字节位图；轮廓后端要先产出位图再接入同一消费层。
4. **格式覆盖边界**：cmap 仅 format 4 / BMP；不支持 format 12、非 BMP；CFF/OTF（Type2 轮廓）不支持；字形 hinting 未实现。
5. **构建与集成**：`ttf.c` 需先入 `build.sh` 清单；字形缓存（LRU 位图表）、畸形字体检验、内存预算未设计。
6. **freestanding 约束复核**：定点 F2Dot14 已用；光栅化须保持整数、无浮点/SSE/x87、无递归（复合字形深度已上限 8）、栈缓冲受控在 8 KiB 内核栈内。`ttf.c` 现有 `raw[512]` 栈缓冲，光栅化再加大栈缓冲需另算预算。

### 6.3 两条路径建议

**路径 A（推荐先做）：构建期位图字形表**
- 做法：宿主侧用 fontTools 把需要的字符集光栅化成 8×16 / 16×16 位图 `.inc`，口径沿用现有 ASCII / Unifont 表；内核不引入任何轮廓光栅化代码。
- 收益：消费层零改动；freestanding 风险最低；与 `textlayout.c` 位掩码接口天然对齐；不增加运行期堆 / 栈压力。
- 代价：字形集合构建期固定；字号 / 字重变化靠既有位图派生路径。

**路径 B（P2 后置）：内核内真轮廓光栅化**
- 前置：J19 字体配置化落地；`ttf.c` 先入构建并补宿主回归；整数扫描转换（曲线平坦化 + 扫描线填充，先不做亚像素 / hinting）；位图字形 LRU 缓存；畸形字体检验补全。
- 风险：扫描转换像素正确性、字形缓存预算、抗锯齿与hinting 缺口带来的字形变形（上游同期仍在反复修字形变形，见 J19 备注）；建议独立立项，不在浏览器增量线内夹带。

**建议接口抽象**：在 `render_font` 层把字形查询收成一个位图表抽象（输入 codepoint + 字号档，输出位图行与 advance），路径 A 先给位图表实现；路径 B 只替换该抽象后端，不动 `textlayout.c` 消费侧。

**本线决策**：不新增 TTF 解析 / 光栅化代码；`ttf.c` 维持宿主单测状态；上述接口抽象与路径 A 登记到 backlog，随 J19 一并立项。

## 7. Blocked / 后置清单

| 项 | 状态 | 依据 / 前置 |
|---|---|---|
| 书签 / 历史磁盘持久化 | 后置（需求明确不做） | 本线口径：纯内存有界表 |
| 书签可见 UI（工具栏 ★ 按钮、书签列表视图、快捷键） | 后置 | 本线只交付数据模型 + 探针接口；UI  affordance 待浏览器 v2 窗口重构时一并挂 |
| `<input>` 表单字段聚焦 / 编辑 / 提交 | 后置 BLOCKED | §4.2 六项前置；含 KB_TAB/KB_F1 码值重叠隐患清理 |
| TTF 真轮廓光栅化 | 后置 P2 | §6 路径 B，依赖 J19 字体配置化 |
| QEMU 全量门禁 / install-boot | 未跑 | 批次纪律：集成批次由另一子代理统一门禁 + 独立审查 |
| drag 常量降级为结构性判据、kinds 常量同步、pixel 坐标解耦 | 后置 | §5 #2/#3/#4 |

## 8. 红线核对

- 未引 GPL；未引第三方源码；未抬无关 MAX / 栈尺寸；无 rustc；无浮点 / SSE / x87。
- CE ABI append-only：未改 `include/ce_abi.h`、未增删 syscall 槽位、未动既有 ABI 语义；新增接口均为 `gui_br_*` 内部探针口径（与既有同族），不经 CE 槽位。
- 无失控静态大数组：新表全部堆分配，随实例释放；无栈上越界缓冲（串长统一走 `BR_URL_MAX` + `xcopy` 截断）。
- 生成物处理：`tests/cc_conformance/results.md`、`tier0.ce` 等 fast_check 产物已 `git checkout` 还原；`build/` 产物 gitignored，不入库。
