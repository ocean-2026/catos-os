
## #243 b39（#243 方案①真正版）结果 2026-12-21 05:51
- b39（commit cdc6cf5d）：任务0(shell/GUI 主循环)迁至专属 32KiB 内核栈 `task0_kstack_buf`（`SCHED:task0-kstack` 留痕），`tasks[0].kstack_top` 非 0，移除 b36-b38 主栈跳过切换守卫（该守卫会让其它任务饿死）。
- 压测 6 轮（`artifacts/review/v291/pf-repro-b39.log`）：**5/6 no-crash**，round6 CRASH `eip=cr2=0x2612010c`，`esp=01285eec`、`ksp=01285f8c`（落在 task0 专属栈 0127e9f0..012869f0 内，不再是 boot 主栈），`eax=0132834c=&tasks[0].ksp`、`ebx=1 ebp=0x31 esi=8 edi=1`。→ 结论：**主栈/task kstack 帧交叉不是根因**；0x2612?x0c 同样会写入 task0 自己的栈上协作帧返回槽。载荷 kernel `aea098c3…` / ISO `027ba0d8…`；候选冻结 `artifacts/delivery/candidate-b39.iso`。
- 待查：谁在写 task0 栈 ksp+0x10 槽（或 cpu_switch_to 恢复路径）；下一步可对 task0 kstack 做写保护/影子拷贝比对，或查 0x2612?x0c 数值来源（非映射地址、低字节恒 0x0c/0x10c）。
- b39 复核补充（06:25）：崩溃寄存器 edi=1/esi=8/ebx=1/ebp=0x31 正好等于从 tasks[0].ksp=01285f8c pop 出的四个 callee-saved 值，ret 槽(+0x10)=0x2612010c → 确认是 task0 切走期间其专属栈上的协作帧被改写。task0 kstack 仅 task0 使用（其余任务栈在 `task_kstacks` 0x01308ba0），下一嫌疑：①TSS.esp0 残留指向 task0 栈顶（崩溃转储 tss.esp0=0 与代码路径不符，需核实转储字段/偏移）导致 ring3 陷入时 ISR 从其栈顶向下压栈约 2.8KB 覆盖保存帧；②DMA/设备写物理内存 0x01285f8c 附近。建议下一轮：在 intr 入口打印 esp 所在区间若落入 task0 kstack 且 cur_task!=&tasks[0] 即留证；或对 task0 栈做写保护/影子校验。

## #243 b39 交付口径 2026-12-21 12:25
- g16 在 b39（ISO 027ba0d8 / kernel aea098c3）上 21/21 GREEN + pixel 全 PASS + install-boot rc=0；delivery/catos-v2.91.iso 已刷新为 b39。
- P0 仍开放：压测 5/6，第 6 轮 CRASH 0x2612010c（task0 专属栈保存帧被改写，写入者未定位）。结论：不得宣称 #243 已修复。

## #243 b40/b41 探针（2026-12-21 13:43，未修复，仅取证）
- b40：IRQ0 各阶段(task_stack_watch)比对任务0保存帧前5字——**0 次命中/从未 ARM**：IRQ0 触发时 cur_task 恒为 tasks[0]（GUI 休眠实际是切到 idle 任务 `cur=ffffffff next=tid0` 的极短往返，tick 未必落在窗口内）。
- b41：改在 schedule_to 入口比对：ARM 打印 ksp 在 01286efc/01286f8c 交替、合法帧 `v=[01329340,0132936c,01328be0, ebp, 01003d64]`，round1 4861帧 no-crash；round2 2251帧 CRASH 但为 **#UD eip=000a0001（非 0x2612?0c 签名）**，CHG=0，疑似探针串口输出时序副作用或二次故障，需继续跑完 6 轮确认。
- 意义：窗口锁定在 "任务0→idle 任务→任务0" 的 idle 运行段；若 CHG 命中，将同时给出 cur/next/新旧帧值。

### v2.92.3 收尾：审美 P1 / b43 自调度根因 / E1·E10 像素证据 / P2 七项（2026-12-22 夜）

