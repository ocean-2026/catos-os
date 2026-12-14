# CatOS #PF 回归 施工修复报告-A（pf-bisect 线）

- 施工线：`/home/user/work/wt-shell-1212b`，分支 `feat/shell-1212b`，本地 tip `e1e77a56`。
- 时间窗：2026-12-13 15:47 起（UTC+8）；本报告落盘 16:25。
- 证据目录：`artifacts/gate/pf-bisect-20261213-1546/`（基线/A 轮）、`artifacts/gate/pf-bisect-20261213-1609-probe/`（探针轮，含 `kernel.pe(.mc)`、`nm.txt`/`nm-mc.txt`、各轮 serial/ppm/png/console）。
- 对照复核：`artifacts/pf/复核报告-B.md`（独立复核方阶段一静态推演）、`artifacts/pf/探针规格-B.md`（探针插入点与判定口径）。

## 0. 结论先行（诚实口径，未达成 green 验收）

1. **本轮没有把 window/menu 两组跑回 GREEN，也没有闭合根因。** 现场仍为 ring0 取指到未映射野地址 `0x2612??0c`；`stack-window` / `stack-menu` 维持 ERROR（探针 rc=2）。
2. 该 #PF **不是**今天两笔产品改动新造的：同一形态在 12-13 00:05（A16 CE loader，`0x2612200c`）与 03:05（shell 空闲，`0x2612060c`）已出现，早于 `25b978b2`（11:22）与 `4789a6bd`（12:15）。更可能是**潜伏内存安全缺陷**，被今天的构建布局 / 触发概率变化暴露。
3. 经 A/B，`4789a6bd` 的 free-list 毒化三行（render/kind/usr）**不是触发因**：关闭毒化重编后，menu 仍稳定 #PF、window 仍 #PF。
4. `25b978b2`（标题栏 align_main 收口）静态形态不符：纯布局改动产不出 ring0 取指野指针；本轮未做活体 A/B（见遗留风险）。
5. **未锁定的最后一环**：是哪一处写操作把一个 PDE9 用户区地址写进了本应存内核 `.text` 指针的槽位。静态上后端钩子槽（`render_be_t.mouse_cursor` 等）只在初始化时赋值、无运行期写点；需要阶段二用完整 SP 帧 + 内存快照定位写入指令。
6. **探针轮结果**：接入 PF:HOOK/BTF/BTA/CALL/MC 后连跑 10 次（window 6、menu 4），**0 崩、0 BAD、0 越界槽**，观测到的钩子/回调 fn 全在合法 `.text` 区间；但探针热路径串口写改变了时序，基线崩溃状态未复现，且 `PF:MC` 因 `con_gui_owned` 早退未观测到 `mouse_cursor` 槽。**未见越界 ≠ 槽位已证明干净**，根因仍未闭合。
7. **MC2 无条件观测轮**：探针改为入口无条件打印 `be/cur/own/ret` + 两侧哨兵；menu3 复现 #PF `0x2612540c`，但崩溃帧快照 `be=011c8360 cur=0101f370` 合法、哨兵完好、0 BAD。野指不是经观测到的 `be->mouse_cursor` 跳入，**崩点在别处**；`own=1` GUI 态槽位首次被观测。样本不足，根因仍未闭合。
8. **MC3 补样 + 旧源码对照（16:54 轮）**：menu 3 跑、window 2 跑，`be->mouse_cursor` 全集仅 `0`/合法 `.text` `0101f370`，**无一落 PDE9**；三崩（menu2 `0x2612060c`、window1 `0x2612310c`、此前 `0x2612540c`）末帧快照 cur/be/哨兵全合法。旧源码 `0c0831e3` 自构 ISO 跑 menu **同样 #PF** `0x2612440c`，钉死为**潜伏缺陷、被构建链/布局变化暴露**，非今日两笔改动新造。根因写入源仍未定位。
9. **PF:NODE/TXT/SP 探针轮 + heisenbug 对照（18:22–18:28）**：新探针构（`6dae6bac`，PE `7d400454`/ISO `4060ff54`）menu×3+window×1 共 4 窗 **0 崩**；但探针关+毒化关对照 `4827551e`（PE `ef90781d`/ISO `52ad9eea`）menu1 **崩同型 #PF** `eip=cr2=2612510c`（esp=011daa14 eax=013022ac，draw=6 kind=4 rnd=0）。**确认新探针改变 BSS 布局/时序掩蔽了 heisenbug**，探针开的"未崩"不是干净信号。该轮"更像间接槽跳入"的判断已被 §2.5 trace 取证更正。
10. **指令级 trace 取证（19:18–19:24，探针关对照 ISO/PE 不重编不插桩）**：两窗 menu 均 **#PF**（`2612160c` / `2612520c`，esp 同为 `011daa14`），末 TB 链逐字一致：`gui_frame→sh_paint→gui_frame→gui_frame→reschedule`，末 TB 直接 jmp 进 `_schedule_to`，跳飞由 `_cpu_switch_to`（0x100025d）`ret` 从换入任务协作帧弹出保存 eip 完成。**不是寄存器间接槽跳飞**：33 条清单间接点寄存器值无一等于 `0x2612xxxx`；机制落位 **ret 到被写坏的内核栈 eip（shell tid0 协作帧返回槽）**。写穿点（错槽保存 / kstack 越界 / 用户帧误当内核帧）尚未闭到具体指令。

> 红线声明：本轮未对 `tests` 断言阈值 / ink 下限做任何放宽；未改 `QEMU_MEM` 默认值；未 merge、未 cherry-pick、未 push。报告内所有门禁结论以串口日志与 `tools/gate_logcheck.py` 内容校验为准，不按退出码 / 日志份数判绿。

## 1. 根因链（提交 → 代码 → 野指针 → `0x2612300c` 逐步推理）

### 1.1 现场定性（取指野指，不是数据越界读写）

五次现场（err 全 0，`eip==cr2`，`cs=8` ring0，低字节恒 `0x0c`，第三字节随堆/映射布局漂移）：

| 时间 | 组 | eip/cr2 | esp | cr3 | eax | 备注 |
|---|---|---|---|---|---|---|
| 12-13 00:05 | A16 CE loader | `0x2612200c` | `011d9da4` | `0132d000` | `013012ac` | 畸形 CE 头装载，无 draw 字段（`H9-ce-0007/ce-j8/A16-serial.txt:117,119,121`） |
| 12-13 03:05 | window | `0x2612060c` | `011d9a14` | `0132d000` | `013012ac` | shell 空闲 frame 211，无 draw 字段 |
| 12-13 15:30 | window | `0x2612430c` | `011daa14` | `0132e000` | `013022ac` | draw=6 kind=4 rnd=0 txtph=0 |
| 12-13 15:31 | menu | `0x2612330c` | `011daa14` | `0132e000` | `013022ac` | 同上 |
| 12-13 15:34 | window | `0x2612300c` | `011daa14` | `0132e000` | `013022ac` | 本线任务给定现场（`20261213-153458/p3c/serial-window.log:80,82,84,85,87`） |
| 12-13 15:49 | menu（基线 R0） | `0x2612470c` | `011daa14` | `0132e000` | `013022ac` | `pf-bisect.../p4c/serial-menu.log` |
| 12-13 15:53 | menu（A 轮 RA） | `0x2612120c` | `011daa14` | `0132e000` | `013022ac` | 毒化关闭后仍崩（`p4c/serial-menu.log:65,69`） |
| 12-13 15:54 | window（A 轮 RA） | `0x2612480c` | `011daa14` | `0132e000` | `013022ac` | 毒化关闭后仍崩（`p3c/serial-window.log`） |

- `err=0` = 页不存在；`PDE=00000000 PTE=00000000` = 完全未映射，不是权限位问题。
- `eip==cr2` 且 `cs=8`：CPU 在 ring0 取指时跳到一个未映射地址——是**野代码指针 / 被踩坏的返回地址被跳转**，不是对已映射数据的越界读/写（那种 fault `eip` 在内核文本、`cr2` 为数据地址）。
- 三次 `esp=011daa14` 完全一致 → 崩点帧位置固定；变的是数据字节 → 像"某个被当作代码指针使用的槽值"随堆布局漂移。

### 1.2 地址区间归属

依据 `kernel_v25/pe.ld`、`include/kvheap.h`、`include/paging.h`、`nm kernel.pe`：

| 区间 | VA | 性质 |
|---|---|---|
| 内核 `.text/.rodata/.data` | `0x1000000` … `_image_end=0x011c8fb8` | 内核静态镜像，恒映射 |
| 内核 `.bss` | … `_bss_end=0x01a2f0a8` | 内核静态 BSS，恒映射 |
| KVHEAP | `0x18000000` … `0x1a000000` | supervisor 堆 |
| 用户镜像/堆/栈 | `0x2000000` … `0x2350000` | CE 镜像 / 匿名堆 / 栈 VMA |
| **PDE9 mmap + PIE 懒映射区** | **`0x2400000` … `0x2700000`** | 首触才由 VMA #PF 建页；PIE/匿名 mmap 落这里 |
| PDE9 固定库 | `0x2700000` … `0x2780000` | 固定基址共享库 |

**`0x2612??0c` ∈ PDE9 `[0x2400000, 0x2700000)`，是用户扩展区 VA。** 合法内核代码指针必须落在 `[0x1000000, _bss_end)`。内核态跳到 PDE9 用户区，只可能是：某槽位（回调槽 / 钩子表 / 实例 `focus_ud` / 被踩栈返回地址 / 越界下标取出的残留用户镜像 VA）里存了用户区地址，被间接 `call` / `ret` 取走。

### 1.3 栈候选返回地址（nm 反推，缺帧指针，仅作方向线索）

- `0x01086e77` → `_menu_paint_sel+0x67`（`chrome.c:2073`），`gui_mark_dirty` 调用返回点。
- `0x01021f6a` → `_kb_getkey_timed+0x1a`（`keyboard.c`），紧跟 `call _con_mouse_poll`（`render.c:1644`）。
- `0x010066a2` → `_sched_timer_tick` 内。
- `eax` 恒指 `.bss` 一带（新件 `0x013022ac` = `tasks[]+0x2c`；旧件 `0x013012ac`）。

> 注意：本内核栈无帧指针，SP 24 字不能直接还原完整帧；`01018f55`（`_con_tick+0x65`，紧跟 `call mouse_take_wheel`）也出现在一份现场。`mouse_take_wheel` 是三指令极简函数、无间接调用，故该字更像残留帧，不能作为故障直接调用点。

### 1.4 四条嫌疑逐条排除（对照复核报告-B §3）

| 路径 | 代码事实 | 现场反证 | 结论 |
|---|---|---|---|
| A. `kind=0xFF` 被当类表/数组下标 | `block.kind` 消费点全是等值比较 / `switch`（`paint.c:1310`、`layout.c`、`input.c`、`cap2p_interact.c`），全仓无 `block.kind` 直接下标；钩子表按 `inst_kind` 索引，与 `block.kind` 是两个字段 | BSOD `kind=00000004`（`BLK_TEXT`），非 `0xFF` | **本实例排除** |
| B. 毒化 `render=0xB10CDF00` 被间接调用 | 块回调唯一调用点 `paint.c:1425` `if (b->render) b->render(b->id)`；毒化写点 `btable.c:62-66` | `rnd=00000000`；EIP/CR2=`0x2612??0c`，与 `0xB10CDF00` 无位运算/字节排布关系 | **本实例排除** |
| C. paint/textlayout 打点全局写坏产品状态 | 新增 `g_draw_id/kind/render`、`g_txt_phase` 均 `volatile uint32_t`，仅 BSOD 转储读取；产品路径不读这四个变量 | `txtph=00000000`；静态无通路把它们写成代码指针 | **倾向不成立** |
| D. 标题栏 `align_main` 收口（`25b978b2`） | `settings.c:959-1041` 布局重排；`titlebar.c` 探针只读几何；`compose.c:799` 帧尾调用 | 布局改动不写函数指针、不造返回地址；产不出 ring0 取指野指，症状应是几何越界 / 像素错 / 命中错 | **形态不符**（未活体复验） |

### 1.5 未闭合环节：哪个槽被写入 PDE9 地址

静态已核：

- 后端钩子槽只在初始化赋值：`be_vbe24.c:1160-1165`、`be_vbe.c:650`、`be_gfx.c:239`、`be_text.c:478`；运行期 `be` 全局仅由 `render.c:728 switch_backend`（`be = nb`，`nb` 恒为四个静态后端之一）与 `render.c:767` 初始化写入，**无任何把用户区地址赋给后端钩子的代码路径**。
- 间接调用候选：`render.c:1650` `if (be->mouse_cursor) be->mouse_cursor(e.x, e.y, 1);`（反汇编 `con_mouse_poll` 内 `[be+0x3c]` 取值后 `call eax`，偏移 0x3c 按 `render_be.h` 字段顺序对应 `mouse_cursor`）。但故障时 `eax=013022ac`（.bss）而非野指 `0x2612??0c`，与"`call eax` 且 eax=野指"的简单假设不完全吻合，故该调用点只列为**候选方向**，未坐实。

**阶段二待取证**：完整 SP 24 字 + FR 5 帧逐帧 nm 反推；在后端钩子槽 / 块回调槽 / 钩子表 / 实例 `focus_ud` 加写守卫（非内核 `.text` 区间即记日志）；定位把 PDE9 地址写入该槽的指令。

## 2. 每轮矩阵（回退项 / 构建 / 串口关键行 / 门禁结果 / 命中率）

> 口径：样本量偏小（协议要求每个配置连跑 3 次，本轮受 QEMU 窗口预算限制 n=1–2），命中率仅作趋势参考，不作为锁定依据。

