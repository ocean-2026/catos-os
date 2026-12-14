# CatOS #PF 回归复核报告-B（独立复核方 · 阶段一：静态推演）

- 复核角色：独立复核，不写产品代码、不提交、不 push、不占 QEMU。
- 工作树：`/home/user/work/wt-shell-1212b`，分支 `feat/shell-1212b`，tip `e1e77a56`。
- 现场只读证据：`artifacts/gate/20261213-153458/p3c/serial-window.log`（本次 #PF）；基线 `artifacts/gate/P1-20261213-1012/stack-window.log`（05:08 旧载荷）。
- 门禁口径：**13/15 绿 + 2 组 ERROR（stack-window、stack-menu rc=2）**；不得按 15/15 说事（05:08 那份 15/15 是旧载荷）。绿必须由 `tools/gate_logcheck.py` 内容校验背书。
- 阶段一完成时间：2026-12-13 15:50 (UTC+8)。阶段二待上层用 send_message 分配槽位后再做。
- **明日方向（§16 更新）**：优先 btable id 复用 / 桌面·菜单条目链方向——旧源码 `0c0831e3` 与新构建对照，盯 BTF/BTA 同 id `free→realloc→使用` 配对与菜单/桌面条目 id 交叉复用；term_t 缓冲方向静态未见越界通路，排在其后，先加边界断言不改产品逻辑。

## 1. 现场事实（逐条带出处）

本次 #PF（`serial-window.log`）：

| 行号 | 内容 |
|---|---|
| :80 | `int=0000000e err=00000000 eip=2612300c cr2=2612300c cr3=0132e000 cs=00000008 efl=00000202 eax=013022ac ecx=00000001 edx=00000000 ebx=0000001e ebp=00000023 esi=00000008 edi=00000001 esp=011daa14` |
| :82 | `[pte] VA=2612300c PDE=00000000 PTE=00000000`（完全未映射，非权限位问题） |
| :84 | `draw=00000006 kind=00000004 rnd=00000000 txtph=00000000` |
| :85 | SP 原始 24 字，含 `SP01086e77 SP01301ad0 SP01021f6a SP010066a2` 等候选返回地址 |
| :87 | `win=00000000 page fault` |

基线（`stack-window.log`）：`:16 WINDOW_INK result=GREEN`，旧载荷同一产品路径（菜单 Alt+T → Enter 开 Terminal，`tests/gui_stack_gate.py:774-795`）通过。

崩溃形态定性：**ring0（cs=8）取指到完全未映射地址，err=0（页不存在、读/写/执行位均未置位），eip==cr2**。即 CPU 跳转到了一个野代码指针，而不是对已映射数据的越界读写。

## 2. 地址形态：0x2612300c 能不能从现有路径推出来

### 2.1 合法内核地址区间对照（nm `kernel_v25/build/kernel.pe`）

- 链接基址 `0x1000000`（`kernel_v25/pe.ld:15`）。
- 栈上候选返回地址落点：
  - `0x1086e77` → `menu_paint_sel`（`chrome.c:2073` 起）内 `gui_mark_dirty` 调用返回点（反汇编 `1086e72 call gui_mark_dirty`）。
  - `0x1021f6a` → `kb_getkey_timed` 内。
  - `0x10066a2` → `sched_timer_tick` 内。
- 其余已知 VA 区间：KVHEAP `0x18000000` 起（`include/kvheap.h:20`）；用户堆 `0x2100000–0x2300000`（`include/paging.h:92,104`）。

**0x2612300c 不在内核文本、不在 KVHEAP、不在用户堆；PDE/PTE 全 0，是未映射野指。**

### 2.2 与毒化三常量的数值比对（4789a6bd `btable.c:62-66`）

毒化写入：`render=0xB10CDF00`、`kind=0xFF`、`usr=0xDEADBEEF`。

- `0x2612300c` 与三者无位与/位或/加固定偏移关系；四字节 `26 12 30 0c` 不对应任一毒化常量的字节排布。
- 上一轮同类野 EIP 为 `0x2612200c`（硬出处见 §9），高位 `0x2612` 近似常量、低段 `0x200c/0x300c` 漂移——形态像**被污染的代码指针或栈上返回地址**，不像毒化常量本身。
- 注意：`0x2612300c` 也不是 `usr=0xDEADBEEF` 的二次解引用（那样 cr2 会落在 0xDEADBEEF 附近，且是读/写 fault）。

## 3. 四条嫌疑路径逐条判据（可验证 / 可证伪）

### 路径 A：kind=0xFF 被当类表下标 / 索引

**代码事实（HEAD）**

- `block->kind` 的消费点全部是等值比较或 `switch`，带 `default: break`：
  - `paint.c:1310`（组件 body 分发，default 空转）
  - `layout.c:36,40,41,44,45,46,60,71,77,83,86,87,97,101,111`（measure/布局，逐条等值判断）
  - `input.c:228,392`（命中/聚焦判断）
  - `cap2p_interact.c:124`（回填 BLK_POPOVER）
- 全仓未发现以 `block->kind` 直接下标数组的写法（`git grep kind]` 仅命中 `browser.c:1788,1792` 的语言串数组、`svg.c:593` 的字形表；后者入口 `render_builtin` 已做 `kind > 3` 钳制，`svg.c:592`）。
- 注册表钩子表按 `inst_kind`（`inst_rec_t.kind`，`gui_int.h:286-305`）索引，与 `block.kind` 是两个字段，毒化 block 字段不会污染钩子表下标。

**若 A 成立应看到什么**

- BSOD 探针 `kind=` 应为 `0xFF`（毒化值），不是合法枚举。
- 即便 OOB 取到表项，首 fault 通常是对表项数据指针的读（err 位 1 = 1，cr2 为数据地址，eip≠cr2）；要再二次解引用才会取指。

**现场反证**

- `kind=00000004` = `BLK_TEXT`（`include/gui/block.h` 枚举：ROOT=0, COLUMN=1, ROW=2, STACK=3, TEXT=4）。**本次实例 A 排除。**

**阶段二待验（坐实/推翻）**

- 串口/BSOD 全量里是否出现 `kind=ff` 的块；free-list 槽是否还能从活树遍历/命中路径触达。
- 复查是否存在 `block.kind` 下标到任一静态表的遗漏通路。

### 路径 B：render 指针 0xB10CDF00 被间接调用

**代码事实**

- 块回调唯一调用点：`paint.c:1425` `if (b->render) b->render(b->id);`。
- 毒化写入点：`btable.c:62-66`（`render=0xB10CDF00`）。
- 探针打点：`paint.c:1423-1427` 先记录 `g_draw_id/kind/render`，回调返回后把 `g_draw_render` 清 0；**回调内部炸时探针保留回调值**。

**若 B 成立应看到什么**

- EIP==CR2==`0xB10CDF00`（取指，err=0）；BSOD `rnd=`=`0xB10CDF00`；栈链 SP 字中出现 `0xB10CDF00`。

**现场反证**

- EIP/CR2=`0x2612300c`，`rnd=00000000`。**本次实例 B 排除。**
- 补充：若该块 `render` 本就为 NULL，流程走不到回调；`rnd=0` 不能单独反推"炸在回调里"（见 §6.3）。

### 路径 C：paint/textlayout 打点写全局破坏产品状态

**代码事实**

- 新增全局：`g_draw_id/g_draw_kind/g_draw_render`（`paint.c:26`）、`g_txt_phase`（`textlayout.c:490`），均 `volatile uint32_t`。
- 写入点仅限：`paint.c:1423-1427`、`textlayout.c:465,475,488,494`；产品路径不读这四个变量，BSOD 转储才读（`bsod.c:591-596`）。
- 打点本身不写 block 树、不写函数指针表、不写 `usr`。

**若 C 成立应看到什么**

- 野写溢出到相邻 `.bss` 函数指针；`txtph` 卡在 1（进入）/2（折行完成）/4（逐行绘制）；打点全局值本身异常。

**现场反证 / 静态结论**

- `txtph=00000000`，`rnd=0`。静态上**不存在通路**把这四个全局写成代码指针；C 不能由本次 dump 证实，倾向不成立。

**阶段二待验**

- 关掉毒化与打点（仅注释 `btable.c:62-66` 与打点全局）后若仍复现，即可排除 C；若不复现，需进一步定位是哪处相邻 .bss 被踩。

### 路径 D：标题栏 align_main 收口改布局（25b978b2）

**代码事实**

- `settings.c:959-1041`：标题条重排为 `[标题左置][grow spacer][圆点组贴右]`，关闭回调 `st_close_click` 挂到第三圆（`settings.c:1039`）；旧的独立关闭矩形块移除。
- `titlebar.c:41-88`：TBAR:align 探针只读几何，不回写；`compose.c:799` 帧尾调用探针。
- `titlebar.c:309-322`：建组后若父 bar 已有其它子块，把父 `align_main` 改 `ALN_SPACE_BETWEEN` 并打脏布局位。

**若 D 成立应看到什么**

- 症状是几何越界（负 x/w、行错位、圆点/标题压叠）、绘图像素错或命中错；fault 多为对像素/堆缓冲的写（err 位 1=1，cr2 是数据地址），EIP 仍落在 `0x010xxxxx` 内核文本区间。
- **D 直接产不出 ring0 取指到未映射野地址**：布局改动不写函数指针，也不造返回地址。

**现场形态对照**

- exec fetch、err=0、EIP 野指 `0x2612300c`。**D 不是本次取指 fault 的直接来源**；最多作为几何侧问题单独观察。

## 4. 初步归因（阶段一结论：**不确定**，倾向真实内存安全缺陷）

1. 本次 dump 现有字段已把 **A（kind 索引）** 和 **B（毒化 render 回调）** 在本实例排除：探针 kind=4（非 0xFF）、rnd=0（非 0xB10CDF00），EIP 与两个毒化常量都对不上。
2. C（打点全局）静态无写代码指针通路；D（布局）产不出取指野指。
3. 最像的形态：**某间接调用/跳转经被污染的函数指针（或栈上被踩坏的返回地址）跳到 `0x2612300c`**。调用链线索：SP `0x1086e77` = `menu_paint_sel` 内 `gui_mark_dirty` 返回点；`gui_mark_dirty`（反汇编 `0x1083b20`）与 `mark_all_paint`（`0x10830e0`）只沿 `parent` 数据链递归打脏位，**自身无回调/间接调用**，野指针来源还需阶段二用完整 SP 帧 + nm 反推其余返回地址（`0x1021f6a kb_getkey_timed`、`0x10066a2 sched_timer_tick` 方向）。
4. `0x2612xxxx` 上轮已现（`0x2612200c`），说明该野指形态早于今天两提交，或与之无关。**4789a6bd 的毒化是诊断手段（让 UAF 落在可识别 EIP），不是根因。**

## 5. 对抗式审查：只"把毒化关掉"算不算真修

### 5.1 掩盖风险

`btable_free` 若移除毒化写入，free 块的 `render/kind/usr` **保留旧值**（stale 回调指针、旧 `usr` 上下文）。此后若仍被悬空引用：

- 会继续跑旧回调，症状可能变成另一个野地址、静默画错、或命中错；
- 门禁"绿"可能只是 fault 地址换了/不再崩，UAF 本体没修；
- 旧载荷能过、新载荷崩，时间相关性也可能来自 25b978b2 的布局/闭包改动，关毒化无法区分。

### 5.2 判定"真修"必须拿到的证据清单

1. **被悬空引用的块身份**：block id、所属子树/窗口、由谁释放（关窗 / 菜单重建 / 终端实例替换 / 任务栏投影），释放后谁仍持有它（`menu_row_ids`、任务栏投影表、registry 记录、焦点链、`focus_ud`）。
2. **触发路径**：哪一帧、哪条回调触发二次绘制/输入（`menu_paint_sel` / `on_menu_row` / `t_render` / 键盘钩子链）；串口时序对照 `TR:render`（`term.c:261`）、菜单 `POS:term`、`TBAR:align`。
3. **修复落在生命周期层**：摘除树 → 置空持有引用 → 分配/取用前经 `btable_get` 合法性校验；free-list 槽不从任何活树可达；修复后 free 块 `kind` 不得残留 `0xFF` 哨兵被误当类/索引。
4. **free-list 复查**：修复提交 diff 里不得保留可被当类表索引/回调入口的 `0xFF` kind 哨兵或 stale `render`。
5. **复跑口径**：stack-window / stack-menu 仍按 2 组 ERROR 基线，其余 13 组绿；结论由 `tools/gate_logcheck.py` 内容校验背书，**不数日志份数、不只看退出码**（本轮刚修过假绿）。
6. **串口字段证据**：`g_draw_kind` 不出现 `ff`；`rnd` 指向合法内核文本（`0x010xxxxx` 区间）；`txtph` 与实际绘制路径一致；SP 24 字可逐帧 nm 反推完整调用链。

### 5.3 判"掩盖"的红线（出现任一即不认可真修）

- 修复提交仅注释/移除 `btable.c:62-66` 毒化写，无任何生命周期/引用置空改动。
- free-list 块仍可经活树遍历、菜单行表、任务栏投影或钩子链触达。
- 门禁只凭退出码/份数判绿，无 logcheck 内容背书。
- 复跑后野 EIP 换成别的未映射地址（仍取指 fault），即只是换了症状。

## 6. 4789a6bd 对 bsod.c 的副作用审查

出处：`bsod.c:587-617`（HEAD）。

### 6.1 不覆盖故障现场

- 故障帧先保存：`bsod.c:540-556` 记录 `esp_k/esp/eflags/err` 等；新打点在保存之后。
- 新增代码只读：读 `g_draw_id/g_draw_kind/g_draw_render/g_txt_phase`（`bsod.c:591-596`），读栈字 `((uint32*)s.esp_k)[si]`（`bsod.c:601-605`），不写 esp、不写寄存器、不改帧结构。

### 6.2 残余风险：24 字栈读缺合法性守卫

- 帧遍历 `s.frames` 有区间判断（`bsod.c:566-573`，`0x1000000–0xFFFFF000` 才记为帧）；
- 但新增的 24 字原始栈读（`bsod.c:601-605`）**没有同样的越界/空指针守卫**。若 `esp_k` 贴内核栈尾，这段读可能二次 #PF，把原始故障现场遮蔽。阶段二需观察 BSOD 是否在转储阶段自二次炸。

### 6.3 探针语义陷阱

- `g_draw_render` 在回调返回后被清 0（`paint.c:1427`）：非回调路径炸时 `rnd=0` 属正常；**不能把 `rnd=0` 单独当作"块无回调/未走回调"的证据**。
- `g_txt_phase=0` 可能是尚未进入 `txt_draw_block_lr`，也可能是已正常退出；需结合 `draw=` 块 id 与栈链判断。

## 7. 反例清单（阶段二逐条坐实 / 推翻）

| # | 假设 | 若成立的观测 | 若不成立的观测 | 现状 |
|---|---|---|---|---|
| R1 | 野指针来自毒化 render `0xB10CDF00` | EIP/CR2=`0xB10CDF00`，`rnd=0xB10CDF00` | EIP≠0xB10CDF00，`rnd=0` | 本次 dump 已倾向不成立 |
| R2 | kind=0xFF 被类表索引 | `kind=ff`；OOB 读表项后二次取指 | `kind` 为合法枚举（本次=4） | 本次 dump 已倾向不成立 |
| R3 | 打点全局溢出踩坏相邻 .bss 函数指针 | `txtph` 卡 1/2/4；相邻 .bss 指针异常 | `txtph=0`，相邻 .bss 完好 | 待阶段二对照 .bss 布局 |
| R4 | 标题栏布局改动直接致崩 | 写/越界数据 fault，EIP 在 `0x010xxxxx` | 取指野指到未映射 | 形态不符，待复跑确认几何无副作用 |
| R5 | 真实 UAF/野代码指针（与毒化无关） | 野 EIP `0x2612xxxx`；SP 链可 nm 反推；释放块仍被持有 | 复跑不复现，且能指出本次野指来源 | 待定，阶段二主目标 |
| R6 | 关毒化即掩盖 | 移除毒化后症状移位/静默错画，free 块仍可达 | 生命周期修复后 free-list 不可达、复跑 13 绿 + 2 ERROR 且 logcheck 背书 | 待审修复提交 |

## 8. 阶段二申请（待上层通知后执行）

- 申请槽位：`pf-verify`，≤12 分钟。
- 命令（固定）：`sh tools/qemu_window.sh run pf-verify 12 -- python3 tests/gui_stack_gate.py window --allow-skip`。
- menu 组另申请槽位，不在本槽混跑。
- 独立复跑：不看施工者日志，只采自己串口；优先 `git show` 审修复提交，不直接跑他的脚本。
- 复核要点：
  1. 复跑是否复现 `0x2612300c`（或等价野指）；`draw/kind/rnd/txtph` 实际值。
  2. 修复提交作用范围：是否只改预期模块；有无新增无条件副作用；free-list 是否残留 `0xFF` kind 哨兵 / stale render。
  3. SP 24 字逐帧 nm 反推调用链，定位野指针来源。
  4. 门禁结果是否过 `tools/gate_logcheck.py`，口径是否守住 13/15 + 2 ERROR。

## 9. 旁证硬出处：上一轮 `0x2612200c` 的日志、时间、载荷与入口

### 9.1 硬证据（可逐条复核）

| 项 | 值 | 出处 |
|---|---|---|
| 串口日志 | `artifacts/gate/H9-ce-0007/ce-j8/A16-serial.txt` | 同目录 `ce-j8/` |
| 寄存器行 | `int=0000000e err=00000000 eip=2612200c cr2=2612200c cr3=0132d000 cs=00000008 efl=00000206 eax=013012ac … esp=011d9da4` | `A16-serial.txt:117` |
| PTE 行 | `[pte] CR3=0132d000 VA=2612200c PDE=00000000 PTE=00000000` | `A16-serial.txt:119` |
| BSOD 行 | `[CPU 0] [bsod] === PANIC: CPU EXCEPTION vector=0000000e eip=2612200c err=00000000 cr2=2612200c esp=011d9da4 page fault` | `A16-serial.txt:121` |
| 运行时间 | 串口 mtime 2026-12-13 00:05:47 (+0800)；`sha.txt` 00:02:07；`ce.log` 该轮 elapsed 377.3 s | `stat`、`ce-j8/summary.json`、`ce.log` |
| 载荷 sha256 · kernel.bin | `4d9c66e326d79b8d9b90c2dda16e0bd887d71a75e14d98ecf026a3c6afdabbec` | `artifacts/gate/H9-ce-0007/sha.txt:2` |
| 载荷 sha256 · kernel.pe | `ba7dee3a409d83db067544ac5164ed35d6604a994fd310fc78f5fb8148a3f0a5` | `sha.txt:4` |
| 载荷 sha256 · catos.iso | `fe48308bfcea080c743bcb821c2f48fa09eae82cd4201bf9a9fc65dc93fd3109` | `sha.txt:6` |
| 崩溃入口 | A16 ce-loader：`crash_attack.py --only A11,A16`，畸形 CE 头装载路径 | `ce.log:4`、`ce-j8/summary.json` |
| 对照 | 同轮 A11 `eip=01000312`（合法内核文本区间），A16 为本次 ring0 #PF | `ce-j8/summary.json:13` |

### 9.2 口径边界（不能过度解读）

- 该 #PF 发生在 **CE 装载/攻击入口**，**不是** Alt+T 菜单开 Terminal 的 GUI 产品路径；与本次 `window` 组崩溃是否同根，未由证据闭合。
- 该轮日志**未固化 source HEAD commit**；构建早于 12-13 06:15 的 `5d11d31e`/`5ad4b3d4`，属 12-12 夜间树，只能以三枚 sha256 追溯，不能反推提交号。
- 可成立的推论：野指 `0x2612xxxx` 形态在今天两个 GUI 提交（`25b978b2` 11:22、`4789a6bd` 12:15）**之前**已出现过一次，支持"潜伏缺陷、被特定路径触发"，而非毒化提交新造；单次出现 + 不同入口，不足以证明同根。

## 10. VA 区间归因：0x2612xxxx 在 CatOS 布局里落在哪、什么错指会把取指送到这里

### 10.1 链接/内存布局对照（HEAD）