- **审美 P1（chrome.c 硬编码 font_bold）**：上游两栏菜单 4 处 `font_bold=1`（root / 关机 / 功能行 / 所有程序）绕过 `bold_title` 令牌；v2.92.1 已把 `bold_title` 三主题归 0 以消除 8px 位图伪粗残缺，残留硬编码仍会伪粗。修：统一 `if (tok->bold_title) tb->font_bold = 1;`（`tok = gui_active_style()`），三主题实拍无伪粗。
- **b43 VK 守卫 `prev==next` 误报根因**：`task_yield()` 在只有当前任务 ready 时 `pick_ready()` 回绕返回当前任务，`schedule_to(self)` 仍走 `cpu_switch_to(&prev->ksp, next->ksp)`；C 实参在调用前求值，`load_esp` 取到的是上次切出时旧 `ksp`（该帧槽已被后续正常调用复写，run-03 见 `nk=0128cecc ra=00000001`）。守卫把旧槽当"即将恢复的帧"校验 → `VK:BAD` 误报；即便跳过守卫，旧 `load_esp` 也会跳回被复写帧。修：`schedule_to()` 入口 `if (next == prev) { next->state = T_RUNNING; return; }`，自调度原地返回；b43 守卫原样保留，所有真正任务间切换继续校验。回归 `vkprobe`（`task_vk_selftest`）自调度 `ksp` 指向 `+0x10=1` 伪帧仍 `self-ok`，idle 伪帧真坏切换仍打印 `VK:BAD ... ra=00000001` 并拒绝 → PASS。
- **E10 caret 帧缓冲不刷新根因**：`gui login hold` 驻留循环 `for (;;) task_sleep_ticks(6);` 不再调用 `gui_frame()`，全局 caret 相位（50 ticks 亮/灭）在走但帧缓冲停在首帧（上轮 6 帧全同、accent=0）。修：hold 循环每 5 ticks `gui_frame()`；新探针 14 帧检测 2×18 caret 竖条 ON=7/OFF=7、翻转 8 次。
- **E1 运行时切档取证**：新增 `gui e1shot <font> <icon>` 探针（`gui_probe_pref_set` 与设置页 combo 同一状态+`gui_desktop_icons_rebuild()` 路径），before/after 两阶段串口锚点 + 宿主 screendump；种子盘 `/Desktop` 3 项重建，右侧图标列饱和像素 684→2088、帧差 4370。
- **P2 七项**：修 P2-1/3（非 classic 下明暗/强调色整行 `inert` 灰化 + 点击拦截，色板半混置灰）、P2-2（image/calc/taskmgr 16×16 图标 2px 粗轮廓重画）、P2-4（filemgr 状态栏 `trs()`+动态宽度+超宽省略；terminal intro 缩短；notepad 状态行 `ALN_START+ellipsis`）、P2-5（upstream 向日葵改 16×16 位图掩码 2× 整数放大）；P2-6 字号层级、P2-7 桌面空态/壁纸样例明确不改（伪粗与像素基线约束 / v2.83 需求 7）。

### v2.92.4 收尾：大内存实测与寻址上限 / 交互节拍（2026-12-23）

- **内存识别无 256MB 硬上限**：`paging.c` 可用帧随 guest 内存线性增长（实测 64MB→5.5k 帧、256MB→54.7k、1GB→251.3k、2GB→513.5k），不存在"只认前 256MB"的固定数组。
- **32 位 PSE、无 PAE，物理寻址上限 4 GiB**：`cpu_paging_enable()` 只开 PSE 4MB 大页；>4GiB 的 RAM 不可达。内存映射只取 multiboot `mem_lower/mem_upper`（flags bit1），**未遍历 mmap 表**（flags bit6），PCI hole（约 3.5–4GiB）以上高区内存不枚举（deferred，未改）。
- **固定内存大头**：内核堆虚拟窗口 8192 页 ≈ 32MiB；滚动回滚 `SB` 固定 8MB（`render.c` 10000 行）；GUI shadow 1280×1024×3=3.75MB；surface 池预算 8MB。32/48MB 降级（surface 失败 `deg=1` 任务栏不画），**64MB 最小可行**，推荐 128–256MB。
- **交互节拍**：`gui_idle_step()` 新增 `mouse_queue_depth()`/`kb_key_pending()` 待处理判定；键鼠排队时帧门控 3→1 tick，静止仍 3 tick。空闲吞吐不回归；合成空桌面短窗口未观测到活动帧率抬升（受 ~19ms/帧渲染吞吐限制），属输入延迟门控缩短，非渲染提速。

