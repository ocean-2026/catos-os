# RCA — 缺陷 2：记事本鼠标移出窗口后整片文字变乱码（移回不恢复）

- 任务类型：**只读代码分析**。未改任何仓库源码，未跑 QEMU / 门禁 / 构建。
- 分析窗口：2026-12-05 20:08 → 20:12（CST, UTC+8）。
- 仓库：`/home/user/work/catos-os`。基线任务给定 HEAD=`de0a617`；工作树 `git log` 顶部为 `561e5d7`（其上一个 docs 台账提交），父提交即 `de0a617`。本报告结论基于当前工作树源码；未与 `de0a617` 逐文件 diff。
- 关联档案：`artifacts/nightshift/V283-BUGS-20261203.md` T-07 行；`docs/developer/90-待办/全局待办总表.md` T-2026-12-03-07。历史两条复现路径（模拟标脏链 300 帧、真 PS/2 鼠标移出）均未复现，本报告不再重复这两条路径，只做读码定位。

---

## 0. 现象与代码事实（直接采用任务已核实项，不重复确认）

- 现象：记事本输入内容后，鼠标移出窗口边界，正文整片变乱码（历史描述"整屏变成 & 类字模"）；移回窗口**不恢复**。
- hover 切换：`kernel_v25/src/gui/input.c:505-531`。无按键移动时 `old_hov→new_hov`，对两者祖先链（到 root 直接子层为止）逐个 `gui_mark_dirty`。
- 帧合成：`kernel_v25/src/gui/compose.c:424-531` `gui_frame()`。第一遍按 snap 子树包围盒生成 damage；第二遍每条 damage 矩形先 `gui_fill_rect(全局 style->bg)` 预填（`compose.c:509`），再遍历相交节点 `paint_node_body_clipped(b)`；帧末清 dirty_paint/snap（`compose.c:521-524`）。
- 绘制：`kernel_v25/src/gui/paint.c`。`paint_node_body()`（`paint.c:1108-1239`）BLK_TEXT 走 `txt_draw_block()`；带 `render` 回调的块在 body 之后调 `b->render(b->id)`（`paint.c:1230`）。`gui_draw_text_utf8()` 在 `paint.c:271-313`。
- 记事本自绘：`kernel_v25/src/gui/notepad.c:264-333` `np_render()`；堆上行缓冲 `np_linebuf` 4096B（`notepad.c:95-96`，open 期 `kvmalloc` `notepad.c:506`，close 期 `kvmfree` `notepad.c:449`）；文本真长 `np_len`，`np_buf` 末尾维持 NUL（`notepad.c:572,580,479`）。
- 文本布局：`kernel_v25/src/gui/textlayout.c`。共享静态 `scratch_at[MAX_ATOM]/scratch_rec[MAX_LINE]`（`textlayout.c:140-143`）；8 槽度量缓存按**文本指针**键控，只缓存行数/宽/高（`textlayout.c:231-264`）；`draw_line()` 把 `&` 当加速键前缀不绘制（`textlayout.c:399`）。

### 0.1 读码后先排除的两类失效（避免错判）

- **度量缓存失配 ≠ 字形乱码**：缓存条目只存 `lines/natw/h`（`textlayout.c:235,247,263`），命中旧条目只影响行高/行宽/几何，不回写字节、不换字形源。它能造成错位、重叠、裁切，不能把字符画成别的字模。
- **字形源不是可复用临时缓冲**：
  - `render_font_glyph()` 返回 `.rodata` 静态 `font_ascii` 或静态 `question` 表（`render_font.c:23-32`）；`render_font_hz()` 返回 `static const hz_font[]` 元素内 `bits`（`render_font.c:36-47`，表定义 `font_hz.inc:21`）。
  - `f8_ascii()` 返回静态 `f8_table`（`font8.c:17,31-35`）；唯一的临时位图 `b8[16]` 是 `draw_line()` 栈内局部，作用域内同步取完即弃（`textlayout.c:404-405,421`），不跨调用留存。
  - 因此"字形缓冲被下一次调用覆盖"在当前代码里没有落点。

---

## 1. 候选根因（按可能性排序）

### C1（最可能）：整窗重绘时，正文读取的源字节已经是错的——`np_buf` 被踩，或某叶子 `b->text` 悬垂/指向复用堆区

