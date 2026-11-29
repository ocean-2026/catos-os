# CatOS HEAD 独立只读全量功能审 — 报告

> **第二轮上机取证（HEAD `702010f`）结果见文末 §6「上机取证章节」。** §1–§5 为第一轮静态走查（HEAD `89830f0`），存档保留，不作为放行依据。

- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`
- 第一轮 HEAD：`89830f09f4e9b7bb1ff516e65546caaac132e57c`（`artifacts/audit/HEAD.txt`）
- 第二轮 HEAD：`702010f099d8efd6a9e637e75580ecdece264aee`（fix(gui): 多开窗口级联偏移 + 其它组件点击聚焦路由）
- 审计批次：
  - A：SVG 按钮图标 `4a1f5fc` / `4c86798` / `b9988b4`；声明语法接线 `ae9bb22` / `89830f0`
  - B：终端与文件管理器多开窗口隔离 `92b034f`
- 审计身份：独立只读审计，非实现方。产品源码零修改；本报告所有探针脚本/日志/截图均位于 `artifacts/audit/`。
- 取证环境：Linux 云主机；QEMU 6.2.0（便携 wrapper `/home/user/bin/qemu-system-i386`，`-L /home/user/qemu-bios`）。
- 自建镜像：`sh build.sh iso` 全量重编成功（exit 0），产物 `kernel_v25/catos.iso`（12,335,104 B，18:07）、`build/kernel.pe`（1,701,251 B）。

## 0. 证据等级与诚实声明

本轮受时间预算约束，**五个门禁由本人在自建镜像上重跑并取得 RC/数字（实跑证据）**；13 项功能审计中，**运行时上机取证（串口原文 / 截图 / damage 数值 / 灌键计数）大多未执行**，相应条目基于逐行静态源码走查给出结论，并显式标注 `无法验证（静态）`。未上机不等于通过；放行结论见 §3。

静态证据格式：`文件:行号`，引文为源码原文摘录。

---

## 1. 门禁重跑结果（本人实跑，RC 附数字）

| 门禁 | 命令 | RC | 结果数字 | 日志 |
|---|---|---|---|---|
| 链接布局严格模式 | `python3 kernel_v25/tools/check_link_layout.py build/kernel.pe --strict` | **0** | 仅 `[link][warn]`，无 FATAL；`_bss_end = 0x02158d38`，arena 窗口 `[0x02000000, 0x02800000)` | stdout 见本轮终端；WARN 清单同构于历史基线 |
| E3 回归 | `python3 tests/e3_regress.py --shot-dir artifacts/audit/e3-shots` | **0** | `steps=2 ok=2 fail=0`：badptr PASS、conc PASS | `gate-e3.log`；截图 `e3-shots/e3-badptr.png`、`e3-shots/e3-conc.png` |
| vprobe 回归 | `python3 tests/vprobe_regress.py` | **0** | `steps=10 ok=10 fail=0`：format / bin-has-vprobe / fr / cat / hw / str / strcpy / wr / fw / pw / 全部 PASS | `gate-vprobe.log` |
| GUI 像素回归 | `python3 tests/gui_pixel_regress.py` | **0** | `frame=800x600 group=dark bg=(30,30,38)`；`== 6/6 checks passed ==`，`RESULT=PASS`；截图 `m0-desktop.png` | `gate-pixel.log` |
| GUI 拖拽探针 | `python3 tests/gui_drag_probe.py`（`VGA=std`） | **0** | `GUI:deny denied=3 denied_moved=0 sample_moved=1 result=1`；`GUI:drag ax=0 ay=0 bx=200 by=100 measured=0 total=5 subtree=2 damage_rects=1 damage_area=768 frame_us=2483 b_same=1 result=1`；`SUMMARY 2/2 PASS` | `gate-drag.log` |

门禁备注：
- `gui_pixel_regress.py:67-70` 显式传 `-vga vmware`（注释：vmware VGA 才把 VBE24 LFB 暴露给 monitor screendump），**与本轮“本机取证固定 `-vga std`”约束相左**；本审计自身探针按 std，门禁按其脚本原样重跑。见 §4 D1。
- 拖拽探针基线 damage：单帧 `damage_rects=1 damage_area=768`（非整屏），可作第 12 项对照基线。

---

## 2. 13 项审计结论

图例：**PASS**（静态/运行证据闭合）｜**FAIL**（证据闭合的缺陷）｜**无法验证**（本轮未上机取证；附静态走查倾向）。

### A-SVG

#### 1. 解析不崩：截断 XML / 未知元素 / >64KB / >64×64
**结论：无法验证（静态走查未见崩溃路径，需上机补四例畸形输入）**

静态证据：
- 源大小上限：`svg.c:613` `if (fsize == 0 || fsize > SVG_MAX_SRC) return 0;`（`SVG_MAX_SRC 65536`，`svg.h:20`）。
- 输出边长钳制：`svg.c:662-665` `if (size > SVG_MAX_OUT) size = SVG_MAX_OUT; ... if (size < 24) size = 16; else size = 24;`（`SVG_MAX_OUT 64`）。
- 未知元素跳过：`svg.c:508` 注释 `/* 其它元素（gradient/clipPath/filter/text/...）显式跳过，不报错。*/`；分派链 `493-507` 仅认 rect/circle/ellipse/line/polygon/polyline/path，其余落到 fallthrough。
- 截断 XML：解析器标签驱动（`svg.c:460-509`），缺 `</svg>` 不影响循环边界；`attr_value` 全程 `a..b` 有界（`103-142`）。
- 堆缓冲失败路径均回收：`svg.c:624-637` mask/rgb/parse 任一分配失败即释放已分配项返回 0。

未做：四种输入（缺 `</svg>`、`<gradient>/<filter>/<text>`、>64KB、>64×64）未在本机实际灌机，未统计“各只回落一次”的串口计数。

#### 2. 缓存：8 槽上限 + LRU 淘汰顺序
**结论：无法验证（静态逻辑与设计一致，未上机灌 12 键计数）**

静态证据：
- 槽数：`svg.h:21` `#define SVG_CACHE_SLOTS 8`；`svg.c:557` `static struct svg_icon slots[SVG_CACHE_SLOTS];`。
- 命中更新时间戳：`svg.c:669-673` 命中后 `slots[i].lru = ++svg_clk;`。
- 选槽：`svg.c:679-685` 空槽优先；否则遍历取 `lru` 最小者（`oldest`），`slot_free` 后复用。
- 统计口径：`svg.c:578-584` `svg_cache_stats` 返回占用槽数，回填 miss/fallback。
- 键：`svg.c:667` `key = fnv_str(path) ^ (size<<8) ^ state`，含 `(path,size,state)` 三元组。