| 区间 | VA 范围 | 性质 | 出处 |
|---|---|---|---|
| 内核 `.text/.rodata/.data` | `0x1000000` … `_image_end=0x011c8fb8` | 内核静态镜像，恒映射 | `pe.ld:15`；`nm kernel.pe _image_end` |
| 内核 `.bss` | … `_bss_end=0x01a2f0a8`（P1 载荷 `0x01a2dc68`） | 内核静态 BSS，恒映射 | `nm`；`P1-20261213-1012/link.log:2` |
| 内核堆 KVHEAP | `0x18000000` … `0x1a000000`（32 MiB） |  supervisor 专用页窗 | `include/kvheap.h:20-21` |
| 用户镜像/代码 | `0x2000000` … `0x2080000` | CE 镜像载入基址（legacy） | `include/paging.h:90` |
| 用户堆 | `0x2100000` … `0x2300000`（2 MiB） | per-task 匿名堆 VMA | `paging.h:92,104` |
| 用户栈 | `0x2330000` … `0x2350000`（128 KiB，下留 guard） | per-task 栈 VMA | `paging.h:107-111` |
| PDE8 用户区尾 | `0x2350000` … `0x2400000` | guard / 未用 | `paging.h:105` |
| **PDE9 扩展区 · mmap + PIE** | `0x2400000` … `0x2700000` | **懒映射**：首触才由 VMA #PF 建页；PIE 镜像/匿名 mmap 落这里 | `paging.h:117-121,128-133` |
| PDE9 CSO1 库区 | `0x2700000` … `0x2780000` | 固定基址共享库 | `paging.h:136-137` |
| PDE9 预留 | `0x2780000` … `0x2800000` | 未用 | `paging.h:138` |

**`0x2612300c` ∈ PDE9 `[0x2400000, 0x2700000)`：PIE/mmap 懒映射扩展区。** 本次 `cr3=0132e000` 为内核目录，该 PDE/PTE 全 0（`serial-window.log:82`），所以内核态跳到这里即取指 #PF。上轮 `0x2612200c` 同属此区（`A16-serial.txt:119`）。

### 10.2 什么类型的错误指针会把取指送到这个区间

合法内核代码指针必落在 `[0x1000000, _bss_end)`；`0x2612xxxx` 是用户扩展区 VA，能作为"取指目标"出现在内核态，候选通路：

1. **用户区绝对地址被存进内核回调槽**：PIE/mmap 镜像入口或数据 VA，落到了 `render` / `on_click` / `on_drag` / 钩子表 / 实例 `focus_ud` 这类本应存内核指针的字段；内核经间接 call 跳到该 VA。
2. **结构体字段错位读**：按错误偏移把一个用户区数据指针（VA）当成函数指针读出并调用；高半字/低半字拼错也会产生 `0x2612xxxx` 这类非规范值。
3. **栈上返回地址被覆盖**：越界写踩坏栈帧，`ret` 取回一个用户区 VA；`eip==cr2` 且帧链上看不到对应内核返回地址。
4. **OOB 访问指针数组**：越界下标取到槽内残留的用户镜像 VA，再间接调用。
5. 排除项：毒化常量本身——`0xB10CDF00 / 0xFF / 0xDEADBEEF` 都不落在 PDE9 区间，也拼不出 `0x2612300c`（见 §2.2）。

### 10.3 两条野指的对照

| 轮次 | EIP/CR2 | 区间 | 入口 | cr3 |
|---|---|---|---|---|
| 12-13 00:05 | `0x2612200c` | PDE9 mmap/PIE | A16 CE loader | `0132d000` |
| 12-13 15:35 | `0x2612300c` | PDE9 mmap/PIE | Alt+T 开 Terminal（window 组） | `0132e000` |

低段 `0x200c→0x300c` 随堆/映射布局漂移，高段 `0x2612` 稳定，更像"同一类用户区基址 + 小偏移"，阶段二需用 SP 帧 + nm 定位是哪一个槽被写入。

## 11. 阶段二复跑可勾选清单（只看自己那份 serial-window.log）

### 11.1 复跑环境与命令

- [ ] 槽位 `pf-verify`，≤12 分钟；命令固定：`sh tools/qemu_window.sh run pf-verify 12 -- python3 tests/gui_stack_gate.py window --allow-skip`。
- [ ] menu 组另申请槽位，不与本槽混跑。
- [ ] 不读施工者日志，只采本轮自己的串口；ISO 为新版构建后再跑（早跑只会复现同一崩溃）。

### 11.2 串口期望（复现崩溃情形）

- [ ] 出现 `[intr] exc page fault` 一行。
- [ ] 寄存器行：`int=0000000e`、`err=00000000`（页不存在）、`cs=00000008`（ring0）、`eip==cr2`；记录实际 eip/cr2。
- [ ] PTE 行：野指所在 PDE/PTE 应为全 0（未映射）；若 eip 落在内核文本区间，PDE/PTE 应非零。
- [ ] BSOD 行字段期望值：
  - [ ] `draw=` 为合法块 id（1..256）；
  - [ ] `kind=` 为合法枚举 `0..16`（`block.h` 枚举），**不得出现 `ff`**；
  - [ ] `rnd=` 为 `0` 或内核文本 VA（`[0x1000000, _bss_end)`）；不得为 `0xB10CDF00`（毒化残留），也不得为 PDE9 用户区野指；
  - [ ] `txtph=` 与实际路径一致（文本路径应为 1/2/4/0，非文本路径为 0）。
- [ ] SP 24 字 + FR 5 帧完整打印；逐帧对照 nm 反推调用链。

### 11.3 串口期望（修复后情形）

- [ ] 无 `[intr] exc page fault`、无第二条 `[CPU 0] [bsod] === PANIC`。
- [ ] 产品路径正常出帧：菜单行 / 终端 `TR:render id=`（`term.c:261`）等打点按序出现。
- [ ] `WINDOW_INK result=GREEN`；门禁其余 13 组绿、stack-window/stack-menu 按 2 组 ERROR 基线，**不得按 15/15 申报**。
- [ ] 结论由 `tools/gate_logcheck.py` 内容校验背书，不只看退出码/份数。

### 11.4 修复提交审查三必查（优先 `git show`，不跑他的脚本）

- [ ] **作用范围**：diff 是否只落在预期模块（生命周期/块表/对应 GUI 组件）；有无顺手改无关布局、令牌、阈值、断言。
- [ ] **无条件副作用**：有无新增无条件毒化/全局覆写/无条件改写块字段；探针打点是否仍只写自己的全局；修复不能把别的路径改成默认带毒。
- [ ] **free-list 哨兵**：释放块 `kind` 不得残留 `0xFF` 被当类/索引；`render/usr` 要么置空、要么取用前经 `btable_get` 合法性校验；free-list 槽不从任何活树、菜单行表、任务栏投影或钩子链可达。

## 12. 最小判定法：怎么从现有串口判断"现场是被二次 fault 覆盖过的"

依据 BSOD 转储顺序（`bsod.c:540-617`）：`[intr]` 入口 → 寄存器行 → `[pte]` → `[CPU 0] [bsod] === PANIC` 行（含 draw/kind/rnd/txtph）→ SP 24 字 → FR 5 帧 → `win=` → crash ring。

只看串口即可判定：

1. **数异常入口**：一份日志里 `[intr] exc page fault` / `int=… eip=` 出现几次。出现**第二次**，即说明在 bsod 路径内再次进了异常入口，原帧很可能已被覆盖。
2. **比对 eip**：若寄存器行的 eip 与 BSOD PANIC 行的 eip 不一致，后一条覆盖了前一条；二次 fault 的 eip 通常落在 `bsod.c` 自身代码区间（`0x010xxxxx`），而不是 PDE9 野指。
3. **看转储是否截断**：PANIC 行之后若缺 SP 24 字、缺 FR、缺 `win=` 或 crash ring，说明转储中途被二次异常打断；顺序完整走完则无覆盖证据。
4. **区分横幅重绘**：BSOD 停住后重复打印的 "CatOS has encountered a problem…#PFR reboot…" 是 idle 重绘横幅，**不是**第二次 fault；判据是它前面没有新的 `[intr]`/`int=` 行。
5. 现有两份样本均为单次异常入口、单条 PANIC：`A16-serial.txt:117-121`、`serial-window.log:80-87`，未见二次覆盖痕迹（阶段二复跑继续按上述 1–4 复核）。

## 13. 嫌疑人清单：菜单 → 终端路径上的间接调用槽位静态梳理

路径：桌面 idle → Alt+T 开菜单（`chrome.c:2412` 挂 `menu_key`）→ 方向键 `menu_paint_sel`（`chrome.c:2073`）→ Enter 激活 `on_menu_row`（`chrome.c:1982`）→ `shell_app_launch(ACT_TERM)`（`chrome.c:1951,1965`）→ `gui_term_open`（`term.c:453`）→ 注册表 `gui_focus_set`（`registry.c:235`）挂终端键钩子。

### 13.1 块结构体字段偏移（HEAD，`offsetof` 实测；`include/gui/block.h`）

| 字段 | 偏移 | 性质 |
|---|---|---|
| `focused` | `0x5a` | 状态字节 |
| `dirty_layout` / `dirty_paint` | `0x5c` / `0x5d` | 脏位 |
| `st.fg` / `st.bg` / `st.role_bg` | `0x114` / `0x118` / `0x131` | 颜色令牌 |
| `on_click` | `0x188` | 函数指针槽 |
| `on_drag` | `0x190` | 函数指针槽 |
| `on_dblclick` | `0x198` | 函数指针槽 |
| `on_rclick` | `0x1a0` | 函数指针槽 |
| `click_on_up` / `icon_fit` | `0x1a8` / `0x1a9` | 标志字节 |
| `render` | `0x1b0` | 函数指针槽 |
| `usr` | `0x1b8` | 数据上下文指针 |
| `buf` | `0x1c0` | 画布缓冲 |
| `free_next` | `0x1c8` | 空闲链 |

> 说明：`build/kernel.pe` 反汇编里出现的旧偏移 `0x4e/0xf0/0xf4/0x10d` 对应一份旧布局；语义映射以 HEAD 源码 + 上表为准。两套布局下被写的都是状态/颜色字段，均不是函数指针槽。

### 13.2 间接调用/跳转点全量（按路径出现顺序）

| # | 文件:行 | 槽位 / 调用点 | 写入者 | 清理 / 复用 | 能否拿到 `0x26xxxxxx` | 一眼证实探针 |
|---|---|---|---|---|---|---|
| 1 | `input.c:595` `key_hook(k, key_ud)`；全局 `key_hook`/`key_ud`（`input.c:78,80,93-97`） | 全局键盘钩子 | `gui_set_key_hook`；菜单开 `chrome.c:2412`、菜单关 `chrome.c:2420`、注册表聚焦 `registry.c:250`、各组件 close | `gui_focus_set(0)` 与 `gui_menu_close` 置 0；fn 派生自静态表 `k_inst_kinds`（`registry.c:178-186`） | **静态未见通路**：fn 只能是静态内核函数；`key_ud` 是 `term_t*`（KVHEAP `0x18000000+`）或 block_id。唯一可能是相邻内存被踩把槽覆盖成 PDE9 VA | 进 `input.c:595` 前打印 `key_hook/key_ud`；断言 fn ∈ `[0x1000000, _bss_end)` 或 0，越界即 `HOOK:bad fn=` |
| 2 | `input.c:321` `wheel_hook(dz, wheel_ud)`；全局 `wheel_hook`/`wheel_ud`（`input.c:80,101`） | 全局滚轮钩子 | `gui_set_wheel_hook`；`registry.c:251` | 同 #1，静态表派生 | 同 #1，未见 PDE9 通路 | 同 #1，打印 `wheel_hook/wheel_ud` 区间 |
| 3 | `input.c:419` `act->on_click(...)`；`input.c:504` `ab->on_click(...)` | 块 `on_click`（`0x188`） | spec 镜像 `desc.c`；菜单行 `chrome.c:2198` 区 `on_menu_row`；终端根 `term.c:410` `t_root_click`；标题圆点 `titlebar.c:283` `cb`；设置 `settings.c:1039` `st_close_click` | **`btable_free` 未清零本槽**（`btable.c:62-66` 只毒化 `render/kind/usr`）；块复用走 `memset` 清零（`btable.c:34,45`）；命中祖先链 `input.c:373` | 静态写入方全是内核静态函数；PDE9 VA 只能来自相邻越界写，或 free 块经 stale id 别名被取回后槽位残留旧值（旧值仍是内核地址，非 PDE9） | 命中链上逐祖先打印 `id/kind/on_click`；断言 on_click=0 或内核文本区间 |
| 4 | `input.c:417` `act_dbl->on_dblclick(...)` | 块 `on_dblclick`（`0x198`） | spec 镜像 | 同 #3，free 未清、复用清零 | 同 #3 | 同 #3，打印 `on_dblclick` |
| 5 | `input.c:456,483,508` `b->on_drag(...)` | 块 `on_drag`（`0x190`） | spec 镜像；桌面图标 `chrome.c:1324` `desk_item_drag` | 同 #3 | 同 #3；本路径（菜单/终端）未挂 on_drag | 打印 `on_drag` |
| 6 | `input.c:528` `act->on_rclick(...)` | 块 `on_rclick`（`0x1a0`） | 菜单行 `chrome.c` `on_menu_row_rclick`（`chrome.c:2027`）；FM 返回上级 | 同 #3 | 同 #3 | 打印 `on_rclick` |
| 7 | `paint.c:1425` `b->render(b->id)` | 块 `render`（`0x1b0`） | spec 镜像；终端标题 `term.c:427` `t_title_render`、体块 `term.c:441` `t_render`；标题圆点 `titlebar.c:285-287`；桌面项 `chrome.c:1325` | free 毒化 `0xB10CDF00`（`btable.c:64`）；复用 memset 清零 | 若 UAF 调毒化 render，EIP 应=`0xB10CDF00`（本次 `rnd=0` 已排除，见 §3-B）；PDE9 VA 未见直接通路 | 回调前快照 `g_draw_render`（`paint.c:1424`）；期望 0 或内核文本 VA |
| 8 | `registry.c:247` `k_inst_kinds[kk].key()`；`registry.c:249` `.wheel()` | 静态表访问器（`registry.c:178-186`） | 编译期常量表，无运行期写入 | 表项缺失取 0；下标有边界守卫 `kk>0 && kk<INST_KIND_MAX`（`registry.c:246,248`） | **未见通路**：表在 `.rodata`，不进 free-list；kind 毒化 0xFF 会被边界守卫挡掉 | 打印 `kk` 与解析出的 `kf/wf`；期望落在内核文本区间 |
| 9 | 数据持有者（非 fn 槽，但别名风险源）：`menu_row_ids/kind/arg`（`chrome.c:239-249`）、`tb_ent[].btn/inst_id`（`chrome.c:1459-1520`）、registry `root/focus_ud`（`registry.c:83,87`） | 块 id / 实例句柄 / 上下文 | `menu_register`（`chrome.c:2175`）、`tb_rebuild`、`inst_register`（`registry.c:62`） | 菜单关 `menu_row_n=0`（`chrome.c:2421`）；`tb_rebuild` 先摘子块；`inst_unregister` memset 记录（`registry.c:101`） | 数据槽本身不产生 fn 地址；风险是 **id 复用别名**：旧持有者记着旧 id，该槽被新块复用后 `btable_get(旧id)` 解析到新块，对新块做旧语义写 | 打印各持有者 id 与 `btable_get` 校验结果；复用时核对旧槽释放来源 |

### 13.3 特别核对：`menu_paint_sel` 写入会不会覆盖函数指针（对应任务第 3 点）

源码 `chrome.c:2073-2086` 写的字段：`r->focused`、`r->st.bg`、`r->st.fg`、`r->st.role_bg`，加 `gui_mark_dirty` 置脏位。对照 §13.1 偏移：

- 写入偏移 `0x5a`（focused）、`0x114/0x118/0x131`（st 颜色）、`0x5c/0x5d`（脏位）；
- 函数指针簇在 `0x188–0x1b8`（on_click/on_drag/on_dblclick/on_rclick/render），**两者不重叠**。

**结论：即使 `btable_get` 返回已 free 或被复用的块，`menu_paint_sel` 这几笔写入也不会恰好覆盖某个函数指针字段。** 它踩不到 `0x188` 之后的 fn 槽；真正的 fn 槽污染只可能来自其它越界写，而非本段。

### 13.4 未见通路（明确写死，不凑结论）

- **CE / 用户态回调进入块槽**：`cap2p_ce.c`、`extapp/` 无 `render/on_click/on_drag/...` 赋值；块槽全部由内核组件与 spec 填充。未见用户态函数指针经 ABI 写入块槽的通路。
- **`shell_apps[]` 表**：`chrome.c:215-224` 只存 act/字符串/图标，无函数指针；`shell_app_launch` 是 switch 直调静态 open 函数（`chrome.c:1951-1966`），不经表驱动间接调用。
- **`usr` 槽解引用**：`usr` 被 cast 成 `term_t*`（`term.c:254,336,356,391`）；毒化值 `0xDEADBEEF` 若被解引用是读/写 fault，取指目标应接近 `0xDEADBEEF`，与本次 `0x2612300c` 不符。

### 13.5 嫌疑排序（静态，待阶段二探针坐实/推翻）

1. **#1 全局 `key_hook/key_ud` 钩子槽**：菜单→终端路径上唯一跨实例复用、且会被 `input.c:595` 间接调用的全局 fn 槽；聚焦切换与菜单开关的时序缝隙最容易留下旧钩子。静态上 fn 应来自静态表，需探针确认槽位是否被踩成 PDE9 VA。
2. **#3/#7 块 `on_click`/`render` 槽与 free-list 复用**：UAF 经典落点；本次 `rnd=0` 暂排 render，但 `on_click` 等四槽在 `btable_free` 未清零、id 别名风险仍在。被 free 块若经 stale id 取回，残留旧内核回调会被再次调用。
3. **#9 持有者 id 复用别名**：菜单行表 / 任务栏 `tb_ent.btn` / registry 记录在块释放后是否仍记旧 id，是 id 别名能否成立的前提。
4. **#8 静态钩子表**：边界守卫齐备，静态最不可能；列为排除项。

## §14 poison-off 现场帧解析与 PDE9 地址写入者普查（纯静态）

> 输入：两份 poison-off（btable_free 毒化整编译期关闭）串口，仍崩。
> - window：`artifacts/gate/pf-bisect-20261213-1546/p3c/serial-window.log:62,67`，eip=cr2=`2612480c`。
> - menu：`artifacts/gate/pf-bisect-20261213-1546/p4c/serial-menu.log:65,70`，eip=cr2=`2612120c`。
> - 两份 esp 均 `011daa14`，cs=8、err=0、kind=4、rnd=0。
> - 符号对照：`kernel_v25/build/kernel.pe`（15:52 构建；本轮证据目录未另存 nm.txt，按口径用当前 build）。`nm -n` 已解析表中地址。
>
> **前置结论（活体确认）**：毒化关闭后仍崩，§4「毒化是诊断手段、非必要条件」的判断被活体确认；野指不依赖 0xB10CDF00/0xFF/0xDEADBEEF 被写进槽。

### 14.1 24 字帧分解

`SP[i] = [esp_k + 4·i]`，esp_k=`011daa14`；地址列为虚拟栈地址。

| i | 栈地址 | window 值 | menu 值 | 判读 |
|---|---|---|---|---|
| 0 | 011daa14 | 00000010 | 00000010 | 段选择子 SEL_KDATA（ds/es/fs/gs） |
| 1 | 011daa18 | 00000010 | 00000010 | 同上 |
| 2 | 011daa1c | 00000010 | 00000010 | 同上 |
| 3 | 011daa20 | 00000010 | 00000010 | 同上 |
| 4 | 011daa24 | 0000000e | 0000000e | trap frame：intno=0x0E |
| 5 | 011daa28 | 00000000 | 00000000 | trap frame：err=0 |
| 6 | 011daa2c | **2612480c** | **2612120c** | trap frame：eip（=cr2，野指） |
| 7 | 011daa30 | 00000008 | 00000008 | trap frame：cs=8（ring0） |
| 8 | 011daa34 | 00000202 | 00000202 | trap frame：eflags=0x202 |
| 9 | 011daa38 | 013022ac | 013022ac | `_tasks+0x2c`（当前 task 指针局部） |
| 10 | 011daa3c | 01301ad0 | 01301ad0 | `_idle_stack+0xfc0` |
| 11 | 011daa40 | 03159000 | ffffffff | 堆/物理数值，无内核静态符号 |
| 12 | 011daa44 | 0315a000 | ffffffff | 同上 |
| 13 | 011daa48 | 00000672 | 00000840 | 局部计数/长度 |
| 14 | 011daa4c | 00000000 | 00000000 | 局部 0 |
| 15 | 011daa50 | 011daab0 | 011daab0 | 栈内地址 `stack_bottom+0x3210`（旧 esp 候选） |
| 16 | 011daa54 | 00000672 | 00000840 | 局部计数/长度（与 i13 同值） |
| 17 | 011daa58 | 00000000 | 00000000 | 局部 0 |
| 18 | 011daa5c | 011daab0 | 011daab0 | 栈内地址（旧 esp 候选，重复出现） |
| 19 | 011daa60 | 00000000 | 00000000 | 局部 0 |
| 20 | 011daa64 | 01021f6a | 01021f6a | **残留返回地址** `_kb_getkey_timed+0x1a`（两轮一致） |
| 21 | 011daa68 | 01018f55 | 01006785 | **上层帧返回地址**：window `_con_tick+0x65`；menu `_sched_timer_tick+0x145`（两轮不同） |
| 22 | 011daa6c | 00000000 | 00000000 | — |
| 23 | 011daa70 | 00000000 | 00000000 | — |