| 轮次 | 配置（相对 HEAD e1e77a56） | 构建 | 构建 OK / strict | 串口关键行 | 门禁结果 | 命中率 |
|---|---|---|---|---|---|---|
| R0 基线 | 原样：毒化开启（`btable.c:62-66` 三行生效） | PE `6a87c850…`、ISO `39b3309a…`（与交接 §4 一致） | 是；`check_link_layout --strict` RC=0 | window：无 fault，`TERM:open=True`，四条 ink PASS；menu：`eip=2612470c`，`MENU_SEL_ROW=ERROR` | window `WINDOW_INK=GREEN` rc=0；menu `MENU_SEL_ROW=ERROR` rc=2 | window 0/1 崩；menu 1/1 崩 |
| RA A 轮 | 回退毒化三行：`btable.c` 毒化段收进 `#ifdef CATOS_GUI_POISON`（默认关闭，未定义该宏即不写 render/kind/usr；保留 `free_next/free_head` 链与 BSOD 打点） | PE `ef90781d…`、ISO `52ad9eea…` | 是；strict RC=0 | menu：`eip=2612120c`（`p4c/serial-menu.log:65,69`）；window：`eip=2612480c`（`p3c/serial-window.log`） | menu `MENU_SEL_ROW=ERROR` rc=2；window 复现 #PF（console 被中断，串口以 p3c 日志为准） | menu 1/1 崩；window 1/1 崩 |

**A/B 判读**：毒化关闭后 menu 仍 1/1 崩，野 EIP 形态不变（`0x2612??0c`，PDE9 区），故**毒化不是触发因**。毒化在 `4789a6bd` 里的定位本就是诊断手段（让 UAF 落在可识别 EIP），复核报告-B §4 同此判断。`25b978b2` 本轮未做回退活体实验（见 §4 遗留风险）。

### 2.1 探针轮取证（PF:HOOK / BTF / BTA / CALL / MC）

探针规格：`artifacts/pf/探针规格-B.md`。三探针 + 后端 mouse_cursor 探针，全部只读取/打印/区间比较，不改控制流、不 abort、不引入新的间接调用。

| 构建 | PE / ISO sha | 探针 | 轮次 | 崩 | BAD / 越界 | 观测计数 |
|---|---|---|---|---|---|---|
| P1 | PE `c6de61ca…` / ISO `31b3e5ec…` | HOOK+BTF+BTA+CALL | window ×3（run1/2/3） | 0/3 | 0 | HOOK 12、BTF 43、BTA 61、CALL 0 |
| P1 | 同上 | 同上 | menu ×1（16:14） | 0/1 | 0 | HOOK 1、BTA 49、BTF 0、CALL 0 |
| P2 | PE `9b75abf8…` / ISO `d9ecdcda…` | 追加 PF:MC | menu ×3（mc1/2/3） | 0/3 | 0 | HOOK 1、MC 0、BTF 0、CALL 0 |
| P2 | 同上 | 同上 | window ×3（mc1/2/3） | 0/3 | 0 | HOOK 12、BTF 43、MC 0、CALL 0 |

- 探针轮合计 **10/10 未崩**；全量串口扫描无 `BAD`、无 PDE9 区间值（`0x24/0x26/0x27` 开头）、无毒化常量 `0xB10CDF00/0xDEADBEEF`。
- 所有被观测到的钩子/回调 `fn`（`01088370`、`01090a40`、`0108e3d0`、`010c4e40` 等）均落在合法内核 `.text` 区间 `[0x1000000, _bss_end=0x01a300a8)`；`PF:BTF` 释放块五槽除上述内核文本回调外全 0，无残留野回调。
- **覆盖缺口（必须注明）**：`PF:MC` 在本批 10 跑里计数为 0——`con_mouse_poll` 在 `con_gui_owned=1`（GUI 会话）时于 `render.c:1645` 早退，`render.c:1650` 的 `be->mouse_cursor` 间接调用在 GUI 菜单/终端路径上**未被探针观测到**。该槽是否被踩，本轮没有证据。
- **判读限制**：探针在热路径（每 free/alloc/按键）追加串口写，改变了时序与代码布局；基线会崩的状态在探针构建里未复现。**"未见越界"不等于"槽位已证明干净"**——故障帧未到达，观测窗口没覆盖到写出野指的那一瞬。

### 2.2 MC2 无条件观测轮（PF:MC2 / PF:BE / 哨兵）

针对 §2.1 缺口②：`PF:MC2` 改为在 `con_mouse_poll` 入口**无条件**打印（不再因 `con_gui_owned` 早退漏看），留档 `be / be->mouse_cursor(cur) / own / ret` 与 `be` 两侧 4 字节哨兵；`PF:BE` 在 `render_init` 与 `switch_backend` 写点后各落档。`be` 合法性按"等于四个静态后端之一"判定；越界只打不 abort，不改控制流。

- 构建：PE `b10829c2…`、ISO `2e1fddf7…`；`check_link_layout --strict` RC=0；`_bss_end=0x01a300a8`。证据 `artifacts/gate/pf-bisect-20261213-1631-probe2/`（含 `kernel.pe`、`nm.txt`、`sha.txt`、`menu1/2/3`）。
- menu1：GREEN，无 fault；MC2 `be=011c8360 cur=0101f370 own=0`，哨兵完好。
- menu2：门禁被中断（孤儿 QEMU 已杀、锁已释放）；已落盘串口直到 `own=1`，`be/cur` 合法、无 BAD。
- menu3：**复现 #PF** `eip=cr2=2612540c`、`esp=011dba14`、`eax=013032ac`、`kind=4 rnd=0 txtph=0`；崩溃前最后一条 MC2（`own=1` GUI 态）：`be=011c8360 cur=0101f370 ret=010221ba`，哨兵 `glo=be110c01 ghi=be110c02` 完好；**全轮 0 条 `BAD-BE` / `BAD-cur` / `GUARD-CLOBBER`**。

**判读（按规格三选一下落）**：本次不属 (a)——MC2 快照里 `cur` 没有落在 PDE9 区间；也不属"3 次全崩"，仅 menu3 一帧复现。崩溃帧 `be` 与 `mouse_cursor` 槽在最后快照中均合法，**野指不是经观测到的 `be->mouse_cursor` 跳进来的**；按 (b) 方向归到"崩点在别处"。覆盖缺口②本轮已补上：`own=1` GUI 态的 `mouse_cursor` 槽首次被观测且快照干净。样本量不足（menu2 中断、未跑 window），不能据此给 `mouse_cursor` 槽/`be` 指针出最终排除结论。

### 2.3 MC2 补样 + 旧源码对照（16:54 轮，复用 PE `b10829c2…` / ISO `2e1fddf7…`）

> 本轮不新增探针、不改产品代码；(a) 复用 `df0aec57` 的 MC2/哨兵探针采样，(b) 旧源码 `0c0831e3` 对照。证据目录 `artifacts/gate/pf-bisect-20261213-1654-mc3/`。重点问题：3 次 menu 里 `be->mouse_cursor(cur)` 是否有一次落在 PDE9（`0x24/26/27` 开头）。

| 轮次 | 配置 | 组 | PIN 结果 | #PF eip/cr2 | esp / eax | 崩溃前最后 MC2（be/cur/own/ret） | 哨兵 / BAD |
|---|---|---|---|---|---|---|---|
| mc3-menu1 | MC2 探针 PE `b10829c2` | menu | GREEN（rc=0） | 无 fault | — | 末条 `be=011c8360 cur=0101f370 own=1 ret=010221ba` | glo=be110c01 ghi=be110c02；BAD 0 |
| mc3-menu2 | MC2 探针 PE `b10829c2` | menu | 几何断言 GREEN；断言后串口 #PF | `eip=cr2=2612060c` | `esp=011dba14 eax=013032ac` | 末条 `be=011c8360 cur=0101f370 own=1 ret=010221ba` | 哨兵完好；BAD 0 |
| mc3-menu3 | MC2 探针 PE `b10829c2` | menu | GREEN（rc=0） | 无 fault | — | 末条 `be=011c8360 cur=0101f370 own=1 ret=010221ba`；cur 全集 `{0, 0101f370}` | 哨兵完好；BAD 0 |

**menu 三跑结论**：3 次 menu 中 `be->mouse_cursor(cur)` **没有一次落在 PDE9（`0x24/26/27` 开头）**——cur 全集仅 `0` 或合法 `.text` `0101f370`；唯一一崩（menu2）的末帧快照 cur/be/哨兵全合法。野指不经观测到的 `mouse_cursor` 槽跳入。

| mc3-window1 | MC2 探针 PE `b10829c2` | window | ERROR rc=2 | `eip=cr2=2612310c` | `esp=011dba14 eax=013032ac` | 末条 `be=011c8360 cur=0101f370 own=1 ret=010221ba`；cur 全集 `{0, 0101f370}` | 哨兵完好；BAD 0 |
| mc3-window2 | MC2 探针 PE `b10829c2` | window | GREEN（rc=0） | 无 fault | — | 末条 `be=011c8360 cur=0101f370 own=1 ret=010221ba`；cur 全集 `{0, 0101f370}` | 哨兵完好；BAD 0 |

**window 两跑结论**：cur 同样从未落 PDE9；window1 一崩末帧快照 cur/be/哨兵全合法。

| oldsrc-menu | 旧源码 `0c0831e3`（无探针）自构 ISO `c0402465…` | menu | ERROR rc=2 | `eip=cr2=2612440c` | `esp=011d9a14 eax=013012ac` | 无 MC2（旧源码无探针） | 无探针；`kind/rnd` 见 BSOD 转储 |

**旧源码对照判读**：旧源码 `0c0831e3` + 今天构建链跑 menu **同样 #PF**（`0x2612440c`，同 PDE9 形态；`esp/eax` 随布局漂移到旧件值 `011d9a14/013012ac`）。据此钉死：**#PF 是潜伏内存安全缺陷，被构建链/布局变化与触发概率暴露，不是今天 `25b978b2`/`4789a6bd` 两笔改动新造**。样本 n=1，旧源码未做 window/多轮复测。

### 2.4 PF:NODE / PF:TXT / PF:TXT-buf / PF:SP + anim_cb 探针轮（18:22–18:28）

> 探针构：PE `7d400454…` ISO `4060ff54…`，提交 `6dae6bac`（前序 `8f211789`），strict RC=0，`_bss_end=0x01a30168`。探针：`paint_node_r` 入口 PF:NODE 环形最近 8 条（id/kind/render/父 id）；`txt_draw_block_lr` 入口 PF:TXT（id/kind/fs）+ PF:TXT-buf（折行缓存 `la[]` 栈地址/长度 `lasz=0xa0`，粗体 scratch `b8[16]` 地址）；字形源指针区间断言；`compose.c:105` anim_cb 前 `PF_CHK_CALL` 区间断言；`bsod.c` 栈 dump 前补 esp-16..esp 四字 PF:SP（PDE9 标记）。证据目录 `artifacts/gate/pf-txt-20261213-1710/`。
>
> **时序纠正（复核方 §18 排序有误）**：`paint.c:1422-1427` 顺序为 `g_draw_render=b->render; if(b->render) b->render(b->id); g_draw_render=0;`（volatile 存储，编译器不重排）。三次现场全 `rnd=0`，故"崩在块 render 回调里"已被现有打点否掉；`eip==cr2` 只剩 ① 未探过的间接 call/jmp、② ret 到被写坏返回地址两种机制。

| 轮次 | 配置 | 组 | PIN / 门禁 | #PF eip/cr2 | esp / eax | 崩溃前最后 8 条 PF:NODE | 首个越界值 |
|---|---|---|---|---|---|---|---|
| W1 menu1 | 探针开 PE `7d400454` | menu | MENU_SEL_ROW GREEN，rc=0 | 无 fault | — | seq 连续，NODE 见串口（无崩溃截断） | 无 |
| W2 menu2 | 探针开 PE `7d400454` | menu | GREEN，rc=0 | 无 fault | — | NODE=166，TXT-buf=70 | 无 |
| W3 menu3 | 探针开 PE `7d400454` | menu | GREEN，rc=0 | 无 fault | — | NODE=166，TXT-buf=70 | 无 |
| W4 window1 | 探针开 PE `7d400454` | window | TERM:open=True，WINDOW_INK GREEN，rc=0 | 无 fault | — | NODE=317，TXT-buf=106 | 无 |
| C1 ctrl-menu1 | **探针关 + 毒化关** `4827551e`（PE `ef90781d…` ISO `52ad9eea…`，`_bss_end=0x01a2f0a8`，PE 无探针字符串） | menu | 串口 #PF（帧级门禁仍 GREEN） | `eip=cr2=2612510c` | `esp=011daa14 eax=013022ac` | 无 NODE（探针关） | 栈 SP6=esp+0x18=`2612510c`（PDE9） |

**对照判读（heisenbug 确认）**：探针开 4/4 未崩，探针关 1/1 崩**同型** #PF（`int=0xe err=0`，`eip==cr2`，`cs=8` ring0，PDE=0/PTE=0 完全未映射；BSOD `draw=6 kind=4 rnd=0 txtph=0`；`esp=011daa14` 落在既往 `011d????` 栈段，`eax=013022ac` 符既往 `0130?2ac` 形态）。**新探针改变了 BSS 布局/执行时序而掩蔽缺陷，探针开的"未崩"不能当作干净信号**；缺陷在探针关构建里仍稳定可复现。

**栈槽定位（C1）**：野值 `2612510c` 在 `SP6`（`esp+0x18=24`），**不在 `esp-4`**。该轮"更像间接槽跳入"的判断已由 §2.5 trace 取证更正为协作帧返回槽被写坏。栈上数据槽归位：`SP9=013022ac`（`_tasks+0x2c`）、`SP10=01301ad0`（`_idle_stack+0xfc0`）、`SP20=01021f6a`（`_kb_getkey_timed+0x1a`，输入轮询返回槽线索）。崩前帧 `GUI:frame n=211`（151/181/211 后）。