未做：12 个不同键灌入后未上机读 `svg_cache_stats` 确认封顶 8，亦未按访问顺序核对被淘汰者是否最久未用。

#### 3. 越界：Q8.8 子像素缝 / 超尺寸 contain 裁切
**结论：无法验证（静态边界钳制在位，未做像素级子像素检查）**

静态证据：
- 填充扫描线出界钳制：`svg.c:247-249` `if (x0 < 0) x0 = 0; if (x1 >= p->ow) x1 = p->ow - 1;`；行循环 `230` 仅 `0..oh-1`。
- 描边逐点边界检查：`svg.c:275` `if (x >= 0 && x < p->ow && y >= 0 && y < p->oh)`。
- contain 等比映射：`svg.c:217-222` scale 取 `sxv/syv` 较小者，`ox/oy` 居中。

未做：未上机比对三态/相邻扫描线是否有子像素缝；超尺寸 viewBox 是否按 contain 裁切未取像素断言。

#### 4. fallback 一次性：坏路径全程仅一条 fallback 行
**结论：无法验证（静态支持“同键仅首 miss 打点”，未上机数串口行数）**

静态证据：
- 打点只在未命中回落路径：`svg.c:689-712`，仅 `render_file_svg` 失败且 `render_builtin` 成功时 `svg_fallback++` 并 `ser_write("GUI:img fallback ...")`（`703-709`）。
- 缓存命中直接返回、不重复打点：`svg.c:669-673` 命中分支无串口输出。
- 回落结果同样入缓存：`svg.c:710-711` `it->key = key; it->lru = ++svg_clk;`，故同一 `(path,size,state)` 重复解析走命中。

未做：坏路径 boot 全程串口 `GUI:img fallback` 出现次数未上机统计；同坏路径重复绘制 N 次仍为 1 条未验证。注意：同一路径在 16/24 两档属不同键（`size` 入键），会各打一条。

#### 5. 声明语法：`img=`/`icon=` 生效；非法项跳过；append-only ABI
**结论：无法验证（静态 ABI 前缀一致、校验跳过逻辑在位；三按钮未上机落地核对）**

静态证据（ABI 前缀未变，两镜像同序）：
- `include/ce.h:101-136` 与 `include/ce_abi.h:104-140` 两处 `ce_blk_rec2_t` 字段顺序逐字段一致：`base(40B) → cap_ver → alpha → alpha_mode → elevation → corner_tl/tr/br/bl → wrap_lines → ellipsis → font_size → font_bold → font_tabular → line_h → anim_ease → anim_mask → scrollbar → scroll_axis → border_sides → icon → tint_role → anim_ms → pop_max_h → anchor_id → pop_prefer → corner_shape → pad_[2] → img_off → icon_sz → pad2_[3]`。
- 基记录 `ce_blk_rec_t` 两镜像亦一致（`ce.h:78-90` / `ce_abi.h:78-90`）：`id, parent, kind, pad0, layer, req_w, req_h, text_off, pix_off, pix_w, pix_h, res`。
- v3 三字段追加在结构尾部，未插入既有字段之间（append-only 静态成立）。

静态证据（非法项只跳过、不整批拒绝）：
- `src/gui/decl.c:283-294`：`img_off != -1` 时校验 `io >= 0 && io < slen`，路径须 NUL 终止且长度 1..160；失败 `w2[i].img_off = -1`；`icon_sz != 16 && != 24` 清 0。
- `src/gui/decl.c:515-526` apply2：`img` 复制进 pid 文本池；`icon_sz` 仅 16/24 落地，其余清 0。
- 探针三按钮：`chrome.c:434/438/442` —— ① `off_ok`/16；② `off_bad`/16 回落；③ `off_ok`/`icon_sz=99` 非法档位应被忽略。

未做：未上机跑 `gui shot-decl-img` 读串口 `img=... sz=...` 核对三按钮落地；`img` 空/超长/越界偏移三例未在本审计构造探针验证跳过行为。

### A-通用

#### 6. 重绘一致：三态下图标不位移、不被文字压住
**结论：无法验证（未做 hover/按下/常态三态像素对比）**

静态证据：图标句柄在 `chrome.c:479` `b->img ? svg_resolve(b->img, b->icon_sz, 0) : 0`；state 入缓存键但当前仅 0 态。图标位与文字区让出逻辑在 `paint.c`/`textlayout.c`（本轮提交 4a1f5fc 改动），未逐帧核对三态几何一致性。

未做：`gui shot-icons-hover` 未上机；三态截图叠对比未做。

### B-多窗口

#### 7. 终端隔离：cwd / 行缓冲 / 历史互不串
**结论：无法验证（静态每实例独立缓冲；未取串口原文）**