**帧边界判读**：trap frame = i4..i8（intno/err/eip/cs/efl），i0..i3 为段选择子；i9..i19 为调用方栈上的保存寄存器/局部变量/旧 esp 候选；i20、i21 为可识别的文本返回地址。`011daab0`（i15/i18）是唯一重复出现的栈内地址，像被保存的旧 esp；i9/i10 是 `_tasks` / `_idle_stack` 附近的指针局部。`011daa14 → 011daab0` 之间没有第二个可按符号定位的函数帧边界（该构建无帧指针，栈链只能按文本返回地址逆推）。

### 14.2 结论：野指是 CPU 直接取指的目标，不是从栈上弹出的值

1. **eip == cr2 == 野指，err=0**：这是取指（instruction fetch）触发的 #PF，不是对某个野指的读/写数据解引用。若是数据解引用，eip 应停在内核文本指令上、cr2 才是野指。
2. **野指只占据 trap frame 的 eip 槽（i6）**；调用方栈 i9..i23 两份样本都没有任何 PDE9 `[0x2400000,0x2700000)` 地址。若故障是 `ret` 弹出一个被覆盖的栈字，被弹槽位于调用帧内、上一帧保存的返回地址处应留有野字痕迹；上扫未见。
3. **两轮 esp 完全相同、`_kb_getkey_timed+0x1a` 返回字相同**，野指低段漂移（`120c` / `480c`）：目标来自「基址稳定、偏移随布局变」的槽位或读出值，而不是某个固定栈字。
4. **边界保留**：dump 只从 esp_k 上扫 24 字，esp 以下（`ret` 刚弹出的那一槽）未 dump；单凭这两份样本不能 100% 排除「ret-on-corrupted-frame」。但已 dump 栈上不存在野返回地址，优先按「间接 call/jmp 取槽内野指」定位探针。

**链路上新定位到的间接调用点**：`_kb_getkey_timed`（`input.c`/`keyboard.c` 轮询路径）→ `con_mouse_poll`（`render.c:1644`）→ `be->mouse_cursor(x, y, 1)`（`render.c:1650`）。反汇编：`10199d4 mov 0x1889504,%eax`（全局 `be` 指针）、`10199d9 mov 0x3c(%eax),%eax`（vtable 槽）、`10199ed call *%eax`。槽位定义 `render_be.h:93`（`mouse_cursor`，偏移 +0x3c 与反汇编吻合）。这是 §13 九槽之外新识别出的一条后端 vtable 通路。

### 14.3 PDE9 `[0x2400000,0x2700000)` 地址写入者普查

| # | 位置 | 写入内容 | 结论 |
|---|---|---|---|
| 1 | `task.c:2984,3047-3052`（ELF/PIE 装载） | `base=USER_EXT_BASE+ASLR(0..15 页)`，`entry=base+e_entry`，`*entry_out=entry` | PDE9 VA 作为用户入口产生；本路径落在 `0x2400000..0x2500000` 一带 |
| 2 | `task.c:4136`（spawn 恢复帧）、`task.c:3683`（线程恢复帧） | `fr->eip = entry` | **唯一把 PDE9 VA 写进内核结构（内核栈恢复帧）作为入口的位置**；随后由 iret 切到 ring3 |
| 3 | `task.c:3234,3328`（PE32 装载） | `load_base` 在 ext arena，`entry=load_base+entry_rva`，同样经 `:4136` 入帧 | 同 #2，PE 形态 |
| 4 | `vma.c:235-262`（`vma_mmap_anon`） | first-fit 扫 `USER_EXT_BASE..USER_LIB_BASE`，`vma_t.start/end` 存 PDE9 VA | anon mmap/线程栈/TLS 的 VA 持有者在 VMA 节点 |
| 5 | `task.c:3658`（`t->thr_stack_va`）、`task.c:3665`（`t->tls_va`） | 存 anon VA；`:3667-3671` 把 TLS 第 4 字 `tls` 写回用户 TLS 页 | 线程栈/TLS VA 挂在 task 结构体；slot 复用时 `task.c` 装载段已清 `tls_va=0/thr_stack_va=0`（对照 `:248-249`、`:3599-3600`） |
| 6 | `fcache.c:210-226`（`alloc_va` + `fmap_t.start/end`） | 文件映射 VA 存进内核 `maps[]` 数组；`fcache_mmap` 经 `out_va` 回用户 | 内核数组里持有 PDE9 VA 的另一处 |
| 7 | 注册表钩子 / CE 回调注册 | — | **未见通路**：内核未把用户态注册的函数指针存进内核 fn 槽；vsyscall 表在用户页 `USER_VSYSCALL=0x2080000`（`paging.h:92`），内核只读；`cap2p`/extapp 通路无 `render`/`on_click` 类赋值（与 §13 未见通路结论一致） |

### 14.4 错位读（size / off / PA 当指针）能否落进 PDE9

- **size/off**：CE 头字段范围小（`task.c:3913-3919` 对 image/bss/api 有上限校验）；ELF/PE 偏移为 RVA。这类字段数值远小于 `0x2400000`，直接当指针落不到 `0x2612xxxx`。
- **PA（物理帧号）**：分配器在 `paging.c:186-199` 把物理切片 `[0x2000000,0x2800000)` 整段保留给用户区，`frame_alloc`（`paging.c:118-122`）不出这段；其余 PA 在 `frames_base..mem_top`。把 PA 当指针，落到的是低物理身份映射区，不是 PDE9。
- **结论**：把 size/off/PA 错位读成指针而恰好落在 `0x2612xxxx` **未见通路**。要得到该区间值，被读字段本身必须是 VA 持有者——即 §14.3 的 `vma_t.start/end`、`fmap_t.start/end`、`t->thr_stack_va/tls_va`、恢复帧 `fr->eip` 之一；若代码按错误类型/偏移把相邻非槽字段当这些槽读，才可能取出 PDE9 VA。
- **待续**：① `be` 全局指针与 `render_be` 静态表（`be_text`/`be_vbe24`/`be_vbe`）是否可能被越界写踩掉 `mouse_cursor` 槽；② `vma_t`/`fmap_t` 节点在 kvheap 上的复用是否清旧 `start/end`。下一轮探针可在 `render.c:1650` 与 §13 槽位一并加 `PF:CALL` 区间断言。

## §15 后端指针通路：mouse_cursor 写入者、布局一致性与 be 指向（纯静态）

> 承接 §14.2 新定位的通路：`kb_getkey_timed → con_mouse_poll（render.c:1644）→ be->mouse_cursor（render.c:1650）`。本节把后端结构体这条通路查穿，回答「谁写 `mouse_cursor`」「布局会不会错位」「be 会不会别名到堆节点」。

### 15.1 `mouse_cursor` 字段的全部写入者

| # | 位置 | 写入时机 | 内容 |
|---|---|---|---|
| 1 | `be_vbe24.c:1161`（静态指定初始化器 `.mouse_cursor = v24_mouse_cursor`） | 模块加载/链接期初始化 | 唯一填充该槽的后端；`v24_mouse_cursor` 定义于 `be_vbe24.c:432` |
| 2 | `be_text.c:462`、`be_gfx.c:223`、`be_vbe.c:634`（静态表定义） | 链接期初始化 | 未列出 `.mouse_cursor`，按 C 规则静态零初始化 = **0**（NULL） |
| 3 | 运行期字段写：**未见** | — | 全树无任何对 `mouse_cursor` 字段的运行期赋值；无 `memcpy`/结构体整体赋值/整体清零后端表（`grep render_be_t *=`、`memcpy.*be`、`be = *` 仅命中四个静态定义与 `old = be` 指针拷贝，`render.c:718`） |
| 4 | 运行期仅改数据字段，不动 fn 槽 | 分辨率/字号切换 | `be_vbe.c:340-341` 改 `cols/rows`；`be_vbe24.c:850-854` 改 `pixel_w/pixel_h/bpp/cols/rows`；`v24_set_scale`（`be_vbe24.c:1075-1082`）改 `cols/rows/cell_w/cell_h`。fn 槽集合运行期不变 |

`be` 指针本身的写入者（非字段）：
- `render.c:767`（`render_init`）：`be = &be_text`，启动期一次。
- `render.c:728`（`switch_backend`）：`be = nb`；`nb` 只可能来自 `con_request_mode`（`render.c:1528-1532`）的 `&be_text / &be_gfx / &be_vbe24 / &be_vbe` 四个静态表。

### 15.2 决定性问题 2a：跨 TU 布局一致性 / 字段错位

**结论：静态上未见布局不一致或错位读通路。**

- **单一结构体定义**：全树 `typedef struct render_be` 仅 `render_be.h:56-115` 一处（`git grep` 无本地副本、无第二个 `struct render_be {`）。
- **条件编译不改字段集合**：头文件内无 `#ifdef` 字段分支；`render.c:65/83` 的 `RENDER_SB_STATIC` 只切换 scrollback 存档（`sb[]`/`sb` 指针）的存储位置，与 `render_be` 布局无关。
- **无打包/对齐差异**：`render_be.h` 无 `#pragma pack`；`build.sh:30` CFLAGS 为 `-m32 -ffreestanding ...`，无 `-fpack-struct`，默认 32 位对齐。
- **字段顺序变更史**：最近一次结构变更 `82018fd0`（v2.84）新增 `mouse_cursor_hide/mouse_cursor_show` 两槽（`render_be.h:106-107`）；同一提交 `be_vbe24.c:1163-1164` 填充这两槽，其余后端留 0。头文件与唯一填充方同提交落地。
- **偏移实测吻合**：反汇编 `con_mouse_poll` 取槽偏移 `0x3c`（`10199d9 mov 0x3c(%eax),%eax`），与头文件字段顺序手算 `mouse_cursor` 偏移 60（0x3c）一致。
- **陈旧目标文件排查**：`render_be.h` mtime 12-12 18:12，`be_vbe24.o`/`render.o` mtime 12-13 16:16，对象新于头文件；本工作树当前未见「.c 用旧头编译」的证据。残留风险仅限增量编译场景（某 .o 早于头变更且未重编），当前样本不支持。

### 15.3 决定性问题 2b：be 是否可能别名到 vma/fmap/堆节点

**结论：静态上未见 `be` 被复用/别名到堆节点的通路。**

- `be` 是 `render.c:37` 的静态指针；写入值只有四个静态后端表地址（见 15.1）。未见把 `vma_t*`/`fmap_t*`/`task_t*`/kvheap 节点地址赋给 `be` 的代码。
- **反证（即便别名，+0x3c 也读不出 PDE9 VA）**：
  - `vma_t`（`paging.h:59-67`）仅 16 字节：`start 0 / end 4 / kind 8 / writable 9 / guard 10 / ref_count 11 / next 12`；偏移 0x3c=60 已越出节点，读到的是相邻堆块内容，不是 `start/end`。
  - `fmap_t`（`fcache.c:188-195`）：`used 0 / start 4 / end 8 / cluster 12 / size 16 / owner_tid 20 / path[24]…`；+0x3c=60 落在 `path[]` 字符区，不是 VA。
  - `task_t`（`task.h:64-…`）：+0x3c=60 落在 `task_space_t` 的 `pt2`（内核物理帧号），不是 PDE9 用户 VA。
- **唯一未排除的形态**：`be` 指针自身是 `.bss` 4 字节（`nm` 地址 `0x1889504`，邻接 `cols 0x1889500`、`rows 0x18894fc`、`tmp_cells 0x1889520`）。若相邻 `.bss` 越界写踩掉这个指针，属「后端全局/结构越界写」，不属于「字段错位」或「节点别名」。该方向需探针在 `render.c:1650` 处同时打 `be` 指针值与槽值。

### 15.4 con_mouse_poll 通路、判空与注册时机

- **be 来源**：`render.c` 全局静态 `be`；对外经 `con_backend()`（`render.c:1487`，返回 `be`）暴露，调用方 `compose.c:578`、`bench_heavy.c:111`。
- **判空现状**：`con_mouse_poll`（`render.c:1644-1650`）入口先判 `con_gui_owned`（`render.c:1645`，GUI 持有屏幕直接返回）；**未对 `be` 本身判空**（依赖 `render_init` 已置 `be=&be_text`）；`be->mouse_cursor` 调用前判了槽非空（`render.c:1650`）。
- **调用链**：`kb_next_scancode`（`keyboard.c:190`）、`kb_next_scancode_timed`（`keyboard.c:204`）、行编辑器（`keyboard.c:633`）→ `con_mouse_poll` → `be->mouse_cursor`。
- **后端注册/切换时机**：`con_request_mode`（`render.c:1524`）→ `switch_backend`（`render.c:717`）；进 VBE24 的调用方 `cap2p_ce.c:403`、`cap2p_interact.c:72`、`cap2p_render.c:36`；回文本 `con_force_text`（`render.c:1536`）。`compose.c:579/762` 只调 `mouse_cursor_hide/show`，不写槽。
- **时序缝隙提示**：按静态代码，GUI 持有屏幕时 `con_gui_owned=1`，`con_mouse_poll` 应在入口返回、走不到 `be->mouse_cursor`。现场能到达该间接槽，说明崩溃瞬间 `con_gui_owned=0`（文本/降级态，或 GUI 接管与置位之间的时序缝隙）。窗口现场 `DESK:empty n=0 / GUI:desk items=0`，菜单现场 `GUI:frame n=31`，处于接管过程中，与「时序缝隙」相容，但不能据此单独定案。

### 15.5 可证伪判据与未见通路

- **探针可一眼证实/推翻**：在 `render.c:1650` 间接调用前打印 `be` 指针、`be->mouse_cursor` 槽值、`con_gui_owned`、调用者返回地址（沿用 §探针规格-B 的 `PF:CALL` 形式，区间外不 abort）。
  - 若 `be` ∈ `[0x1000000,_bss_end)` 且 `mouse_cursor` ∈ 内核文本区间 → 后端通路干净，排除本槽。
  - 若 `be` 落在 kvheap/用户区 → 证实 2b 别名（当前静态未见）。
  - 若 `be` 合法而 `mouse_cursor` 槽值越界 → 后端静态表被越界写踩槽（15.3 残留形态）。
- **未见通路汇总**：运行期写 `mouse_cursor`；后端表 `memcpy`/整体清零；跨 TU 结构体布局错位；`be` 指向 vma/fmap/task/堆节点。

## §16 两条待查方向前置静态判断：term_t 缓冲越界 / chrome 桌面·菜单条目链

> 纯静态，不占 QEMU、不改代码。本节为「抓不到就转」的两条方向做前置判断，让施工方少烧窗口。
> 新事实（MC2 无条件观测轮，menu3 复现）：`artifacts/gate/pf-bisect-20261213-1631-probe2/menu3/p4c/serial-menu.log:1565-1597`，eip=cr2=`2612540c`，cr3=`0132f000`，esp=`011dba14`，eax=`013032ac`，kind=4、rnd=0。MC2 末帧：`be=011c8360=_be_vbe24`（`pf_be_valid` 合法）、`cur=0101f370=_v24_mouse_cursor`（内核文本）、`own=1`、`ret=010221ba=_kb_getkey_timed+0x1a`；`glo/ghi=BE110C01/02` 哨兵完好，无 `BAD-BE/BAD-cur/GUARD-CLOBBER`。同轮 `1654-mc3` menu1/2/3 未再崩；esp 较 1546 轮下移 `0x1000`（探针加进来后的栈/布局位移），eax 同构 `013032ac`。

### 16.1 方向 A：term_t 缓冲越界

`term_t` 结构（`term.c:45-62`）字段：`in_use/num/root/body/status/title_blk/cwd/ring[200][80]/ring_tail/ring_n/hist[32][80]/hist_n/hist_idx/line[80]/title_buf[32]/status_buf[80]/len/pos/view_top/follow/inst_id`。实例池走堆：`term.c:66` 静态指针 `terms`、`:71` `kvmalloc(sizeof(term_t)*TERM_MAX,16)`；`.bss` 仅留指针 `_terms`（nm `0x01a22180`，`_bss_end=0x01a300a8`）。

**(i) 是否存在写越 ring 边界 1..N 字节、落点覆盖相邻全局函数指针**

| 写入路径 | 位置 | 边界防护 | 结论 |
|---|---|---|---|
| 行环 `ring[ring_tail][o]` | `term.c:151` | 列界 `o < T_COLS-1`；`:156` 行界 `(ring_tail+1)%T_RING`；`:154-155` 写 NUL 并清尾列到 `T_COLS` | 未见行/列越界写 |
| 历史环 `hist[hist_n]` | `term.c:208,211-212` | 全走 `t_copy`（`:111-115`，`cap-1` 裁剪）；`hist_n` 上界 `:214` | 未见越界 |
| 单行编辑 `line[]` | `term.c:522-526` | `t_insert` 入口 `len >= T_LINE-1` 直接 return 再移位/写入；历史回取 `:585/:593` `t_copy T_LINE` | 未见越界 |
| 标题/状态/cwd | `term.c:318-327,432-433,231,485` | `t_copy/t_cat` 带 `sizeof` | 未见越界 |

- **相邻符号**：`term_t` 本体在 kvheap（`KVHEAP_BASE=0x18000000`，`kvheap.h:20`），不在 nm 静态区；相邻堆节点是其它 `kvmalloc` 块。即便发生越界，落点 VA 应在 KVHEAP 段 `0x18000000–0x1a000000`，与现场 PDE9 `[0x2400000,0x2700000)` 段不符。
- `term_t` 内**无函数指针字段**（`:45-61` 全为块 id / 串 / 标量）；函数槽在 btable 块上（`t_build`：`term.c:410` `root.on_click=t_root_click`、`:427` `title.render=t_title_render`、`:441` `body.render=t_render`），`usr` 存 `term_t*`（`:411/:428/:443`）。
- **结论：未见 term_t 内部 1..N 字节越界通路。**

**(ii) Alt+T→Enter 打开时有无「先写后校验容量」窗口**

- `gui_term_open`（`term.c:479-487`）：先置 `in_use=1`、清零 ring/hist/len/pos、cwd 兜底，再 `t_build`（`:488`）、registry 登记（`:490`）；欢迎语 `t_ring_push` 在 `t_build` 之后。容量边界在 `t_insert/t_copy` 内就地裁剪，未见「先写后校验」窗口。
- `t_exec`（`term.c:225-228`）：输出缓冲 `cap[2048]` → `t_ring_push` 列裁剪到 `T_COLS`。

**(iii) 若越界写覆盖栈返回地址，栈上应出现的特征（可证伪判据）**

- 判据：被踩的返回槽位于调用帧内，dump 栈上除 trap eip 槽外应**再出现一个 PDE9 值**（弹出即 eip）；合法内核返回字（如 `kb_getkey_timed+0x1a`）应被野字覆盖。
- mc3 帧核对（esp=`011dba14`，24 字，`1631-probe2/menu3/p4c/serial-menu.log:1597`）：`2612540c` 仅在 trap eip 槽（i6，esp+8）；i9=`013032ac`=`_tasks+0x2c`、i10=`01302ad0`=`_idle_stack+0xfc0`、i15/i18=`011dbab0`=`stack_bottom+0x3210`、i20=`010221ba`=`_kb_getkey_timed+0x1a`，全为内核/栈内地址，**未见第二个 PDE9 值**。与 §14.2 同构：野指是「从某内存槽读入 eip」，不是「栈上返回地址被覆盖弹出」。
- `term_t` 栈缓冲：`t_submit:537` `echo[T_COLS]`、`t_exec:202` `line[T_LINE]`，均 `t_copy/t_cat` 有界；未见覆栈通路。