### 2.5 指令级 trace 取证（19:18–19:24，探针关对照 ISO `52ad9eea` / PE `ef90781d`，不重编、不插桩）

方法：QEMU `-d exec,int,in_asm`。w1 带 `-dfilter 0x1000000+0x900000`，触 500MB 守护 rc=4 未崩；w1b/w2 退 `-d int,in_asm`。runner `tests/pf_trace_run.py`、分析 `tests/pf_trace_analyze.py`；证据 `artifacts/gate/pf-trace-20261213-w1/`、`-w1b/`、`-w2/`（含 `kernel.pe.ctrl`、`nm-ctrl.txt`、`run-summary.json`、`归位笔记.md`）。

| 窗 | #PF | eip/cr2 | esp | trace 行 | gzip |
|---|---|---|---|---|---|
| w1（filter） | 否（守护截断） | — | — | 8,404,209 | 4,807,435 B |
| w1b（no-filter） | 是 | `2612160c` | `011daa14` | 685,557 | 460,432 B |
| w2（no-filter）  | 是 | `2612520c` | `011daa14` | 786,494 | 529,523 B |

**末 TB 链（两窗逐字一致）**：`_gui_frame+0x444 → _sh_paint+0x1e9 → _gui_frame+0x6f0 → _gui_frame+0x880 → _reschedule+0x60`；末 TB
```
0x10052b0: mov %edx,%eax
0x10052b2: pop %ebx
0x10052b3: jmp 0x1003ad0      # 直接 jmp -> _schedule_to
```
异常在其后未被记录的 TB 抛出。

**跳飞点定位（推翻"间接槽"假设）**：
- `_schedule_to`（0x1003ad0）非 park 路径调 `_cpu_switch_to`（0x100024b）。
- `cpu_switch_to` 是 **callee-saved-only 协作帧**：prologue push ebp/ebx/esi/edi（16B），保存 `prev->ksp=esp`，换入 `esp=next->ksp`，epilogue pop edi/esi/ebx/ebp，`ret`（0x100025d）从换入任务栈弹出保存返回地址。
- 两窗野 eip 都是被该 `ret` 从换入任务 kstack 弹出的保存 eip；**33 条间接 call*/jmp* 清单寄存器值无一等于 `0x2612xxxx`**。机制落位：**ret 到被写坏的内核栈 eip（机制②）**，不是寄存器间接槽跳飞。
- 复核方 §17"cs=8 不符 ring3 帧、否掉 resume 通路"对 ring0 协作切换不成立：`cpu_switch_to` 的 `ret` 恢复的就是内核 eip，cs 保持 8。

**静态核对 a/b/c**：

a) **帧字数**（`cpu.s:179-185` ↔ PE `0x100024b`）：协作帧低→高 `[edi][esi][ebx][ebp][retaddr]`，共 20B；不含 eip/cs/eflags，非完整中断帧。idle 手搭帧与之匹配（`ksp=top-20`，`[ksp+16]=idle_main`，`task.c:268-272`）。

b) **三路径帧假设一致性**：
  1. 协作让出（`next->ring0 || !resume_frame`）→ `cpu_switch_to`：20B callee 帧；
  2. ring3 park → `cpu_switch_park_and_resume`：prev 存 4-callee 帧，next 走完整 ISR 帧（popal + pop segs + add 8 + iret）；
  3. 定时器抢占 ring3 → `c->ksp=f` 完整 ISR 帧，`resume_frame=1`，irq_0 stub 换 esp 后 iretl。

  守卫：定时器只抢占 ring3（`(f->cs&3)!=3` 早退，`task.c:479`）；ring0 置 `need_resched` 并回原帧。本崩在 ring0 shell 协作路径，未观察到跨格式切换。

c) **esp 归属**：
  - boot 主栈 `[stack_bottom 0x11d78a0, stack_top 0x11db8a0)`；`esp=011daa14` 落此区间 → **boot 主栈（tid 0 shell ring0 内核栈）**，非 `idle_stack`（`0x1300b10`+4096）、非 `task_kstacks`（`0x12e2b00` 起）。
  - `SP10=01301ad0` = `idle_stack+0xfc0`（链上残留槽）；换入任务是 shell（tid 0），脏 eip 在 shell 协作帧的返回槽。
  - 栈帧链返回地址：`_menu_paint_sel+0x47` → `_kb_getkey_timed+0x1a` → `_sched_timer_tick+0x62`。

**根因形态（三选一，未闭到写穿点）**：
  ① 换出时保存错槽位（协作帧偏移/布局不一致）；
  ② kstack 越界写（栈溢出到帧区，覆盖协作帧返回槽）；
  ③ 用户任务帧被当内核帧恢复。

Heisenbug 解释：代码尺寸/栈深度一变，帧深度与槽位随之漂移；野值第三字节随布局漂（`0x16`/`0x52`/…），低字节恒 `0x0c`。

**野值地址归属（paging.h:90/119/120）**：`0x2612??0c ∈ [USER_EXT_BASE 0x2400000, USER_EXT_END 0x2800000)`（PDE9，ELF/PIE/匿名 mmap 区，偏移约 `0x212000`），是一个**用户代码地址**，不是任意野值；崩溃时 `cr3=0132e000`、`PDE=0`，即恢复那一刻当前地址空间里这块用户区未映射——等于跳进了"别的地址空间的用户代码地址"。

**静态帧布局核对（int_frame_t ↔ cpu.s，task.h:30-35 / cpu.s:85-207）**：
- ISR 帧低→高：`edi,esi,ebp,esp_k,ebx,edx,ecx,eax`（pushal）、`gs,fs,es,ds`、`intno,err`、`eip,cs,eflags`、`esp,ss`（ring3）；与 `cpu.s` 各 stub 压栈顺序逐字段一致。
- 协作帧（`cpu_switch_to`）低→高：`edi,esi,ebx,ebp,retaddr`，共 20B，不含 eip/cs/eflags；idle/r0-thread 手搭帧匹配。
- 三条路径帧型：① 协作让出（`next->ring0 || !resume_frame`）→ `cpu_switch_to` 20B 帧；② ring3 park → `park_and_resume`（prev 存 4-callee 帧，next 走完整 ISR 帧 iret）；③ 定时器/系统调用抢占 ring3 → `ksp=完整 ISR 帧, resume_frame=1`，由 `frame_resume`/`iretl` 恢复。
- 守卫：`schedule_to` 分支 `next->ring0 || !resume_frame` 走协作路径；ring3 且 `resume_frame=1` 走 park 路径；定时器只抢 ring3（`(f->cs&3)!=3` 早退，`task.c:479`）。**受控路径里未发现显式"ISR 帧进 / 协作帧出"或反之的错位。**

**待 watchpoint 二分的两条假设**（工具 `tests/pf_wp_catch.py` 已备，未实跑）：
- **命中**：PC 即写者。PC 在 `_cpu_switch_to`/`_schedule_to` → 保存协作帧按错偏移写；在 `gui_frame`/`sh_paint`/`txt_*`/`memset`/`memcpy` 一类 → 栈被越界/批量写。
- **零命中（NO-HIT）**：槽在本运行内未被写，是**栈上陈旧值被当返回地址弹出**——帧模型/ksp 偏移错位，恢复 esp 指到含旧 ISR 帧（带用户 eip）的位置。wp 客户端会在停住后尽力读 `_cur_task/_tasks/_idle_task_v` 的 `ksp@0x2c / kstack_top@0x28 / resume_frame@0x30` 留证。

### 2.6 GDB-RSP 写保护点取证（20:27–20:50，探针关对照 ISO `52ad9eea` / PE `ef90781d`，不重编、不插桩）

**工具与流程**：`tests/pf_wp_catch.py`，gdbstub（`-s` :1234）在野槽 `0x011daa2c`(=崩溃 esp+0x18)、`0x30/34/38` 上下 4 个写观察点；命中记录 `PC/符号/槽/值/第几次/当次 ksp`，自动重下点续跑，串口 PANIC 即停，增量落盘 `wp-hit.json`。值判据：落 `[0x2400000,0x2800000)` 或签名 `(v&0xffff0000)==0x26120000 且低字节==0x0c)` 记 `CANDIDATE-WRITER`，否则 `benign`。

**本轮先修的工具缺陷（前几窗作废，均无 guest 结论）**：
- 旧顺序先跑完触发键才下点（写者已发生）→ 改为 开机→桌面/首帧→开菜单→下点→`vCont;c` 续跑→再发触发键。
- RSP 串序：附着初始停住包 `T02` 排空；Z2 回包非 `OK` 重试；`m/g` 回包防御 `fromhex`；停住包不带 watch 地址时用下点前基线差值兜底定位被写槽。
- 每次命中都快照 `prev/cur/idle` 的 `ksp/kstack_top/resume_frame/tid`；串口 panic 轮询（不等 stub 停止包）；每命中即写盘，避免收尾抛错丢记录。
- 重复 benign（同 PC/槽/值）跳过不计上限、不重复快照；`max-hits` 默认 40，跑到崩溃/超时。
- 作废目录：`pf-wp-20261213-w1`（旧顺序）、`w2`（卡在被遮提示符正则空等）、`w3`（漏发开菜单命令致空闲）、`w4`（脚本 `NameError`）。

**有效窗 w5（`pf-wp-20261213-w5`，menu）**：8 次记录全部 `benign`，PC 均为 `_mark_all_paint`（`0x10830c0` 及 `+9/+a`），是 paint 函数自身栈帧在写保存寄存器/局部（值为代码地址 `0x01083b2b`、`0`、栈地址 `0x011daab0`），无野值；画到 frame n=151 撞满旧 8 次上限被收尾，**未复现崩溃**，本窗不构成 NO-HIT 陈旧结论。

**有效窗 w6（`pf-wp-20261213-w6`，menu）**：记录 40 次 + 跳过重复 benign 213 次；**12 次 `CANDIDATE-WRITER`**，特征高度一致：

| 项 | 值 |
|---|---|
| PC | `0x010245d5` = `_rtc_read+0x105`（`_rtc_read` 基址 `0x10244d0`） |
| 被写槽 | `0x011daa34`（崩溃 esp+0x20 邻槽） |
| 写入野值 | `0x2612220c`（#10/25–30）、`0x2612230c`（#35/37–40），签名吻合 |
| 命中时 esp | `0x011daa18`（贴近崩溃 esp `0x011daa14`） |
| 命中时 edi | `0x011daac0` = `rtc_read(&t)` 的 `t` 结构指针 |
| 当次 ksp | cur_task `ksp=0x011daab4`（task `0x01302280`）；idle `ksp=0x01301ad0` |

**解读（已按复核报告-B §25 独立核证更正，rtc 降级为同槽低字节覆写者，不是根因写者）**：

- **指令偏移更正**（对照 PE `ef90781d` 实读反汇编）：`0x1024532: mov al,0x1e(%esp)` 写的是原始 BCD 月副本槽 `0x1e`，**不写 `0x1c`**；真正写 `0x1c(%esp)` 工作槽的两条是 `0x1024536: mov al,0x1c(%esp)`（原始 BCD 月 `0x12`）与 `0x10245d1: mov al,0x1c(%esp)`（bcd2bin 后月 = 12 = `0x0c`）。命中上报 PC `0x10245d5` 是 `0x10245d1` 的下一条，与 x86"写后报告"一致。
- **几何无越界**：`rtc_read` 入口 RA 槽 `esp0=0x011daa94`；4 次 push（ebp/edi/esi/ebx）后 `sub $0x6c,%esp`，帧底 `0x011daa18`，局部带 `[aa18, aa84)`；野槽 `aa34=esp0-0x60`，**落在 rtc 自身局部带内**，不存在把 4 字节用户指针越界写到该槽的指令，rtc 路径不构成越界写写者。
- **野值字节拆解**：`0x2612??0c` 小端 `[0c,??,12,26]`。低字节 `b0=0x0c` 是 rtc 新写的月（12 月）；两条 `mov al,0x1c(%esp)` 是单字节写，只改 `b0`，`b1/b2/b3` 不被触碰。高 3 字节 `0x2612??` 是**上一 occupant 压在该单元的陈旧 USER_EXT 用户指针残留**，rtc 产生不了这个形态；`t->year=2026`、内核 RA/堆/BSS 指针（高字节 `01`）均已排除（§25.2 逐字节表）。
- **接缝**：`call _cpu_switch_to` 会整 4 字节压 RA，干净协作帧 `b3` 必为 `0x01`；现场 `b3=0x26` ⇒ 该槽在陈旧 VA 落位后**没再被一次完整 call 覆盖**。
- **rtc 调用链（paint 路径静态对齐）**：`gui_idle_step`（chrome.c:5643）→ `clock_refresh(0)`（chrome.c:1578）→ `rtc_read(&t)`（chrome.c:1580）；`rtc_time_t t` 是 `clock_refresh` 局部（命中时 `edi=0x011daac0` 指向它），而野槽 `aa34` 在 `rtc_read` 自身帧局部带内。另一处建栏调用 `clock_refresh(1)`（chrome.c:1668）；shell.c:1983/2286/2379（date/fortune/cal）、fat.c:661、tls.c:768、user.c:193 亦经 `rtc_read`。两个 epoch 相隔 `0x80`，约一帧 rtc 栈用量，可对齐到同一 boot 主栈带。
- **已排除类别**：命中里未见 `memset/memcpy/批量 txt 写` 的 PC；`_cpu_switch_to` 帧保存按错偏移写的情形见 §2.7 实读。
- **帧级结论以 §2.7 为准**：本节只裁定 rtc 非越界写者、仅低字节同槽覆写；协作帧本身是否真帧、根因排序与错误 `ksp` 定位，见 §2.7.2–2.7.3（排序：① 错误/stale `prev->ksp` ＞ ② 栈复用未清零 ＞ ③ 越界写）。