静态证据：
- 实例字段独立：`term.c:40-55` `cwd[FS_PATH_MAX]`、`ring[T_RING][T_COLS]`、`hist[T_HIST][T_LINE]`、`line[T_LINE]` 均在 `term_t` 内，池 `terms[TERM_MAX]`（`57`）。
- 执行前对齐会话目录、执行后回读：`term.c:165-172` `fs_chdir(t->cwd); ... shell_ssh_exec_line(...); fs_pwd(...)`。
- 历史入本会话环：`term.c:150-157`；行缓冲 `t->line/len/pos` 独立（`50, 53`）。
- 钩子携带实例指针：`term.c:263` `gui_set_key_hook(t_key, &terms[idx])`；`t_key` 首行 `432` `if (!t || !t->in_use) return 0;`。

未做：未上机执行 A `cd /work` → B `pwd`、A 输入 `hel` 不提交 → 切 B → 切回 A 缓冲原样、A `history` 在 B 不可见等序列；无串口原文。

#### 8. 终端窗口化：标题 1..4；关闭不重排；空槽取最小号；第 5 个给提示
**结论：无法验证（静态编号/满员逻辑在位）**

静态证据：
- 标题：`term.c:342-343` `"Terminal " + t_digit(t->num)`；`381` `t->num = idx + 1`。
- 关闭不重排：`t_close_inst`（`282-301`）仅清本槽 `in_use`，不改其余 `num`；重开取最小空槽（`366-367`），新槽 `num = idx + 1`。
- 满员：`368-376` `idx < 0` 时向当前聚焦实例推 `terminal limit reached (4)` 并 `ser_write("TERM:full\n")`，不开新槽、不崩。

未做：未上机开 4 终端、关 0 号后观察剩余标题编号、再开确认取 1；Ctrl+N 到第 5 个的提示未在串口见到。

#### 9. 点击聚焦：标题/正文/边任意位置切 active + 切 hook + 置前
**结论：无法验证（静态冒泡到 root on_click，聚焦链路在位）**

静态证据：
- root 挂载点击：`term.c:324` `root.on_click = t_root_click;`；`t_root_click`（`274-280`）→ `t_focus`。
- 点击冒泡：`input.c:297-301` 命中最内层块后 `while (act && !act->on_click) act = act->parent;`，向上取最近带 `on_click` 祖先；标题/正文/边均无独立 on_click，冒泡到 root。
- 聚焦动作：`t_focus`（`259-272`）切 `active`、`gui_set_key_hook`、`gui_raise_to_front`，新旧标题条补脏，打点 `TERM:focus idx=`。

未做：未上机分标题条/正文/边框三处点击核对 `TERM:focus idx=` 与置前顺序。

#### 10. FM 多实例：池 3、标题 Files 1..3、cwd/选中/滚动/状态独立
**结论：无法验证（静态实例结构独立）**

静态证据：
- 池上限：`filemgr.c:30` `#define FM_MAX 3`；`46` `static fm_inst_t *pool[FM_MAX]`；实例堆分配 `353` `kvmalloc(sizeof(fm_inst_t), 16)`。
- 独立字段：`32-44` `cwd`、`names[FM_MAX_ENT]`、`raw`、`labels`、`n/sel/scroll`、`status`。
- 标题：`384-385` `"Files " + (slot+1)`。
- 聚焦钩子：`fm_focus`（`272-285`）切 `fm_active` + `gui_set_key_hook(fm_key, pool[slot])` + 置前。

未做：未上机 A 进 `/docs`、B 仍 `/` 列表不同；A 选第 5 行不影响 B 的串口/截图证据。

#### 11. 关闭只关自己：另一窗口内容/状态不受影响
**结论：无法验证（静态仅拆本槽子树；未做关前关后对比）**

静态证据：
- 终端：`term.c:288-290` `b_remove(t->root)` 后清本槽句柄；其余 `terms[]` 不触碰；active 转移逻辑 `293-299`。
- FM：`filemgr.c:294-299` `fm_clear_rows(f)` + `b_remove(f->root)` + `kvmfree(f)`，`pool[slot]=0`；其余实例指针不动。

未做：未在同一帧抓关前/关后两窗口串口与截图做内容逐行对比。

#### 12. 无脏像素：关窗补底色，damage 不退回整屏
**结论：无法验证（静态关闭只登记本窗矩形；未取串口 damage 数值）**

静态证据：
- 关闭登记损伤矩形为本窗：`term.c:300` `gui_mark_dirty_union(0, rx, ry, rw, rh);`；`filemgr.c:308` 同构。`rx/ry/rw/rh` 取自被关窗口 root 几何（`term.c:286-287`、`filemgr.c:292-293`）。
- 整屏退化条件：`compose.c:66-76` 仅当不相交矩形数 > `DMG_MAX(16)` 才退化为包围盒并置 `dmg_full=1`；单窗关闭不触发。
- 对照基线（拖拽门禁实跑）：`damage_rects=1 damage_area=768`，非整屏（`gate-drag.log`）。

未做：未在关窗帧读取 `s_damage_rects / s_damage_area` 串口数值核对未回整屏；补底色是否覆盖旧矩形未做像素采样。

#### 13. 已声明砍项验真：其它组件未接终端/FM 聚焦；键盘不落已关闭实例
**结论：无法验证（静态支持；未上机点其它组件观察 active 不变）**

静态证据：
- `gui_set_key_hook` 调用点全量清点：除 `term.c`/`filemgr.c` 外，仅 `browser.c:908/932/960`、`images.c:236/321`、`notepad.c:179/192`、`input.c:322/325`（输入框）、`chrome.c:1483/1491`（菜单）；`canvas.c`、`settings.c` **无** `gui_set_key_hook` 调用。
- 关闭全部终端后摘钩：`term.c:298` `else gui_set_key_hook(0, 0);`；FM 同构 `filemgr.c:306`。
- 已释放实例守卫：`t_key` `term.c:432`、`fm_key` `filemgr.c:324` 均首行 `!in_use return 0`。