### 16.2 方向 B：chrome 桌面图标 / 菜单条目链

**共享 btable id 空间（关键事实）**

- btable 单表 `slots[GUI_MAX_BLOCKS=256]`，`block_id = 数组下标+1`（`btable.c:16-23`）。菜单行 `menu_row_ids[MENU_MAX]`（`chrome.c:239`）、桌面条目 `desk_item_blk[DESK_MAX_ITEMS]`（`:944`）、任务栏按钮 `tb_ent[].btn`（`:178`）、终端/窗口块共用同一 id 空间。alloc 取最小空闲槽（`btable.c:42-53`），id 复用机制客观存在。

**释放 / 遍历路径**

| 环节 | 位置 | 行为 |
|---|---|---|
| 菜单关闭 | `chrome.c:2416-2424` `gui_menu_close` | `b_remove(menu_root)` 摘树标 leaving；两阶段销毁（`desc.c:242-255`），下一帧 sweep 回收；同时 `menu_row_n=0` 重置索引计数，关闭后不再遍历旧 id |
| 菜单重建 | `chrome.c:2168-2171` `menu_refresh`；`2228` `menu_open` 重置 `menu_row_n`；`2210` `menu_app_row` 登记新行 | close+open 顺序硬约束（`:1991-1994` 先收菜单再执行动作） |
| 桌面重建 | `chrome.c:1307-1329` `build_desktop_icons` | 逐条 `b_column` 分配，`desk_item_blk[i]=it` 覆盖；旧子树 `b_remove` |
| 槽位清理 | `btable.c:38,49` alloc `memset(0)` 清五槽；`:60` 起非毒化构建 free 不覆写五槽（`#ifdef CATOS_GUI_POISON`） | 被复用块的槽由新 owner 经 spec 赋值 |

**守卫现状（静态未见 freed 块活遍历）**

- `btable_get` 以 `b->id == id` 校验（`btable.c:20-23`）；dispatch 先取块再判空：`desk_item_render:1157-1158`、`desk_item_drag:1240-1241`、`desk_icon_click:1183-1184`、`desk_icon_dblclick:1208-1209`、菜单行 on_click 链 `:1788/:1988/:2030`、`popover.c:209,258`。
- **未见通路**：已 free 块被当活块遍历、取到前一使用者（CE/用户态 app 注册）残留回调的路径。

**CE/VMA 地址进入这些结构的通路**

- CE 声明块只写几何 / owner（tid 小整数）/ text（`decl.c:393-399`）；`ce_blk_rec_t`（`ce_rec_gen.h:41-52`）**无回调指针字段**；CE 事件经 `ce_blk_event_t{type,code,id,x,y,w,h}`（`:53-59`）按 tid 路由，不存入块 fn 槽。
- `tb_entry_t`（`chrome.c:174-183`）无函数指针字段：`btn` 是 block_id、`inst_id` 是句柄、`label[24]` 是字符数组；`act` 是内置动作码小整数。
- **未见 PDE9 经 CE ABI 进入槽位的通路**（与 §14.3 #7、§15.5 一致）。

**布局一致性**

- `block.h:287-300` 槽序：`on_click / on_drag / on_dblclick / on_rclick / click_on_up / icon_fit / render / usr`；单头文件定义，全文无 `#ifdef` 字段分支、无 `#pragma pack`（`block.h:1-320`）；kind 枚举追加在末段（`:35-41`）。未见跨 TU 布局错位历史通路。

**静态盲区（未排除，需活体）**

1. 两阶段销毁一帧宽限内，旧子树已摘树但未 sweep 回收；若有全局数组按旧 id 遍历即可触达——本轮菜单/桌面路径都在关闭/重建时重置了索引计数，未见残留遍历者。
2. 相邻 `.bss` 越界写覆盖全局 hook / `be` 指针：mc3 轮 `glo/ghi` 哨兵完好、`be` 合法；该形态仍需探针同时打指针与槽值（§15.3 残留项）。

### 16.3 两条方向优先级

- **term_t 方向静态证据更弱**：无越界写入通路、堆邻域 VA 段与现场不符、栈帧无第二个 PDE9 值、`term_t` 内无 fn 槽。
- **chrome/btable id 复用方向虽静态也未见 freed 块活遍历，但机制面最贴近现场**：单表共享 id 空间 + free 不覆槽 + alloc 才清零；野指从槽读出、eip 槽独有 PDE9 的形态与之相容。
- **建议先试**：旧源码 `0c0831e3` + 新构建对照（施工方已排 menu1），对照中重点盯 `PF:BTF/BTA` 同 id `free→realloc→使用` 配对、菜单行与桌面条目 id 是否交叉复用；term_t 方向排在其后，先在 `t_ring_push`/`t_insert` 加边界断言（不改产品逻辑），不先改代码。

## §17 假设排查：是不是 resume 上下文帧把 `fr->eip` 装进了 eip（而非 UI 槽位被写坏）

> **⚠ 结论已被 §22 推翻。** 本节 17.4 反证 #1「cs=8 与 ring3 帧不符」对本案无效：ring0 协作式切换经 `cpu_switch_to` 的 `ret` 恢复内核 eip 时，cs 本来就是 8（SEL_KCODE），不切 ring、不换 ss。§22 依据指令级追踪（对照 ISO 52ad9eea）重做：野 eip 是从上下文切换帧恢复的，不是间接调用槽。本节其余栈归属/帧形态记录保留作对照。

> 纯静态，不占 QEMU、不改代码。背景：§14 普查全内核仅 5 处会把 PDE9 区地址写进内核内存（`task.c:4136/3683` `fr->eip`、`vma_t.start/end`、`thr_stack_va/tls_va`、`fmap_t.start/end`）。本节排查一种更根本的可能：**野 eip 不是间接调用取槽，而是内核从保存的上下文帧 resume 时装入 `fr->eip`**。若成立，方向从「UI 槽位被写坏」变成「上下文帧被污染」。

### 17.1 两处 `fr->eip` 写入来源：是否只写内核 .text，有没有路径写用户区地址

| 写入点 | 帧内容 | 配对选择子 | 性质 |
|---|---|---|---|
| `task.c:3683`（线程创建 `thread_create`） | `fr->eip = entry`（用户入口） | `cs=SEL_UCODE=0x1B`、`ss=SEL_UDATA=0x23`、`esp=usp`、`gs=SEL_TLS`、`ring0=0`（`:3684-3689,3692`） | ring3 入口帧，挂在该任务自己的 kstack（`:3680`） |
| `task.c:4136`（进程 spawn，CE/ELF/PE） | `fr->eip = entry`（CE 映像基址 / ELF ASLR 滑址） | `cs=SEL_UCODE=0x1B`、`ss=SEL_UDATA=0x23`、`esp=usp`、`ds/es/fs/gs=SEL_UDATA`（`:4137-4141`） | ring3 入口帧，挂在 `task_kstacks[slot-1]`（`:4133,4152`） |

- **fork 帧克隆**：`posix_proc.c:125-127` `memcpy(cf, f, sizeof(*cf))` 保留父帧全部选择子（注释 :122-124 明确「TLS 描述符与选择子必须存活，归一化到 UDATA 会退化 ring3 resume」）；子帧 cs/ss 仍继承 ring3 值。
- **exec 换映像**：`posix_proc.c:137-155` 直接放弃旧 syscall 帧，`cpu_frame_resume(cur->ksp,…)` 走入口帧；不把旧用户 eip 留在 ring0 可恢复的帧里。
- **ring0 协作式切换帧**：`cpu_switch_to`（`cpu.s:179-185`）只存 callee-saved（edi/esi/ebx/ebp）+ 一个内核返回地址；idle 伪任务帧（`task.c:271`）压的是 `idle_main` 内核文本地址。ring0 帧里**不存在可被装成 eip 的用户槽**。
- **信号 / trampoline**：`task_signal`（`task.c:755-791`）只做状态迁移——SIGCONT 唤醒、SIGTSTP 挂起、SIGINT/TERM 走 `task_kill`，**不构造信号帧、不回写用户 eip**；`VS_EXIT_STUB` 退出 trampoline 压在**用户栈**上（`task.c:3676-3678, 4106`），不在内核帧内。
- **syscall/定时器帧**：`isr_syscall` 入口 `t->resume_frame=0`（`task.c:1660`）；`preempt_at_syscall_exit`（`:1630-1637`）与 `sched_timer_tick`（`:492-501`）保存的 ISR 帧仅在被中断者是 ring3 时参与换出（tick 判据 `(f->cs & 3)!=3` 直接返回，`:479-483`）；恢复一律走 `cpu_frame_resume` 的 `iretl`（`cpu.s:209-217`），cs/ss 从帧内恢复。
- **结论 1**：静态未见任何路径把 PDE9 用户区地址写进一个 **cs=8（ring0）** 的内核可恢复帧。用户 eip 只存在于 cs=0x1B 的 ring3 帧中，恢复方式是 iret 切回 ring3。

### 17.2 用 esp 反查栈归属（nm 区间对照）

nm 栈符号（`pf-bisect-20261213-1631-probe2/nm.txt`）：

| 符号 | 地址 | 区间 / 尺寸 | 来源 |
|---|---|---|---|
| `stack_bottom` / `stack_top` | `0x011d88a0` / `0x011dc8a0` | boot 主内核栈 16 KiB（`0x11d88a0–0x11dc8a0`） | `boot.s:24-26,51`；tasks[0] ring0 shell / kernel main 上下文 |
| `_task_kstacks` | `0x012e3b00` | 15 × 8 KiB，尾端 ≈ `0x01301b00` | `task.c:145`（`MAX_TASKS=16`） |
| `_idle_stack` | `0x01301b10` | 4 KiB，尾端 ≈ `0x01302b10` | `task.c:131` |
| `_idle_task_v` | `0x01302b20` | 伪任务控制块 | `task.c:131` 附近 |
| `_tasks` | `0x01303280` | 任务控制块数组 | `task.c` |

- 现场 esp：`0x011daa14`（1546 两轮）、`0x011dba14`（1631 menu3 `2612540c`、1654 mc3 menu2 `2612060c`）。
- 两者都落在 **boot 主内核栈** `[0x011d88a0, 0x011dc8a0)` 内；**不在** `_task_kstacks` 段，也**不在** `_idle_stack` 段。
- 若 eip 来自某任务的 `fr->eip` 恢复帧：esp 应等于该任务 kstack（`0x012e3b00+` 区间）或 idle 栈（`0x01301b10`），且 cs=0x1B、ss=0x23、帧内带用户 esp/ss 字。现场 esp 在 boot 栈、**cs=8=SEL_KCODE**、err=0、帧内无 ss/udata 字（ring0→ring0 不切栈，`cpu.h:35` 注释）。
- esp 两轮下移 `0x1000`（`011daa14→011dba14`）仍在 boot 栈内，与「探针加入后栈/布局位移」相容，不是任务切换换栈。

### 17.3 崩溃前串口调度痕迹核对

- `1631-probe2/menu3/p4c/serial-menu.log:1570-1590`（#PF 前 20 行）：仅 `PF:MC2`、`SURF:stat`、`GUI:frame n=181 us=10400`；**无** `[SCHED]`、`tid=`、`ksp=`、`switch_to`、任务唤醒/挂起输出。
- `1654-mc3/menu1|menu2|menu3/p4c/serial-menu.log`：`grep SCHED/ksp=/resume_frame/switch_to` 计数均为 0；menu2 崩溃 `2612060c`、esp=`011dba14`、cs=8（`:2000-2006`），帧结构与 menu3 同构。
- 口径限制：`CATOS_SPAWN_TRACE` 为编译期开关，`schedule_to` 的调度打印（`task.c:315-327`）默认关闭，因此「无调度日志」是**弱证据**，不能单凭它排除换任务；但 17.1 的 cs/帧类型与 17.2 的 esp 栈归属两项是硬反证。

### 17.4 结论

**未见 resume 通路。** 三条硬反证：

1. **cs 不符**：现场 `cs=8=SEL_KCODE`（ring0）；任何从 `fr->eip` 恢复的用户帧 cs 必为 `SEL_UCODE=0x1B`、ss=`SEL_UDATA=0x23`（`cpu.h:17-21`；`task.c:3684-3687,4137-4140`）。
2. **esp 栈归属不符**：现场 esp 在 boot 主内核栈，不在任务 kstack / idle 栈；resume 帧挂在被恢复任务自己的 kstack 上。
3. **帧形态不符**：ring0→ring0 帧不带用户 esp/ss 字；现场帧（§14.1、1631 menu3 SP dump）eip 槽之外无第二个 PDE9 值，返回字是 `_kb_getkey_timed+0x1a` 内核地址。

残留不确定：调度 trace 编译期关闭，无法用串口日志直接证明崩溃瞬间没发生过换任务；但若真是 resume 路径，cs/esp/帧形态三项至少应吻合其一，目前三项全部不符。方向上仍回到「ring0 内核间接调用经某槽取出 PDE9 野指」（§13/§15/§16 线索），**不支持**「上下文帧被污染后 resume 装错 eip」这一假设。

## §18 BLK_TEXT 绘制链路间接调用普查 + 故障注入规格

### 18.0 背景与判读修正

三次 BSOD 全部 `draw=6 kind=4`（第 6 个块 = BLK_TEXT）、`rnd=0`、`txtph=0`。

判读修正：`g_draw_id/g_draw_kind/g_draw_render` 在**默认绘制之后**才写（`paint.c:1422-1424`），`txt_draw_block` 是 BLK_TEXT 分支内部直画；因此 BSOD 的 `draw=6/kind=4` 只说明第 6 个 TEXT 块已画完并复位 render，崩溃发生在它之后。候选三段：

- **(i) 块尾巴**：`gui_hover_target()`（`paint.c:1433`）/ `gui_draw_border()`（`paint.c:1435`）；
- **(ii) 节点间裁剪/遍历**：`clip_with` 祖先链求交（`paint.c:1446`）、`CLIP_CHAIN_MAX=32` 局部链、`first_child/next_sibling` 子块遍历（`paint.c:1459-1465`）；
- **(iii) 下一节点默认绘制**：`body_fill`、`sh_paint` 阴影九宫、`txt_draw_block`、`gui_blit24/_scaled`、`icon_glyph_run`、块 `render` 回调；崩时 `g_draw_*` 仍停在第 6 块。

### 18.1 普查方法与区间

- 反汇编 `kernel_v25/build/kernel.pe`（`objdump -d -M intel`），按函数地址区间筛 `call*/jmp*`；源码侧核对 `paint.c`/`compose.c`/`input.c`/`render.c`、`textlayout`、font/glyph、blit、clip、`sh_paint`、`glass`、icon。
- 地址区间：内核代码/数据 `[0x1000000, _bss_end=0x01a300a8)`；PDE9 mmap/PIE 懒映射 `[0x2400000,0x2700000)`；KVHEAP `[0x18000000,0x1a000000)`；用户堆 `[0x2100000,0x2300000)`。

### 18.2 间接调用普查表

| # | asm 地址 | 函数 / 调用点 file:line | 槽字段偏移 | 槽名 | 写入者 / 时机 | 可达性 | 能否喂 PDE9 |
|---|---|---|---|---|---|---|---|
| 1 | `0x01081dc5` `call ebx` | `paint_node_body.part.0` / `paint.c:1426` | block `render` `0x1b0` | `b->render` | spec 镜像、各组件静态赋值；非毒化构建 `btable_free` 不清本槽，`alloc` memset 清零 | 绘制递归链直接可达 | 静态写入方全为内核静态 fn；PDE9 只可能来自相邻越界写 / 槽残留 |
| 2 | `0x0108434f` `call [ebx]`；`0x01084392`、`0x01084a51` `call eax` | `gui_frame_cb_tick` / `compose.c:105` | `frame_cb_t.cb`（`s_frame_cbs=0x01a11620`，偏移 0） | `s_frame_cbs[i].cb` | 仅 `browser.c:2265` 注册 `br_anim_frame_cb`（`0x010b6af0`）；`gui_frame_cb_reset` 清 active | 合成帧节拍路径，画帧后/前 | 同上，越界写或残留 |
| 3 | `0x01086a67` `call ds:0x01a1246c` | `gui_pump_input` / `input.c:622` | 全局 `key_hook` `0x01a1246c` | `key_hook`/`key_ud` | `gui_set_key_hook`；菜单/注册表/组件挂载，关闭置 0 | 键盘分发链，与现场 `ret=_kb_getkey_timed+0x1a` 同链 | 静态表派生；越界写才可能 |
| 4 | 全局 `wheel_hook` | `input.c:332` | 全局 `wheel_hook` | `wheel_hook`/`wheel_ud` | `gui_set_wheel_hook`；`registry.c:251` | 滚轮分发 | 同上 |
| 5 | 块交互槽 | `input.c:419/504` | `on_click` `0x188` | 块槽 | spec 镜像；菜单行/终端根/标题圆点 | 输入命中链（§13.2 #3） | 同 §13 |
| 6 | 块交互槽 | `input.c:417` | `on_dblclick` `0x198` | 块槽 | spec 镜像 | 输入命中链（§13.2 #4） | 同 §13 |
| 7 | 块交互槽 | `input.c:456/483/508` | `on_drag` `0x190` | 块槽 | spec 镜像；桌面图标拖拽 | 输入命中链（§13.2 #5） | 同 §13 |
| 8 | 块交互槽 | `input.c:528` | `on_rclick` `0x1a0` | 块槽 | 菜单行/FM 返回 | 输入命中链（§13.2 #6） | 同 §13 |
| 9 | `be->mouse_cursor` | `render.c:1690` | 后端 vtable `0x3c` | `be->mouse_cursor` | 后端静态表四选一；`con_gui_owned=1` 时 `render.c:1686` 早退 | `con_mouse_poll`，GUI 路径未必走到 | 静态后端表；`be` 指针自身 `.bss` 被踩一项未排除（§15） |
| 10 | `be->mouse_cursor_hide/show` | `render.c` con 路径 | 后端 vtable | 后端槽 | 同上 | con 路径 | 同上 |
| 11 | `0x01081c74` `jmp [eax*4+0x1180d60]` | `paint_node_body.part.0` | kind 分发表 `0x1180d60` | 编译期 `.rodata` 表 | 表项全为 `.text` 标签（`0x01081d60` 等），链接期固化，无运行期写入 | 绘制链 | **非喂入点**：表项不被堆数据改写 |

**未见间接调用段**（反汇编区间内无 `call*/jmp*`，全部为直接调用静态函数 + 位图/数组指针解引用）：

- 文本/字形：`txt_draw_block` `0x010cc260`、`txt_draw_block_lr` `0x010cbc50`、`draw_glyph` `0x010cbb20`、`icon_glyph_run` `0x010cc840`、`render_font_glyph` `0x01019fe0`、`render_font_hz` `0x0101a000`；
- 阴影九宫：`sh_paint` `0x010d2dd0`；
- 合成/毛玻璃：`glass_apply` `0x010d5600`；
- blit/填充：`gui_blit24` `0x010817e0`、`gui_blit24_stride` `0x01081620`、`gui_blit24_scaled` `0x01081810`、`body_fill` `0x010800e0`、`body_border.part.0` `0x01080c10`；
- 裁剪/遍历：`clip_with`、`gui_eff_clip`、`first_child/next_sibling` 链——纯指针走链，无 fn 槽。

**普查条数**：可达间接调用/跳转点 **11 个**（块 render 1、帧回调 1、全局钩子 2、块交互槽 4、后端 vtable 3）；另静态 kind 分发表 1 个（不可污染，单列）；6 段直画/合成/裁剪路径未见间接调用。

### 18.3 嫌疑排序（前 3）

**第一嫌疑：块 `render` 槽（`paint.c:1426`，`0x1b0`）。** ⚠️ 已被 §19.1 反证降级：`rnd=0` 排除"经 render 槽野跳"，本项仅当现场 `rnd≠0` 时重新成立。

理由：① 就在绘制递归链上，是 (iii) 本块/下一节点自绘唯一的间接调用取槽；② 现场形态 `eip==cr2==PDE9`、`cs=8`、`err=0` 正是"经槽取到野指直接跳取指"的形态，与数据指针解引用 fault（`eip` 留内核 `.text`）不同；③ 非毒化构建 free 不清本槽，块 id 复用后 stale 槽别名是最现实的残留途径（§16 btable 方向）。`rnd=0` 已排除毒化值 `0xB10CDF00`，但 PDE9 残留/越界写未排除。