### 2.7 崩溃帧寄存器拆解、错误 ksp 定位与 PF:KS 守卫（w2 trace 复核 + w7/w8 旁证）

#### 2.7.1 崩溃瞬间完整寄存器组（`pf-trace-20261213-w2/trace.log.gz` 行 8458/8459，零成本复核，不占窗）

- 行 8458（`v=20` 定时器抢入，shell 在自身深帧被抢）：`IP=0008:0100528d`，`SP=0010:011daae0`，`EAX=0ea0`，`ESI/EDI/EBP=0`。
- 调度入口反汇编：`0x010052b0 mov %edx,%eax`；`0x010052b2 pop %ebx`；`0x010052b3 jmp 0x1003ad0`（`_schedule_to`）。
- 行 8459（`v=0e #PF`）：`IP=0008:2612520c`，`SP=0010:011daa38`，`CR2=2612520c`，`CR3=0132e000`；寄存器：

  | 寄存器 | 值 | 寄存器 | 值 |
  |---|---|---|---|
  | EAX | `013022ac` | ESI | `00000008` |
  | EBX | `00000034` | EDI | `00000001` |
  | ECX | `00000001` | EBP | `00000018` |
  | EDX | `00000000` | ESP | `011daa38` |

#### 2.7.2 协作帧拆解：四保存寄存器全非法 ⇒ 这枚帧不是 `cpu_switch_to` 压出来的

`ret` 弹出后 `esp=aa38` ⇒ 弹出槽 = `0x011daa34`，协作帧基址（`ksp`）= `0x011daa24`。四次 `pop` 读到的 callee-saved 依次为：

| 帧槽 | 偏移 | 恢复寄存器 | 值 | 合法性 |
|---|---|---|---|---|
| `aa24` | `+0x00` | EDI | `1` | 非栈/对象指针 |
| `aa28` | `+0x04` | ESI | `8` | 非栈/对象指针 |
| `aa2c` | `+0x08` | EBX | `0x34` | 非栈/对象指针 |
| `aa30` | `+0x0c` | EBP | `0x18` | **不可能是任何真实帧指针** |
| `aa34` | `+0x10` | RA | `0x2612520c` | USER_EXT 野指 |

`edi=1 / esi=8 / ebx=0x34 / ebp=0x18` 一个都不是合法栈指针或对象指针，`ebp=0x18` 更不可能是真实帧指针。⇒ **这枚"协作帧"从来不是 `cpu_switch_to` 在这个深度压出来的**；`ksp=aa24` 是一枚**错误/stale 的 `prev->ksp`**（更早、更深 epoch 留下，或存错）。对照被抢时真实栈深 `esp=011daae0`，`aa24` 低了 `0xbc`（`0x11daae0 − 0x11daa24 = 0xbc`）。

#### 2.7.3 第三次修正结论（覆盖 §2.6 与 §25 排序）

1. **不是"干净协作帧被 rtc 覆盖低字节"**：四保存寄存器全非法，帧本身就不是真帧；rtc 覆写低字节的说法建立在"先有一枚真协作帧"的前提上，该前提已被现场否定。
2. **真因是恢复了一个错误的 `prev->ksp`**（`task.c:325-349` 调度路径疑点方向被现场坐实）：换入时 `mov next->ksp,%esp` 装进了 `aa24` 这枚陈旧/错指帧基址，`ret` 从 `+0x10` 弹出 USER_EXT 野指。`aa24` 相对当时真实深度（IRQ 抢在 `esp=011daae0`）低了 `0xbc`。
3. **rtc 字节写只是"签名制造者"，不是根因写者**：`0x1024536`（原始 BCD 月 `0x12`）/`0x10245d1`（bcd2bin 后月 `0x0c`）写 `0x1c(%esp)`，把该陈旧槽的低字节改成月 `0x0c`，使野值凑巧呈现 `0x2612??0c` 形态；rtc 几何已证无越界，高 3 字节 `0x2612??` 仍来自更早 occupant 残留。
4. **排序更新**：**① 错误/stale `prev->ksp`（帧 epoch 错位）＞ ② 栈复用未清零 ＞ ③ kstack 越界写**。§22/§23 的"跨地址空间用户 eip / 跨 CR3 有意传参"**彻底降为旁证**：`PDE=0`、`cr3=0132e000` 只说明残留 VA 当前空间未映射，不是调度路径主动装用户指针。

#### 2.7.4 旁证（w7 / w8，写保护点线已停）

- **w7（`pf-wp-20261213-w7`）**：记录 200 次、跳过重复 benign 2033 次；野值第三字节随秒/分漂移（`0x2612140c…2612250c`），低字节恒 `0x0c`。帧到历史崩溃帧 n=271 仍未崩——写保护点改变时序/布局（探针掩蔽 heisenbug，§4.2-7 同型），崩溃现场 dump / ebp 链 / `ksp+0x10` 对齐在保护点下未取得。
- **w8（`pf-wp-20261213-w8`，残留扫描窗）**：20 次记录、1 次候选（`rtc_read+0x105`，槽 `aa34`，`0x2612270c`，`esp=aa18` 落 rtc 局部带 `[aa18,aa84)`，`edi=0x11daac0=&t`）。扫满 `[0x011d78a0,0x011db8a0)` 16 KiB，除 `aa34` 外无其他 `0x2612??xx` / USER_EXT 残留字（`residual n=0`）；命中时 `tasks[0]`：`tid=0 / ring0=1 / ksp=0x011daab4 / resume_frame=0 / space.dir=0`。同窗 `_cpu_switch_to` 下一帧保存把干净内核 RA `0x01003b3d` 压入 `aa34`——该槽在下一次完整 `call`/换帧时会被整 4 字节干净覆盖。
- **写保护点线全线停止**：w7/w8 已证 heisenbug，不再加窗硬凑；后续靠 2.7.5 的只打印守卫在最少打点构建上钉 ksp 来源。

#### 2.7.5 PF:KS 只打印守卫（`task.c`，DIAGNOSTIC，默认关）

按复核-B §24.6.1 第 1 条，在 `schedule_to` 协作支 `cpu_switch_to` 调用前加帧合法性守卫（`kernel_v25/src/task.c`，宏 `CATOS_PF_KSP_GUARD`，默认 0；诊断构建 `-DCATOS_PF_KSP_GUARD=1` 开启）：

- 读 `*(next->ksp+0x10)`（saved RA）与 `*(next->ksp+0x0c)`（saved ebp）；RA 不在 `[0x01000000, 0x01b00000)`、或 ebp 不在 boot 主栈 `[0x011d78a0,0x011db8a0)`，即打一行 `PF:KS`：`ksp` + `edi/esi/ebx/ebp/ra/w14` 六字 + `next->tid / rf / cur=cur_task->tid`。
- `ksp` 本身不在可行栈/堆区间时，打 `PF:KS bad-ksp=` 后跳过解引用，避免二次 #PF 遮蔽现场。
- **只打印**：不 abort、不改控制流、不改返回值；命中后照常 `cpu_switch_to`。目的是把"谁给了这个错误 ksp"在串口钉住，回查 `next->ksp` 的上一次写入点。

**未闭合事项**：
1. 守卫开启后需在最少打点构建上抓一次 `PF:KS` 行：定位 `next->ksp` 被写成 `aa24` 这类陈旧/错指帧基址的赋值点（`schedule_to` 保存 `prev->ksp`、park/resume、`c->ksp=(uint32_t)f` 三条写入路径逐一对照）。
2. 把 `0x2612??xx` 压上 boot 主栈的**上一 occupant**（旧 ISR 帧 / 旧用户态帧 / 装载入口 / fr->eip / CE 映像入口 / .rodata 常量表之一）仍未定位；残留来源锁定后回查 §23.4 对应枚举项。
3. 探针/诊断提交（`30a66b2f`/`e72e53ae`/`df0aec57`/`6dae6bac`/`a66447b8`/`2f8ead6c`/`383951a1`/`d6894cb3`/本轮 `PF:KS` 守卫等）根因闭合后整体摘除。

### 2.8 崩态自抓（PF:CR）：两窗现场与帧字核验

#### 2.8.1 守卫落点（`intr.c`，DIAGNOSTIC，只打印）

放弃 GDB 写点路线（w1b/w2 崩、w7/w8 挂点不崩 = 时序扰动掩蔽，与插桩同类），改在 **#PF 处理入口、BSOD 打点之前**加只读转储 `PF:CR`（`kernel_v25/src/intr.c`，`isr_exception` ring0 `intno==14` 分支，`fault_record` 之后、`bsod_enter` 之前）：

- 打 `cr3 / cs / 故障 esp / eip / cr2`；
- 以故障 esp 锚定 16 字窗口（`base=esp-0x10`，`w0@base … w15@base+0x3c`）；
- `cur_task->tid / ksp / resume_frame`，可解引用时打 `ksp+0x10` 与 `[ksp..ksp+0x14]` 五字；
- ebp 链 5 级（`ebp / [ebp] / [ebp+4]`）。
- **只打印**：不 abort、不改控制流、不改返回值；越界指针不解引用，避免二次 #PF 遮蔽。根因闭合后随探针一并摘除。

#### 2.8.2 两窗现场（menu，诊断重建 ISO，对照 `52ad9eea/ef90781d` 未覆盖）

| 窗 | ISO sha256 前缀 | PE 前缀 | eip=cr2 | esp | cr3 | 关键寄存器 |
|---|---|---|---|---|---|---|
| 1 `diag-pfcr` | `a84b958c` | `8a189cda` | `2612110c` | `011dba14` | `0132f000` | EAX=`013032ac` EBX=`0x0b` ECX=1 EDX=0 ESI=8 EDI=1 EBP=`0x17` |
| 2 `diag2-pfcr` | `b183d72a` | `603f6a0c` | `2612140c` | `011dba14` | `0132f000` | EAX=`013032ac` EBX=`0x0e` ECX=1 EDX=0 ESI=8 EDI=1 EBP=`0x1c` |

两窗均 ring0 `cs=8`、`PDE=0/PTE=0`，野值低字节恒 `0c`；故障复现 **2/2**。证据目录 `artifacts/gate/pf-cr-20261213-w1/`（`serial-menu.log`、`cr-hit.json`、`nm-cr.txt`、`build.log`/`build2.log`、对照备份 `ctrl-52ad9eea.iso`/`ctrl-ef90781d.pe`）。

#### 2.8.3 帧字拆解（窗2，esp 锚定窗口 `win=011dba04`）

`cur_task->ksp=011dbab4`，`rf=0`；ksp 帧五字：

| 槽 | 值 | 判读 |
|---|---|---|
| `ksp+0x00` (edi) | `013032ac` | bss/任务区指针 |
| `ksp+0x04` (esi) | `01303280` = `_tasks` | 任务区指针 |
| `ksp+0x08` (ebx) | `01303280` = `_tasks` | 任务区指针 |
| `ksp+0x0c` (ebp) | `00000000` | 空帧链 |
| `ksp+0x10` (RA) | `01003b3d` = `_schedule_to+0x6d` | **合法内核 RA** |

- **取出的这枚 `ksp` 帧是干净协作帧**：RA 落内核代码段，保存寄存器为 bss/任务区指针 + 0，不是野指针。野 `2612140c` **不在**该 `ksp+0x10` 槽。
- 野 VA `2612140c` 落在当前中断带 `ba2c`；按 `ret@+0x10` 反推野帧基址 `ba1c`，其四保存槽 `ba1c=0x10 / ba20=0x10 / ba24=0x0e / ba28=0x00`，配合 `EBP=0x1c` 小整数——与 §27 一致，**该野帧不是 `cpu_switch_to` 压出的真协作帧**。
- 异常链 RA（BSOD 24 字栈转储）：`0x01087147 = _menu_paint_sel+0x47`（`menu_paint_sel=0x1087100`），`0x01021f6a = _kb_getkey_timed+0x1a`；调用链 `kb_getkey_timed → menu_paint_sel → schedule_to`。

#### 2.8.4 对「ksp 偏 0x10」假设的核验

> 本节两条 ksp 推断已在 §2.9.2 作废，结论以 §2.9 为准。

父代理线索：若 `aa44` 是 `menu_paint_sel+0x47` 内核 RA，则真帧基址可能是 `aa34`（`edi@aa34/esi@aa38/ebx@aa3c/ebp@aa40/ret@aa44`），存下的 `ksp` 比真帧基址低 `0x10`。

- 本批现场：存下 `ksp=011dbab4`，野帧基址 `ba1c`，两者差 `0x98`，**不是 0x10**；且 `ksp` 帧 RA 干净（`schedule_to+0x6d`），野跳不来自这枚已存 `ksp` 帧。
- 结论：**暂不支持"ksp 少减/多加 0x10"**；更贴近 §26 路径③——野帧在当前被抢占的栈带内，恢复路径误弹了该带的陈旧单元，而已存 `prev->ksp` 反而是干净帧。此点仍需在最少打点构建复抓、对照 `ksp` 三条写入路径（`schedule_to` 存 `prev->ksp`、park/resume、`c->ksp=(uint32_t)f`）后定案。

#### 2.8.5 §26 配套收紧建议（记下，是否改动待现场证据）