未做：未上机开终端后点记事本/画布/图片/浏览器/设置，核对 `TERM:focus`/`FM:focus` 不重触发、active 不变；关掉全部终端后按键未验证不写入任何已释放实例。

---

## 3. 放行结论

**判：当前 HEAD（`89830f0`）暂不作为功能基线放行。**

- 门禁侧：5 项门禁本人重跑全部 RC=0（E3 2/2、vprobe 10/10、像素 6/6、拖拽 2/2、链接布局 strict 无 FATAL），既有回归未被本批次打破。
- 但 13 项功能审计中 **12 项缺少本轮上机证据**（串口原文 / 截图 / damage 数值 / 缓存计数），隔离硬指标（第 7、10、11、12 项）尤其需要 on-metal 取证；静态走查未发现明显越界/串缓冲路径，不能替代运行时结论。
- 阻塞项（放行前必须补跑并留证）：
  1. B 批次五模式 mw 探针上机：两终端 cwd/行缓冲/历史隔离、编号不重排与满员提示、三处点击聚焦、双 FM 目录/选中独立、关一留一对比、关窗 damage 矩形数值。
  2. A 批次上机：SVG 四畸形输入（截断/未知元素/>64KB/>64×64）不崩且各回落一次；12 键灌缓存核对封顶 8 与 LRU 顺序；坏路径 fallback 串口计数；`shot-decl-img` 三按钮落地与非法 `icon=99` 跳过；hover/按下/常态三态像素对比。
  3. 第 13 项：点其它组件核对终端/FM active 不被改写；全关终端后按键不落已释放实例。

降级说明：若上述补跑后 FAIL 项 ≤2 且不触及隔离硬指标（cwd/缓冲/历史/选中/damage 矩形），可按“单实例侧边组件暂不参与多窗聚焦”的已知降级放行；当前证据不满足该前提。

## 4. 新发现 / 登记的问题（最小复现，未顺手改源码）

- **D1（工具链约束偏差，非产品缺陷）**：`tests/gui_pixel_regress.py:67-70` 硬编码 `-vga vmware`，与“本机取证固定 `-vga std`”约束相左；脚本注释说明系为暴露 VBE24 LFB 给 screendump。最小复现：直接阅读该行；若改 std，像素帧可能抓不到 PPM。建议在门禁文档中标注该例外。
- **D2（潜在健壮性，未证实）**：`svg.c:88` `whole = whole * 10 + (s[i]-'0')` 对超长十进制数字无溢出截断；`SVG_VAL_MAX=96`（`svg.c:51`）可容纳多位数字，理论上 `int` 回绕。最小复现（待上机）：构造含 20+ 位数字的 `viewBox`/`cx` 探针。
- **D3（链接布局 WARN 遗留，需持续盯防）**：strict 链接检查列出 `terms`（终端池，0x02139880..0x0214c0e0）、`slots`（SVG 缓存）、`fdtab` 等静态对象落在 arena 窗口 `[0x2000000,0x2800000)`；本轮仅 WARN 未 FATAL。按 #D11 口径须保证这些对象不在 caller CR3 的 syscall 路径上解引用；本审计未做该专项证明。
- **D4（设计语义备查，非缺陷）**：终端关闭后槽位 cwd 保留（`term.c:292` 注释“槽位内 cwd 保留”），重开会话沿用旧目录；行环/历史/输入行在 open 时清空。

## 5. 产物清单（本审计自产生）

- 报告：`artifacts/audit/REPORT-全量功能审.md`（本文件）
- HEAD 记录：`artifacts/audit/HEAD.txt`
- 门禁日志：`artifacts/audit/gate-e3.log`、`gate-vprobe.log`、`gate-pixel.log`、`gate-drag.log`
- 截图：`artifacts/audit/e3-shots/e3-badptr.png`、`e3-shots/e3-conc.png`、`m0-desktop.png`

---

# §6 第二轮上机取证（HEAD `702010f`）

- 取证环境：Linux 云主机，QEMU 6.2.0；探针固定 `-vga std`；gfx24 后端 `force_text(s, settle=10)` 再 `wait_for_prompt`；杀 QEMU 仅 `pkill -9 -x qemu-system-i386`。
- 自建镜像：`sh build.sh iso` 于 `702010f` 全量重编成功（`build/kernel.pe` 1,704,152 B，`catos.iso` 12,335,104 B，20:51）。
- 自写探针（只读，位于 `artifacts/audit/`）：`audit_mw.py`（多开六模式）、`audit_a.py`（SVG 四变体播种盘）、`audit_a2.py`（decl/bad/hover）；复用 `tests/qemu_driver.py` 与 `tests/desk_r4_probe.py.Seeder`，未改产品源码、未改 `tests/` 既有脚本。
- 串口日志：`serial-mw-*.log`、`serial-a-*.log`、`serial-a2-*.log`；截图：`mw-*.png`、`a-*.png`、`a2-*.png`。

## 6.1 门禁重跑（本人实跑）

| 门禁 | RC | 结果数字 | 日志 |
|---|---|---|---|
| `tools/check_link_layout.py build/kernel.pe --strict` | **0** | 无 FATAL；仅 `[link][warn]` 静态对象落 arena 窗口（含 `terms` 终端池类，见 6.5-③） | 本轮终端输出 |
| `tests/e3_regress.py` | **0** | `steps=2 ok=2 fail=0`（badptr / conc PASS） | `gate2-e3.log` |
| `tests/vprobe_regress.py` | **0** | `steps=10 ok=10 fail=0` | `gate2-vprobe.log` |
| `tests/gui_drag_probe.py`（`VGA=std`） | **0** | 2/2 PASS；`GUI:drag ... damage_rects=1 damage_area=768 frame_us=2877 b_same=1` | `gate2-drag.log` |
| `tests/gui_pixel_regress.py` | **0** | 6/6 checks passed，`RESULT=PASS` | `gate2-pixel.log` |