若该槽被写成 PDE9：崩溃前串口最后一条 `GUI:frame` 停在该块；`eip=cr2=0x2612xxxx`；`g_draw_id=该块 id`、`g_draw_kind=该块 kind`、`g_draw_render=PDE9 槽值`（探针打印瞬间）；`txtph` 取决于崩块是否文本块，TEXT 块为 0。

**第二嫌疑：帧回调 `s_frame_cbs[i].cb`（`compose.c:105`，`0x01a11620`）。**

理由：合成帧提交期间接调用，槽在 `.bss` 静态数组，此前 `PF:CALL/PF:HOOK` 均未覆盖；注册方当前仅 `br_anim_frame_cb`（browser 动画），若该槽被相邻越界写覆盖成 PDE9，调用即野跳。排第二：调用点在 `gui_frame` 帧节拍，不在 paint 递归内部；现场 `g_draw` 停在第 6 块更像 paint 链内崩溃。

若该槽被写成 PDE9：`eip=cr2=0x2612xxxx`；串口最后可见帧节拍统计；`g_draw_*` 停在上一帧最后一块（`draw=6 kind=4`）；崩溃与具体块 kind 无关。

**第三嫌疑：全局 `key_hook`（`input.c:622`，`0x01a1246c`）。**

理由：现场返回字 `_kb_getkey_timed+0x1a`、`cs=8` 都在键盘分发栈；`key_hook` 是该栈上唯一间接调用。排第三：它不在纯绘制链，且 `PF:HOOK` 探针已在入口留档；若槽坏，崩溃前应有按键事件（Alt+T 开终端），串口能看到 code/ud。

若该槽被写成 PDE9：`eip=cr2=0x2612xxxx`；打印 code/ud；`ud` 应为 `term_t*`（KVHEAP `0x18000000+`）或块 id；`g_draw_*` 不受绘制流程维护，残留上一块值。

### 18.4 (i)/(ii)/(iii) 三层判读对照表

| 层 | 触发位置 | 链上是否有间接调用 | eip 落点 | cr2 | eip==cr2? | `g_draw_id/kind/render` | 串口最后可见 | 现场吻合度 |
|---|---|---|---|---|---|---|---|---|
| **(i) 第 6 块尾巴** | `gui_hover_target()` `paint.c:1433`（只读全局）/ `gui_draw_border()` `paint.c:1435` | 无 | 若指针被踩致数据解引用，`eip` 留内核 `.text`（`0x01081xxx` paint 区） | PDE9 | **否** | 第 6 块 id、`kind=4`；render 回调后已复位 0 | hover/border 描边相关 | 现场 `eip==cr2` **不吻合** |
| **(ii) 节点间裁剪/遍历** | `clip_with` `paint.c:1446`、祖先链 32 指针、子块链 `1459-1465` | 无（纯指针走链） | 数据解引用 fault，`eip` 内核 `.text`（`paint_node_r` `0x01082600` 区间） | PDE9 | **否** | 停在上一块；无新块打点 | 无新块绘制痕迹 | **不吻合** |
| **(iii-a) 下一节点·块 render 回调** | `paint.c:1426` 经槽间接 call | **有** | `eip=cr2=PDE9` | PDE9 | **是** | 下一节点 id/kind（可能非 TEXT）；render=槽值 | 新块打点前野跳 | **吻合** |
| **(iii-b) 下一节点·直画** | blit / icon / glyph / shadow / glass | 无 | 源位图/像素指针解引用，`eip` 内核 `.text`（`0x010816xx` / `0x010cc8xx` / `0x010d2dd0` / `0x010d5600` 区间） | PDE9 | **否** | 下一节点 id/kind | 直画段痕迹 | **不吻合** |

现场（`eip==cr2==2612xxxx`、`cs=8`、`err=0`、`kind=4`、`draw=6`）与 **(iii-a)** 吻合；(i)/(ii)/(iii-b) 都是 `eip≠cr2` 的数据 fault。

### 18.5 故障注入规格（兜底：同型复现 `mouse_cursor` 槽）

目的：在 `con_mouse_poll` 第 N 次调用把 `be->mouse_cursor` 临时换成 `0x2612xxxx`，验证"槽坏了长这样"；注入只作用于本函数局部变量，**绝不写回静态后端表**。

- 守卫：编译期开关 `CATOS_PF_INJECT`；次数宏 `PF_INJECT_N`；注入值 `PF_INJECT_ADDR`（默认 `0x26120000u`）。默认构建不启用。
- 插入点：`render.c:1690`，`if (be->mouse_cursor) be->mouse_cursor(e.x, e.y, 1);` 替换为局部快照注入骨架：

```c
if (be->mouse_cursor) {
#ifdef CATOS_PF_INJECT
    static int pf_inject_n = 0;
    void (*pf_cur)(int, int, uint8_t) = be->mouse_cursor;   /* 局部快照，不写回 be 表 */
    if (++pf_inject_n >= PF_INJECT_N)
        pf_cur = (void (*)(int, int, uint8_t))(uintptr_t)PF_INJECT_ADDR;
    pf_cur(e.x, e.y, 1);
#else
    be->mouse_cursor(e.x, e.y, 1);
#endif
}
```

**作用域/恢复**：`pf_cur` 为函数内局部指针；`be` 静态后端表的 `mouse_cursor` 槽全程保持原值，注入不写回；函数返回局部销毁即恢复。注入路径不另做间接调用之外的语义改动。

**同型判据**（对照真实现场 1654 轮 `esp=011dba14`）：

- 期望：`eip==cr2==PF_INJECT_ADDR(0x2612xxxx)`、`err=0`、`cs=8(SEL_KCODE)`。
- **关键**：`esp` 应≈真实现场 `011dba14`（同一 `con_mouse_poll`→鼠标槽调用深度）。若 `esp` 不一致（差一帧/一个调用深度），说明真实崩点不在这个调用；注入只能证明"此槽坏了会长这样"，**不能反推根因**。
- 同时核对栈上返回字：注入帧返回字应落在 `con_mouse_poll` 调用者链；真实现场返回字为 `_kb_getkey_timed+0x1a`。

**形态不符的三种解释与区分**：

1. **槽不在路径上**：GUI 路径 `con_gui_owned=1` 早退（`render.c:1686`），`mouse_cursor` 根本未被调。区分：看注入轮串口 `PF:MC2 own` 值与 `pf_inject_n` 是否累计到 N；`own=1` 即未走到，注入不会触发。
2. **调用深度不同**：注入走 `con_mouse_poll` 内直接 call，真实崩点在更深/更浅帧。区分：对照 `esp` 栈地址与栈上返回字序列；注入帧返回字必须与现场 `_kb_getkey_timed+0x1a` 同链才算同型。
3. **注入时机晚于真实触发点**：真实在菜单/键盘分发早期已崩，注入等到第 N 次 poll 才触发，彼时布局/帧号已变。区分：对照崩溃前 `GUI:frame n`、菜单行号与真实现场（`1631-probe2/menu3/p4c/serial-menu.log:1565-1597`；`1654-mc3/menu2/p4c/serial-menu.log:2000-2006`）。

### 18.6 PF:TXT 探针规格（前 3）

硬约束：只打不 abort；不改控制流语义；不改断言阈值；不改 `QEMU_MEM` 默认；探针自身不引入新的间接调用（区间外只打印返回地址，不跳）。

**TXT-1 render 槽**

- 插入点：`paint.c:1426`，`if (b->render) b->render(b->id);` 之前（`PF_CHK_CALL` `1425` 之后）。
- 片段：

```c
{
    uint32_t rv = (uint32_t)(uintptr_t)b->render;
    ser_write("PF:TXT slot=render id="); ser_hex("", b->id);
    ser_write(" kind="); ser_hex("", b->kind);
    ser_write(" val="); ser_hex("", rv);
    ser_write(" ret="); ser_hex("", (uint32_t)(uintptr_t)__builtin_return_address(0));
    if (rv < 0x1000000u || rv >= (uint32_t)_bss_end) ser_write(" BAD");
    ser_write("\n");
}
```

- 字段：槽名 render / 值 / 所属块 id、kind / 返回地址。
- 命中：val 落在 PDE9 `[0x2400000,0x2700000)` 或 KVHEAP，行尾 `BAD`。排除：`val=0` 或内核 `[0x1000000,_bss_end)`。

**TXT-2 帧回调**

- 插入点：`compose.c:105`，`s->cb(s->usr, s->frames, elapsed * 10u);` 之前。
- 片段：

```c
{
    uint32_t cv = (uint32_t)(uintptr_t)s->cb;
    ser_write("PF:TXT slot=fcb idx="); ser_hex("", (uint32_t)(s - s_frame_cbs));
    ser_write(" val="); ser_hex("", cv);
    ser_write(" usr="); ser_hex("", (uint32_t)(uintptr_t)s->usr);
    ser_write(" ret="); ser_hex("", (uint32_t)(uintptr_t)__builtin_return_address(0));
    if (cv < 0x1000000u || cv >= (uint32_t)_bss_end) ser_write(" BAD");
    ser_write("\n");
}
```

- 字段：槽名 fcb / 槽位序号 / 值 / usr / 返回地址。
- 命中：val 落 PDE9。排除：`cv=0` 或内核文本区间（`br_anim_frame_cb=0x010b6af0`）。

**TXT-3 key_hook**

- 插入点：`input.c:622`，`if (key_hook(k, key_ud)) k = -1;` 之前（`PF:HOOK` `612-621` 已有留档，TXT-3 补返回地址与 ud 区间）。
- 片段：

```c
{
    uint32_t fn = (uint32_t)(uintptr_t)key_hook;
    ser_write("PF:TXT slot=keyhook code="); ser_hex("", (uint32_t)k);
    ser_write(" val="); ser_hex("", fn);
    ser_write(" ud="); ser_hex("", (uint32_t)(uintptr_t)key_ud);
    ser_write(" ret="); ser_hex("", (uint32_t)(uintptr_t)__builtin_return_address(0));
    if (fn < 0x1000000u || fn >= (uint32_t)_bss_end) ser_write(" BAD");
    ser_write("\n");
}
```

- 字段：槽名 keyhook / 键码 / 值 / ud / 返回地址。
- 命中：fn 落 PDE9。排除：`fn=0` 或内核静态表函数；`ud` 合法区间（KVHEAP 或块 id）。

## §19 机制 B：栈返回地址被局部缓冲写穿的定向静态核查

### 19.1 先确认反证：render 槽野跳被 `rnd=0` 排除

`paint.c:1422-1427` 序列（三值均 volatile）：

```c
g_draw_id = (uint32_t)b->id;
g_draw_kind = (uint32_t)b->kind;
g_draw_render = (uint32_t)(uintptr_t)b->render;
PF_CHK_CALL("render", b->render, b->id);
if (b->render) b->render(b->id);
g_draw_render = 0;
```

若崩溃发生在"经被写坏的 `b->render` 槽跳飞"，故障点在 `1426`，`1427` 的复位尚未执行，`g_draw_render` 必然保留那个野值，BSOD 应打印 `rnd=0x2612xxxx`。三轮现场（mc3 menu2 `2612060c`、window1 `2612310c`、1631 menu3 `2612540c`）全部 `rnd=0`，因此 **"崩在块 render 回调"被排除**。§18.3 第一嫌疑降级为对照项：仅当某次现场 `rnd≠0` 时该槽才重新成立。

注意：`rnd=0` 不排除其他槽——帧回调（`compose.c:105`）、`key_hook`（`input.c:622`）都在 `1427` 复位之后被调，此时 `g_draw_render` 已归 0，`rnd=0` 与这些槽野跳相容。

### 19.2 机制 B 描述与可证伪判据

**B**：某函数帧内的定长局部缓冲写穿，覆盖栈上返回地址；`ret` 弹出 PDE9 值 → `eip=cr2=PDE9`、`err=0`、`cs=8`、`rnd` 保持 0，与现场形态吻合。

判据（若为 B，崩点栈帧应满足）：

1. 栈顶 `esp-4`（被 `ret` 弹出的坏返回地址槽）应为 PDE9 值；其上方字（调用者保存 ebp / 上层 RA）应为合法内核返回地址 `[0x1000000, _bss_end)`。
2. BSOD 24 字栈 dump 应在栈顶附近见到**第二个 PDE9**（除 trap eip 槽外）。
3. 坏 RA 所在帧必须是包含该越界缓冲的函数；现场返回字链为 `_kb_getkey_timed+0x1a`（`keyboard.c`），该帧的局部变量须是可写穿的数组。

现状对照：§14 两份 poison-off 现场的 24 字帧解析，除 trap eip 槽外**未见第二个 PDE9 值**——B 被弱反证；但当时 dump 是否从 `esp` 顶部连续打全需复核，若漏打栈顶，结论不能坐实。

### 19.3 BLK_TEXT 链局部缓冲普查

| # | 位置 file:line | 缓冲 / 大小 | 写入函数 | 边界检查 | 能否穿到 RA |
|---|---|---|---|---|---|
| 1 | `textlayout.c:285` | `atom_t at[MAX_ATOM=256]` | `txt_measure_w` → `build_atoms` | `build_atoms` 循环 `n < maxa` 守卫（`textlayout.c:113`） | 否，有界 |
| 2 | `textlayout.c:300 / 488 / 539` | `txt_line_t la[MAX_LINE=8]` | `txt_wrapped_h` / `txt_draw_block_lr` / `txt_probe_layout` → `layout_core` | `layout_core` 写 `outsz`，`li < max_lines ≤ 8`（`textlayout.c:157,161`） | 否，有界 |
| 3 | `textlayout.c:140,143` | `scratch_at[256]` / `scratch_rec[8]` | `layout_core` | **静态全局**，不占栈 | 否（非栈） |
| 4 | `textlayout.c:431` | `uint8_t b8[16]` | `draw_line` ← `f8_ascii_bold` | 8×8 字模 = 16B，大小匹配 | 否 |
| 5 | `paint.c:789` | `char nb[12]` | `p_ser_dec` | 十进制数字 ≤10 位 + 符号 | 否 |
| 6 | `glass.c:54` / `render_surf.c:83` / `blkgen.c:12` / `input.c:21,570` / `compose.c:348` | `char b[12]` / `nb[12]` / `buf[12]` | 十进制序列化辅助 | 无 `sprintf/strcpy`，逐位入缓冲，≤10 位 | 否 |
| 7 | `render.c:1654` | `uint8_t tmp[4]` | 终端行文本拼装 ← `utf8_encode_cp` | UTF-8 最长 4B，循环按返回码 `k` 界 | 否 |
| 8 | `term.c:225,230` | `char cap[2048]` + `char pwd[FS_PATH_MAX]` | `t_exec_line` ← `shell_ssh_exec_line(line, cap, sizeof(cap))` / `fs_pwd(pwd, sizeof(pwd))` | 写出端 `n > outmax-1` 截断（`shell.c:4299` 区）；**属命令执行分支，不在开终端/绘制链** | 否（不在现场链路；§16 同向排除 term_t 缓冲） |
| 9 | `shell.c:328,364,370,384` | `l1[96]/l2[192]`、`seg[64]`、`line[160]/[128]` | shell pager / help 文本 shell | 文本 shell 路径，不在 GUI 键盘/绘制链 | 否（不在现场链路） |
| 10 | `icons.c:207` | `struct {…} tab[]` | `icon_for_entry` | 元素数定长，循环 `sizeof(tab)/sizeof(tab[0])` | 否 |
| 11 | `shadows.c:25,26` / `glass.c:214` | `sh_corner/sh_edge`、`keep[]` | 阴影/玻璃槽表 | **静态全局**，不占栈 | 否（非栈） |

普查结论：绘制链与键盘链上**未见可写穿到返回地址的定长局部缓冲**。链上局部数组要么有界（#1/#2/#4/#7），要么是 ≤12B 的数字序列化缓冲（#5/#6）；最大局部缓冲 `cap[2048]`（#8）在命令执行分支，不在现场链路上。全链未检出 `memcpy/strcpy/strcat/sprintf/memmove` 类无界串写（paint/textlayout/icons/shadows/glass/render_surf/blkgen 均为 0 命中）。

### 19.4 栈几何与高水位判断

- 现场 `esp=011dba14`；boot 主内核栈区间 `0x011d88a0–0x011dc8a0`（16KB，`boot.s:24-26`）；水位距栈底 `0x3174 ≈ 12.6KB`，距栈顶 `0x0c8c ≈ 3.2KB`。
- 帧内布局：局部缓冲在帧低地址侧，返回地址在帧高地址侧（高于 saved ebp）。缓冲写穿到 RA，须先越过 saved ebp（4B）再覆盖 RA（4B），至少需 8B 量级的额外越界；链上候选缓冲要么有界、要么不在链上，不具备这个量级。
- 现场返回字链为 `_kb_getkey_timed+0x1a`；`kb_getkey_timed`（`keyboard.c`）帧内局部仅 `deadline / s / sc / k / c` 标量，**无任何数组**，不具备写穿条件。

### 19.5 折行 / 省略路径越界专项（文本块宽高小于字形）

- `txt_draw_block_lr`：`avail = b->w - l_inset - r_inset`，钳到 `≥1`（`textlayout.c:489-495`）；`layout_core` 按 `avail` 折行，省略号 `"..."` 在 `draw_line` 尾部追加（`textlayout.c:478-484`）。
- 像素落点：`draw_glyph` → `blk_cov` 先做块矩形钳制（`paint.c:1051-1053`：`x < b->x || y < b->y || x >= b->x+b->w || y >= b->y+b->h` 返回 0）；块外像素 `cov=0`，`blend_px` 直接跳过（`paint.c:567`）。即使文本块宽高小于实际字形，越界像素也不写后缓冲，更不写栈。
- 未见折行/省略路径对栈或块缓冲越界写。残留风险在后端后缓冲（`clip_putpx` / `gfx24_getpx`）自身边界守卫；那属于数据指针解引用 fault（`eip` 留内核 `.text`、`eip≠cr2`），与现场 `eip==cr2` 形态不符。

### 19.6 §19 结论

- **B（栈返回地址被局部缓冲写穿）静态不成立**：链上无可写穿的局部缓冲；`kb_getkey_timed` 帧无数组；现有栈 dump 未见第二个 PDE9。
- **最可能写穿点**：未在绘制/键盘链上定位到；唯一大缓冲 `term.c:225 cap[2048]` 属命令执行分支，排除（与 §16 同向）。
- **一句结论**：现场 `eip==cr2` 的取指野跳，更符合机制 A——某尚未普查到的间接 `call/jmp` 槽（hover 尾巴、父链遍历/裁剪、下一节点默认绘制）被写成 PDE9；机制 B 降为低优先，留待下次 BSOD 把栈 dump 从 `esp` 顶部连续打全，核对 `esp-4` 是否为 PDE9。

## §20 TB 内联间接跳转清单 + TB→符号判读表

### 20.0 证据前提与版本口径

- 新事实：探针版 4/4 不崩、探针关对照版 1/1 崩（eip=cr2=2612510c、esp=011daa14、err=0、cs=8、draw=6 kind=4 rnd=0）。**插桩会掩蔽缺陷（BSS/时序变化），"插桩后不崩"不是干净信号**；野值位于 SP6=esp+0x18（trap frame eip 槽），esp-4 不是 PDE9，已排除"顶层 ret 弹出被写坏返回地址"（§19）。
- 版本口径（已更正）：崩溃对照 PE 留存在对照树 `/home/user/work/wt-pf-ctrl/kernel_v25/build/kernel.pe`，sha256 前缀 `ef90781d4548f660`（完整 `ef90781d4548f660a42eb61229403f7d012f1bf1484ec38582617402cea2ec86`），md5 `4a434f00fe1161f23003203915761a1f`（另一哈希，勿混），对应对照 ISO 52ad9eea、commit `4827551e`。**§20.1-B 正式表按这份 PE 重算，地址与 trace 对齐**；可 grep 清单见 `artifacts/pf/trace-symbols-ef90781d.txt`。
- 旧表（§20.1-A）基于工作树构建 `v2.82-1070-gc82df517`，PE md5 `71b8b21d9c220548e204eb3c0872899d`，相对 ef90781d 地址漂约 `0x400`。**该表仅留作漂移对照，禁止用于 trace 归位。**