### v2.92.7 显卡后端限制 / VMware 适配（2026-12-24，已取证+部分修复）

- **后端只有两类：SVGA II（PCI 15AD:0405/0710）与 Bochs dispi（0x1CE/0x1CF）**。Cirrus / 纯 8bpp 索引显卡 / 无 dispi 的通用 VGA 当前无可用后端，`desktop` 会回文本 shell 并打印 `why=no SVGA II PCI device and no Bochs dispi ID port`（预期失败，不是新回归）。
- **真实 VMware 无 dispi 端口**：QEMU `-vga vmware` 复用公共 VGA 核仍应答 dispi，故 QEMU 上 24bpp dispi 兜底能成；真机上 dispi 档一律落空，32bpp SVGA 低档（1024×768/800×600/640×480）是真机唯一兜底链。
- 已修：svga 模式失败打原因标签（FB/FIFO 地址/大小、pitch、VRAM、FIFO 窗口、LFB 映射、回读、enable 回读、超 max W/H）；`vbe24_last_diag()` 汇总后由 desktop 入口打印 `gui: 进入图形块桌面失败: <why>`，串口 `IB:desktop-fail mode=vbe24 why=<why>`。
- 未修/待真机复核：真机 SVGA FIFO/MMIO 与 QEMU 仍可能有差异；真机若回 shell，串口 `why=` 值是第一定位线索。

### v2.92.7 二轮：登录/动画静默回落（2026-12-24，已修+正常路径回归，兜底未触发验证）
- 症状：动画播完回命令行、输入 desktop 同样播完动画回 shell。动画能播 = VBE 模式成功，根因在 `gui_boot_login_flow()` 内部：①bootanim 阶段退出标志直接打断流程；②自动登录 `system` 缺失即 return -1 → 落 shell，屏幕无提示。
- 已修：bootanim 退出/rc<0 记 `bootanim-skip` 并 `gui_input_reset()` 后续进桌面；`gui_session_login()` 兜底链 system/root/guest，全缺落 UID_ROOT/CAP_ALL 内置会话（`GUI:login fallback session`）；流程退出分支 `IB:boot-flow-fail why=<why>` 上屏幕。
- 未验证：QEMU 正常启动未触发兜底（种子用户存在）；缺用户/Esc 动画窗口分支仅代码走查，下一阶段可 `userdel system`（盘上持久化）重启复核。

### v2.92.8 网络/声卡/TLS 已知限制（2026-12-24，QEMU 取证，真机待复核）
- **NIC 驱动**：e1000（8086:100E/100F/1004）与 PCnet vlance（1022:2000）可用；**vmxnet3（15AD:07B0）无驱动**，net_ready=0。推荐 VMware `ethernet0.virtualDev="e1000"`。
- **PCnet 大响应部分收包**：小体 HTTP/HTTPS 正常，>5 KB 响应可能丢段（rx 丢包），既有驱动可靠性问题，v2.92.8 未修。
- **TLS**：无内置根 CA 包，链签名/主机名/有效期已校，根锚点不受信（`trust=chain-hostname-noroot`）；HTTPS 路径 chunked Transfer-Encoding 与 gzip 未解组；跨 http→https 跳转不自动跟随（-7）。
- **声卡 ES1371**：驱动匹配 1274:1371 与 1274:5000；QEMU 6.2 无 es1371 模型，真机 VMware ES1371 未实测，若走 MEM BAR/异 IRQ/寄存器偏移会在 snddiag/串口给 reject 原因，sndtest 报 UNSUPPORTED/FAIL 不假 PASS。
- **sndtest 判据已收紧**：PCSPK/OPL2 tone-only 与缺卡一律 UNSUPPORTED(rc=3)，仅真实 PCM（SB16/ES1371/AC97/HDA/CS4231A）出帧 frames>0 且播完才 PASS(rc=0)；门禁探针需把 UNSUPPORTED 视为 SKIP。