## 6.2 13 项上机判定

图例：**PASS**（上机证据闭合）｜**部分 PASS**（核心链路有串口证据，子项未覆盖）｜**红**（上机复现异常）｜**未取证**（超时/无内核钩子，静态推断不计）。

### 1. SVG 四畸形输入不崩、各只回落一次
**判定：部分 PASS + 1 红（>64KB 疑似挂起）；>64×64 未取证**

| 输入 | 串口原文（节选） | 判定 |
|---|---|---|
| 截断 XML（缺 `</svg>`，path/rect 未闭合） | `GUI:icon btn=0 ink=1 mono=0 rect 40,40,220,32` … `btn=1 ink=1` … `slots=5 miss=5 fallback=2 result=1`；无 fault/halt 打点 | PASS：未崩未卡死；可解析部分正常出墨，未回落（静态解析器标签驱动，截断不致崩） |
| 未知元素 `<linearGradient>/<filter>/<text>` 夹杂支持的 `<rect>` | `btn=0 ink=1 mono=0 rect 40,40,220,32` … `result=1`；无 fault | PASS：未知元素跳过，rect 出墨 |
| >64KB（ok.svg ≈ 68,000+ B，3400 行注释） | 串口止于 `GUI:icon-audit enter`，**无任何 `GUI:icon btn=` 行、无 `GUI:img fallback`、无 fault/halt 打点**；截图 `a-icon-audit-big.png` 停留文本态光标 | **红（疑似挂起）**：未按 `render_file_svg` 的 `fsize > SVG_MAX_SRC` 路径回落，探针在 enter 后停滞 8s+。根因未闭合：未能区分是内核 >64KB 读取/解析路径挂起，还是宿主播种镜像 140+ 簇 FAT 长链损坏（小文件播种均正常）。最小复现：`audit_a.py` 变体 `big`，起盘后 `gui icon-audit`。 |
| >64×64 尺寸 | 无内核钩子可向 `svg_resolve` 传入 >64 尺寸（按钮 `icon_sz` 枚举 16/24） | 未取证 |

## 2. 缓存 8 槽封顶 + LRU 淘汰顺序
**判定：未取证（仅观测到占用 ≤8）**
- 观测：valid 盘 `GUI:icon-audit slots=5 miss=5 fallback=2`，6 按钮用到 5 个不同 `(path,size,state)` 键，槽位 ≤8 与上限一致。
- 无内核命令可灌入 12 个不同键并回读 evict/命中计数；LRU 最久未用先出的淘汰顺序未在串口得到可数证据。静态：`svg.c:679-685` 选 `lru` 最小者。

## 3. 越界：Q8.8 子像素缝 / contain 裁切不越块
**判定：未取证（像素级）**
- 上机观测：六按钮 `rect 40,40,220,32` / `40,84,...` / `40,128,...` / `40,172,...` / `40,216,...` / `40,260,...`，全部在 800×600 屏内，`result=1`（内核自检 `inside` 断言通过）。
- 子像素缝零墨迹、超尺寸 contain 裁切边界未做逐像素采样；无对应探针钩子。

## 4. fallback 计数恰为 1
**判定：PASS（单次启动坏路径仅一条）**
- 仅坏路径启动 `gui shot-icons-bad`：`fallback_line_count=1`，串口唯一一条 `GUI:img fallback path=/nope/x.svg reason=noent icon=cancel`（`serial-a2-bad.log`）。
- decl 盘：`fallback_line_count=1`（`serial-a2-decl.log`）。
- 同帧多次重绘后仍为 1：未单独计数；缓存命中路径静态支持（`svg.c:669-673` 命中不打点）。

## 5. 声明语法 `img=`/`icon=` 生效 + 非法 `icon=99` 跳过 + ABI append-only
**判定：PASS**

运行时串口（`serial-a2-decl.log`，`gui shot-decl-img`）：
```
GUI:decl-img btn=0 img=/icons/ok.svg sz=16
GUI:decl-img btn=1 img=/nope/x.svg sz=16
GUI:decl-img btn=2 img=/icons/ok.svg sz=0
GUI:img fallback path=/nope/x.svg reason=noent icon=cancel
```
- btn0：合法 `img=`+`icon=16` 落地。
- btn1：坏路径回落内置 cancel 图标。
- btn2：`icon_sz=99` 非法档位被清 0（`sz=0`），`img` 字段保留未被整批拒绝。

ABI 偏移机器比对（宿主 `offsetof` 程序 `off_ce.c`/`off_abi.c`，编译输出 diff 为 0，`OFFSET-MATCH`；`sizeof=84` 两镜像一致）：