**机制**：记事本正文 `np_render()` 不经过 `b->text`，直接从 `np_buf` 取字节切片进 `np_linebuf`（`notepad.c:286-304`）。字形身份只由 `np_buf` 字节决定（`paint.c:276-312` 同步解码、同步取 rodata 字形）。若在输入阶段（敲字/打开文件/滚轮）`np_buf` 或其堆邻接区被越界踩写，hover-out 触发的整窗重绘是第一次把错字节全量画到屏上；此后每帧都从同一已坏模型重读，所以**移回窗口也不恢复**——这与现象"不恢复"最吻合。叶子 `b->text` 悬垂是同族机制（指针指向已释放/被复用的堆缓冲，重绘按错字节解码）。

**证据**：
- `np_buf` 堆 4096B（`include/fs.h:13` `FS_DATA_MAX 4096`；`notepad.c:504`），与 `np_linebuf` 4096B（`notepad.c:506`）、`fs_entry_t.data[4096]`（`include/fs.h:29`）、registry 记录（`registry.c:51`）等同处一个堆分配器；任何邻接越界都可能互踩。
- 写入口：`np_insert()` 上界守卫 `np_len >= FS_DATA_MAX - 1`（`notepad.c:561`）；`np_backspace()`（`notepad.c:576-581`）；`np_load()` 按 `np_file->size < FS_DATA_MAX` 拷贝并补 NUL（`notepad.c:475-479`）。守卫口径看起来完整，但 UTF-8 多字节、`fs_entry_t` 大小、堆块头部对齐是否留有余量，静态读码无法排除堆邻接踩写。
- 块文本只存指针、不拷贝：`apply_spec` `b->text = s->text`（`desc.c:114`）；`b_text()`/`b_button()` 把调用方指针直接落块（`desc.c:180-188,205-210`）。
- 两阶段销毁：`b_remove()` 摘树标 `leaving`，句柄留一帧，`gui_presence_sweep()` 计数到 2 才 `btable_free`（`desc.c:237-250`；`compose.c:686-697`；`btable.c:58-65`）。`btable_free` 只清 `id/parent/child/next/free_next`，**块结构其余字段不清**；槽位再分配时才 `memset`（`btable.c:37,51`）。
- 记事本自身叶子指针目前指向静态区：状态行 `st->text = np_status`（`notepad.c:257`）；标题 `c->text = np_title`（`notepad.c:496`）；`b_text(np_root, &st, np_status)`（`notepad.c:539`）；registry 登记 `np_title` 指针（`notepad.c:544`；`registry.c:76`）。**记事本本体没有把 `b->text` 指到堆缓冲**，所以正文 body 走 C1 时，落点更可能是 `np_buf` 被踩，而不是 body 自身 `b->text` 悬垂。
- 跨组件同类指针模式（系统性风险，供排查悬垂时对照）：`filemgr.c:306,426,576` `tb->text = f->labels[k]`；`term.c:747` `c->text = t->title_buf`；`images.c:262` `st->text = im_status`；`browser.c:414,431` `st->text = b->status`；`settings.c:180,186` `sb->text = st_shape_txt[i]/st_opt_txt[i]`。

**能否解释整片乱码**：
- 能解释"整片错字节 → 错字形 + 移回不恢复"：每帧重读同一坏模型。
- 静态读码**未能在 hover-out 路径上找到任何写 `np_buf`/释放堆缓冲的动作**——hover 分支只做 `gui_mark_dirty`（`input.c:522-529`）。所以踩写更可能发生在更早的输入/打开阶段，hover-out 只是暴露时机。这一点必须实机取证（见 §3）。

### C2：damage 预填用全局桌面底色 + 裁剪链求交，导致"先被刷掉、只画回一部分"（候选 c）

**机制**：damage 矩形在画节点之前先按 `gui_active_style()->bg`（桌面底色）整条填实（`compose.c:509`）；节点重画时 `paint_node_body_clipped()` 把 `clip_chain` 与 damage 帧口 `g_clip` 求交（`paint.c:1322-1335`），`OVF_CLIP`（默认 `block.h:46`）祖先链逐层裁（`paint.c:1252-1258,1296-1308`；`layout.c:367-386`）。若某节点的生效裁剪口算窄了，或 body 自身铺底被预填覆盖后只画回部分笔画，屏上会出现"被桌面色刷掉一块、文字缺笔/留白"。

**证据**：
- 预填颜色与块自身底色脱钩：`compose.c:509` 用全局 `tok->bg`；body 自己铺 `tok->panel`（`notepad.c:268-269`），标题条/状态行由节点各自铺底（`paint.c:1134,1210`）。
- body 是 `OVF_CLIP` 默认，裁剪沿 `np_root → bar → body` 祖先链求交；damage 矩形若只是 body 局部，预填进 body 范围的桌面色不会被 body 外的祖先补回。