### 20.1-A 间接跳转清单（基于 c82df517，仅供漂移对照，勿用于 trace 归位）

普查对象：`paint_node_r`、`paint_node_body`、`gui_hover_target`、裁剪/遍历循环，及其相邻的文本/字形/图标/阴影/玻璃/blit/输入分发/后端路径。除源码函数指针外，一并纳入编译器生成的 switch 表、tail-call、`ret→jmp*` 优化点。

**A. 绘制递归/body（`_paint_node_body.part.0` `0x01081bd0`）**

| # | 地址 | 指令 | 槽/来源 | 说明 |
|---|---|---|---|---|
| A1 | `0x01081d24` | `jmp DWORD PTR [eax*4+0x11810e0]` | kind 分发表 | 编译期 `.rodata` 表，表项全为 `.text` 静态标签（`0x01081e10` 等），链接期固化，堆越界写不到表项；脏的只能是表索引 kind，越界下标会落到其他 rodata 静态地址，**取不到 PDE9** |
| A2 | `0x01081e75` | `call ebx` | 块 `render` 槽（block `0x1b0`，`paint.c:1431`） | §19.1 已由 `rnd=0` 降级为对照项，仅当现场 `rnd≠0` 复活 |

**B. 输入分发链（`_gui_pump_input` `0x01086a00` / `_gui_inject_key` `0x01087150` / `on_wheel` `0x010860e0` 等）**

| # | 地址 | 指令 | 槽/来源 |
|---|---|---|---|
| B1 | `0x01086c67` | `call DWORD PTR ds:0x1a1252c` | 全局 `key_hook`（`0x01a1252c`），pump 路径 |
| B2 | `0x01087201` | `call DWORD PTR ds:0x1a1252c` | 全局 `key_hook`，inject 路径 |
| B3 | `0x010861bc` | `call eax` | 块交互槽（`on_wheel/on_press` 区） |
| B4 | `0x01086266` | `call ecx` | 块交互槽（`on_right_press` `0x01086230` 区） |
| B5 | `0x010862ca` | `call edx` | 块交互槽（`on_release` `0x01086280` 区） |
| B6 | `0x0108642f` | `call ebp` | 块交互槽（`on_press` `0x01086440` 区） |
| B7 | `0x01086664` | `call eax` | 块交互槽（拖拽/点击链） |
| B8 | `0x0108686f` | `call esi` | 块交互槽（拖拽/双击链） |

> B3–B8 寄存器与源码槽位（`on_click 0x188 / on_drag 0x190 / on_dblclick 0x198 / on_rclick 0x1a0 / wheel_hook`）的精确对应见 §13.2；调用前由 `btable_get` 解析块，槽值静态写入方均为内核静态函数。

**C. 后端 vtable（con 路径，`con_gui_owned=1` 时早退，GUI 路径未必走到；§15）**

| # | 地址 | 指令 | 槽/来源 |
|---|---|---|---|
| C1 | `0x01015222` | `call DWORD PTR [eax+0x38]` | `paint` 后端槽 |
| C2 | `0x0101615c` | `call DWORD PTR [ebx+0x24]` | `redraw_all` 后端槽 |
| C3 | `0x0101624f` | `call DWORD PTR [edi+0x20]` | `switch_backend` 槽 |
| C4 | `0x01016252` | `call DWORD PTR [ebx+0x1c]` | `switch_backend` 槽 |
| C5 | `0x01016358` | `call DWORD PTR [edi+0x1c]` | `switch_backend` 槽 |
| C6 | `0x01016789` | `call DWORD PTR [eax+0x24]` | `con_repaint_frame` 槽 |
| C7 | `0x01016f80` | `call DWORD PTR [esi+0x24]` | `render_init` 槽 |

**D. 帧回调（`gui_frame_cb_tick` 被内联进 `_gui_frame` `0x01084370`，源行 `compose.c:105`）**

| # | 地址 | 指令 | 槽/来源 |
|---|---|---|---|
| D1 | `0x0108454d` | `call edx` | `s_frame_cbs[i].cb`（帧回调槽，`s_frame_cbs=0x01a116e0`） |
| D2 | `0x01084594` | `call eax` | 帧节拍/后端刷新槽（`_gui_frame` 内联路径） |
| D3 | `0x01084c51` | `call eax` | 帧节拍/后端刷新槽（`_gui_frame` 内联路径） |

**E. 相邻布局/角色 switch 表（遍历链邻接，非直画）**

| # | 地址 | 指令 | 符号 |
|---|---|---|---|
| E1 | `0x0107cef5` | `jmp DWORD PTR [eax*4+0x118108c]` | `_layout_node.part.0` |
| E2 | `0x0107e187` | `jmp DWORD PTR [eax*4+0x11810c0]` | `_role_token` |
| E3 | `0x0107c6e5` | `jmp DWORD PTR [edx*4+0x1181034]` | `_leaf_natural_w` |
| E4 | `0x0107c76e` | `jmp DWORD PTR [eax*4+0x1181060]` | `_leaf_natural_h` |

**F. 未见间接跳转的段**（反汇编区间内无 `call*/jmp*`，仅直接调用静态函数 + 位图/数组指针解引用）：`paint_node_r` `0x010826b0–0x01082af0`、`gui_hover_target` `0x01086990`、`gui_eff_clip` `0x0107dc80`、`clip_chain` `0x0107ec40`、`body_fill` `0x01080190`、`body_border` `0x01080cc0`、`gui_blit24/stride/scaled`、`txt_draw_block_lr/block`、`draw_glyph`、`icon_glyph_run`、`sh_paint`、`glass_apply`。

**计数（旧 c82df517 表）**：`jmp *` **5** 条（A1、E1–E4）；`call *` **19** 条（A2、B1–B8、C1–C7、D1–D3）；合计 **24** 条。本编译（gcc -O2）未把任何 `return fnptr` 尾调用优化成 `jmp *`；尾调用均落成直接 `jmp 010xxxx`。

### 20.1-B 间接跳转清单（正式，基于 ef90781d 对照 PE）

普查对象：`paint_node_r`、`paint_node_body(.part.0)`、`gui_hover_target`、`gui_pump_input/inject_key`、`on_press/release/wheel/drag/right_press`、帧回调、后端 vtable、相邻布局/角色 switch 表。除源码函数指针外，一并纳入编译器生成的 switch 表、tail-call、`ret→jmp*` 优化点。

**版本事实**：`_paint_node_body` @ `0x010824c0` 是薄壳（判空/可见性检查后落入实体），实体在 `_paint_node_body.part.0` @ `0x010816f0`；**不要把薄壳地址当崩点**。

**A. 绘制 body / 帧回调**

| # | 地址 | 符号 | 指令 | 槽/来源 |
|---|---|---|---|---|
| A1 | `0x01081844` | `_paint_node_body.part.0` | `jmp [eax*4+0x1180580]` | kind 分发表，.rodata 静态标签，越界下标落其他静态地址，取不到 PDE9 |
| A2 | `0x0108197f` | `_paint_node_body.part.0` | `call eax` | 块 render 槽（block `0x1b0`）；现场 `rnd=0` 已降级对照项，仅当新现场 `rnd≠0` 复活 |
| A3 | `0x01082de0` | `_framelog_rects` | `call esi` | 诊断日志钩子（framelog） |
| A4 | `0x01083e8f` | `_gui_frame` | `call [ebx]` | `s_frame_cbs[i].cb` 帧回调槽 |
| A5 | `0x01083ed2` | `_gui_frame` | `call eax` | 帧节拍/后端刷新槽（内联路径） |
| A6 | `0x01084591` | `_gui_frame` | `call eax` | 帧节拍/后端刷新槽（内联路径） |

**B. 输入分发链（pump / inject / press / release / wheel / drag / right）**

| # | 地址 | 符号 | 指令 | 槽/来源 |
|---|---|---|---|---|
| B1 | `0x01086396` | `_gui_pump_input` | `call eax` | 全局 `key_hook`（`0x1a1146c`），pump 路径 |
| B2 | `0x01086896` | `_gui_inject_key` | `call eax` | 全局 `key_hook`，inject 路径 |
| B3 | `0x01085a9b` | `_on_wheel` | `call eax` | 全局 `wheel_hook`（`0x1a11464`） |
| B4 | `0x010854df` | `_on_drag_move.part.0` | `call eax` | 块 `on_drag` 槽 |
| B5 | `0x01085658` | `_on_drag_move.part.0` | `call eax` | 块 `on_drag` 槽 |
| B6 | `0x01085b16` | `_on_right_press` | `call ecx` | 块 `on_rclick` 槽 |
| B7 | `0x01085b78` | `_on_release` | `call edx` | 块 `on_click/on_release` 槽 |
| B8 | `0x01085c5a` | `_on_release` | `call ecx` | 块 `on_click/on_release` 槽 |
| B9 | `0x01085e94` | `_on_press` | `call eax` | 块 `on_click` 槽 |
| B10 | `0x0108602a` | `_on_press` | `call eax` | 块 `on_click` 槽 |

> 块槽偏移（HEAD `block.h`）：`on_click 0x188 / on_drag 0x190 / on_dblclick 0x198 / on_rclick 0x1a0 / render 0x1b0 / usr 0x1b8`。槽值静态写入方均为内核静态函数。

**C. 后端 vtable / con 路径（`con_gui_owned=1` 时早退，GUI 路径未必走到；§15）**

| # | 地址 | 符号 | 指令 | 槽/来源 |
|---|---|---|---|---|
| C1 | `0x01015212` | `_paint` | `call eax` | 后端绘制钩子（寄存器间接） |
| C2 | `0x01015222` | `_paint` | `call [eax+0x38]` | 后端 vtable 槽 `+0x38` |
| C3 | `0x0101523a` | `_paint` | `call eax` | 后端绘制钩子（寄存器间接） |
| C4 | `0x01015250` | `_paint` | `call eax` | 后端绘制钩子（寄存器间接） |
| C5 | `0x0101607c` | `_redraw_all.part.0` | `call [ebx+0x24]` | 后端 vtable 槽 `+0x24` |
| C6 | `0x0101616f` | `_switch_backend` | `call [edi+0x20]` | 后端 vtable 槽 `+0x20` |
| C7 | `0x01016172` | `_switch_backend` | `call [ebx+0x1c]` | 后端 vtable 槽 `+0x1c` |
| C8 | `0x01016268` | `_switch_backend` | `call [edi+0x1c]` | 后端 vtable 槽 `+0x1c` |
| C9 | `0x01016699` | `_con_repaint_frame` | `call [eax+0x24]` | 后端 vtable 槽 `+0x24` |
| C10 | `0x01016e88` | `_render_init` | `call ds:0x11c7244` | 全局初始化钩子 |
| C11 | `0x010199ed` | `_con_mouse_poll` | `call eax` | `be->mouse_cursor` 类（`be+0x3c` 取出后间接调用） |
| C12 | `0x01019c77` | `_con_mouse_poll` | `call esi` | be 第二个鼠标钩子 |

**D. 相邻布局/角色 switch 表（遍历链邻接，非直画）**

| # | 地址 | 符号 | 指令 |
|---|---|---|---|
| D1 | `0x0107c205` | `_leaf_natural_w` | `jmp [edx*4+0x11804c0]` |
| D2 | `0x0107c28e` | `_leaf_natural_h` | `jmp [eax*4+0x11804ec]` |
| D3 | `0x0107ca15` | `_layout_node.part.0` | `jmp [eax*4+0x1180518]` |
| D4 | `0x0107dca7` | `_role_token` | `jmp [eax*4+0x1180560]` |
| D5 | `0x01086f9c` | `_shell_app_launch` | `jmp [eax*4+0x1183540]`（shell 启动表，非绘制链） |

**E. 未见间接跳转的段**（反汇编区间内无 `call*/jmp*`，仅直接调用静态函数 + 位图/数组指针解引用）：`_paint_node_r` `0x01082140`、`_gui_hover_target` `0x01086150`、`_gui_eff_clip` `0x0107d7a0`、`_body_fill` `0x0107fcb0`、`_body_border.part.0` `0x01080cc0`、`_gui_blit24_stride` `0x010811f0`、`_gui_blit24` `0x010813b0`、`_gui_blit24_scaled` `0x010813e0`、`_draw_glyph` `0x010cbd20`、`_txt_draw_block_lr` `0x010cbed0`、`_txt_draw_block` `0x010cbb00`、`_icon_glyph_run` `0x010cc0e0`、`_sh_paint` `0x010d2670`、`_glass_apply` `0x010d4ea0`。

**计数（ef90781d 正式表）**：`jmp *` **6** 条（A1、D1–D5）；`call *` **27** 条（A2–A6、B1–B10、C1–C12）；合计 **33** 条崩溃可达链间接跳转/调用。

### 20.2 TB → 符号判读表

拿到 `-d exec,int,in_asm` trace 后，按最后一个 TB 的地址区间定位符号（ef90781d 符号区间见 20.1-B 表尾与 `trace-symbols-ef90781d.txt`；旧 c82df517 漂移参考见 20.1-A），按下表分流：

| 最后 TB 落在 | 崩点操作类别 | 下一步先看的字段 |
|---|---|---|
| `_paint_node_body.part.0` / `_body_fill` / `_body_border` | 某块的默认绘制（填充/描边/圆角） | `g_draw_id/g_draw_kind/g_draw_render`；块 `kind`；`bg/fg` 令牌；块 `buf` 指针 |
| `_paint_node_r` | 递归遍历 / 裁剪帧保存还原 | 父链 `first_child/next_sibling`；`g_clip` 矩形；`overflow` 标志；栈深 |
| `_txt_draw_block_lr` / `_txt_draw_block` / `_draw_glyph` | 文本/字形位图落点 | `g_txt_phase`(1 进/2 折行/4 逐行后)；块 `w/h/avail`；字形源指针；行宽 |
| `_icon_glyph_run` | 图标位图 run | `ICON_GLYPH` 索引；`scale`；`x/y`；目标块 id |
| `_sh_paint` | 阴影九宫源位图/缩放 | `pad` 档；源位图指针；块 `w/h` |
| `_glass_apply` | 毛玻璃槽源表面混合 | `g_slots a/b/c` 指针；`w/h`；槽 `owner` |
| `_gui_blit24` / `_gui_blit24_scaled` / `_gui_blit24_stride` | 源像素行 blit | 源 `buf/pitch/w/h`；目标矩形；缩放表 |
| `_gui_hover_target` | 命中链 `hover_block` 读取 | `hover_block` 指针；目标块 `id/kind` |
| `_clip_with` / `_gui_eff_clip` / `_clip_chain` | 父链裁剪求交 | `g_clip` 矩形；祖先链指针；`overflow` |
| `_gui_frame`（A4 `call [ebx]` @01083e8f / A5 `call eax` @01083ed2 / A6 `call eax` @01084591，ef90781d） | rAF 帧节拍回调 | `cb` 值；`usr`；`frames`；槽序号 |
| `_gui_pump_input` / `on_press` / `on_release` / `on_wheel` / `on_drag_move` / `on_right_press` | 输入分发（hook / 块交互槽） | 事件 `code`；`ud`；各槽值；命中祖先链 |
| `_con_repaint_frame` / `_switch_backend` / `_paint` 后端 | 后端 vtable 调用 | `be` 指针；vtable 槽偏移；`mouse_cursor` |
| `_kb_getkey_timed` | 键盘扫描等待 | scancode；E0 态；返回字链（现场 `_kb_getkey_timed+0x1a`） |

判读要点：
- 若最后 TB 落在 **A2 块 render 槽**：先核对 `g_draw_render`（§19.1：现场 `rnd=0` 已排除该路径，除非新现场 `rnd≠0`）。
- 若最后 TB 落在 **D1 帧回调**：崩点在 rAF 节拍，与块 `kind` 无关，查 `s_frame_cbs[i].cb/usr`。
- 若最后 TB 落在 **C 后端 vtable**：先确认 `con_gui_owned`；own=1 时这些槽本应早退，走到即说明 own 判定或后端指针被踩。
- TB 内联注意：QEMU TB 可能把被调函数内联进调用者 TB，最后 TB 符号未必是崩点函数名；以区间内间接跳转指令地址（20.1 表）为准，再回溯调用者。

## §21 故障注入兜底规格（con_mouse_poll 槽位同型复现）

纯静态兜底，详见 `artifacts/pf/inject-patch-b.md`。要点：

- 补丁：`kernel_v25/src/render.c`，45 行；`CATOS_PF_INJECT` 默认关，关闭时产物零差异（仅 ifdef 内新增静态计数器 `pf_inject_n`）。
- 插入点：`con_mouse_poll` 定义前（pre-image `render.c:1665` 前）插宏块；调用点 `render.c:1690` `be->mouse_cursor(e.x,e.y,1)` 替换为局部 `pf_inject_cur` 间接调用，只改局部、绝不写回后端表。
- 命中条件：第 `PF_INJECT_N`（默认 1）次调用，目标换成 `PF_INJECT_ADDR`（默认 `0x2612300c`，可 `-D` 覆盖）。
- 同型判据：`eip==cr2==PF_INJECT_ADDR`、`err=0`、`cs=8`、`esp∈0x011d????`、野值在 `esp+0x18`；结果三分（同型 / eip 同但形态不同 / 不崩）及三解释（槽不在路径 / 调用深度不同 / 注入时机晚）见 §21.3。
- 自测：临时拷贝 `git apply --check` → `CHECK-OK`（未真 apply）。
- 交接：诊断代码，根因闭合后与 PF:NODE/TXT/SP/MC2 一并整体 revert。

## §22 上下文切换帧 resume 通路重做（推翻 §17）

> 纯静态复核。证据：指令级追踪（不插桩，对照 ISO 52ad9eea / PE `ef90781d`）末 TB 链 `gui_frame → sh_paint → gui_frame → gui_frame → reschedule+0x60` → `_schedule_to` → 非 park 路径调 `_cpu_switch_to`，其 `ret` 从换入任务 kstack 弹出 eip=`0x2612160c`。结论：野 eip 来自上下文切换帧恢复，不是间接调用槽。

### 22.1 `_cpu_switch_to` 帧布局与偏移表（ef90781d 反汇编核对）

符号 `_cpu_switch_to` @ `0x0100024b`，`ret` @ `0x0100025d`（与 trace 记的 `0x100025d` 同一指令）。反汇编：

```
0100024b: push ebp
0100024c: push ebx
0100024d: push esi
0100024e: push edi
0100024f: mov  eax,[esp+0x14]      ; &prev->ksp
01000253: mov  [eax],esp
01000255: mov  esp,[esp+0x18]      ; next->ksp
01000259: pop  edi
0100025a: pop  esi
0100025b: pop  ebx
0100025c: pop  ebp
0100025d: ret
```

进入 `cpu_switch_to` 时调用者压 2 参数（`save_esp`、`load_esp`），栈上 `[esp+0]=返回地址`、`[esp+4]=save_esp`、`[esp+8]=load_esp`。四次 `push` 后帧布局（low→high，相对保存的 `ksp`）：

| 偏移 | 寄存器/字 | 保存方 | 恢复方 |
|---|---|---|---|
| `ksp+0x00` | `edi` | `push edi` | `pop edi` |
| `ksp+0x04` | `esi` | `push esi` | `pop esi` |
| `ksp+0x08` | `ebx` | `push ebx` | `pop ebx` |
| `ksp+0x0c` | `ebp` | `push ebp` | `pop ebp` |
| `ksp+0x10` | **返回 eip（`ret` 弹出格）** | 调用者帧原有返回地址 | `ret`（`0x0100025d`） |

- **保存/恢复范围**：仅 callee-saved `ebp/ebx/esi/edi` + 一个内核返回地址。**不保存/恢复** `eax/ecx/edx/esp_k/ebx`(pushal 全集)、`ds/es/fs/gs`、`eflags`。
- **`pushf/popf`**：`cpu.s:179-185` 与反汇编均**未见**；协作切换不压/不弹 eflags。
- **eip 所在格**：`ksp+0x10`（第 5 个字，0 起算）；`ret` 前 `esp` 指向 `ksp+0x10`。
- 对照 ISR 帧（`int_frame_t`，`cpu.h:30-36`）偏移：`edi 0x00 / esi 0x04 / ebp 0x08 / esp_k 0x0c / ebx 0x10 / edx 0x14 / ecx 0x18 / eax 0x1c / gs 0x20 / fs 0x24 / es 0x28 / ds 0x2c / intno 0x30 / err 0x34 / eip 0x38 / cs 0x3c / eflags 0x40 / esp 0x44 / ss 0x48`。两套布局字宽与字段完全不同，混用即错位。