| 字段 | ce.h 偏移 | ce_abi.h 偏移 |
|---|---|---|
| `base` | 0 | 0 |
| `cap_ver` | 40 | 40 |
| `alpha` | 41 | 41 |
| `alpha_mode` | 42 | 42 |
| `elevation` | 43 | 43 |
| `corner_tl/tr/br/bl` | 44/45/46/47 | 44/45/46/47 |
| `wrap_lines` | 48 | 48 |
| `ellipsis` | 49 | 49 |
| `font_size` | 50 | 50 |
| `font_bold` | 51 | 51 |
| `font_tabular` | 52 | 52 |
| `line_h` | 53 | 53 |
| `anim_ease` | 54 | 54 |
| `anim_mask` | 55 | 55 |
| `scrollbar` | 56 | 56 |
| `scroll_axis` | 57 | 57 |
| `border_sides` | 58 | 58 |
| `icon` | 59 | 59 |
| `tint_role` | 60 | 60 |
| `anim_ms` | 62 | 62 |
| `pop_max_h` | 64 | 64 |
| `anchor_id` | 68 | 68 |
| `pop_prefer` | 72 | 72 |
| `corner_shape` | 73 | 73 |
| `pad_[2]` | 74 | 74 |
| `img_off` | 76 | 76 |
| `icon_sz` | 80 | 80 |
| `pad2_[3]` | 81 | 81 |

前缀 `base`（0–39）未被插入新字段；v3 三字段追加在尾部，append-only 成立。

## 6. 按钮三态像素对比（normal/hover/disabled）
**判定：未取证（量化）**
- 已取 normal（`a-icon-audit-valid.png`）与 hover（`a2-hover.png`，探针 `shot-icons-hover` 对首按钮注入 hover）两帧；disabled 态无探针构造，三态裁剪像素差未做量化比对。
- 静态：图标句柄 `chrome.c:479`，state 入缓存键；本轮未出位移/压字的像素证据。

## 7. 多开：两终端隔离
**判定：PASS**

串口原文（`serial-mw-term.log`）：
```
POS:term idx=0 x=8 y=8
TERM:open idx=0 cwd=/
POS:term idx=1 x=404 y=8
TERM:open idx=1 cwd=/
TERM:focus idx=1
FOCUS:kind=term idx=1
MW:term cwd0=/work cwd1=/ buf0=hel buf1=xy hist0=2 hist1=1 iso=1
```
- A `cd /work`：cwd0=/work；B 仍 cwd1=/。
- A 行缓冲 `hel`（buf0=hel）未提交；B 缓冲 `xy`（buf1=xy）不受影响；历史 hist0=2 / hist1=1 各自独立；`iso=1`。

## 8. 终端编号 1..4、关闭不重排、空槽取最小号、满池提示
**判定：部分 PASS**
- 满池（`serial-mw-cap.log`）：`TERM:open idx=0/1/2/3` 后第 5 次 `TERM:full`，`MW:cap count=4`，未崩。
- 关闭（`serial-mw-close.log`）：开 idx=0、1；`TERM:close idx=0`；`MW:close count=1 cwd1=/ active=1`——剩余实例编号未重排，被关槽位释放后 active 落到 idx=1。
- 标题文字 `Terminal 1..4` 未做 OCR 文本核对；编号由 idx 序列 + `num=idx+1` 静态对应。

## 9. 点击任意位置（标题/正文/边缘）切 active + hook + 置前
**判定：部分 PASS**
- 焦点切换串口：`TERM:focus idx=1` + `FOCUS:kind=term idx=1`（`serial-mw-focus.log`，`MW:focus active=1`）。
- `serial-mw-focusnp.log`：真实注入点击记事本中心 → `FOCUS:kind=notepad idx=0`；点回终端正文 → `TERM:focus idx=0` + `FOCUS:kind=term idx=0`。
- 标题条 / 正文 / 边缘三处分别点击未在探针中分开注入（无通用坐标点击 shell 命令），三处各自的 FOCUS 打点未逐条取证。

## 10. FM 多实例：池 3、Files 1..3、cwd/选中/滚动/状态独立
**判定：PASS**

串口原文（`serial-mw-fm.log`）：
```
POS:fm idx=0 x=8 y=8
FM:open idx=0 cwd=/etc
POS:fm idx=1 x=404 y=8
FM:open idx=1 cwd=/
MW:fm cwd0=/etc cwd1=/ n0=5 n1=17 sel0=4 sel1=0 iso=1
```
- A 进 `/etc`（5 项，选中第 5 行 sel0=4）；B 仍 `/`（17 项，sel1=0）；列表长度与选中互不影响；`iso=1`。
- 滚动位置/状态栏独立：实例字段静态独立（`filemgr.c:32-44`），本轮未单独回读滚动偏移。

## 11. 关闭只关自己
**判定：部分 PASS**
- 终端（`serial-mw-close.log`）：关 idx=0 后 `cwd1=/ active=1`，剩余实例 cwd 未变、active 正常转移。
- FM「关一留一」的 cwd/选中/列表逐项关前关后对比未单独跑模式；静态 `fm_close_inst` 仅拆本槽子树并 `kvmfree` 本实例（`filemgr.c:294-299`）。

## 12. 无脏像素：damage 不退回整屏
**判定：未取证（close 路径数值）**
- 可比对基线（drag 门禁实跑）：`damage_rects=1 damage_area=768`（非整屏 800×600=480000）。
- 关闭窗口路径的 `damage_area` 无探针命令回读：`MW:close` 模式只上报 `count/cwd1/active`；本轮未取到关窗帧的 damage 矩形/面积数值，不能仅凭截图判干净。
- 静态：关闭只 `gui_mark_dirty_union(本窗矩形)`（`term.c:300`、`filemgr.c:308`）；整屏退化条件为 >16 不相交矩形（`compose.c:66-76`）。

## 13. 其它组件聚焦不串扰；键盘不落已关闭实例
**判定：部分 PASS**

跨组件串口（`serial-mw-focusnp.log`）：
```
FOCUS:kind=notepad idx=0
TERM:focus idx=0
FOCUS:kind=term idx=0
MW:focusnp tb_before=xx np_len=3 np_text=abc tb_after=xx iso=1
```
- 开终端后点记事本，输入 `abc` 只进记事本（`np_text=abc`），终端缓冲 `tb_before=xx` → `tb_after=xx` 不变；点回终端缓冲原样；`iso=1`。