**能否解释整片乱码**：**部分能，且只解释一类**。能解释缺笔画、漂白、局部残影、错位叠压；**不能解释"字形身份变成别的字符（& 类字模点阵）"**——裁剪只决定画不画、画在哪，不换解码字节和字形源。若现场截图是"字符还认得、只是缺/偏/叠"，归 C2；若是"每个格子都变成另一种陌生点阵"，排除 C2 指向 C1。

### C3：文本度量缓存按指针键控，堆缓冲复用后命中旧几何（候选附注，非字形根因）

**机制**：`cache_get()` 只比指针相等和参数，不比对内容（`textlayout.c:239-252`）。块文本缓冲被释放后同地址复用给新内容，旧缓存条目命中，返回旧行数/宽/高 → 行高、行宽、折行点错位。

**证据**：`textlayout.c:231-264`；测量入口 `txt_wrapped_h()`（`textlayout.c:291-311`）；布局消费 `layout.c:36,68`。

**能否解释整片乱码**：**不能解释错字形**。只能解释行/列错位、文字重叠、被裁断。历史上若把"错位重叠"误记成"乱码"，本条才相关；需在实机截图里按 §5 断言分型。

### C4：`np_linebuf` 单一静态指针被同帧复用/被释放后仍引用（候选 a）

**机制核查**：
- `np_render()` 逐视觉行切片写 `np_linebuf`，写完一行立即 `gui_draw_text_utf8(..., np_linebuf, ...)`（`notepad.c:296-304`）；`gui_draw_text_utf8()` 在同一调用内同步解码、同步取像素（`paint.c:276-312`），不留跨帧/跨回调的悬挂引用。
- 同一帧若有多条 damage 矩形与 body 相交，`np_render()` 会被重复调用（`compose.c:510-515`），每次进入重写缓冲并同步画完，未见异步快照。
- 全仓 grep 未见任何路径把 `np_linebuf` 地址存进 `block->text` 或其他长期指针。
- close 路径先 `b_remove(np_root)` 再 `kvmfree(np_linebuf)`（`notepad.c:444-449`）；`b_remove` 摘树后 `collect()` 只沿树遍历（`compose.c:183-189`），离树块不再进 `paint_list`，回收前两帧也不会被绘制回调。

**能否解释整片乱码**：**当前代码下基本不能**。残余风险只在"未来/现场存在把行缓冲指针外存"的路径；本次读码未发现。列为低优先级待观察项。

### C5：渲染期重入 layout/paint（候选 e）

**机制核查**：grep 所有 `render` 回调（`notepad.c:533`、`term.c:423,442`、`filemgr.c:474`、`browser.c:978`、`inputbox.c:46,57`、`settings.c:491,511,531,549,563`、`canvas.c:286`、`chrome.c:1208`），回调体内只出现 `gui_fill_rect/gui_draw_text_*` 等绘制调用与个别 `gui_mark_dirty`；**没有回调内直接 `layout_run()` 或 `gui_frame()`**。`layout_run()` 只出现在 open/close/点击处理器（`notepad.c:428,541`；`term.c:499`；`filemgr.c:158,229,503`）。

**能否解释整片乱码**：**不能**。重入路径在当前代码不存在；`render` 内打脏位是允许的既有约定（`paint.c:1229` 注释）。

---

## 2. 最可能根因与决定性判别实验

### 2.1 判定

**首选 C1：整窗重绘时正文源字节已损坏（`np_buf` 被邻接堆踩写），或叶子文本指针悬垂到复用堆区。** hover-out 只是触发首次全量重绘的时机，不是损坏动作本身；"移回不恢复"是因为坏数据留在模型/指针里，后续每帧照旧重读。

次选 C2（若现场影像实为缺笔/漂白/错位而非错字形）。C3/C4/C5 静态读码已基本排除为字形乱码根因。

> 注意：这是读码排序结论，**不是已证实根因**。C1 依赖"堆邻接踩写"或"悬垂指针"，二者在当前静态代码里都还没有直接落点；必须用 §2.2 的实机探针区分。

### 2.2 不改代码的判别实验（串口打点 / 探针）

现有可复用探针：`chrome.c:4889-4901` 的 `BUG:npg`（开 `/npg.txt` 后取 `np_digest()`，注入 hover，跑 300 帧再比对 digest）；damage 转储开关 `s_probe_dmg_dump`（`compose.c:543`）；帧日志 `gui_frame_log(1)`（`compose.c:242-243`）。

按下面顺序在实机采集（只读，不改源码）：