### 22.2 各调度路径帧布局假设对照（找不一致）

`schedule_to`（`task.c:304-349`）分两支：`next->ring0 || !next->resume_frame` → 协作支；否则 → park/ISR 支。

| 路径 / 入口 | 切换原语 | 帧布局 | eip 格 | 帧归属 |
|---|---|---|---|---|
| `schedule_to` 协作支（ring0 或无 `resume_frame`） | `cpu_switch_to` @ `0x0100024b`（call @ `0x01003b38`） | 5 字协作帧（22.1 表） | `ksp+0x10` | 当前/目标任务 ksp |
| `schedule_to` park 支（ring3 有 `resume_frame`） | `cpu_switch_park_and_resume` @ `0x0100025e`（call @ `0x01003b57`） | 完整 ISR 帧，`popal`+pop segs+`add $8`+`iretl` | ISR `eip+0x38` | 目标任务 kstack |
| `cpu_frame_resume`（`preempt_at_syscall_exit`、exec 重入） | `_cpu_frame_resume` @ `0x0100028b` | 完整 ISR 帧，`iretl` | ISR `eip+0x38` | 目标任务 kstack |
| fork 帧克隆（`posix_proc.c:125-127`） | 不入原语，`memcpy(cf, f, sizeof(*cf))` 整帧拷到子 kstack，`ksp=cf`、`resume_frame=1` | 与父帧同构 ISR 帧 | ISR `eip+0x38` | 子任务 kstack |
| ring0 spawn（`task_spawn_r0` `task.c:3528-3539`） | 首次 `cpu_switch_to` 进入 | 5 字协作帧，`ksp=ks_top-20`，edi/esi/ebx/ebp=0，`ksp+0x10=entry` | `ksp+0x10` | 静态 `task_kstacks[slot-1]` |
| idle 伪任务（`task.c:267-272`） | 首次 `cpu_switch_to` 进入 | 5 字协作帧，`ksp=kstack_top-20`，`ksp+0x10=idle_main` | `ksp+0x10` | `idle_stack` 0x01300b10 |

**不一致点**：

1. **两套帧模型共用一个 `ksp` 字段**：协作支按 5 字、无 eflags/无 segs 布局保存/弹出；ISR 支按 19 字、带 eflags/segs 布局保存/`iretl`。若一个任务的 `ksp` 被写成协作帧，却从 ISR 支（或反之）恢复，`ksp+0x10` 会读到邻接字段（协作帧里是 eip，ISR 帧里 `+0x10` 是 `ebx`），整帧错位。
2. **park 支把 `prev` 存成协作帧**（`task.c:344-347` 注释：`cpu_switch_park_and_resume` 压 callee-saved regs，`prev` 必须经 `cpu_switch_to` 恢复，不能走旧 ISR 帧）。即 `prev` 离开时是 ISR 帧，回来时按协作帧弹——两支之间靠 `prev->resume_frame=0` 切换约定；该约定一旦被越界写或分支误判破坏，即错位。
3. **fork 克隆帧与入口帧同构 ISR**，未见混用；ring0 spawn / idle 的协作帧都显式清零 4 个保存寄存器、只写 eip 格，布局自洽。

### 22.3 `0x2612xxxx` 进入 eip 格的三种机制与可证伪判据

野值落在 `ksp+0x10`（协作帧 eip 格）。三种可能：

| 机制 | 机理 | 可证伪判据（看到什么即排除/确认） |
|---|---|---|
| ① 帧偏移错位 | `ksp` 指偏一字/一套布局，把邻接槽（用户 eip / 返回地址 / 局部变量 / ISR 帧 `ebx`）当成协作 eip 弹出 | 同一 kstack 上 `ksp+0x00/0x04/0x08/0x0c` 应是 4 个保存寄存器值；若 `ksp+0x10` 取错格，相邻格会出现第二个内核文本地址或局部数组值。核对崩溃帧 SP dump：除 `esp+0x18` 野值外，邻格是否全为合法内核 RA/寄存器；若邻格干净，错位只能是整套布局混用，而非单字偏 |
| ② kstack 被越界写 | 某函数栈帧越过 kstack 边界，把 PDE9 写进 eip 格 | 应能看到某个大局部缓冲 / 递归帧贴到 8 KiB kstack 边界；对照 `task_kstacks[slot-1]` 上下界，被踩格与越界写者栈帧同处一片。若 kstack 边界内无越界帧、邻格未被踩，则排除 ② |
| ③ 栈复用未清零 | 任务 kstack（或主栈/ idle 栈）退出后复用，上一个占用者残留的 PDE9 留在协作帧 eip 格；新任务只清了 4 个保存寄存器，eip 格沿用旧值 | 重入同一槽位的任务，其 `ksp+0x10` 在未被显式写过时即为上一 occupant 残留；静态看 spawn/exit 路径是否整栈清零（ring0 spawn `task.c:3530` 清零整栈；fork 子帧整帧拷贝；主栈/idle 栈无整栈清零）。若残留值与历史某帧 eip 同型（0x2612xxxx 懒映射区），支持 ③ |

### 22.4 esp 归属与机制排序

- 现场 esp：`0x011daa14`（1546/1710）、`0x011dba14`（1631/1654）。nm 实测区间（ef90781d）：`stack_bottom=0x011d78a0`、`stack_top=0x011db8a0`（boot 主内核栈，tid0 shell ring0）；`_task_kstacks` @ `0x012e2b00`（15×8 KiB）；`_idle_stack` @ `0x01300b10`。**两轮 esp 都落在 boot 主栈，不在任务 kstack，也不在 idle 栈**。（§22 曾记 `0x011d88a0–0x011dc8a0`，系上偏 0x1000，已以 nm 实测更正。）
- 按任务口径：esp 属 boot 主栈说明换入的是 idle/主线程这类最早初始化、长期复用的上下文；其帧被反复复用，主栈与 idle 栈又没有 ring0 spawn 那样的整栈清零。**机制排序：③ 栈复用未清零 ＞ ① 帧偏移错位 ＞ ② kstack 越界写。**
  - ③ 权重最高：长期复用帧 + 无整栈清零，残留 PDE9 留在 eip 格最符合现场（esp 在主栈、rnd=0、无第二个野值）。
  - ① 次之：两套布局共用 `ksp` 的约定一旦被破坏即可错位；需第二样本核对邻格是否全为合法值。
  - ② 最后：8 KiB kstack 越界写需有越界帧贴边，静态链上未见大缓冲溢出（§19），权重最低。

**待第二样本核对**：(a) 崩溃帧 `ksp+0x00..0x0c` 四格是否为合法保存寄存器（判 ①）；(b) 主栈/idle 栈上是否有上一 occupant 残留 0x2612xxxx（判 ③）；(c) `cpu_switch_to` 调用点 `schedule_to+0x60` 走的是协作支还是 park 支，与 `prev->resume_frame` 约定是否一致。

## §23 帧模型混用 / CR3 维度重判（推翻 §22 排序）

> 纯静态复核。窗2（不插桩，对照 ISO 52ad9eea）与窗1b 完全同构：last 5 TB `gui_frame+0x444 → sh_paint+0x1e9 → gui_frame+0x6f0 → gui_frame+0x880 → reschedule+0x60`，末 TB 后 `ret` 弹出 `eip=0x2612?20c`，`esp=011daa14`（异常行 SP=0010:011daa38），`err=0 cs=8`，`PDE=0`，`cr3=0132e000`。

### 23.1 两套帧布局逐字对照（ef90781d 反汇编 + `cpu.h:30-36`）

**A. ISR 帧（`int_frame_t`，`cpu.h:30-36`；`isr_exception_body`/`isr_irq_body`/`_irq_0`/`isr_0x80` 压栈顺序）**

`pushal` 留 EDI 在最低地址；其后 `push ds/es/fs/gs`；CPU 压 `eip/cs/eflags`（ring3 再加 `esp/ss`）。字段偏移（low→high）：

| 偏移 | 字段 | 偏移 | 字段 |
|---|---|---|---|
| `0x00` | `edi` | `0x20` | `gs` |
| `0x04` | `esi` | `0x24` | `fs` |
| `0x08` | `ebp` | `0x28` | `es` |
| `0x0c` | `esp_k` | `0x2c` | `ds` |
| `0x10` | `ebx` | `0x30` | `intno` |
| `0x14` | `edx` | `0x34` | `err` |
| `0x18` | `ecx` | **`0x38`** | **`eip`** |
| `0x1c` | `eax` | `0x3c` | `cs` |
| | | `0x40` | `eflags` |
| | | `0x44` | `esp` |
| | | `0x48` | `ss` |

恢复路径：`popal`（edi…eax）→ `pop gs/fs/es/ds` → `add $8`（intno+err）→ `iretl`（弹 eip/cs/eflags，ring3 再弹 esp/ss）。

**B. 协作帧（`cpu_switch_to`，cpu.s:179-185；ef 反汇编 `0x0100024b–0x0100025d`）**

| 偏移 | 寄存器/字 | 保存 | 恢复 |
|---|---|---|---|
| `0x00` | `edi` | `push edi` | `pop edi` |
| `0x04` | `esi` | `push esi` | `pop esi` |
| `0x08` | `ebx` | `push ebx` | `pop ebx` |
| `0x0c` | `ebp` | `push ebp` | `pop ebp` |
| **`0x10`** | **返回 eip（`ret` 弹出格）** | 调用者帧原有返回地址 | `ret` @ `0x0100025d` |

- 协作帧**不含** eip/cs/eflags、不含 `ds/es/fs/gs`、不含 `eax/ecx/edx`；无 `pushf/popf`。
- **偏移对照结论**：ring3 eip 在 ISR 帧 `+0x38`；协作 eip 在协作帧 `+0x10`。两套字宽/字段完全不同，混用即错位。§22 所述偏移与反汇编一致，无偏差。

### 23.2 帧模型可能不一致的路径清单（谁会把 `+0x38` 当 `+0x10` 读/写）

| 路径 / 入口 | 切换原语 | 帧模型 | 不一致风险点 | file:line |
|---|---|---|---|---|
| `schedule_to` 协作支（`next->ring0 \|\| !next->resume_frame`） | `cpu_switch_to` @ `0x0100024b`（call @ `0x01003b38`） | 5 字协作帧 | 若 `prev`/`next` 的 `ksp` 实持 ISR 帧却按协作帧弹，`+0x10` 读到 ISR `ebx`（`+0x10`） | `task.c:325-339` |
| `schedule_to` park 支（ring3 有 `resume_frame`） | `cpu_switch_park_and_resume` @ `0x0100025e`（call @ `0x01003b57`） | 完整 ISR 帧，`iretl` | 注释 `task.c:344-347`：park 把 `prev` 存成协作帧，`prev` 必须经 `cpu_switch_to` 恢复；两支之间靠 `prev->resume_frame=0` 约定切换 | `task.c:341-349` |
| `cpu_frame_resume`（`preempt_at_syscall_exit`、exec 重入） | `_cpu_frame_resume` @ `0x0100028b` | 完整 ISR 帧，`iretl` | 直接加载 `next->ksp`，不走协作支；若该 `ksp` 被写成协作帧即错位 | `task.c:1630-1637`；`posix_proc.c:153-154` |
| fork 帧克隆 | `memcpy(cf, f, sizeof(*cf))` 整帧拷到子 kstack | ISR 帧，与父同构 | 未见混用；子帧 cs/ss 继承父帧 ring3 选择子 | `posix_proc.c:120-127` |
| ring0 spawn / idle 手搭帧 | 首次 `cpu_switch_to` | 5 字协作帧，清 4 寄存器、只写 eip 格 | 自洽；`ksp=ks_top-20`，`ksp+0x10=entry` | `task.c:3528-3539`；`task.c:267-272` |
| signal 投递 | 无帧构造 | — | `task_signal` 只做状态迁移，不压信号帧、不回写用户 eip | `task.c:755-791` |
| syscall 返回 / 定时器抢占 | ISR 帧 | `iretl` | 定时器只抢 ring3（`task.c:479` `cs&3!=3` 早退），ring0 只置 `need_resched` | `task.c:479-501` |

**最可疑路径**：`schedule_to` 两支对 `prev->ksp` 的帧模型约定（`task.c:325-349`）。`prev` 离开时若是 ring3 ISR 帧，回来按协作 5 字弹；该约定一旦被越界写破坏，或分支判错 `resume_frame`，`+0x10` 格就会从邻接字段取到一个用户侧值。

### 23.3 CR3 维度：`0x2612??0c` 属于哪个地址空间

- 常量（`paging.h:90/119/120`）：`USER_IMAGE_BASE=0x2000000`、`USER_EXT_BASE=0x2400000`、`USER_EXT_END=0x2800000`。`0x2612????` 落 PDE9（`USER_EXT`，ELF PIE 映像 + anon mmap 懒映射区），第三字节随构建漂移 = 映像/装载基址变化。
- CR3 分配：每任务 `task_space_create`（`paging.c:253-285`）经 `frame_alloc` 各取 `dir/pt/pt2` 三页；`d[PDE_USER]=pt`、`d[PDE_USER_EXT]=pt2`，并镜像内核 PDE。**崩溃 `cr3=0132e000`、`PDE=0`**：当前活动地址空间里 PDE9 无映射。
- CR3 切换点：`schedule_to` 协作支 `cpu_cr3_write(next->space.dir)`（`task.c:333`）；park 支 cr3= `next->space.dir`（`task.c:348`）；`cpu_frame_resume`（`posix_proc.c:153`）；`preempt_at_syscall_exit`（`task.c:499`）；`sched_timer_tick` 返回 `pick->ksp` 由 stub 换 esp。
- **跨空间定性判断**：若被恢复帧的 eip 来自 A 任务、却在 B 任务的 CR3 下执行，A 的 USER_EXT 页在 B 的目录里本就不存在 → PDE=0，与现场吻合。静态可成立的判据：崩溃帧所属任务的 `space.dir` 与 `cr3=0132e000` 是否一致；若不一致，即"值来自 A 任务、执行在 B 任务 CR3"。**本轮静态未能把 `0132e000` 归到具体任务目录**（需逐任务 dir 物理地址 dump，属第二样本核对项）。

### 23.4 谁会把 USER_EXT 地址写到 tid0 内核栈 return slot（来源枚举）

| 持有 USER_EXT 值的来源 | 存放位置 | 是否压到内核栈 / 写进帧槽 | 静态核对 |
|---|---|---|---|
| ELF/PE 装载 `entry`（`pref_base+entry_rva`） | `spawn` 栈局部 `entry`，经 `&entry` 出参传给 `spawn_load_elf/pe` | 只写入 `fr->eip`；不作为调用参数压栈，不拷到邻帧 | `task.c:3047/3328/4140` |
| `vma_t.start/end` | 堆上 vma 结构（`vma_new`） | 不压栈 | `vma.c:27-28` |
| `fr->eip` 本身 | 该任务 kstack 帧槽 | 即被问的槽；写入方仅 spawn/exec 入口帧构造 | `task.c:4133-4141` |
| `VS_TABLE` / `VS_EXIT_STUB` | `USER_VSYSCALL=0x2080000`，**不在 USER_EXT** | 不压栈 | `task.c:4113-4119` |
| `fmap` 位图 | 仅 `fcache.c`，与 eip/帧无关 | 不压栈 | `fcache.c` |

- **静态未见**任何"调用参数 / 结构体拷贝 / memset 临时值"会把 USER_EXT 4 字节压到 tid0 内核栈 return slot。
- 若后续一条都找不到，写者即**越界写**：能把 4 字节用户指针精确写进该槽的越界形态——(a) 某 `memcpy`/`k2u_copy` 长度或源指针被算成用户 VA，落点压过 RA 槽；(b) 某 `*(uint32_t*)p = user_va` 的 `p` 指到栈上邻帧；(c) 栈帧复用未清零时，上一 occupant 的 USER_EXT 残留留在协作帧 eip 格（§23.5 排序第二位）。

### 23.5 机制排序更新（替代 §22 旧序）

**排序：① 帧模型混用 / 偏移错位 ＞ ② 栈复用未清零 ＞ ③ kstack 越界写。**

> 旧 §22 序：③ 栈复用 ＞ ① 错位 ＞ ② 越界；本版按"用户代码地址"值形态重排。

理由：
- 崩溃值是 **USER_EXT 用户代码地址**（`0x2612????`），不是内核堆/栈残留形态。三类机制里，只有**帧模型混用**能一次解释三件事：(1) 值是用户 eip；(2) `cs` 仍是 8（ring0 协作帧经 `ret` 恢复内核 eip，不切 ring、不换 ss）；(3) `PDE=0`（跨 CR3 下 A 任务的 USER_EXT 页在 B 目录不存在）。栈复用未清零只能解释"残留值还在"，解释不了该值为何是 USER_EXT 代码 VA；越界写需先有贴边越界帧，静态链上未见大缓冲溢出（§19）。
- 第二位留栈复用：主栈/idle 栈无 ring0 spawn 那样的整栈清零，长期复用帧上残留旧值的可能性仍在；但它解释不了用户代码地址形态，故降次。
- 第三位 kstack 越界写：8 KiB kstack 越界需有越界帧贴边界，静态未见。

**待第二样本核对**：(a) 崩溃帧 `ksp+0x00..0x0c` 四格是否合法保存寄存器（判帧模型混用）；(b) `cr3=0132e000` 对应任务 dir 与崩溃帧所属任务是否一致（判跨空间）；(c) `cpu_switch_to` 调用点 `schedule_to+0x60` 走协作支还是 park 支，与 `prev->resume_frame` 约定是否一致。

## §24 两支帧模型逐字节对照（写保护零命中时的直接依据）

> 纯静态。范围：`task.c:325-349` 的 `schedule_to` 两支——协作支 `cpu_switch_to`（20B 5 字帧）与 park 支 `cpu_switch_park_and_resume`（完整 ISR 帧 `iretl`）。区间基准（ef90781d nm）：内核文本/数据 `[0x01000000, _bss_end=0x01a2f0a8)`；用户区 `[0x2000000, 0x2800000)`；boot 主栈 `[0x011d78a0, 0x011db8a0)`。

### 24.1 字段级偏移表（从 `ksp` 起逐 4 字节）

**A. 协作帧 `cpu_switch_to`（cpu.s:179-185；20 字节，5 字）**

| 偏移 | 字段 | 保存/恢复 | 说明 |
|---|---|---|---|
| `+0x00` | `edi` | `push edi` / `pop edi` | callee-saved |
| `+0x04` | `esi` | `push esi` / `pop esi` | callee-saved |
| `+0x08` | `ebx` | `push ebx` / `pop ebx` | callee-saved |
| `+0x0c` | `ebp` | `push ebp` / `pop ebp` | callee-saved |
| `+0x10` | **返回 eip（ret 地址）** | 调用者帧原有；`ret` 弹出 | 帧内唯一可跳值 |
| `+0x14` 起 | 无内容 | — | 不属于本帧，下方是邻栈/他帧 |

**B. ISR 帧 `int_frame_t`（cpu.h:30-36；park_and_resume / frame_resume / `iretl`）**

| 偏移 | 字段 | 偏移 | 字段 |
|---|---|---|---|
| `+0x00` | `edi` | `+0x20` | `gs` |
| `+0x04` | `esi` | `+0x24` | `fs` |
| `+0x08` | `ebp` | `+0x28` | `es` |
| `+0x0c` | `esp_k` | `+0x2c` | `ds` |
| `+0x10` | `ebx` | `+0x30` | `intno` |
| `+0x14` | `edx` | `+0x34` | `err` |
| `+0x18` | `ecx` | **`+0x38`** | **`eip`** |
| `+0x1c` | `eax` | `+0x3c` | `cs` |
| | | `+0x40` | `eflags` |
| | | `+0x44` | `esp`（ring3 才有） |
| | | `+0x48` | `ss`（ring3 才有） |

**C. 两支语义不同的偏移（错位最小判据）**