- `pick_ready`（`task.c` 轮询选任务）：跳过 `cur_task`，且只选 `state==T_READY`，避免把自身/非就绪任务作为 `next` 取出陈旧 `ksp`。
- 守卫若确认为陈旧 `ksp`：以该任务当前 `kstack_top` 重建协作帧或重新 spawn，而不是装载旧帧。
- 以上为复核-B §26.4 建议，**本轮不改产品逻辑**；待 PF:KS / PF:CR 现场再定取舍。

#### 2.8.6 写点 heisenbug 对照（记入 `08-debugging.md`）

- 无写点对照：w2 trace（`ef90781d`/`52ad9eea`）崩 `2612520c`；本次 diag 重建无 GDB 写点，menu 2/2 崩（`2612110c`/`2612140c`）。
- 带写点：w7/w8 挂 4 个 watchpoint 后帧到 271+/1400+ 不崩。
- 判读：写点/探针改变调度时序与栈布局，掩蔽了潜伏缺陷；带写点的"不崩"不能作为排除依据，复现必须在最少打点/无探针构建上做。

**未闭合**：
1. 野帧 `ba1c` 的 occupant 来源（旧 ISR/用户态帧、装载入口、`fr->eip`、CE 映像入口、.rodata 常量表之一）仍未定位。
2. 已存 `ksp` 帧干净、野 RA 却在当前中断带弹出——两者衔接（恢复路径为何弹 `ba2c` 而非干净 `ksp` 帧）待解。
3. 需在最少打点构建复抓 `PF:CR`/`PF:KS`，对照 `ksp` 三写入路径后再决定 `pick_ready` 收紧与帧重建修法。

### 2.9 采集缺陷正解、两条 ksp 结论作废与新问题陈述

> 本节口径覆盖 §2.6/§2.7/§2.8.4 中与"ksp 存错 / stale ksp"相关的推断；凡两处并存，以本节为准。

#### 2.9.1 采集缺陷：旧锚点是 `esp-0x10` 的估计值，不是真 trap frame

窗2 旧 dump 以 `win=011dba04`（`esp-0x10` 估计）打出的字里混入了 trap frame 字段（err/eip/cs/eflags）。

**故障前 esp 正解（更正）**：CPU 压 `eflags/cs/eip/err`，`err` 落在 `E-0x10`；实测 `err@ba28` ⇒ **`E = 0x011dba38`**（故障前 esp）。QEMU 打印的 `esp=011dba14` = `ba38 − 0x24`（`0x24 = 0x14` intno+4 段选择子 + `0x10`），是 stub 压完选择子、尚未 `pushal` 时的 `esp_k`，**差值 0x24 不是帧错位**；不能拿它当帧锚。

按 `int_frame_t` 逐字段对齐，整套 frame 从 `b9f4` 起完全合法（`eax@ba10`、`ebx@ba04`、`ebp@b9fc` 全对）：

- trap frame 基址 = `&f->eip − 0x38 = 0x011db9f4`；
- 故障前 esp `E = &f->err + 0x10 = 0x011dba38`。

| 槽 | 字段 | 窗2 值 |
|---|---|---|
| `b9f4` | edi | — |
| `b9f8` | esi | — |
| `b9fc` | ebp | `0x1c` |
| `ba00` | esp_k | — |
| `ba04` | ebx | `0x0e` |
| `ba08` | edx | `0` |
| `ba0c` | ecx | `1` |
| `ba10` | eax | `013032ac` |
| `ba14` | gs | `10` |
| `ba18` | fs | `10` |
| `ba1c` | es | `10` |
| `ba20` | ds | `10` |
| `ba24` | intno | `0e` |
| `ba28` | err | `0` |
| `ba2c` | eip | `2612140c` |
| `ba30` | cs | `8` |
| `ba34` | eflags | `202` |

与 QEMU 寄存器（`eax=013032ac ebx=0e ecx=1 edx=0 ebp=1c`）逐一吻合 ⇒ 不是"窗口偏了"，而是锚到了 `esp-0x10` 估计值；正解锚点是从 int 帧槽地址反推的帧基址。

#### 2.9.2 两条 ksp 结论作废

取出的 `cur_task->ksp=011dbab4`，`rf=0`，`ksp+0x10=01003b3d = _schedule_to+0x6d`（干净内核 RA），保存寄存器 `013032ac / _tasks / _tasks / 0`。**保存帧是干净协作帧**。

- **作废①**："ksp 存错 / 偏 0x10"——否掉（含 §2.8.4 与父代理 0x10 偏移假设）。
- **作废②**：§27/§26 主结论"stale / 错误 `prev->ksp`（帧 epoch 错位）"——**作废**。故障发生在比 ksp 深 `0x7c` 的中断链内部（`E=ba38`，`ksp=bab4`），不是任务恢复点；已存 ksp 帧并未被拿来弹这枚野 eip。
- §2.7 排序①"错误/stale `prev->ksp`"降级为**已排除假设**；§2.6 中 rtc 的定位维持"同槽低字节签名制造者，非根因写者"。

#### 2.9.3 新问题陈述：谁把用户 VA 写进中断链返回槽

- 故障前 `esp=E=ba38`、`eip=野值 0x2612??0c` ⇒ 最可能是一条 `ret` 在 `esp=0x011dba38` 弹出 `[ba38]=0x2612??0c`；ret 后 `esp=ba3c`，CPU 再把 err 压回 `ba28` 覆盖原值（原始值被覆盖是机制必然，不是证据缺失）。
- `E=ba38` 比 `ksp=011dbab4` **深 `0x7c`** ⇒ 该 ret 发生在**中断处理链内部**，不在任务恢复点。
- 待查：谁把 USER_EXT 用户 VA 写进 `0x011dba38` 这枚中断链返回槽。paint 路径里 `edi` 合法持有 `0x2612??0c` 这类 block 指针；重点查 `_menu_paint_sel` / `_gui_mark_dirty` / textlayout 一带有无 `push %edi`（或把用户指针存进本函数帧）的指令。
- 复核方 §28 正在判"野 VA 被谁当成 eip / 返回地址"；两窗原始串口 + 16 字窗口 + bsod 24 字已交。

#### 2.9.4 下一窗采集口径（已落 `intr.c` PF:CR，只打印）

- 从 int 帧取槽地址：`E = &f->err + 0x10`（故障前 esp）；**不再按 esp 自己估帧锚**。
- 一段转储 `[E-0x60, E+0x40)`，标段基址 `E-0x60`（40 字，逐字标地址）；再打 `cur_task->ksp` 五字、`tss.esp0`、`cr3` 与 `cur->space.dir`（核是否同一地址空间）。
- 守卫仍**只打印**：不 abort、不改控制流、不改返回值；越界指针不解引用，避免二次 #PF；根因闭合后随探针一并摘除。

**未闭合**：
1. 写 `ba38` 返回槽的指令 / 调用点（`menu_paint_sel` / `gui_mark_dirty` / textlayout 一带 push 寄存器存用户指针）未定位。
2. 野 VA `0x2612??0c` 作为 block 指针的原始来源（USER_EXT 区哪段对象 / 常量）未定位。
3. `cr3` 与 `space.dir` 是否同一地址空间，待下一窗 PF:CR 对照。

### 2.10 下一步：路径级 A/B 二分（22:00 后只本地 commit，06:00 后补推）

放弃写点/watchpoint（heisenbug 掩蔽），改走时序扰动更小的路径级短路二分：

1. **三版诊断构建各 1 窗**，A/B 同 ISO 配置、同组、同窗长，每版记 sha：
   - (a) 基线：无探针对照构建，已证 2/2 崩（`2612110c`/`2612140c`）；
   - (b) 关掉鼠标轮询：`con_mouse_poll` 直接 `return`；
   - (c) 关掉 dirty 标记：`menu_paint_sel` 内 `_gui_mark_dirty` 调用点短路。
   哪一版不崩，写者就在那条路径里。
2. 命中后下一层：候选 `con_mouse_poll` / `kb_getkey_timed` / `menu_paint_sel` 三选一，逐函数短路。
3. 开关用 `#ifdef CATOS_PF_AB_*` 默认关，与毒化开关同风格；**不动产品主线逻辑**；每刀一提交、记用时。
4. 二分到函数后，再回头做 §24.6 的守卫式 fix，**3/3 不崩**才算闭合。

纪律：A/B 期间**不跑 15 门**；口径维持 **13/15 + 2 组 ERROR**，不得写成 15/15；闸门 15 分钟轮转，不连占两隙（别线 `o_000Bl72tRCw`/`o_000BJZe5X9F` 同抢）。

#### 2.10.1 A/B 首轮与硬闸修正（23:21）

- 开关已落 `build.sh`（`PF_AB_MOUSE`/`PF_AB_DIRTY` 环境，宏 `CATOS_PF_AB_MOUSE`/`CATOS_PF_AB_DIRTY` 默认关）与源短路：`render.c` `con_mouse_poll` 入口 return；`chrome.c` `menu_paint_sel` 内 mark_dirty 调用短路。
- **rc=0 定性**：旧 runner 主流程恒 `return 0`，退出码未接崩溃判定；`rc=0` 既不代表崩、也不代表干净，结论只看串口与 summary。
- **硬闸（已落 runner）**：有效窗必须串口出现 `menu-rect` 且 `GUI:frame n=` 最大帧号 ≥ 60；否则判 `INVALID-NO-MENU` 并以 **rc=7** 退出。落盘 `serial-<group>.log`、`run-summary.json`（`crashed/eip/esp/frames/menu/valid/iso_sha/pe_sha`）、`verdict.txt`、`nm.txt`。
- **A/B 台账（硬闸复核，全部 menu=yes、valid）**：
  - 基线 diag2 `b183d72a`/`603f6a0c`：#1 `CRASH eip=2612160c esp=011dba14 frames=3541`；#2 `CRASH eip=2612050c esp=011dba14 frames=2641`。**基线 2/2 崩，地基成立**。
  - (b) 关鼠标 `91203b00`/`65cdfdaa`：#1 `NO-CRASH frames=7531`；#2 `NO-CRASH frames=7441`。**鼠标轮询路径 2/2 全防**。
  - (c) 关 dirty `4d337d52`/`ba8d90e3`：#1 `CRASH eip=2612400c esp=011dda14 frames=4921`；#2 `NO-CRASH frames=7441`。**dirty 路径仅 1/2 阻断，不构成干净隔离**。
- 判读：写坏中断链返回槽的路径在鼠标轮询一侧；dirty 标记不是阻断点。下一层在 `con_mouse_poll` 子分支再切（中键 paste / 右键 sel_clear / 左键选区与 `sel_repaint_box` / 滚轮 `con_scrollback` / 拖动重绘 / `be->mouse_cursor` 绘制）。
- 续跑与原始证据见 `pf-ab-20261213-w1/AB-STATUS.md`。

#### 2.10.2 静态排除 event 队列拷贝 + e 版（事件 dispatch 短路）

- **静态核查 `mouse.c:343 *e = evq[tail]`**：`mouse_event_t` = 5×int + 4×uint8 = **24B**，全整数/字节、无指针字段；`evq` 元素类型与 `*e` 同一 `mouse_event_t`，sizeof 同为 24；出队/入队头尾均 `% EVQ_SZ` 有界。**结构体尺寸不一致压 RA 的假设被证伪**，野 VA `0x2612??0c` 不可能来自事件字段。
- **e 版**（`PF_AB_MOUSE_LOOP=1`，入口/MC2 观测保留，事件一到即 return、不进 dispatch）：`bf33f71a`/`941e72e5`，`run-e1/` **CRASH** `eip=2612000c esp=011dba14 frames=1441`。
- e1 崩链：`_sched_timer_tick+0x62(010066a2, task_tick_wake 之后) → _kb_getkey_timed+0x1a → _kb_getkey_timed+0x107 → _menu_paint_sel+0x47 → 野`。
- 判读：跳过事件 dispatch 仍崩 ⇒ 写者**不在**六子分支（左键/拖动/滚轮/右键/中键/cursor）；b 干净而 e 崩，差异只在 `con_mouse_poll` 入口 prologue/MC2 观测/`mouse_poll_event` 调用这一段，或定时器抢占/`con_tick` 路径。下一步静态核 `con_tick`/`sched_timer_tick` 抢占交换段与 `kb_getkey_timed`、`menu_paint_sel+0x47` 的栈存指针。

#### 2.10.3 RAG 守卫单变量取证（2026-12-14 00:27）

**作废记录**：早前 `ab-h-rag` 镜像 `4a9b04cb`/`c786ed9c` 系从 wt-shell 重诊断树构建，串口带 `PF:MC2`(1927)/`PF:NODE`(376)/`PF:TXT`(164)/`PF:BTA`(49)/`PF:HOOK`(6)，**非单变量**，对应 `b1/b2` 两窗（崩 391/451 帧）整批作废，不得作为 RAG 判据。

**基线保留样本**（diag2 `b183d72a`/`603f6a0c`，零鼠标注入）：`A1` 871 帧崩 `2612450c`、`A2` 3301 帧崩 `2612060c`、`A3` 2491 帧崩 `2612590c`，3/3 崩。

> **注记：下表为样本级事实，不代表结论。** 各行 eip/帧/命中数仅为当窗串口观测记录，不可作为根因定位或写者证据。

**单变量 RAG 镜像**：ctrl 树仅加 `-DCATOS_PF_RAG=1`（不含 MC2/NODE/TXT/BTA/POISON），ISO `913c14be` / PE `b044844f`。守卫挂 `con_mouse_poll` 返回前、`menu_paint_sel` 返回前、`kb_getkey_timed` 入口；每次调用检查自身 RA，不在 `[0x01000000,0x01b00000)` 即计数并前 20 条打印 `PF:RAG fn/ra/esp/n`，崩溃转储尾打 `PF:RAG total=N`。