1. **基线模型指纹**：开窗输入后、鼠标未移出前，导出：
   - `np_len`、`np_buf` 前 32 字节 hex、`np_buf` 全块 digest（复用 `np_digest()` 口径）；
   - `np_root` 子树每个叶子：`id / kind / text 指针 / 指针指向前 8 字节`（对照 `chrome.c:2489-2492` 既有 `b->text` 打点口径）。
2. **触发**：真 PS/2 鼠标在 body 内停一下 → 移出窗口边界，等 2 秒；记录串口 `HOVER:switch` 行（`input.c:513-530`）与 damage 矩形转储。
3. **事件后复采**：鼠标仍在窗外时，再采一遍第 1 项全部指纹 + 屏上 body 区域像素 digest。
4. **移回再采**：鼠标移回窗内，第三遍采指纹与像素 digest。

**判别矩阵**：

| 观察到的结果 | 判定 |
|---|---|
| 事件后 `np_buf` digest / 前 32 字节与基线不一致 | **C1-堆踩写**：模型已坏；下一步在 `np_buf` 前后堆块插 canary 定位越界写来源 |
| `np_buf` 完好，但某叶子 `text` 指针指向的前 8 字节变成别的内容 / 指针落在未分配槽 | **C1-指针悬垂**：记录该叶子所属组件与关闭/重开序列 |
| `np_buf` 与所有 text 指针内容都完好，但屏上 body 缺笔画/留白，damage 矩形未覆盖 body 全宽高 | **C2-预填/裁剪**：对照帧日志 damage 与 `clip_chain` 口 |
| 源数据完好，字形身份正确但行列偏移/叠印 | **C3-度量几何**：查缓存命中与行高行宽 |
| 像素 digest 三帧都一致、屏上无异常 | 现场条件未触发（内容/序列/块 id 复用序列与实验室不同），需要用户现场文件与操作序列 |

### 2.3 最小插桩补丁（仅在需要时另开分支，不进当前仓库）

- `np_render()` 入口（`notepad.c:264`）加只读打点：`NP:render len=<np_len> head=<hex 16B> bufnul=<np_buf[np_len]==0>`；每帧或每次 hover 切换后打一行。
- 探针在 hover-out 前后比对 `np_digest()` 与叶子 text 指针对照表（在 `chrome.c` 既有 `BUG:npg` 块内扩展，不动组件源码路径）。
- 堆校验：`kvmalloc` 前后在 `np_buf` 尾部放固定 canary 字，`np_render` 入口校验；不通过则串口 dump 邻居块指针。

---

## 3. 最小修复方案草案（按假设分列，待实机判别后再落）

1. **若证实 C1-堆踩写**：
   - 给 `np_buf` 分配带 canary 的堆块；复核 `np_insert/np_backspace/np_load/np_save` 所有下标与 NUL 维护点（`notepad.c:560-581,475-479,584-593`）。
   - `np_render()` 入口校验 `np_len` 范围与 `np_buf[np_len]==0`，非法时只画空体并串口告警，不按坏字节解 UTF-8。
2. **若证实 C1-文本指针悬垂**：
   - 在 `b_text()/b_button()`（`desc.c:180-210`）内部把 `txt` 拷贝进块内定长副本（或块持有堆副本），`block->text` 不再外悬；close 路径回收块时同步释放副本。
   - 过渡措施：各组件 close/重开路径上，把引用私有缓冲的叶子 `b->text` 置 0，避免离树帧内被任何探针/遍历解引用。
3. **若证实 C2-预填/裁剪**：
   - damage 预填不再一刀切用全局 `tok->bg`（`compose.c:509`）：按损伤矩形内最底节点的角色底色（桌面 bg / panel / bar）分层预填；或至少对 WORK 层窗口范围预填 panel 色。
   - 复核 `paint_node_body_clipped()` 的 `clip_chain` 与 damage 帧口求交（`paint.c:1322-1335`）在局部 damage 下是否把 body 笔画裁掉。
4. **`np_linebuf` 加固（C4 防御性，改动小）**：把行缓冲从"静态单一指针"改为 `np_render()` 函数内局部数组（注意 8KiB 栈红线，4096B 局部数组需评估；或保留堆但确保不向块结构外存地址）；渲染入口判空与长度校验。
5. **度量缓存（C3 防御性）**：缓存条目在缓冲释放/复用时失效，或键控追加内容哈希；避免地址复用后的旧几何命中。

---

## 4. QEMU 复现序列与截图断言方案

> 纪律：本次分析未跑 QEMU；以下为交付后实机执行脚本口径。注意上游占用线，不要抢跑。

### 4.1 复现序列