| 偏移 | 协作支 | ISR 支 | 是否语义不同 |
|---|---|---|---|
| `+0x00` | `edi` | `edi` | 同 |
| `+0x04` | `esi` | `esi` | 同 |
| `+0x08` | `ebx` | `ebp` | **不同** |
| `+0x0c` | `ebp` | `esp_k` | **不同** |
| `+0x10` | 返回 eip | `ebx` | **不同（关键）** |
| `+0x14` | 帧外 | `edx` | 协作帧此处无定义 |
| `+0x18` | 帧外 | `ecx` | 协作帧此处无定义 |
| `+0x1c` | 帧外 | `eax` | 协作帧此处无定义 |
| `+0x20..+0x2c` | 帧外 | `gs/fs/es/ds` | 协作帧此处无定义 |
| `+0x30..+0x34` | 帧外 | `intno/err` | 协作帧此处无定义 |
| `+0x38` | 帧外 | `eip` | 协作帧此处无定义 |
| `+0x3c/+0x40` | 帧外 | `cs/eflags` | 协作帧此处无定义 |

### 24.2 哪支存 eip、哪支不存

- **协作支不存独立 eip/cs/eflags**：可跳值只有 `+0x10` 的 `ret` 地址（内核返回 RA）；帧内没有 `cs`、没有 `eflags`，切回 ring 由调用者 `ret` 保持当前 ring0。
- **ISR 支 eip 在 `+0x38`**，配对 `cs`（`+0x3c`）、`eflags`（`+0x40`），ring3 再带 `esp/ss`（`+0x44/+0x48`）；由 `iretl` 一次性弹回。
- **错取时 `+0x10` 读到什么**：若把 ISR 帧当协作帧弹，`ret` 取 `+0x10` = ISR 的 **`ebx`**（不是 eip）；若把协作帧当 ISR 帧 `iretl`，eip 从 `+0x38` 读，而协作帧只到 `+0x10`，`+0x38` 落在帧外邻栈。

### 24.3 `ksp` 指向与每条读写赋值（task.c:325-349）

两支的 `ksp` 都指向**栈顶 push 完后的最低地址**（`edi` 槽，帧基址），不是"最后一个字"。

| 行号 | 代码 | 对 `ksp` 的操作 | 等价表达式 |
|---|---|---|---|
| `task.c:329` | `prev->resume_frame = 0;` | 置协作帧标记（不直接写 `ksp`） | `prev->resume_frame = 0` |
| `task.c:338` | `cpu_switch_to(&prev->ksp, next->ksp);` | **写**：`prev->ksp = esp`（4 次 push 后的协作帧基址，cpu.s:182 `mov %esp,(%eax)`）；**读**：`next->ksp` 装入 `esp`（cpu.s:183 `mov 24(%esp),%esp`） | `prev->ksp = (esp after 4 pushes); esp = next->ksp` |
| `task.c:346` | `prev->resume_frame = 0;` | 置协作帧标记（park 后 `prev` 仍经 `cpu_switch_to` 恢复） | `prev->resume_frame = 0` |
| `task.c:347-349` | `cpu_switch_park_and_resume(&prev->ksp, next->ksp, next->ring0?paging_kdir():next->space.dir, next->kstack_top);` | **写**：`prev->ksp = esp`（4 次 push 后协作帧基址，cpu.s:197）；**读**：`next->ksp` 作为 `frame_esp`（ISR 帧基址，cpu.s:198/203 `mov %eax,%esp`） | `prev->ksp = (esp after 4 pushes); esp = next->ksp`（ISR 帧） |

> 注意：park 支把 **`prev`** 存成协作帧（cpu.s:195 只压 4 个 callee），把 **`next`** 当完整 ISR 帧恢复；`prev` 之后必须走 `cpu_switch_to` 回来，不能走旧 ISR 帧（task.c:343-345 注释）。

### 24.4 运行期判据（套到 `pf_wp_catch.py` 读出的 ksp 快照）

给定一个 `ksp` 值与栈 dump，按下列顺序判定是 20B 协作帧还是 ISR 帧：

1. **`+0x10` 取值区间**
   - 协作帧假设：`ksp+0x10` 应落内核文本/数据区间 `[0x01000000, 0x01a2f0a8)`（`ret` RA）；高字节 `0x01`。
   - ISR 帧假设：`ksp+0x10` 是 `ebx`，可为任意内核/堆值，不要求落文本区间。
2. **`+0x38/+0x3c/+0x40` 三元组（ISR 特征）**
   - ISR：`+0x3c cs` ∈ `{0x08,0x10,0x1b,0x23,0x33}`；`+0x40 eflags` 含 `IF=0x202`；`+0x38 eip` 与 `cs` 环级匹配（cs=0x1b/0x23 → eip 用户区；cs=8 → eip 内核区）。
   - 协作帧：`+0x38` 起全是帧外邻栈，不应出现合法 `cs` 选择子 + `IF` 成对存在。
3. **段选择子块 `+0x20..+0x2c`**：ISR 帧四格是 `gs/fs/es/ds` 选择子；协作帧此处无定义。
4. **帧长**：ISR 帧占 `0x48`（ring0）/ `0x50`（ring3）；协作帧仅 `0x14`。
5. **标记交叉核对**：`task_t.resume_frame=1` 应对应 ISR 帧，`=0` 对应协作帧；若标记与上述特征矛盾，即帧模型错位（标记本身也可能被踩，以字段特征为准）。

### 24.5 错位后果推演（对照现场 `eip=0x2612??0c`、`cs=8`、`esp=011daa14`）

- **协作帧被当 ISR 帧 `iretl`**：`iretl` 从 `+0x38` 取 eip、`+0x3c` 取 cs、`+0x40` 取 eflags。20B 协作帧只到 `+0x10`，`+0x38` 距帧基 36B，落在帧外邻栈。现场 `eip=0x2612??0c` 要由此路径产生，必须有一个用户 VA 恰好压在协作帧尾栈 `+0x38` 处；且 `+0x3c` 读到 `cs=8`。
- **ISR 帧被当协作帧 `ret`**：`ret` 从 `+0x10` 取值 = ISR 的 `ebx`。现场 eip=`0x2612??0c` 等价于"该 ISR 帧保存的 `ebx` 就是用户 EXT 区 VA"。
- **现场自洽性**：`cs=8`（SEL_KCODE）+ `esp=011daa14`（boot 主栈）+ trace 末段进入 `schedule_to → cpu_switch_to`，与**协作支 `ret` 回 ring0** 形态吻合；`iretl` 回 ring3 会带用户 `esp/ss` 且 cs 应为 `0x1b/0x23`，现场不符。故崩点更贴近"协作支 `ret` 弹出的 `+0x10` 槽被装进了用户 VA"，至于是该槽被越界写覆盖、还是把一个 `ebx` 落在 `+0x10` 的 ISR 帧错当成协作帧，静态暂不能二选一，需第二样本按 24.4 特征核对。

### 24.6 最小修正建议（写保护零命中时直接照改）

1. **协作支入口加 RA 区间守卫**（`task.c:338` 调 `cpu_switch_to` 之前）：读 `*(uint32_t*)(next->ksp+0x10)`，若不在 `[0x01000000, _bss_end)`，先打帧转储（`ksp`、`+0x00..+0x10`、`+0x38/+0x3c/+0x40`）并停在诊断，不放行 `ret`。正常路径零影响，只在异常帧上触发。
2. **park 支入口加 ISR 帧校验**（`task.c:347` 调 `cpu_switch_park_and_resume` 之前）：核 `*(uint32_t*)(next->ksp+0x3c)` 是合法选择子、`*(uint32_t*)(next->ksp+0x40) & 0x202` 置位；不符即判定帧模型错位并转储。
3. **分支条件对称性**：保持 `task.c:328` `next->ring0 || !next->resume_frame` 走协作支；任何 `resume_frame=1` 的 ring3 任务不得落入 `cpu_switch_to`。`task.c:329/346` 两处 `prev->resume_frame=0` 需对称保留，防止 `prev` 被按 ISR 帧二次恢复。
4. 若守卫在协作支 `+0x10` 命中用户 VA：优先回查该 `ksp` 上一 occupant 帧与 `ebx` 保存值（§23.4 枚举），确认是越界写覆盖还是 ISR/协作帧错标。

## §25 rtc_read 字节写命中：几何对齐、高 3 字节来源与接缝自洽性（纯静态核证）

> 新事实：写保护点在 `_rtc_read`（0x010244d0）内抓到候选写者。本节独立复核该命中能否把"rtc 字节写"定为根因写者，并据此降级 §22/§23 的"跨地址空间用户 eip"结论。PE 基准 ef90781d（sha256 前缀 ef90781d4548f660）。
>
> **一处对指令偏移的更正**（对照 `/tmp/ef.asm` 实读）：`0x1024532: mov al,0x1e(%esp)` 写的是 `mo` 的原始 BCD 副本槽 `0x1e`；真正写 `0x1c` 工作槽的两条是 `0x1024536: mov al,0x1c(%esp)`（原始 BCD 月）与 `0x10245d1: mov al,0x1c(%esp)`（bcd2bin 后月=12=0x0c）。命中报告 PC=0x10245d5 是 0x10245d1 的下一条，与 x86"写后报告"一致。

### 25.1 几何对齐：两个 epoch 是否落在同一栈区段

**栈区间（nm 实测）**：boot 主内核栈 `[0x011d78a0, 0x011db8a0)`，16 KiB，tid0 shell ring0。

| 量 | 值 | 推导 |
|---|---|---|
| 命中槽 `0x011daa34` 距栈顶 | `0xe6c` | `0x011db8a0 − 0x011daa34` |
| 命中槽距栈底 | `0x3194` | `0x011daa34 − 0x011d78a0` |
| rtc_read 自身 RA 槽 `esp0` | `0x011daa94` | 调用 `rtc_read` 时压入的返回地址 |
| 崩溃时 `esp` | `0x011daa14` | 异常行 SP 0010:011daa38（快照差 0x24） |
| `esp0 − crash_esp` | `0x80` | `0x011daa94 − 0x011daa14` |
| 假定 switch_to 协作帧 `ksp` | `0x011daa24` | `+0x10 = 0x011daa34`（槽位自洽） |
| rtc 帧底（4 push 后 `sub $0x6c`） | `0x011daa18` | `esp0 − 0x7c` |
| `crash_esp − rtc 帧底` | `−4` | 崩溃 esp 恰在 rtc 帧底之下 4B |

**帧深度关系**：
- rtc_read 帧：入口 RA @aa94；4 次 push（ebp/edi/esi/ebx）占 aa90/aa8c/aa88/aa84；`sub $0x6c` 后帧底 aa18；局部带 `[aa18, aa84)`。月局部 `mo` 在 `esp+0x1c = aa34`。
- 崩溃协作帧 `ksp=aa24`：`+0x00 edi@aa24 / +0x04 esi@aa28 / +0x08 ebx@aa2c / +0x0c ebp@aa30 / +0x10 RA@aa34`。其整帧 `[aa24, aa34]` **落在 rtc_read 的局部带 `[aa18, aa84)` 之内**，RA 槽 aa34 与 rtc `mo` 局部槽是**同一个物理 4 字节单元**。
- 两 epoch 相隔 `0x80`，约等于一帧 rtc 栈用量（`0x7c` 局部 + `0x10` 保存寄存器）。**结论：两个 epoch 完全可以对齐到同一 boot 主栈区段**；崩溃帧不是在 rtc 帧之外另开的独立帧，而是复用了 rtc 那一层栈带。若崩溃瞬间 rtc_read 仍是最深活帧，aa24 不可能是另一枚现役保存帧，只能是同带上的陈旧/复用单元。

### 25.2 高 3 字节来源：按字节序排除候选

单元 `aa34` 小端四字节 `b0@aa34 / b1@aa35 / b2@aa36 / b3@aa37`。现场野值 `0x2612??0c` 的 LE 字节：`b0=0x0c, b1=0x??, b2=0x12, b3=0x26`。rtc 两条 `mov al,0x1c(%esp)` 是**单字节写**，只改 `b0`，`b1/b2/b3` 不被触碰。

| 候选来源 | LE 字节（低→高） | 与现场 `[0c,??,12,26]` 比对 | 判定 |
|---|---|---|---|
| rtc `mo` 局部（月=12=0x0c） | `[0c, —, —, —]` | `b0=0x0c` 吻合；高字节未写 | **只解释低字节** |
| `t->year = 2026 = 0x07EA` | `[EA, 07, 00, 00]` | `b0=EA≠0c`，`b3=00≠26` | **排除**（且 year 写入 `*t`，即 edi 指向的调用者栈，不在此单元） |
| 内核 RA / 内核数据指针（`0x010xxxxx`） | `[5d,02,00,01]` 例 | `b3=01≠26` | **排除** |
| 内核堆 / BSS 指针（`0x012exxxx`、`0x0130xxxx`） | 高字节 `01` | `b3=01≠26` | **排除** |
| 上一 occupant 留下的 USER_EXT 用户 VA（`0x2612??xx`） | `[xx,??,12,26]` | `b2=12, b3=26` 吻合；`b1` 随构建漂移 | **唯一吻合高 3 字节的候选** |

**判读**：
- 低字节 `0x0c` 是 rtc 字节写新填的（12 月）；跨轮野值末字节恒为 `0c`（2612200c/2612060c/…/160c），与"月局部每轮被 rtc 覆盖"一致，不像残留 VA 的低字节（那样应随指针漂移）。
- 高 3 字节 `0x2612??` 是更早某 occupant 压在该单元的**陈旧用户指针残留**，rtc 没有、也无法产生这个形态。
- "陈旧指针残留"**成立**，但要纠正一处口径：rtc 写者**不是**用户指针的来源；它只是在陈旧 VA 之上局部覆写了低字节。把高 3 字节归因给 rtc 属于推快了。
- 残留用户指针最初由谁压上 boot 主栈，本节静态仍未定位（§23.4 枚举的 ELF/PE 装载入口、vma_t 边界、fr->eip、CE 映像入口、fmap、.rodata 常量表中，哪一条曾把 USER_EXT VA 压栈，需 w7 按清单追）。

### 25.3 接缝自洽性：`call switch_to` 会不会覆盖这个槽

**接缝矛盾**：`call _cpu_switch_to` 会把返回地址**整 4 字节**压入调用者栈槽；若 aa34 是一枚刚被 `call` 建立的现役协作帧 RA 槽，该字应是内核 RA（`b3=0x01`），不会是用户 VA（`b3=0x26`）。现场 `b3=0x26` 说明：**在陈旧用户指针落进 aa34 之后，该槽没有再被一次完整 4 字节 `call` 写过**。

按 §24 帧判据，两种自洽情形：

- **情形 A：复用栈上的陈旧协作帧（栈复用未清零为主）**。任务早前被 park，保存帧 RA 槽当时是内核 RA；之后该 boot 主栈带被 rtc_read（及更早某用户态/上一任务帧）复用，陈旧用户 VA 残留在 aa34，rtc 又把低字节改成 `0c`；再次调度换入时 `mov next->ksp,%esp` 直接弹该槽，整帧未经过新的 `call` 压 RA。此情形下 `ksp=aa24` 指向的是一枚**长期复用、未清零**的栈帧。
- **情形 B：`ksp` 错指 / 帧模型错位**。aa34 根本不是现役协作帧 RA 槽，而是一枚被误当 RA 读出的邻栈单元（§24 中 ISR 帧 `+0x10=ebx` 被错当 ret，或 `resume_frame` 标记与帧模型不符）。此情形下高 3 字节来自邻帧/邻结构，低字节 `0c` 与 rtc 只是同槽噪声。

**排除情形**：aa34 不可能是"现役、刚 `call` 出来的干净协作帧"——那样 `b3` 必为 `01`。
**几何已证无越界**：rtc 局部带 `[aa18, aa84)`，aa34 在带内；`0x1c(%esp)` 寻址相对 rtc 自己的 esp，不存在把 4 字节用户指针越界写到该槽的指令。rtc 这条路径不构成越界写写者。

**对 §22/§23 结论的降级**：现场更符合"boot 主栈复用残留用户指针 + rtc 字节写改低字节"，**不是**内核调度路径主动把用户指针装进内核返回槽。`PDE=0`、`cr3=0132e000` 只说明残留 VA 落在另一空间、当前空间未映射；不能据此定性为"跨 CR3 有意传参"。§23"跨地址空间用户 eip"由定性结论降为待 w7 复核的旁证。

### 25.4 w7 采集清单与判读表（一刀钉死用）

**采集项（崩溃瞬间只读快照，不占额外 QEMU 时长）**：

1. **帧字转储**：`ksp` 起 `[ksp+0x00 .. ksp+0x14]` 逐字记录；标注 `+0x10` 是否落内核区间 `[0x01000000, _bss_end=0x01a2f0a8)`。
2. **命中槽四字节原始值**：`aa34` 的 `b0..b3`；与当前 `rtc_time_t t` 六字段（year/month/day/hour/minute/second，LE）逐字节对照，确认 `b0=month`、`b1..b3` 不匹配任何时间字段。
3. **任务身份**：该 `ksp` 所属 `task_t` 的 `tid / ring0 / resume_frame / space.dir`；与当前 `cr3=0132e000` 比对，判是否跨空间（dir 物理地址是否一致）。
4. **栈边界**：当前 `esp`、TSS.esp0、rtc 调用链 LR 回溯，确认崩溃时最深帧是不是 rtc_read（`esp` 是否落在 rtc 局部带 `[aa18, aa84)`）。
5. **主栈残留扫描**：扫 `[0x011d78a0, 0x011db8a0)` 内所有形如 `0x2612??xx` 的残留字，列出地址与值，定位上一 occupant。
6. **保存寄存器合法性**：`ksp+0x00..+0x0c` 四格（edi/esi/ebx/ebp）是否为合法内核/堆值，还是邻栈垃圾。
7. **PDE 复核**：在 `cr3=0132e000` 下读 USER_EXT（PDE9）页表项，确认 `PDE=0`。

**判读表**：

| 观察结果 | 判定 |
|---|---|
| `+0x10` 落内核区间 + 四保存寄存器合法 + `resume_frame` 与帧模型一致 | 干净协作帧；野值来自该槽后续被局部覆盖，回查 aa34 写入时序与上一 occupant |
| `+0x10` = 用户 VA；`ksp` 所带 `resume_frame=1` 与协作帧假设矛盾 | 情形 B：帧模型/偏移错位（§24 守卫在 `+0x10` 即会触发） |
| 主栈扫出 ≥2 个 `0x2612??xx` 残留字，高 3 字节跨轮漂移、低字节恒 `0c` | 情形 A 坐实：栈复用未清零；rtc 仅低字节同槽噪声 |
| `b0` 与当前 month 不符 | rtc 写与现场无关，rtc 路径整体排除 |
| 高 3 字节可匹配到某一上一任务/帧的保存值（如旧 fr->eip、旧用户栈址） | 锁定残留来源，回到 §23.4 对应枚举项 |

**排序更新（替代 §23）**：① **栈复用未清零**（陈旧用户指针落长期复用的 boot 主栈）＞ ② **帧模型/偏移错位**（`ksp` 是否错指待 w7 项 1/3/6 判）＞ ③ **kstack 越界写**（rtc 几何已证无越界，此路径权重最低）。

**一句话结论**：rtc 字节写**不是根因写者**，只是 aa34 同槽的低字节局部覆写者；野跳的主体是 boot 主栈上未清零的陈旧用户指针残留。根因写者（把 `0x2612??xx` 压上 boot 主栈的那个 occupant）仍待 w7 采集项 5 定位。

## 附：commit / 文件索引

- `4789a6bd`：`bsod.c:587-617`（打点 + 24 字栈 + 5 帧）、`btable.c:62-66`（毒化）、`paint.c:26,1423-1427`（draw 探针）、`textlayout.c:465-497`（txt phase）。纯增量 +41 行，无产品逻辑删改。
- `25b978b2`：`compose.c:799`、`gui_int.h:255-256`、`settings.c:959-1041`、`titlebar.c:41-88,309-322`、`tests/t2_tm_tbar_shot.py`。
- 现场串口：`artifacts/gate/20261213-153458/p3c/serial-window.log:80,82,84,85,87`。
- 基线串口：`artifacts/gate/P1-20261213-1012/stack-window.log:16`。
- 上轮野指：`artifacts/gate/H9-ce-0007/ce-j8/A16-serial.txt:117,119,121`；载荷 `artifacts/gate/H9-ce-0007/sha.txt:2,4,6`。
- 地址区间：`kernel_v25/pe.ld:15`、`include/kvheap.h:20-21`、`include/paging.h:90-138`、`include/gui/block.h`（kind 枚举）、`kernel_v25/tools/check_link_layout.py:35-36`。