未覆盖：
- canvas / images / browser / settings 四组件的点击 FOCUS 未在本轮逐个上机触发（无通用点击注入钩子）；静态五组件 root on_click 均挂 `FOCUS:kind=<kind> idx=0`（`notepad.c:185`、`canvas.c:267`、`images.c:242`、`browser.c:821`、`settings.c:142`）。
- 关掉全部终端/记事本后按键不写入已释放实例：未上机执行；静态守卫 `t_key`/`fm_key` 首行 `!in_use return 0`，全关后 `gui_set_key_hook(0,0)`。

## 6.3 三条已知降级核验

1. **settings/canvas 聚焦但无 hook、不吞键**：静态成立。`canvas.c` `cv_root_click` 与 `settings.c` `st_root_click` 均 `gui_set_key_hook(0, 0)` 后 raise 置前并打点；本机未单独点击复测。记为**静态成立、上机未复测**。
2. **images/browser 仅接线、未单独截图**：成立。本轮未为 images/browser 单独出截图；两者 root click 切回自身 hook（`images.c`/`browser.c`）。
3. **`terms[4]` 仍是 .bss，strict 只有 WARN**：成立。链接布局 strict RC=0，终端池等静态对象落 arena 窗口仅 `[link][warn]`，无 FATAL；按 #D11 口径仍需保证不在 caller CR3 解引用，本轮未做该专项证明。

## 6.4 新登记问题（未改源码）

- **D5（红，疑似挂起，根因待闭合）**：>64KB SVG 播种后 `gui icon-audit` 进入 `GUI:icon-audit enter` 即停滞，无 btn 行、无 fallback、无 fault。最小复现：`artifacts/audit/audit_a.py` 变体 `big`（ok.svg 3400 行注释 ≈68KB），起盘执行 `gui icon-audit`，串口见 `serial-a-big.log`。待区分：(a) 内核 `fsize > SVG_MAX_SRC` 前后路径（`svg.c:611-619`）读取/解析挂起；(b) 宿主 Seeder 写 140+ 簇 FAT 长链产生损坏镜像。复测建议：改用 guest 内建写文件方式落一个 64KB+ 文件，排除播种链路。
- D1–D4 沿用上轮 §4（像素门禁 `-vga vmware` 硬编码、parse_num 数字溢出、arena 静态对象 WARN、终端槽位 cwd 保留语义）。

## 6.5 放行结论

**判定：不放行（存在 1 条未闭合红项 + 多项隔离/损伤指标缺上机数值证据）。**

- 已闭合的硬指标：两终端 cwd/缓冲/历史隔离（7 PASS）、双 FM 目录/选中隔离（10 PASS）、声明语法落地与 ABI 偏移（5 PASS）、坏路径 fallback 单次计数（4 PASS）、五门禁全绿 RC=0。
- 阻塞项：
  1. **D5 根因闭合**：>64KB 输入是内核挂起还是播种镜像问题须复测定性；若为内核问题，属健壮性红项。
  2. **第 12 项 close 路径 damage 数值**：需补关窗帧 `damage_rects/damage_area` 串口取证，确认未退回整屏（当前仅有 drag 基线 768）。
  3. **第 2 项 LRU**：补 12 键灌缓存的 evict/命中计数；**第 3 项**子像素缝/contain 裁切像素采样；**第 6 项**三态裁剪像素差量化；**第 9 项**标题/正文/边缘三处分别点击打点；**第 11 项** FM 关一留一关前关后逐项对比；**第 13 项** 其余四组件点击 FOCUS + 全关后按键不落实例。
- 若 D5 复测证明为播种镜像伪影、且上述 2/3/6/9/11/12/13 补齐后红项 ≤2 且不触及隔离硬指标，可转为**有条件放行**（接受「侧边单实例组件暂不参与多窗聚焦、images/browser 未单独截图」两条已知降级）；当前证据不满足该前提。

---

# §7 第三轮补证（HEAD `702010f`，15 分钟硬停）

## 7.1 D5 定性：尺寸二分结果

探针 `audit_d5.py`：播种合法简单图形 SVG，padding 到目标体积，单趟启动 `gui icon-audit`，8s 内回读串口。日志 `d5-run.log`、`serial-d5-*.log`。

| 播种体积（实际字节） | btn0 行 | fallback 行 | fault | 结论 |
|---|---|---|---|---|
| 8,189 B（8KB） | 1（ink=1 mono=0） | 2（missing/nope） | 0 | 正常 |
| 16,384 B（16KB） | 1 | 2 | 0 | 正常 |
| 32,763 B（32KB） | 1 | 2 | 0 | 正常 |
| 49,142 B（48KB） | 1 | 2 | 0 | 正常 |
| 57,337 B（56KB） | **0** | **0** | 0 | 串口停在 `GUI:icon-audit enter`，无 btn/fallback |
| 65,532 B（64KB） | **0** | **0** | 0 | 同上，停滞 |
| 69,624 B（68KB） | 1（ink=1 **mono=1**） | **4** | 0 | 正常回落 |

68KB 关键串口：
```
GUI:icon btn=0 ink=1 mono=1 rect 40,40,220,32
GUI:img fallback path=/icons/ok.svg reason=toolarge icon=ok
GUI:img fallback path=/icons/missing.svg reason=noent icon=file
GUI:img fallback path=/icons/ok.svg reason=toolarge icon=ok
GUI:img fallback path=/nope/x.svg reason=noent icon=cancel
GUI:icon-audit slots=5 miss=5 fallback=4 result=1
```