| 样本 | 镜像 | 帧 | verdict | eip | esp | RAG fn 命中 | 鼠标注入 |
|---|---|---|---|---|---|---|---|
| s1 | `913c14be`/`b044844f` | 2671 | CRASH | `2612120c` | `011dba14` | 0（`rag_total=0`） | 0 |
| s2 | 同上 | 301 | CRASH | `2612190c` | `011dba14` | 0（`rag_total=0`） | 0 |
| s3 | 同上 | 1741 | CRASH | `2612000c` | `011dba14` | 0（`rag_total=0`） | 0 |

- 三窗崩链一致：`kb_getkey_timed+0x4a(0102203a) → menu_paint_sel+0x47(01087687) → 野`。
- **RAG 未命中**：三个挂钩函数自身 RA 均未被换野值（`rag_total=0`）。以上仅为样本级观测，不对"被踩槽位于哪一层帧"下结论。守卫口径：它钉住的是"被野 RA 进入的函数"，不是写入者 PC。
- **零鼠标注入仍 3/3 崩**（`mouse_events_approx=0`）：样本级事实为鼠标事件分支在本三窗未作为触发条件出现；不在此推断主假设路径。
- 待续：减法隔离（只改配置/构建开关，不写读点），按单任务 / 关 GUI / 关 tick 分步缩范围。

#### 2.10.4 直读帧槽守卫 v2026-12-14c（2026-12-14 00:40）

**探测器口径修正**：上一版用 `__builtin_return_address(0)`，-O2 下编译器可能读寄存器/栈副本，读不到被踩的栈槽。本版改为在挂钩函数**入口直接内存读帧槽 `[ebp+4]`** 存 `saved_ra`，**返回前再直读同一槽** `now_ra`：`now != saved` 或 `now` 不在 `[0x01000000,0x01b00000)` 即打 `PF:RAG-CORRUPT fn/ saved/ now/ esp/ ebp/ esp_rel/ n`，`esp_rel = esp - _tss`；前 20 条 + `PF:RAG total=N`。

**挂钩点（10 处 C 函数入口/出口）**：`task_sleep_ticks`、`con_mouse_poll`、`gui_mark_dirty`、`btable_get`、`schedule_to`、`usb_service`、`paint_node`、`paint_node_body`、`menu_paint_sel`、`kb_getkey_timed`（后者仅入口，多出口未挂 leave）。`cpu_switch_to` 为 `cpu.s` 汇编、无 C 入口帧，**不可挂**；`ser_write/ser_hex` 内联，跳过。

**单变量镜像**：仅 `-DCATOS_PF_RAG=1`，无 MC2/NODE/TXT/BTA/POISON；ISO sha256-8 `2b51a414` / PE `999afbe0`。自检：串口 `PF:RAG armed v2026-12-14c` 计数=1；PE 内零 MC2/NODE/TXT/BTA/HOOK 串。

| 样本 | 帧 | verdict | CORRUPT 条数 | 鼠标注入 |
|---|---|---|---|---|
| u1 | 1051 | NO-CRASH menu=yes | 1 | 0 |
| u2 | 6301 | NO-CRASH menu=yes | 0 | 0 |
| u3 | 6301 | NO-CRASH menu=yes | 0 | 0 |

**唯一命中原样（u1）**：

```
PF:RAG-CORRUPT fn=schedule_to saved=0100670d  now=00000001  esp=011dca08  ebp=011dca20  esp_rel=000031d0  n=00000001
```

- `saved=0100670d` 反推 = `_task_sleep_ticks(01006680)+0x8d`：`schedule_to` 是被 `task_sleep_ticks → task_block` 调进来的；被踩的是 `schedule_to` 停车帧自己的返回槽，由合法 RA 被改成 `0x00000001`。
- 与复核 §34.4 假设一致：`task_sleep_ticks` 空闲停车帧保留最久，最可能被后来者踩。本轮三窗**均未 #PF**，u2/u3 长跑 6301 帧未复现基线崩溃；**不得判"修好"**——守卫在热路径加了入口/出口桩，观测本身改变时序与栈布局，可能掩蔽 heisenbug；且 u1 仅 1051 帧、u2/u3 零命中，样本不足。
- 残留：污染槽 `00000001` 的写入者/写入指令未定位；`schedule_to` 停车期间被谁复用该栈帧，待下一刀（`schedule_to`/`task_block` 栈生命周期 + 停车帧保存区）核查。

#### 2.10.5 槽位定位与重叠核查 v2026-12-14d（2026-12-14 01:10）

**打点扩充**：CORRUPT 行补 `slot`（`ebp+4` 绝对地址）、`kstack`（`cur_task->ksp`）、`kstack_top`（`cur_task->kstack_top`），保留 saved/now/esp/ebp/esp_rel。单变量镜像 ISO `a105d5ce` / PE `22d09c25`，`PF:RAG armed v2026-12-14d`=1，零 MC2/NODE/TXT/BTA/HOOK。

| 样本 | 帧 | verdict | eip | CORRUPT | 鼠标 |
|---|---|---|---|---|---|
| v1 | 6331 | NO-CRASH | — | 0 | 0 |
| v2 | 6091 | CRASH | `01006773` | 1 | 0 |
| v3 | 3091 | CRASH | `01006773` | 1 | 0 |

**v2/v3 命中行完全一致（原样）**：

```
PF:RAG-CORRUPT fn=task_sleep_ticks saved=01022597  now=0100676d  esp=011dda18  ebp=011dda50  slot=011dda54  kstack=011dda54  kstack_top=00000000  esp_rel=000031e0  n=00000001
```

- `saved=01022597` = `_kb_getkey_timed(01022490)+0x107`（合法回栈 RA）；`now=0100676d` = `_task_sleep_ticks(010066e0)+0x8d`（自身 `jmp 1006715` 自循环地址）；崩点 eip `01006773` = `task_sleep_ticks+0x93`（`mov [ebp-0x2c],edx`，崩时 `ebp=0`/`1`，`cr2=ffffffd4/d5` 写访问错）。
- `kstack_top=0`：崩态 `tid=0` idle 任务记录该字段为空；`ksp=slot=011dda54`。
- **栈重叠核查**：14d PE 静态栈区间 `task_kstacks 012e5b00–01303b00`（15×8192）、`idle_stack 01303b10–01304b10`；`slot=011dda54` 远低于二者起点，**不在其他任务/空闲栈区间内**，落在 shell 自身 `011dxxxx` kstack。`esp_rel=0x31e0` 与旧崩态 `0x41dc` 是同一 kstack 的两个不同受害偏移，**不是两栈重叠**；性质仍为"自身 kstack 返回槽被踩"。
- **gdb 写点未挂**：本轮先跑样本，未 attach gdb；`slot=011dda54` 在 v2/v3 同构建下稳定，可作下一轮 `watch *(uint32*)011dda54` 目标。写点已知掩蔽崩溃，样本只用于抓写入者 PC，不据此做任何"不崩/排除"结论。
- 待办：在 `task_sleep_ticks`/`task_block`/`_reschedule` 停车窗口内，核查向 `011dda54` 写 `0100676d` 的指令；`now` 为函数内代码地址（非整数 1），写入者可能是邻栈 spill/回调槽搬运，而非布尔 `flag=1`。

#### 2.10.6 任务表栈归属枚举 v2026-12-14e（2026-12-14 01:35）

**② 谁在 boot 栈上跑**：14e 在首次 `schedule_to` 时一次性枚举任务表（`PF:TASK` 行）。镜像 ISO `cc5f9c79` / PE `c4d32c7c`，`PF:RAG armed v2026-12-14e`=1，零重诊断串。

```
PF:TASK-DUMP begin
PF:TASK tid=0 state=3 kstack_top=00000000  ksp=00000000  ring0=1 kstack_va=00000000  name=shell
PF:TASK idle tid=-1 kstack_top=01304b30  ksp=01304b1c
PF:TASK-DUMP zero-top=1
```

- **除 tid0 外，没有任何任务 `kstack_top==0`**（`zero-top=1`，仅 shell）。
- tid0 shell `kstack_top=0` 是**设计如此**：ring0 boot 任务，跑在 boot 栈（`011dxxxx` 区），字段不填；`ksp=0` 表示它当前正在运行、无保存帧。idle 自有栈 `01303b30–01304b30`，不与 boot 栈重叠。
- 本轮表内只有 shell + idle；**"两个执行上下文共用 boot 栈"在启动期不成立**。局限：dump 为首次切换时一次性，后台派生任务（静态 `task_kstacks`/kvheap 线程栈）需在派生后再 dump 一次，确认其 `kstack_top` 非 0。
- 14e 复跑 w1：5341 帧 NO-CRASH，CORRUPT 0。连同 14d v1 NC / v2 C / v3 C，守卫桩仍改变时序与栈布局，**不判修好**。

**① gdb 硬件写点——本轮未执行（环境阻塞）**：本机无 gdb 二进制（`/usr/bin` 仅 `gdbus`，`apt` 候选为空，无 sudo 可装），`qemu -s` + gdb attach 抓写者 PC 无法落地。槽位 `011dda54` 在同构建下稳定，待 gdb 可用后：断 `schedule_to` 入口 → 到 shell 停车 → `watch *(uint32*)011dda54` → 记录写者 PC/反汇编/当时 esp·ebp/tid·kstack_top/写入值，判定是否落在 `call`/`push`。写点已知掩蔽崩溃，只用于抓写者，不据此做排除。

#### 2.10.7 ESP 漂移监视器 v2026-12-14g（2026-12-14 01:30）

**探针**：`task_sleep_ticks`/`reschedule`/`schedule_to` 入口存 `esp0`，在 `call reschedule` 前、切换回来后各读一次 `esp/ebp`，`d=esp-esp0`；阈值 `|d|>0x40` 才打点（抑制 prologue 压寄存器的正常 `-0x10`），前 40 条，结尾 `PF:ESP total=N maxabs=.. fn=..`。镜像 ISO `efbb92ef` / PE `7724bb20`，`PF:RAG armed v2026-12-14g`=1，零重诊断串。

| 样本 | 帧 | verdict | eip | esp |
|---|---|---|---|---|
| e1 | 961 | CRASH | `ab706803` | `011de274` |
| e2 | 3001 | CRASH | `ab706803` | `011de274` |
| e3 | 901 | CRASH | `ab706803` | `011de274` |

**ESP 判读（三窗一致）**：
- `task_sleep_ticks` / `reschedule`：`total=0`、`maxabs=0x10`——函数体内 **`d=0`，无栈不平衡累积**；`0x10` 即 prologue 正常压寄存器。
- `schedule_to`：打点全部来自 shell↔idle 两栈切换（`esp=011de274` ↔ `01304af0`），`maxabs` 恒定 `0x12688c`（两栈固定落差），**不是单调 +0x4/+0x8 累积**；iter=1 切换回来后 esp 仍落回 `011de274`。
- **结论**：排除"栈不平衡逐轮累积"这条路径；现有迹象指向"切换回来后栈槽/esp 被换掉（`ksp` 存取偏移错）"方向。下一步在 `cpu_switch_to` 前后补 `esp_before/esp_next` 与 `ksp` 落槽对照（探针已在 `schedule_to` 留 iter 0/1 点可接）。
- 崩态 `eip=ab706803`（非内核 `.text` 段）、`esp=01006478`、`ebp=6a0cc483 bad`、`ksp=011dda24`；探针桩再次改变布局，eip 形态随构建漂移，不据此固定根因。

#### 2.10.8 切换前后槽位对照实验 v2026-12-14h（2026-12-14 01:55）

**目的**：质疑"钩子跨切换读帧"是测量伪影。在 `schedule_to` 的 `cpu_switch_to` / `cpu_switch_park_and_resume` 前后各按**绝对槽地址**读一次值（不依赖 ebp 回溯），打 `PF:SWAP slot= before= after= tid= esp=`，并打 `frame_ok`（ebp 是否落在 shell kstack `[011da8a0,011de8a0)`）。镜像 ISO `c85ec572` / PE `e3e230c2`，armed=1，零重诊断串。

| 样本 | 帧 | verdict | eip | 切换次数 | before≠after | frame_ok 1/0 |
|---|---|---|---|---|---|---|
| f1 | 1681 | CRASH | `ad876803` | 39 | 0 | 21 / 20 |
| f2 | 121 | CRASH | `ad876803` | 39 | 0 | 21 / 20 |
| f3 | 1561 | CRASH | `ad876803` | 39 | 0 | 21 / 20 |

- 三窗 watched slot 均为 `011de334`（本构建 task_sleep_ticks 帧槽；与 14d 的 `011dda54` 不同，布局随构建漂移，一窗一槽）。
- 事实：39×3 次切换 `before` 全部等于 `after`；`frame_ok` 约一半为 0（切到/切自 idle 栈时帧指针不在 shell kstack）。
- **工具级结论：切换期读点法不可信。** 不再由该批读点样本对切换相关缺陷做定性；14c/14d 各批 `PF:RAG-CORRUPT` 读数不作为写者证据。后续若再监视栈槽，只按绝对槽地址、切换两侧对照；该纪律已写入 `docs/developer/08-debugging.md`。
- 三窗仍崩于 `ad876803`；按规约停手，不再加探针，等新方案。

#### 2.10.9 切换内侧存/取侧记录 v2026-12-14h（SWAPREC，2026-12-14 02:07）

**目的**：放弃 GDB 写点（环境无 gdb，heisenbug 时序掩蔽），改为在 `cpu_switch_to` 存/取侧各落一次只读快照到固定 BSS 环 `swr_ring[64][8]`，开机首条打 `PF:SWAPREC base=` 报环基址，串口按编号对号，不依赖运行时指针。整段包 `#ifdef CATOS_PF_SWAPREC`，默认关。