1. 启动进 GUI 桌面，打开记事本（桌面条目双击，或既有探针 `gui_notepad_open("/notes.txt")`）。
2. 输入多行混合内容：
   - ASCII 行：`ABC&" 123 def`（含 `&`、引号、空格，覆盖加速键前缀字符）；
   - 中文行：`中文测试 记事本`；
   - 重复到 ≥15 可见行，制造软换行与滚动边界。
3. **S0 基线截图**；串口导出模型指纹（§2.2 第 1 项），记 digest D0。
4. 真 PS/2 鼠标移入 body 停留 1 秒；再向右/向下移出窗口边界，窗外停留 2 秒。记录 `HOVER:switch old=#… new=0`。
5. **S1 出窗截图**；复采指纹与像素 digest D1。
6. 鼠标移回窗内停留 2 秒；**S2 回窗截图**；复采指纹与 digest D2。
7. 对照序列（排除输入法/按键干扰）：重复 1–6，但只输 ASCII、只输中文各跑一轮；另跑一轮"开窗后不敲字直接移出"。

### 4.2 截图断言（区分三类征象）

对 body 矩形逐 8px 单元（宽字 16px）与 S0 同位置比对：

| 分型 | 像素/串口判据 | 指向 |
|---|---|---|
| **A. 整片错字形（& 类字模）** | 每个单元点阵与 S0 同字符不符；陌生点阵跨行列重复出现；字符身份不可辨认；`np_buf` dump 与屏上解码不一致 | C1 |
| **B. 错位 / 重叠** | 单字身份可辨认，但行列偏移、两行叠印、行高/列宽异常；文字整体还在 body 范围内 | C3 或 C2 几何 |
| **C. 漂白 / 缺笔 / 留白** | 区域只剩 panel 或桌面底色，无笔画；damage 转储显示矩形未覆盖或缺角 | C2 |

补充断言：
- A 型必须同时核对串口 `np_buf` 字节：字节坏 → C1-堆；字节好而字形错 → 回到字形源路径复查（当前 §0.1 已排除 rodata 覆盖，需另找解码/索引异常）。
- S2 与 S1 像素 digest 若相同（移回后画面不变），说明 body 后续帧未被重绘或模型未恢复；对照帧日志确认 body 是否进 `paint_list`、damage 是否覆盖 body。
- 保留 S0/S1/S2 原图与串口日志命名 `shot_np_s0.png / s1.png / s2.png`、`bugs.serial.log`，按 `artifacts/v283/bugs/` 既有口径归档。

---

## 5. 推断 vs 必须实机确认

### 5.1 代码层面已核实（静态读码可定论）

- 字形源为 `.rodata` 静态表，不存在跨调用临时缓冲覆盖（`render_font.c:23-47`、`font8.c:17,31-45`、`font_hz.inc:21`）。
- 度量缓存只存几何量，不回写字形数据（`textlayout.c:231-264`）。
- `render` 回调内无 `layout_run()/gui_frame()` 重入点（§1-C5 grep 结果）。
- 记事本叶子 `b->text` 当前指向静态 `np_title/np_status`，body 不走 `b->text`（`notepad.c:257,496,539,544`）。
- hover-out 分支本身不写 `np_buf`、不释放堆缓冲，只标脏（`input.c:505-531`）。

### 5.2 仅为推断，必须实机确认

- `np_buf` 是否在输入/打开阶段被邻接堆越界踩写（C1-堆踩写）：需要 canary 与事件前后 digest 对比。
- 是否存在叶子 `b->text` 悬垂到已释放/复用堆区（C1-指针悬垂）：需要事件前后指针与指向内容对照；跨组件 `filemgr/term/images/browser/settings` 的堆标签指针模式只是风险清单，未在记事本现场证实。
- 现场影像到底是错字形（A）、错位重叠（B）还是漂白缺笔（C）：需要用户现场截图或 §4 复现截图分型；历史"& 类字模"描述不能替代像素判读。
- 触发是否依赖特定文件内容（长行/中文/`&`/引号）、特定块 id 复用序列、或关窗重开次序：需要多轮对照序列与串口日志。
- damage 预填/裁剪是否在局部 damage 下把 body 笔画裁掉（C2）：需要帧日志 damage 矩形与裁剪口读数。

### 5.3 遗留待办建议（交主代理登记，不在本报告内改代码）

- 补一条探针：hover-out 前后 `np_buf` digest + 叶子 text 指针快照（扩展既有 `BUG:npg`）。
- 向用户索取事发时 `/notes.txt` 内容与"输入→移出"的完整鼠标/按键序列。
- 若 C1 证实，堆邻接越界需单独开 bug 单（2 天内修复口径）；缓存失效、预填底色、行缓冲加固归非 bug 改进清单。