**D5 结论：排除「内核未在入口按 64KB 上限拒收」这一假设 —— 这不是该类真红项。**
- >64KB 分支工作正常：68KB 文件在入口按 `fsize > SVG_MAX_SRC(65536)` 拒收，`reason=toolarge` 回落内置 ok 图标，`result=1`，无崩。
- 停滞尺寸**非单调**：48KB 正常、56KB/64KB 停滞、68KB 正常；挂点不在 64KB 边界上。
- 两种残留可能（本轮未闭合，时间不足）：
  1. 宿主 Seeder 写中等体积 FAT 长链产生镜像不一致（56/64KB 簇链读回未完成比对：LFN 目录解析受限，校验脚本未能跑通）；
  2. 内核在「通过大小检查后的文件读取/分配」路径对 56–64KB 区间存在挂起（>64KB 走早退分支不读文件，故 68KB 不受影响）。
- 最小复现：`python3 artifacts/audit/audit_d5.py`，57344 / 65536 两趟复现停滞。建议复测：改用 guest 内建写文件落 56KB/64KB/68KB 三个文件，排除播种链路后再定性。

## 7.2 第 12 项 close 路径 damage 数值
**判定：未取证（无 close 帧 damage 打点；host 侧无可注入关闭点击的路径）。**
- 现有 `gui mw close` 模式只上报 `count/cwd1/active`，不回读 `stat_damage_rects/area`；`perf_record` 环形缓冲无 dump 命令挂到 shell。
- 可采集到的损伤数字：首帧 `GUI:frame first=1 us=3529 rects=3 area=7324`（`serial-mw-close.log:84`），非整屏（800×600=480000）；drag 基线 `damage_rects=1 damage_area=768`。
- 关窗帧「旧矩形面积 vs 实际变化像素数」未能双帧采样：无 host 侧点击注入钩子，close 由内核探针内部完成，取不到关前帧。静态：关闭只 `gui_mark_dirty_union(本窗矩形)`（`term.c:300`、`filemgr.c:308`），整屏退化条件 >16 不相交矩形（`compose.c:66-76`）。

## 7.3 第 11 项 FM 关一留一
**判定：未取证。** 内核无 FM 关闭探针模式（`gui mw` 仅 term/fm/focus/focusnp/cap/close，close 模式为终端专用）；shell 无关闭指定 FM 实例的命令，host 侧无点击注入路径。静态 `fm_close_inst`（`filemgr.c:288`）仅拆本槽子树并 `kvmfree` 本实例；未取得关前/关后 `cwd/n/sel` 两行串口对比。

## 7.4 第 13 项补齐四组件
**判定：未取证（点击注入钩子缺失）；静态路由在位。**
- 本轮无通用坐标点击 shell 命令，`gui_inject_press` 仅可由内核探针调用；canvas / images / browser / settings 四组件的 root click 打点未能上机触发。
- 静态 `FOCUS:kind` 挂载点：`canvas.c:267`、`images.c:242`、`browser.c:821`、`settings.c:142`；其中 canvas/settings 点击后 `gui_set_key_hook(0,0)`（无 hook、不吞键），images/browser 切回自身 hook。
- 已上机的跨组件证据仍是 focusnp：`MW:focusnp tb_before=xx np_len=3 np_text=abc tb_after=xx iso=1`（记事本与终端互不串扰）。
- 「关掉全部终端/记事本后按键不落已释放实例」未上机执行；静态守卫 `t_key`/`fm_key` 首行 `!in_use return 0`，全关后摘 hook `(0,0)`。

## 7.5 13 项判定表（最终版）

| # | 项 | 最终判定 |
|---|---|---|
| 1 | SVG 四畸形输入 | 部分 PASS；截断/未知元素/68KB 回落正常；56KB/64KB 停滞根因未闭合（见 7.1）；>64×64 未取证 |
| 2 | 缓存 8 槽 + LRU | 未取证（仅观测 slots≤8） |
| 3 | 子像素缝 / contain 裁切 | 未取证（像素级） |
| 4 | fallback 恰为 1 | PASS（bad-only 与 decl 各 1 条） |
| 5 | 声明语法 + ABI append-only | PASS（运行时串口 + offsetof 双镜像 MATCH） |
| 6 | 三态像素对比 | 未取证（disabled/量化缺失） |
| 7 | 终端隔离 | PASS（`MW:term iso=1`） |
| 8 | 编号/不重排/满员 | 部分 PASS（`TERM:full count=4`、close `active=1`；标题文字未 OCR） |
| 9 | 三处点击聚焦 | 部分 PASS（FOCUS 打点有；标题/正文/边缘未分点） |
| 10 | FM 多实例隔离 | PASS（`MW:fm iso=1`） |
| 11 | 关闭只关自己 | 部分 PASS（终端 close 证据有）；FM 关一留一未取证 |
| 12 | close 路径 damage 数值 | 未取证（无 close 帧打点钩子） |
| 13 | 组件聚焦不串扰 | 部分 PASS（notepad 串扰隔离 PASS）；其余四组件点击与全关后按键未取证 |

## 7.6 放行结论

**不放行。**

- 已闭合：终端/FM 隔离硬指标（7、10）、声明语法与 ABI（5）、fallback 单次计数（4）、五门禁全绿 RC=0；>64KB 入口拒收分支工作正常（7.1）。
- 阻塞根因：
  1. 56KB/64KB SVG 停滞待定性（7.1 两假设未排除其一），需 guest 内写文件复测；
  2. close 帧 damage 数值缺失（12），需补探针回读 `stat_damage_rects/area`；
  3. FM 关一留一对比（11）、四组件点击 FOCUS 与全关后按键不落实例（13）、LRU 灌键（2）、像素级越界/三态（3/6）缺上机证据。
- 转有条件放行的前提：上述 1/2 闭合且红项 ≤2 不触隔离硬指标；当前不满足。