**记录字段**（存侧）：esp 绝对 VA、ksp 槽地址、edi/esi/ebx/ebp、RA、待装入 next->ksp；取侧：落地 esp、恢复后 ebp，并判定 `ebp ∈ [save_esp, kstack_top)`，`in_frame=1` 落原帧、`0` 不落、`2` 判不了（区间不完整）。

**构建自证**：PE 内 `PF:SWAPREC base=` 计数=1；`PF:MC2/NODE/TXT/BTA/POISON/HOOK` 串全 0。镜像 ISO `ed93e448` / PE `3b6223d9`。

**g1（首窗，部分）**：`INVALID-NO-MENU frames=91`，未到 ≥120 帧硬闸；未崩（`crashed=false`）。记录已出，原样：
```
PF:SWAPREC base=0130a7c0
PF:SWAPREC n=1 prev_k=011dc2d4 next_k=01302ac0 ebp=011dc330 esp=011dc2f8 in_frame=0
PF:SWAPREC n=2 prev_k=01302ac0 next_k=011dc2d4 ebp=01302b1c esp=01302ae4 in_frame=2
PF:SWAPREC n=3 prev_k=011dc2d4 next_k=01302ac0 ebp=011dc330 esp=011dc2f8 in_frame=0
```
**g2/g3（补窗，有效样本）**：g2 `NO-CRASH frames=5011`、g3 `NO-CRASH frames=5431`，均 `menu=yes`、≥120 硬闸；探针开启期间未崩，**不计入"修好"**（探针改时序/栈布局，heisenbug 不可作排除依据）。

**`in_frame` 定性：判不了——记录器跨调用覆盖伪影（非真错位，也非有效校验）。** 补打 `save_esp/save_top` 后，两窗各 26 条记录、`in_frame=0`×13、`=2`×13，原样：
```
PF:SWAPREC n=1 prev_k=011dc2d4 next_k=01302ac0 ebp=011dc330 esp=011dc2f8 save_esp=01302ae4 save_top=01302b30 in_frame=0
PF:SWAPREC n=2 prev_k=01302ac0 next_k=011dc2d4 ebp=01302b1c esp=01302ae4 save_esp=011dc2f8 save_top=00000000 in_frame=2
```
- n=1 恢复回 shell 栈（`ebp/esp=011dc330/011dc2f8`），但存侧快照 `save_esp/save_top=01302ae4/01302b30` 是 **idle 栈**；n=2 反之。原因：`schedule_to` 是"停车后晚些才返回"，本次 `save` 的全局快照被**反向方向下一次 `save` 覆盖**，`restore` 取到的是对方任务的区间，配错了对。
- 因此 `in_frame=0` 是错配区间的产物，不能据此判定"恢复出的帧不是原帧"；`=2` 来自 shell tid0 `kstack_top=0`（boot 栈，无自有栈区间，判不了）。
- **记录器缺陷（待修）**：存侧快照必须按任务键存（`task_t` 内或环条目按 tid 索引），`restore` 只查 `prev` 自己的条目，不得用全局 `swr_save_esp/top`。修完前 `in_frame` 字段一律视为无效。
- 镜像（补 save_top 后）ISO `50203d11` / PE `bff03f65`。

#### 2.10.10 BTGUARD 回调槽体检 + 守卫拒派发 v2026-12-14h（2026-12-14 02:33）

**手段**：`#ifdef CATOS_PF_BTGUARD` 遍历 `btable slots[256]`（存活 `id!=0`），校验五类回调槽 `on_click/on_drag/on_dblclick/on_rclick/render` ∈ `[0x01000000, _bss_end)`；另体检 `usr/buf` 的 USER_EXT 残留指针区间 `[0x02400000,0x02800000)`。时机：首进桌面一次、每 60 帧抽样、#PF BSOD 前全表扫。派发点（input.c 321/419/456/483/504/509/595/659、paint.c 1427、registry.c 250-251）调用前 `bg_ok` 校验，非法记 `[guard] skip bad callback` 并拒派发。常量集中 `include/pf_btguard.h`。

**构建自证**：PE 内 `PF:BTGUARD` 格式串=1；`PF:MC2/NODE/TXT/BTA/POISON` 全 0。镜像 ISO `b3c3d997` / PE `fc75fc4f`。

**三窗结果（均 INVALID，frames=0，早崩）**：

| 样本 | 帧 | verdict | eip | cr2 | PF:BTGUARD | `[guard]` 拒派发 |
|---|---|---|---|---|---|---|
| h1 | 0 | CRASH | `01000015` | `a3e9b0ed` | 0 | 0 |
| h2 | 0 | CRASH | `01000015` | `a3e9b0ed` | 0 | 0 |
| h3 | 0 | CRASH | `01000015` | `a3e9b0ed` | 0 | 0 |

- 三窗确定性同点早崩（寄存器全同）：`ebx=00e8e8ec ebp=004c8dff esi=003a3a48 edi=019f1dcf esp=011da908`。
- **未见非法回调槽，也未见 USER_EXT 残留进 usr/buf**；`[guard]` 零次拒派发。
- **对照构建（2026-12-14 02:45）**：干净控制镜像 `sub-ctrl` ISO `22891b3f` / PE `faf08bff`（PE 内 `PF:BTGUARD`/`skip bad` 串=0），跑窗 c1 **frames=721**（≥120 硬闸过），CRASH `eip=00000029 esp=011da9f0`（baseline 野生 #PF，vector=0），**无 `01000015` 早崩**。⇒ **`01000015` 早崩确系 BTGUARD 改动引入的回归**，非基线既有。

**第 2 步归因（对着两版 PE 实测）**：
1. **入口点被改动**：否。两版 PE `start address` 均 `0x01000020`，`nm _start` 同为 `01000020`，入口未挤动。
2. **新增 BSS/`_bss_end` 把 `.text`/入口挤动**：否。`.text` 基址 `0x1000000`、入口 `0x1000020` 均不变；`_bss_end` 由 `0x1a2f0a8` 增到 `0x1a300c8`（+0x1020，下游增长，未顶到入口）；`btable_get` 等函数位移 `+0xf0` 属新增代码顺延，非布局挤压。
3. **体检/守卫在 GUI 初始化前被调用**：成立（最可能）。原守卫调用点未包 `#ifdef`、未挂"GUI 已初始化"标志，早期 bring-up 路径即对尚未安装的钩子求值；`bg_ok/kfn_valid/_bss_end` 被无条件编进多个 TU。

**第 3 步重新落地（已改码，待下隙重建复核）**：
- `pf_btguard.h` 全量收到 `#ifdef CATOS_PF_BTGUARD`；开关关闭时 `kfn_valid/bg_ok/is_user_ext` 给空宏，不引用 `_bss_end`、不产生新 codegen，纯基线构建与未加探针前一致。
- 体检 `btguard_scan()` 仍挂 `gui_frame` 内（首帧 + 每 60 帧）与 `intr.c` BSOD 前全表扫，均已 `#ifdef` 门控。
- 待办：BTGUARD=1 重建后复跑三窗，确认 `01000015` 是否消失；若仍早崩，按守卫点逐个二分（input/paint/registry）。

**v2 重建 + 扫描二分（2026-12-14 02:40）**：
- `BTGUARD=1` 重建 PE/ISO 与上轮逐字节相同（`b3c3d997`/`fc75fc4f`）——头文件 `#ifdef` 兜底只在开关关闭态生效，开启态 codegen 未变，故早崩依旧。h1 v2 复现 `eip=01000015 cr2=a3e9b0ed`，frames=0，`PF:BTGUARD=0`、`[guard]`=0。
- **二分 1：体检扫描排除**。摘掉 compose 首帧/抽样扫描挂钩（保留派发守卫）重建 `btguard-bisect-scanoff` ISO `6350ed6c` / PE `ef593099`；窗 b1 仍 `eip=01000015` frames=0。⇒ **早崩不是扫描读 btable 引起**，嫌疑落在 input/paint/registry 派发守卫类。
- **已知守卫自身缺陷（待修）**：原 `if (b->render)`/`act->on_click)` 空指针判断在替换为 `bg_ok()` 时被丢掉；`bg_ok(0)=1`，空槽会落到对 0 指针取指（与本早崩 eip 不符，但属必须补回的空判）。
- **下一分二**：按 registry（最早，gui_focus_set）→ paint（render 每帧）→ input（事件/钩子）逐类摘掉，一次一类，钉到单点。

**退回干净基线 + 单点最小守卫（2026-12-14 02:45）**：
- **定位到真正的非门控 codegen**：`schedule_to` 内 `esp_probe_enter/hit/done`、`task_dump_table`、`rag_frame_ok/read_slot/esp` 等调用**未包 `#ifdef`**，关开关仍编进产物；这才是 h1–h3 `01000015` 早崩的来源，并非回调守卫本身。
- 退回 ctrl HEAD 干净基线后，基线窗 base0 **1831 帧**崩 `eip=2612010c esp=011daa14`（目标缺陷形态，无早崩）。
- **单点最小守卫**（仅 `input.c:419` `act->on_click`）：保留原 `act->on_click` 空判，区间 `[0x01000000, 0x01a40000)` 内联判（上界 `0x01a40000` 为 `_bss_end≈0x1a2f0a8` 之上留余量，不引用 `_bss_end` 符号）；无扫描、无头文件宏、无 BSOD 全表扫。自证：`_start=01000020`，PE 内诊断串=0；镜像 ISO `1a9bb22f` / PE `fa63902a`。
- 单点守卫窗 g1 **1201 帧**崩 `eip=2612180c cr2=2612180c esp=011daa14`，无 `01000015` 早崩，守卫跳过=0。⇒ 基线缺陷形态保留；本窗未捕获到非法 `on_click` 回调。
- 注：ctrl HEAD 基线 PE/ISO 与 sub-ctrl `22891b3f`/`faf08bff` sha 不同——sub-ctrl 来自 wt-shell 工作树提交（函数位移高约 0x340），非 ctrl HEAD；行为级一致（进桌面 → 0x2612xx0c 崩）。

**8 点回调守卫（2026-12-14 02:54，窗 i1）**：
- 守卫点：paint `render`、registry `kf/wf`、input `on_click/on_drag/on_rclick/on_dblclick/wheel/key/inject_key`；每点 `fp && guard_ok(fp)`，区间 `[0x01000000, 0x01a40000)`（上界 `_bss_end≈0x1a2f0a8` 之上留余量，不引 `_bss_end`）；跳过打 `[guard] skip <fn> fp=%08x t=%d`，计数 `g_guard_skip`。共享头 `include/pf_guard.h`。
- 自证：`_start=01000020`；PE 内除 `[guard]` 外零探针诊断串；镜像 ISO `a64ac450` / PE `353aaeea`。
- **i1：1621 帧**崩 `eip=2612220c cr2=2612220c esp=011dba14`，无 `01000015`；**回调守卫 `[guard] skip` 命中 0 条**（串口唯一 `[guard]` 行是基线 `paging.c` 静态槽自检，非本守卫）。
- **判读**：崩点回到 `0x2612xx0c` 但 8 槽零命中 ⇒ 坏的不是这 8 个回调槽；转 §44.3 查 `cvchan.c:134 vma_mmap_anon` 用户缓冲链路、`task.c:2528` CE `SYS_MMAP` 对象 `+0x0c`。
- **样本可信度降级**：u/v/w、e1–e3、f1–f3、g1–g3、h1–h3 等旧窗跑在含未门控探针的树上，读数可用性降级（不推翻已记结论）。

**cvchan 用户缓冲对账（2026-12-14 02:58，窗 j1/j2）**：
- 探针：`cvchan_create` 打 `PF:CVSURF id/uaddr/bytes/w/h`；`intr.c` BSOD 前 `cvchan_pfaddr(eip,cr2)` 遍历 `cv_pool[8]`，判定 `cr2 ∈ [uaddr, uaddr+bytes)`，打 `PF:PFADDR in_surf/id/off`。镜像 ISO `ef68573b` / PE `6a0036e9`；自证 `_start=01000020`。
- j1：**391 帧**崩 `eip=2612130c cr2=2612130c esp=011dca14`；`PF:CVSURF=0`；`PF:PFADDR in_surf=0 id=0 off=00000000`。
- j2：**421 帧**崩 `eip=2612030c cr2=2612030c esp=011dca14`；`PF:CVSURF=0`；`PF:PFADDR in_surf=0 id=0 off=00000000`。
- **判读**：野值 `0x2612xxxx` 不落任何 cvchan 表面 ⇒ **排除 cvchan 像素缓冲链路**；转 `task.c:2528` CE `SYS_MMAP` 对象 `+0x0c` 方向。
- 保留口径：本 menu 会话未拉起带画布的 CE 应用（CVSURF 恒 0），对账在"无已分配表面"下完成；后续跑带 canvas 的 CE 应用须复核 `in_surf`。

**崩溃 eip 字节结构对账（2026-12-14 03:02，纯数据）**：
- 20 窗 `0x2612xx0c` 形态，byte3=0x26、byte2=0x12、byte0=0x0c 全恒定；字节1(HH) 取值 `00 05 40 00 06 20 20 45 28 06 52 59 19 00 12 01 18 22 13 03`。
- **趋势不成立**：相邻 9 增 9 减；Pearson(HH, 宿主分钟)=-0.403、Pearson(HH, 帧数)=0.064，无线性相关；HH 范围 `0x00–0x59`（含 >0x3B 的 0x40/0x59），越出分钟 0–59 与小时 0–23。
- 跨晚（12-13 / 12-14）同形态、HH 不受限，无系统性漂移。
- **判读**："时间结构误当指针"假设的单调与范围两条均不满足；HH 更像 USER_EXT arena 内偏移/槽号。主线性质暂维持野指针/野槽，**不改定性**。

**干净基线（零探针，2026-12-14 03:08，窗 c1/c2/c3）**：
- 全部探针 `#ifdef` 关；源码退回 HEAD，未跟踪 `pf_*.h/c` 不被引用。自证：`_start=01000020`，PE 无探针串，每窗 `^PF:`=0。镜像 ISO `52ad9eea` / PE `ef90781d`。

| 窗 | eip | frames | esp | cr3 |
|---|---|---|---|---|
| c1 | 2612340c | 301 | 011daa14 | 0132e000 |
| c2 | 2612080c | 2701 | 011daa14 | 0132e000 |
| c3 | 2612030c | 541 | 011daa14 | 0132e000 |

- 与 diag2 并列：diag2 a1 871 崩 `2612450c`、a2 3301 崩 `2612060c`、a3 2491 崩 `2612590c`；base0 1831 崩 `2612010c`。
- **判断**：新基线 **3/3 崩**，与 diag2 **3/3 崩**同量级；frames 量级可比（新基线 301–2701，diag2 871–3301）。eip 恒 `0x2612xx0c` USER_EXT 形态，`esp=011daa14`、`cr3=0132e000` 三窗一致；干净基线复现目标缺陷，无早崩、无探针输出。

**切入前帧 eip 体检（2026-12-14 03:19，窗 f1/f2/f3b）**：
- 唯一观测点：`schedule_to` 切入侧读 `next->ksp` 保存帧 eip（`int_frame_t->eip`，现成结构），命中 USER_EXT `[0x02400000,0x02800000)` 才打 `[frame] eip_in_user_ext tid/eip/ksp/n`；纯只读。其余探针族全关。自证 `_start=01000020`、每窗 `^PF:`=0；镜像 ISO `4dba29cd` / PE `d82e4fc2`。
- f1：NO-CRASH 5341 帧；f2：CRASH 2821 帧 `2612560c`；f3b：NO-CRASH 4561 帧（超时 SIGTERM，无 PANIC）。**`[frame]` 命中 0 条**。
- **判读**：保存帧 eip 切入时未带 USER_EXT 值 ⇒ 野 eip 不是"切入时就坏"，而是切入后内核代码运行中被弹出；下一步做栈上 ret 目标体检（只打日志）。
- 注：f3 仅 91 帧未过闸（崩 `2612360c`），样本降级不计入三窗。

**干净基线 `-d int` 重抓崩溃链（2026-12-14 03:26，窗 t1/t2，源码零改动）**：
- 基线镜像 ISO `52ad9eea` / PE `ef90781d`（零探针）；QEMU 仅加 `-d int -D int.log`，未用 `-d in_asm`。串口菜单驱动，零鼠标注入。
- t1：541 帧崩 `eip=2612450c cr2=2612450c esp=011daa14 cr3=0132e000`。栈 RA（深→外）：`menu_paint_sel+0x47 (01086e57)` → `kb_getkey_timed+0x1a (01021f6a)` → `sched_timer_tick+0x145 (01006785)`。
- t2：601 帧崩 `eip=2612250c cr2=2612250c esp=011daa14 cr3=0132e000`。栈 RA（深→外）：`menu_paint_sel+0x47 (01086e57)` → `kb_getkey_timed+0x1a (01021f6a)` → `con_tick+0x65 (01018f55)`。
- **分支性质**：三枚存活 RA 全部跟在**直接 call** 之后（t1：`gui_mark_dirty`/`con_mouse_poll`/`task_tick_wake.part.0`；t2：`gui_mark_dirty`/`con_mouse_poll`/`mouse_take_wheel`）；`menu_paint_sel`、`kb_getkey_timed` 函数体内部无间接 call/jmp。野 eip 站点自身未保留在栈上（其目标槽被覆盖）。
- **与旧链对比**：内层两帧 `kb_getkey_timed → menu_paint_sel` 在干净树上复现，`menu_paint_sel+0x47` 与旧记录偏移一致 ⇒ 旧链尾部在干净树仍成立，可升回可信；KB 帧在干净 PE 中映射为 `kb+0x1a`（旧 `+0x4a` 系带探针树位移，跨版本不可直接比偏移）。外层帧随 tick 入口（`sched_timer_tick`/`con_tick`）变化，属正常调度入口。
- **局限**：`-d int` 只记录异常投递，不产 TB/反汇编流；最后一条间接转移站点无法从 int.log 定位。间接嫌疑仍需靠栈上 ret 目标/回调槽体检（只打日志）。

## 3. 最终门禁 SUMMARY（真结果，未充数）

本轮**未跑全量 15 门**：根因未闭合，window/menu 仍会 #PF，强行跑全量只会复现既有红项。当前可核实口径（沿用交接 §1 与上一轮全量门）：

- 基线：**13/15 绿 + 2 组 ERROR**（`stack-window`、`stack-menu` 探针 rc=2）。
- 05:08 旧载荷（payload `ef52ca8d…`，source HEAD `0c0831e3…`）那份 15/15 不代表当天更晚改动，不作为"已绿"依据。
- 本线 R0 window 串口 SUMMARY（`p3c` 对应 console）原文：

```
== WINDOW_INK 产品路径终端窗口上墨守卫 ==
rect win=(8, 8, 384, 448) title=(8, 8, 384, 24) body=(12, 40, 376, 392) status=(12, 432, 376, 16)
ink win=10892 title=7440 body=1644 status=282
TERM:open=True
  PASS :: TERM:open in serial
  PASS :: window ink >= 200
  PASS :: title band ink >= 8
  PASS :: body band ink >= 20
  PASS :: status band ink >= 8
WINDOW_INK result=GREEN
== SUMMARY: STACK_BUTTON=SKIP REGION_CLOSE=SKIP RAISE_FLIP=SKIP ZORDER_TERM=SKIP WINDOW_INK=GREEN MENU_SEL_ROW=SKIP ==
```

- R0 menu 串口 SUMMARY 原文：

```
== MENU_SEL_ROW 菜单高亮落点行矩形守卫 ==
== SUMMARY: STACK_BUTTON=SKIP REGION_CLOSE=SKIP RAISE_FLIP=SKIP ZORDER_TERM=SKIP WINDOW_INK=SKIP MENU_SEL_ROW=ERROR ==
```

- 复核口径：`tools/gate_logcheck.py` 已把 SUMMARY 内 `=ERROR` / `=FAIL` 与"# SKIP 组视为未验证 rc=2"判红；绿必须由该工具内容校验背书，不只数日志份数 / 退出码。

> 待根因闭合后，需重跑全量 15 门（`ce e3 vprobe locktest pixel drag dedup kinds stack-stack stack-region stack-flip stack-ztwo stack-window stack-menu link`，命令见 `docs/developer/交接-2026-12-13.md` §6 / `tools/gate_all.sh`），产出带 `SUMMARY.txt` 的结果目录并过 `gate_logcheck`。

## 4. 提交 sha 列表与遗留风险

### 4.1 本轮提交（未 push）

| sha | 类型 | 内容 |
|---|---|---|
| `4827551e` | `diag(gui)` | `btable.c` free-list 毒化段收进 `#ifdef CATOS_GUI_POISON` 编译期开关、默认关闭；保留 `free_next/free_head` 链与 BSOD 打点。**诊断可观测性收口，不是 §5 野指针根因修复**。 |
| `637a4c70` | `docs(gui)` | 交接文档 §5.4 / §8 第 1 条 / §9 毒化陷阱改判；本轮要点 `回复要点/要点-2026-12-13-pf-bisect-A.md`。 |
| `30a66b2f` | `diag(gui)` | PF:HOOK（`input.c` 键/轮/注入三处）、PF:BTF/BTA（`btable.c` free/alloc 配对）、PF:CALL（`gui_int.h` 宏 + `paint.c` render、`input.c` 两处 on_click）区间探针。**临时诊断，用完即摘**。 |
| `e72e53ae` | `diag(gui)` | PF:MC 探针：`render.c:1650` `be->mouse_cursor` 间接调用前留档 `be`/`fn`/`ret`，越界追加 BAD-be/BAD ret，只打不 abort。**临时诊断，用完即摘**。 |
| `df0aec57` | `diag(gui)` | PF:MC2 无条件观测（`con_mouse_poll` 入口打 `be/cur/own/ret`，不再因 `con_gui_owned` 早退）+ PF:BE 写点落档 + `be` 两侧 4 字节哨兵；替换 `e72e53ae` 旧 PF:MC 块。**临时诊断，用完即摘**。 |
| `8f211789` | `diag(gui)` | PF:NODE ring8（`paint_node_r` 入口 id/kind/render/父 id）+ PF:TXT 入口/字形源指针区间断言 + `compose.c:105` anim_cb 前区间断言。**临时诊断，用完即摘**。 |
| `6dae6bac` | `diag(bsod,textlayout)` | PF:SP：BSOD 栈 dump 前补 esp-16..esp 四字 + PDE9 标记；PF:TXT-buf：折行缓存 `la[]`/粗体 scratch `b8[16]` 栈地址与长度留档。**临时诊断，用完即摘**。 |

- 按复核红线（复核报告-B §5.3），本轮**未申报真修**：根因（PDE9 野指针写入源）尚未锁定，"关毒化"不得当作生命周期修复。
- 探针提交 `30a66b2f` / `e72e53ae` 为临时诊断代码，根因闭合后应摘除；当前保留供阶段二复用。
- 若阶段二判定需要保留无条件毒化暴露 UAF，应回退 `4827551e` 的开关改动。
- 另：`artifacts/nightshift/任务时长台账.md` 为本并行复核线遗留的未提交脏改，非本线产物，未纳入本线提交；既有 `要点-2026-12-13.md` 未改动。
- 门禁证据（`artifacts/gate/pf-bisect-20261213-1546/`、`pf-bisect-20261213-1609-probe/`）在仓库内被 gitignore，仅落盘留存，未入提交；探针轮 PE 与 `nm -n` 符号表已随轮次留存（`kernel.pe(.mc)`、`nm.txt` / `nm-mc.txt`）。

### 4.2 遗留风险 / 待办

1. **PDE9 野指针写入源未定位（最高优先）**：window/menu 在基线载荷仍会 #PF；在锁定写入指令并做生命周期/引用置空修复前，不能申报 GREEN。
2. **探针快照不能替代最终排除**：MC2 轮 menu3 复现 #PF，崩溃帧 `be`/`mouse_cursor` 快照合法、哨兵完好，野指不经该观测槽跳入；但 MC2 每帧入口打一次，两次轮询之间被踩的槽仍未覆盖，不能据此给该槽/`be` 指针出最终排除结论。探针热路径串口写仍改变时序/布局，命中率随构建波动。
3. **下一步方向（复核规格-B §5，探针未见越界时转入）**：
   - 方向 1：`term_t` 缓冲越界覆盖栈返回地址——`term.c:45-61`（`ring[T_RING][T_COLS]`、`hist[T_HIST][T_LINE]`、`line[T_LINE]`、`title_buf[32]`、`status_buf[T_COLS]`）；写点 `t_insert`、`t_ring_push`（`term.c:151-157`）、历史回填（`term.c:208-210`）、`t_copy/t_cat` 长度裁剪。
   - 方向 2：非块槽的全局函数指针 / CE·VMA 地址泄漏——`chrome.c` 桌面图标链 `desk_item_blk[]:944`、`desk_item_render:1155`、`desk_item_drag:1236`；任务栏 `tb_ent[]` 回调；`popover.c`/`decl.c` 注册回调；`registry.c` `g_recs[]` 之外的钩子表。
4. **`25b978b2` 未做活体 A/B**：静态形态不符取指野指，但标题栏/设置窗几何副作用需独立复验。
5. **BSOD 24 字栈读缺守卫**：`bsod.c:601-605` 未做越界/空指针校验，`esp_k` 贴内核栈尾时可能二次 #PF 遮蔽原始现场（复核报告-B §6.2）。
6. **旧源码对照（MC3 已做）**：`/home/user/work/wt-pf-oldsrc` 检出 `0c0831e3`，今天构建链、默认 `QEMU_MEM=256` 跑 menu 同样 #PF `0x2612440c`，坐实"潜伏缺陷被布局变化触发"，不把责任算到 `4789a6bd` 头上；window 组与多轮复测样本仍不足。
7. **探针掩蔽 heisenbug（本轮新增）**：PF:NODE/TXT/SP 探针构 4 窗 0 崩，探针关对照 `4827551e` menu1 崩同型 `2612510c`。后续定位必须在探针关（或最少打点）构建上复现，探针开构建的"未崩"不可作为排除依据；故障注入同型判据见 `08-debugging.md` 对应小节。

### 4.3 阶段二建议步骤

1. 申请 `pf-verify` 槽位（≤12 min，menu 另开槽不混跑）：固定命令 `sh tools/qemu_window.sh run pf-verify 12 -- python3 tests/gui_stack_gate.py window --allow-skip`；menu 单独一槽。
2. 现场取证：完整 SP 24 字 + FR 5 帧，逐帧 nm 反推调用链；记录 `draw/kind/rnd/txtph` 实际值（`rnd` 应为 0 或 `[0x1000000,_bss_end)` 内合法 `.text`，不得为 `0xB10CDF00` 或 PDE9 野指）。
3. 写守卫：在块回调槽 / 钩子表 / 实例 `focus_ud` / 后端钩子槽写入处加区间校验，非内核 `.text` 区间即打点记录，反向追到写入指令。
4. 对照旧源码 `0c0831e3` + 新构建，判断是否布局/时序变化触发。
5. 定位后在生命周期层修复（摘除树 → 置空持有引用 → 取用前 `btable_get` 合法性校验；free-list 槽不从任何活树/菜单行表/任务栏投影/钩子链可达），再重跑全量 15 门并过 logcheck。
