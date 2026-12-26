
## v2.96 Northstar 平台缺口（待集成，2026-12-26）

> 来源：Northstar 浏览器移植调研分支 `research/northstar`（基线 b15e33db，G3/G7 修复 commit `c4017a09`）。完整证据见 `artifacts/review/v296-northstar/northstar-survey.md`、`porting-checklist.md`、`handoff-northstar.md`。下表为 CatOS 侧挂账；v2.96 已在本分支小步落地 G3、G7（内核侧），其余条目仍挂账，须在主线跑完整 build + ISO + guest 回归后再动工。
> 三态：**已有**可直接复用／**需适配**有相近能力需包一层／**缺失**未实现需新建。

| # | 能力域 | Northstar 需求 | CatOS 现状 | 三态 | 最小适配接口 / 挂账动作 |
|---|---|---|---|---|---|
| G1 | libc 类型/头 | stdint/stddef/stdarg/stdbool/limits/string/stdio/stdlib/errno/time/locale/math | CE stub 仅少量字符串/atoi；内核 freestanding C99 | 缺失 | 适配层先给固定宽度类型 + 字符串原语；stdio 流后置 |
| G2 | GLib 容器/分配 | g_new0/g_free、GString/GArray/GPtrArray/GHashTable、g_strdup/strndup/g_ascii_*、g_strstrip/strsplit | CE alloc/free + brk/mmap；内核 kvmalloc | 缺失 | 新建 GLib-lite：容器 + 字符串 + 分配，头文件隔离；不引事件循环 |
| G3 | 时间基准 | g_get_monotonic_time、time 格式化 | 内核 tick、`time_str`、CE 槽 106 `clock_ms()`（v2.96 落地） | 部分已修 | **单调时钟槽位已落地**：`clock_ms()` 返回开机单调 ms（`uptime_ms()`，不回卷）；探针 `tests/v296_g3_clock_ms_probe.py` rc=91（日志 `artifacts/review/v296-northstar/g3_clock_ms_probe.log`）。time 格式化/本地化后置 |
| G4 | 线程/同步 | pthread_create/join/detach/cancel、GMutex/GCond、atomic refcount、TLS | `task.c` 任务、`lock.c` mutex/wq、`task_signal`；无 ring3 线程/futex/condvar/TLS | 缺失（架构级） | 首轮单线程；worker 推迟到“扩展线程 ABI”；适配层先串行队列替代并发 |
| G5 | 进程/信号 | fork/exec/wait、信号、worker 进程 | `posix_proc.c` fork/exec/waitpid、`task_signal`；CE spawn/wait | 需适配 | 子进程走现有 task spawn；无线程需求不上 ring3 |
| G6 | 文件系统 | POSIX open/close/read/write/seek/stat、目录、路径 | `fs.c` FAT32 行文本 + raw 读写、`fs_enum_entries` | 需适配 | 适配层 fd 表 + `ns_open/read/write/lseek/stat/close` 包 fs 助手 |
| G7 | 网络 | getaddrinfo/socket/connect/send/recv/poll、多句柄、HTTP/2、WebSocket | `netstack.c` 单连接阻塞 TCP + 一个 listen/accept + UDP + DNS + 一次性 HTTP GET；v2.96 内核侧非阻塞钩子 `net_tcp_readable/recv_nb` | 部分已修 | **内核侧非阻塞 RX 钩子已落地**（不 poll/yield， draining 已有缓冲），探针 `tests/v296_g7_net_nb_probe.py`（日志 `artifacts/review/v296-northstar/g7_net_nb_probe.log`）。CE 事件循环/多路复用/多句柄/socket syscall 仍后置；HTTP/2、WS 后置 |
| G8 | TLS/密码学 | OpenSSL EVP（AES/哈希/EC）、TLS 流 read/write | `tls.c` AES + 根证书 + 算法，公开仅 `tls_https_get` 一次性 GET | 需适配 | 暴露通用 TLS 流 connect/handshake/read/write；WebCrypto 后置 |
| G9 | 字体/文本 | FreeType、HarfBuzz、FriBidi、fontconfig、行内换行 | `font8.c` 8×16 位图 + TTF 子集、`textlayout.c` | 缺失（后置） | 首轮位图字体 + 简单折行；shaping/双向/字体匹配后置 |
| G10 | 图形/绘制 | Cairo 矢量路径、帧缓冲合成、Canvas 2D、SVG | `canvas.c` 24bpp pixel/rect/blit、块树、`chrome.c` 桌面 | 需适配（外壳层） | canvas blit/rect 承接页面位图；矢量路径/合成层后置；不追求 Cairo 语义等价 |
| G11 | 输入 | 键盘/鼠标事件队列、分发 | `input.c` 队列、`mouse.c`、`keyboard`、`pollkey`、`gui_inject_key` | 已有 | 浏览器视图从现有输入队列取事件，映射 REQ_KEY/REQ_CLICK |
| G12 | ELF/加载器 | 系统动态链接、PIE、LTO、`.so` | CE01 扁平镜像（320 KiB image / 256 KiB BSS）、`dl.c`、`mkelf.py` | 缺失（大用户空间模型） | 浏览器不能走 CE；需独立 ELF + 动态堆/mmap 区间，路线图后置 |
| G13 | 内存模型 | 大堆、mmap、共享缓冲、2 GiB+ 地址空间 | 32 位 PSE 无 PAE、4 GiB 上限；内核堆窗口 32 MiB；CE 512 KiB 窗口 | 缺失（撞墙约束） | 不在 32 位内模拟 64 位；控制单页内存预算；超出挂账 |
| G14 | 压缩/编码 | zlib、brotli、zstd | `deflate.h` 通道；brotli/zstd 无 | 需适配 | 先核对 deflate；brotli/zstd 后置 |
| G15 | 持久化存储 | SQLite（IndexedDB）、Cookie/缓存分区 | fs 文本/raw 写盘 | 缺失（后置） | 首轮无 IndexedDB；书签/历史 fs 文件兜底 |
| G16 | 硬化/沙箱 | seccomp、Landlock、PR_SET_NO_NEW_PRIVS | 无 seccomp/Landlock 概念 | 不适用 | 不移植过滤器；挂账记录 |

**候选微修复状态（v2.96）**：
- 网络（G7，**已修-内核侧**）：netstack 加 `net_tcp_readable()` / `net_tcp_recv_nb()` 非阻塞钩子，只 drain 已有缓冲、不 poll/yield；既有阻塞 `net_tcp_recv(buf,max,ticks)` 保留。回归：`tests/v296_g7_net_nb_probe.py`（对象编译 + 符号 + 非阻塞属性断言）。残余：CE 侧非阻塞 socket/poll 事件循环接口后置。
- 时间（G3，**已修-内核侧**）：CE 槽 106 `clock_ms()` 暴露单调 uptime-ms，映射 GLib `g_get_monotonic_time` / `CLOCK_MONOTONIC`；探针 `tests/v296_g3_clock_ms_probe.py` 经 `ce_sim` rc=91。残余：time 格式化/本地化后置。
- 工具链：cc 自举线补 `long`、`typedef`、基础原型类型、`const`（Tier-0 前置）。验收：cc 与 gcc 双产物跑同一纯 C 例程，输出一致。（cc 线已在 `b3b07753` 补 cast-long 与 const-ptr-param；其余 typedef/原型类型仍挂账。）

**边界结论**：Northstar 本体 0 Rust 文件（跨 tag 1.0.1–1.0.34 + main 复核）；Rust 线参考实现是家族 Southstar（Rust/Cargo）。Northstar 引擎扁平 C 97 文件 / 220,923 LOC，GLib 调用面数千处；首轮可编译切入点为纯 leaf 模块 `src/datetime.c/.h`（宿主 gcc + 4 行类型 stub 已自测通过）。

---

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

### v2.93.0 收尾：四条线（B5 自举 / L3 自举链 / Linux ELF / Links）收口与内核侧限制（2026-12-25）

- **交付基线**：`catos-v2.93.0.iso` 13,807,616 B，sha256 `f1f601118a94234ebd4e6f569de824ca02ec32522890828d81efbc4a56f97f20`；`kernel_v25/include/catos_version.h` = `2.93.0`；集成分支 `integ/v2.93-1225` 合并 `feat/b5-rem-1224`、`feat/l3-selfhost-1224`、`feat/linux-elf-l3-1224`、`feat/links-port-1224` 与 main 的 GUI 提交 `682e57dc`。集成回归证据 `artifacts/review/v293-integ/`。
- **cc B5 自举（固定点）**：conformance **394/394**；宿主固定点 **256,248 B** md5 `8861e5b09098109b77305002940e40ad`；`check_cc_std` 9/9；`cc_self_probe` rc=0；**客态两段自举** `cc.ce → CC2.CE → CC3.CE`（QEMU 真机态，256 KiB CE image / 2.75 MiB 用户堆）同样 256,248 B 同 md5（证据 `artifacts/review/v293-integ/guest-fixedpoint/summary.txt`）。
- **cc B5-3 结构体按值/返回口径（易错点）**：按值传参分支必须**收紧为单 token 裸标识符**（`ends[a]==starts[a]+1`）；旧判定把 `f(m.disp_sym)` 这类成员表达式也当整结构体块推送 → `as.c` 被误编译 → ce_sim 崩（集成后 40/39/30 掉到 30/30 的根因）。返回路径走 hidden sret 指针 + 单层 `.member` 接收器。
- **Linux ELF L3（内核侧，已取证）**：
  - **初始栈 frame 词数必须 `an+3+2·naux`**（`argc` + argv[argc]=NULL + envp[0]=NULL + auxv 成对 + AT_NULL）；旧实现少算 1 word → 最长 argv 首字节被 AT_NULL(0) 清掉（表现为 PIE/Links 报 "URL expected after -dump"）。
  - 加载器：ET_EXEC rebase + ET_DYN(PIE) RELATIVE/IRELATIVE(42) 重定位、PT_TLS + `set_thread_area` entry 6、i386 auxv、fd 表(open/read/write/close/lseek)、pipe/mkdir/rlimit/stat64 布局；`links-musl.elf`(ET_EXEC) 与 `links-musl-pie.elf`(ET_DYN, 16010 RELATIVE) `-dump /TEST.HTML` 均 PASS（`artifacts/review/v293-integ/{links-local,links-pie,reg-hello,reg-file,reg-sys}`）。
  - 系统调用补齐：`select`(82/142)/`poll`(168) 回写就绪位、`getsockopt`(写 optval / SO_ERROR)、`fcntl`、`socketcall`(102) 与直连号、`sendto/recvfrom`。
  - **HTTP 未通（已知限制，v2.93.0 未修）**：slirp DHCP 正常（10.0.2.15 / gw 10.0.2.2）、`connect` 返回 ESTABLISHED，但 Links 陷入 `select`/`clock_gettime` 紧循环、**始终未发出 sendto/write**；四个待核对点（connect 返回值/errno 语义、select 回写 fdset、fd↔槽位映射（fd 3/5/7 vs `lx_fd_slot`：`LX_FD_BASE=3`、8 槽）、`getsockopt` optval）见 `docs/developer/93-设计规格/kernel/linux-elf-l3-syscalls-2026-12-24.md §7` 与 `artifacts/linux-elf/20261225-links-http/NOTES.md`。另：`sendmsg/recvmsg` iovec 解包、多连接/teardown 未做。
- **L3 自举链**：`ldce.ce`（多模块链接）+ `packce.ce`（打包）客态闭环，banner `multi-module link OK`，三段 exit code 0（`tests/l3_ldce_guest_probe.py`，在最终 ISO 上 ALL PASS，证据 `artifacts/l3/20261225-selfhost/guest/`）；探针缺 `--serial` 时不再漏读串口（默认落临时文件）。
- **webdump 内置命令**：`webdump URL` 包装 `/bin/links-musl.elf -dump URL`（posix/sec/help/tab 注册，`999babdf`），干净盘 + `/TEST.HTML` 实测 PASS。
- **GUI**：CDE 拖拽 surface 复用 + release-click 阈值 + Tab 焦点链（`682e57dc`，main 并行线并入）。
- **教训**：集成期「宿主固定点散字节 diff」先看 `ce_diff.py` 定位到哪个模块字节不同，再二分 commit；本轮两次回归（本地 init 退化、push_args 过宽）都由宿主固定点 md5 变化第一时间暴露。串口诊断（`[SOC]/[CNT]/[SEL]/[STK]` 等）只可临时挂，交付前必须清干净（`ser_putc` 逐字符输出，禁止 `printf` 风格批量写串口）。

### v2.93.x 未决（2026-12-25 收尾口径）：Links HTTP 根因定位 + HTTPS 完整化缺口

- **Links `-dump http://` 未通（定位收敛）**：DHCP 正常；`connect(10.0.2.2:8123)` 返回 `cr=0`（ESTABLISHED）；`getsockopt(SO_ERROR)` 写回 optval=0/optlen=4；`select(142)` 返回 `ready=1, act=1, rx=0`（可写位在位）；`clock_gettime` 前进正常。**根因（最可能）**：Linux fd 表生命周期/`dup` 模型未独立跟踪——事件循环每轮派发的 read 回调落在 fd7（内核该槽为空/管道 → `-EAGAIN`），握手成功的 TCP socket 是 fd5，其写回调没进派发集合，HTTP 请求帧一次都没发出（`sendto/write` 计数=0）；`dup(41)/dup2(63)` 未实现，socket/pipe 与 close 后客态 fd 和内核槽错位。下一步：`task.c` 补独立 fd 表 + `dup/dup2`，核对 Links `socket_and_bind`/`make_connection` 是否对 socket 保留第二 fd（详见 `artifacts/linux-elf/20261225-links-http/NOTES.md` §下一步 1–4）。
- **HTTPS 完整化缺口（内置 curl → `tls.c`）**：入口链 `shell.c cmd_curl → net_http_get(netstack.c) → http_fetch → tls_https_get(tls.c:987) → tls_verify_peer(tls.c:785)`。已有：ECDHE secp256r1；AES-128-CBC/HMAC-SHA256、AES-128-GCM、ChaCha20-Poly1305；X.509 解析、有效期、相邻链签名（RSA-SHA256 `cert_signed_by` tls.c:717；ECDSA-P256 724/734）、主机名匹配、自签/孤叶拒绝；`crypto.c:847` RSA PKCS#1 v1.5 SHA-256 verify（2048-bit bignum）；`inflate.c dfl_inflate`（RFC1950/1951 zlib/deflate）**已存在**。缺：①内置根 CA 存储（`certs[]` 只装对端链，孤叶直接 untrusted）；②链顶 CA 与根锚点比对（根 DNs/SPKI 指纹匹配 + 验签到根）；③签名算法仅 RSA-SHA256/ECDSA-P256，缺 RSA-SHA1、P-384/SHA-384；④EKU/keyUsage/CRL/OCSP；⑤HTTP 层 chunked/gzip/deflate 解组与 30x 重定向；⑥Links 当前 `--without-ssl --without-zlib` 构建（`tools/links/build_links.sh:84`）。

### v2.94.0 收尾：HTTPS 完整链（根锚点验证 / 响应解码 / curl CLI / webdump https）（2026-12-25）

- **交付基线**：`catos-v2.94.0.iso` 13,957,120 B（`kernel_v25/build/kernel.bin` 3,190,240 B）；`catos_version.h` = `2.94.0`；集成 `be854afd`(linux-elf-l3 H1+H2) + `22ee36bc`/`fa38a3db`(b5-rem H3/H4) + 集成侧 4 修。
- **H1 根锚点验证（tls.c）**：`tools/tls/mk_roots.py` 把宿主 `/etc/ssl/certs/ca-certificates.crt` 115 根转 DER 嵌 `tls_roots.c`（121,335 B）。`tls_verify_peer` 逐段验签 + 根锚点（subject hash + 根公钥）+ 有效期 + 扩展策略（BasicConstraints/keyUsage/EKU/SAN）+ 主机名。**易错点**：证书扩展块 `[3]` 是 `EXPLICIT SEQUENCE OF Extension`，必须先进 SEQUENCE 再循环——旧实现只读第一个扩展（leaf 只剩 keyUsage → 全被 `TLS:cert EKU/keyUsage/basicConstraints reject`）。修后：`TLS:chain ok anchor=alb-outbound-gateway CA`、`trust=verified-root-anchor`。自签/不受信：`curl: (60) TLS certificate rejected` + 串口 `[curl] FAIL rc=-9`，且失败路径 `net_tcp_reset()` 收尾连接。
- **H2 响应层**：`Accept-Encoding: gzip, deflate`、Content-Length/chunked、gzip/deflate 解码（gzip 剥 10B 头+8B CRC/ISIZE 合成 `78 01` zlib 头喂 `dfl_inflate`；`inflate.c` 容错路径先 flush 已攒块）。**易错点**：`dfl_inflate` 需要 zlib 头，raw deflate 直接喂必失败；`DFL_E_TRUNC/CHECK` 时 `sk.len>0` 应为部分成功。
- **H3/H4 CLI**：`curl [-L] [-s] [-o FILE] URL`（失败 rc 非 0 + curl 风格 `(nn)` 原因；`posix.c` 注册短选项 `Lso:`）；`webdump https://…` 走内核 `net_http_download` 落 `/tmp/WEB.HTML` 再交 Links `-dump`，失败 rc=1 不误报；`netstack.c` 跨协议重定向（http↔https、`//host` 继承 scheme、6 跳上限 `(47)`）。
- **实测（最终 ISO，QEMU e1000 + slirp，`tests/v294_https_verify.py`，证据 `artifacts/review/v294-https/final/`）15/15**：A curl https example.com 正文+`TLS:chain ok anchor=alb-outbound-gateway CA`+`[curl] OK status=200 bytes=577 scheme=https`；B `curl -s -o /tmp/EX.HTML https://example.com/` OK；C `webdump https://example.com` 渲染正文 exit(0)；D/E 自签站 curl `(60)`、webdump `HTTPS fetch failed: (60)` rc=1；F/G/G2/H 明文 gzip/deflate/chunked/302 相对 Location 解码正文上屏；I 循环 `(47) too many redirects`；J/K `curl -o /tmp/GZ.HTML` 落盘为解码后正文（`webdump /tmp/GZ.HTML` 渲染 <p> 行）。注：80 列屏会滚掉正文首行 `h1` 标记，判据改用解码后的 `<p>line01 abcdefg</p>` 行。
- **已知限制（v2.94.0 未补）**：验签算法仅 ECDSA P-256/SHA-256 + RSA PKCS#1v1.5 SHA-256 + CHACHA20-POLY1305/AES-GCM；无 RSA-SHA1/SHA-384/SHA-512、ECDSA-SHA384、P-384；本环境网关下真实站点均为 EC P-256+ecdsa-with-SHA256，故正向链均通。Links 原生 HTTP/HTTPS 未做（`webdump` 取内容仍靠内核栈）。tls.c 保留 `TLS:dbg parsed[…]` 串口诊断行（每次握手 1–2 行）。

### v2.95.0 收尾：GUI 7 项缺陷 / 光标形状 / 玻璃性能 / 上游保真 / HTTPS 算法补齐 / B5 结构体两场景（2026-12-26）

- **7 项 GUI 缺陷逐项口径**（用户 20:23 批）：
  1. **文字纵向压扁（根因已修）**：`font8.c::f8_ascii_bold()` 旧版把 8 行字模逐行复制成 2 行写满 16 行（按 16px 槽布局），而 `textlayout.c::cov_at(slot=1,eight=1)` 只读 `a[ty]`（ty=0..7）→ 8px 粗体只画出原字形上半（切半 = 压扁感）。修为直接输出 8 行 `out[r]=g[r]|(g[r]>>1)`，读写两端布局一致。残差说明：8px 非粗体 ASCII 字模由 VGA 8×16 行两两 OR 压缩为 8 行，纵向体高天生偏矮，属字模设计而非渲染管线裁剪（`draw_line`/`draw_glyph`/`blk_cov` 纵向循环与裁剪已静态核对无截断），v2.95.0 未换 8×8 专用字模。
  2. **鼠标变方块（已修，a830ad19）**：光标从 8×8 单色方块改为 16×16 点阵 5 套形状（箭头 arrow / 移动 move / 水平 hres / 垂直 vres / 对角 dres），XOR 反相 + 1px 白描边 + 按形状热点；`be_vbe24.c` 绘制、`render_be.h` 增 `mouse_cursor_shape` 钩子、`input.c` 命中解析形状并串口打 `CURSOR:shape=N`；晃动放大（600ms 窗内 ≥3 次反向、≥36px 位移 → 2× 放大）。客态截图可见箭头光标（`artifacts/review/v295-gui/*.png`）。
  3. **Settings 文字黑底矩形 + 任务栏顶灰白条（已修）**：黑底矩形 — a830ad19 把设置页行内左列容器 `ROLE_NONE/bg=0` 改透明。**灰白条根因（本轮钉死并修）**：任务栏根块（`ROLE_TASKBAR`）被当成玻璃浮层进了 `compose.c` 的 `glass_capture/glass_apply` 后处理——`blend(body, back, 8, 2)` 把条身从令牌色 `3A3A48` 压暗成 `343441`，顶缘 `band && dot>40` 的镜面高光 `blend(out, 0xFFFFFF, 100-hla, hla)`（hla≤25）再把顶部 5 行提成 `666670`（与用户截图 `v3.png` 逐字节吻合）。修：`compose.c` 玻璃候选跳过 `r->st.role_bg == ROLE_TASKBAR`（任务栏是不透明 chrome 条，不是浮层窗口）。复测 `classic-dark-personal.png` 行 992+ 全为 `3A3A48`，无 `666670` 带；`hc-personal.png` 任务栏全 `202020`。
  4. **主题/accent/HC（已修，a830ad19 + b099df4f）**：新增 `tok_fresh_dark`/`tok_upstream_dark`（`FLAVOR_HIGH_CONTRAST`/`TOK_FRESH_DARK`/`TOK_UPSTREAM_DARK`）；settings 扩为 4 张主题卡（含 High Contrast）并去掉 "(Original only)" 门控；强调色对所有非 HC 主题生效；shell `skin` 命令支持 `highcontrast`。客态实拍：classic/fresh/upstream 明暗 6 档 + hc 均正常出帧，HC = 纯黑底 + 黄强调 + 白字（`hc-personal.png`）。**未客态验证**：accent 点击即时切换、重启持久化（`/etc/desk.cfg`、`/etc/cde.conf`）；探针 `theme_sync_probe.py` 依赖 `catos_disk.img` 本树缺该镜像跑不起。
  5. **Fresh 输入框（部分）**：浏览器地址栏在 Fresh 亮态实拍正常（圆角、深色文字、边框清晰，`browser-fresh-light.png`）；`shot-e3-input` 探针夹具失效（`layout_run()` 手动置位后回流把输入框落 (0,0)，串口 `GUI:e3-input state=typed rect 0,0,240,28 len=0`），空/占位/聚焦三态未在真实搜索框/地址栏上逐态核对。另：探针新增 `gui_probe_light_override`（镜像 `gui_probe_skin_override`，仅取证不落盘），否则 demo build 的 `theme_apply_cfg_token()` 重读持久化 scheme 会冲掉探针的 light 档；但 `gui shot-settings ... fresh light` 帧里设置页本体仍按启动时持久化暗色绘制（底层桌面/块树不重建），属探针夹具限制。
  6. **任务管理器只有 shell（已修，903e5753 + 本次）**：根因 `taskmgr.c` 只遍历内核 PCB，而 GUI 窗口都在 shell 同进程、登记在 `registry.c`。改为「内核 PCB 任务 + GUI registry 会话」合并列表，新增类型列 T/K/U/G，内核与 shell 不可结束。**本轮补修**：名称列改用 `k_inst_kinds[kind].name` 的 ASCII 显示名（`settings`/`taskmgr`/`browser`/`term`/`files`）——表格走 8px ASCII 位图字体，直接印中文 `title` 会变成一串 `?` 乱码（`tm-fresh-light.png` 首版即如此）。
  7. **上游标题栏（部分，cca21cfe）**：`tokens.c` 仅 `tok_upstream`、`chrome.c` 仅 `FLAVOR_UPSTREAM`：活动标题条 `#1E3A8A` 白字、任务栏 `#9CA3AF`、Start 3D 凸起钮、开始菜单配色、时钟 `HH:MM`、壁纸 `#06101E`；`term.c` 标题栏渐变随令牌。活动窗标题栏在 browser/taskmgr/term/settings 上已实拍随主题走（`term-fresh-light.png`、`browser-fresh-light.png`、`tm-fresh-light.png`、`files-fresh-light.png`）。**未做**：非活动标题栏双窗对照客态帧、终端纸面、按钮 hover、几何尺寸、Aero 玻璃。差异清单 `docs/developer/93-设计规格/gui/upstream-ui-fidelity-2026-12-25.md`。
- **GUI 性能（366879a5）**：瓶颈 = 静止帧约 98% 时间耗在玻璃后处理；`compose.c` 零损伤帧（`frame_static=(dmg_n==0)`）跳过玻璃采样/模糊/高光（影子缓冲保留上一帧合成结果）。整帧 µs median：static 18011→53、mouse 18977→26、drag 32060→73；`gui idem`/`gui idle3`（`dmg_rects=0`、`double_commit=0`）OK。新增 `gui perfbench <static|mouse|drag>`。证据 `artifacts/review/v295-perf/REPORT.md`。
- **HTTPS 算法补齐（c041f3eb）**：`crypto.c`/`tls.c` 新增 SHA-1/SHA-384/SHA-512、RSA PKCS#1v1.5 SHA1/256/384/512、ECDSA P-256 SHA-384 验签；宿主 KAT（`tests/host/host_rsa_algo_test.c`、`host_ecdsa_algo_test.c` 对拍 libcrypto）PASS。限制：P-384 未实现（uECC 无该曲线），ECDSA-SHA512 仅分发路径。
- **易错点（GUI 探针）**：`gui shot-settings` 的 light 档会被 `theme_apply_cfg_token()` 重读持久化 scheme 冲掉，需 `gui_probe_light_override`；`gui cur-probe` 在同一会话先进桌面后会被桌面键盘吞掉，形状走查 `CURSOR:shape=` 需独立会话（本轮仍未跑通，仅箭头实拍）。
- **任务管理器名称列**：GUI 行别直接印 `inst_rec_t.title`（中文），用 `k_inst_kinds[kind].name`。

### v2.95.0 集成 ISO 客态回归（中间构建 `779817f89161958c2c847c4e5840f697740800f20a0ab6576449f6abb9281b9e` 上跑全量回归矩阵；随后只改 `compose.c` 一行任务栏玻璃排除，最终 ISO sha256 `092e76e0b848fe634f6ab679970983fce9b523637790f0243281dd96134143c3`，13,969,408 B，并在最终 ISO 上复跑 GUI 17 帧 + taskmgr 探针）

- 全部 rc=0：taskmgr 7/7 PASS（`shell` + `taskmgr`）；`v295_gui_fix_probe` 17 帧 bad=-；`v2941_https_sites` 15/15 PASS（3 真站 + self/mismatch/**expired** 三类负例）；`v294_https_verify` 15/15 PASS；客态自举固定点 CC2==CC3 259,349 B md5 `4dd76c58c3847d525c0b4337102f93d7`；`l3_ldce` ALL PASS；linux_elf hello/file/sys 3×PASS；links ET_EXEC/PIE 2×PASS；webdump local PASS。证据与明细 `artifacts/review/v295-regress/REPORT.md`。
- **任务栏灰白条（v2.95.0 最终修）**：玻璃后处理只属于浮层窗口；`ROLE_TASKBAR` 根块必须排除在 `glass_capture/glass_apply` 之外，否则 blend 压暗条身 + 顶缘镜面高光带出 5 行灰白条（`666670`）。

### v2.96.0 内置 computer-use bridge（agentd M1）

- **串口 TX guard 太紧会吞字节**：`serial_log.c:ser_putc()` 原 `SER_GUARD=4000` 次轮询 THRE 超时即丢字符；QEMU `-chardev socket` 流控下全屏 `screen.capture`（RLE base64 ~101KB）丢 1 字节 → base64 坏（`Incorrect padding`）。已放宽为 `SER_GUARD*256`（UART 缺失时 LSR=0xFF 立即通过，不会挂死）。
- **`build.sh` 有两条源文件清单**：`for src in ...` 与 `KERNEL_OBJS="..."`，加新 .c 两处都要加（否则 `ld: undefined reference to agent_poll`）。
- **`ser_dec_u` 是 compose.c 的 static 函数**，其它 .c 不可见；agentd.c 自带 `ag_u()`。
- **GUI 合成事件打标**：鼠标 `mouse_event_t.synth`；键盘在 `keyboard.c` 增加 `scq_syn[]` 平行环 + `kbd_feed_byte_synth()` + `kb_last_key_synth()`；消费处 `input.c:gui_pump_input()` 打 `SYNTH:mouse/key` 串口标记（探针需读整份 serial.log，滚动窗口会漏计）。
- **point-click 覆盖判定**：点被上层窗口盖住的坐标命中的是上层窗口（z-order 正确行为）；探针“再点回 notepad”必须选未被 settings 盖住的区域。
- **急停热键 Ctrl+Alt+X** 放在 `keyboard.c:scq_pop()` 入口消费（任何模式先命中，不落应用），`kb_estop_requested()` 读即清。
### v2.96 HTTP/HTTPS 收口（独立分支 `fix/http-closure`，基线 15678ed7，2026-12-26）

- **HTTPS 线在新基线 ISO 复跑全绿**：`tests/v294_https_verify.py` 15/15（纯/gzip/deflate/chunked/302/循环/落盘/自签拒）；`tests/v2941_https_sites.py` 15/15（example.com/httpbin.org/www.baidu.com 三真站 `trust=verified-root-anchor`；self 8161 / mismatch 8162 / expired 8163 三负例 `[curl] FAIL rc=-9`）。证据 `artifacts/review/v296-http/https-verify/`、`artifacts/review/v296-http/https-sites/`；交接 `artifacts/review/v296-http/handoff-http.md`。
- **P-384（secp384r1）未实现，记为限制**：`spki_parse`（tls.c:538-553）只认 secp256r1，其它 EC 曲线（含 secp384r1）在 `pt==0x06` 分支 `return -1` 通用拒证，无专门“P-384 不支持”诊断。uECC 只编 secp256r1。下一轮二选一：补 secp384r1 曲线点运算，或在识别 secp384r1 OID 时打明确 unsupported 诊断并写边界。
- **Links 原生 HTTP 仍 FAIL（未收口）**：L3 `links-musl.elf -dump http://10.0.2.2:8123/...` 写出 534B 请求后卡在 select(0x8e)/clock_gettime(0x109) 紧循环，响应段未进 `rcv_buf`。已确认主线路径缺口：`task.c` 的 L3 `poll`(nr=168)/`select`(nr=142/82) 只读 `net_tcp_active()/net_tcp_rxlen()`，入口未 `net_poll()` 排空 NIC（对照 idle 循环 task.c:495、UDP 接收 task.c:2929、内核 `net_tcp_recv` 都有排空）；CE 自带 curl/webdump 阻塞在 `net_tcp_recv` 内循环排空，故内核 TCP 收发 + e1000 收包路径本轮实测通过。第二个收包丢弃点尚未定位（e1000 路径缺 RX 面包屑）：下一轮在 `net_rx_dispatch`/`tcp_handle`/`e1000_recv` 加面包屑重建，复跑 `tests/links_http_probe.py` 定位。遗留串口 `/home/user/wt/links-port/artifacts/linux-elf/20261225-links-http-fix2/serial.txt.gz`。
- **负例口径**：mismatch 叶自签，客态先在“无受信根锚点”被拒，SAN/主机名匹配未走到；主机名匹配由宿主 KAT 覆盖。要客态验主机名不匹配，需一张受信锚点签发但 SAN 不符的测试叶（内置根表当前未签发这类叶）。
### v2.96 cc 北极星转向：独立编译 Chrome/Chromium 差距盘点（2026-12-26，分支 exp/cc-chrome，基线 15678ed7；未起 QEMU，证据在 artifacts/review/v296-cc-chrome/）

- **范围结论**：完整 Chromium（x86-64 / C++20 / libc++ / GN+Ninja / 8–16 GiB RAM / 35–100 GiB 磁盘）不在本批交付边界；现实中段锚点是先让 cc 编「使用标准头的真实通用 C 程序」，再到 Northstar 级别纯 C 极简浏览器内核。本轮不宣称 cc 能编 Chrome。
- **G-PP-1（🟠 预处理器）**：条件编译跳过分支内的 `#define`/`#undef` 仍注册进宏表（`cc.c` `pp_process()` 的 define 分支未像 include 那样先判 `pp_cond_skip()`）。探针 `probe_if5.c`：`M=1` 取真分支，宏 `L` 却被 `#else` 的 `"min"` 覆盖，ce_sim rc=2（应为 1）。修法：define/undef 指令包进 `if (!pp_cond_skip())` 门控。
- **G-VA-1（🟠 变参）**：`rt_snprintf` 格式串里 `%s`（char* 槽）之后的局部 int 实参 va_arg 错位，读出字符串指针/陈旧槽（`"%d %s %d"` 输出 `62 bravo 117571611`）；两个局部 int 的 `"%d %d"` 正常，全字面量用例 359 通过。待定位调用侧 `push_args` 与 callee `va_arg` 步进口径。
- **G-FP-1（🟠 函数指针）**：数组元素上的间接调用 `fa[0](x,y)` 未打通——下标链结束后不回查尾随 `(`；裸名 `fp(...)`、`(*fp)(...)` 可用。落点 `gen_postfix`/`gen_lvalue`，复用现有 `push_args` + `FF D0 call eax`。
- **现状基线（宿主链）**：conformance 401/401 PASS；宿主 cc 可完整解析 `cc.c`；CE 镜像上限 320 KiB、用户堆 2.75 MiB、i386 32 位。缺标准头：`stdio/stdlib/string/math/errno/time/unistd/pthread/signal`；无多 TU 链接、无 libc/libc++、无 C++ 前端。
- **未做**：未改 cc.c/cc_self.c/打包脚本；标准头最小映射、P2 C 特性补齐、P3 C++ 子集均为后续阶段。

### v2.96 cc 北极星转向 Northstar（2026-12-26，分支 exp/cc-chrome；证据 artifacts/review/v296-cc-northstar/）

- **目标口径**：近期验收从 Chromium 改为 **Northstar**（github.com/nordstjernen-web/northstar-web-browser，GPL-3.0，单进程，约 240 kLOC 自有 C + GTK4 壳）；第一阶段能独立编译运行 Northstar 纯 C 最小子集，第二阶段 Nordstjernen 旗舰。Northstar 树内无 Rust（Rust 解析器在旗舰/Southstar）；HTML 解析 lexbor(C)、JS QuickJS(C)。
- **依赖清单（待 cc 逐步对齐）**：系统必需 GTK4≥4.14、GLib/GObject/GIO≥2.80、Cairo 1.18、HarfBuzz 8.3、FriBidi 1.0.6、fontconfig 2.15、FreeType、libcurl≥8.5、OpenSSL、libpsl、SQLite、zlib、libseccomp、SDL3 3.2；可选 GStreamer/MF、dav1d/vpx/openh264、avif、epoxy/glslang、brotli/zstd、enchant、thai；子项目 pinned：lexbor c7d7c4a、QuickJS 6daaa0f、Wuffs 0.4.0-alpha.13、WAMR 2.4.6、pl_mpeg/minimp3/web-text-lib in-tree。构建 meson≥1.3 + ninja，无 CMake/C++（1.0.21 起）；C 标准 gnu2x/c2x/gnu11/c11。
- **第一批阻塞（未解除）**：B1 GLib 类型/容器/字符串/Unicode 层（最高层硬阻塞）；B2 标准头未映射 `string/stdlib/stdio/math/errno/time/unistd/fcntl/wchar/signal`；B3 POSIX/平台头（mm/socket/stat/prctl/random、pthread、seccomp、Win/macOS 专有）；B4 链接期第三方库与子项目（cc 单 TU 扁平镜像，无链接器/外部符号解析）。
- **本轮已修 cc 缺口**：G-CAST-1 cast 到 long/long long/short/signed 及尾随宽度词（long long 64 位截宽未验证）；G-CONST-1 指针形参 const 误标对象 const（改 `ptr ? 0 : pconst`）。回归：conformance 401/401 FAIL=0，宿主 cc 自解析 rc=0。
- **仍未修语言缺口**：G-PP-1 跳过分支宏污染、G-VA-1 变参 `%s` 后 int 槽错位、G-FP-1 数组元素 fptr 调用、G-DI-1 指定初始化器、G-CL-1 复合字面量；`static inline/restrict/VLA/跨 TU/字面量拼接` 待核。
- **可运行证据**：P1 样例 rc=89（`sum=62 best=27`）；Northstar  lifted 日期/解析模块 rc=91（`d2=20813 ms=45045500`，参考值独立对拍）。逐字 Northstar 源编译 FAIL（预处理 include not found）。不宣称 Northstar 已可编译。
### v2.96 前置：Rust 正面支持 —— 最小闭环（exp/rust-target，2026-12-26，内核零改动）

- **现状**：Rust 工具链 rustc 1.101.0（host x86_64，交叉 i386），闭环样例 no_std+core+alloc（bump 分配器）编成静态 ELF32 i386，挂已有 Linux-ABI ELF 加载器客态跑通：屏幕回显 `RUST_CATOS_BOOT / RUST_CATOS_HEAP_OK len=20 sum=0xdf0 / RUST_CATOS_DONE [task 1 'rusthello' exit(0)]`，校验和手算 0xDF0 一致。证据 `artifacts/review/v296-rust/logs/`，报告 `artifacts/review/v296-rust/rust-report.md`，交接 `handoff-rust.md`。**仅最小闭环，不代表 Rust 已全面支持**；std/cargo/线程/完整 libc shim 未做。
- **Rust 侧已知缺口（移植上游解析器前必补）**：
  - R-1 分配器：当前 64 KiB 静态 BSS bump，不回收；需接 brk(45)/匿名 mmap2(192) 做可增长 arena，支持 realloc 移动与 alloc_zeroed。
  - R-2 HashMap：解析器 4 处 `std::collections::HashMap`，需换 hashbrown（alloc-only）或 BTreeMap；`std::hash` → `core::hash`。
  - R-3 std→alloc：`Cow`/`String`/`Vec`/`Box` 走 `alloc::*`；`CString` 用 alloc 实现或 FFI 改 `(ptr,len)`；stable 通道无 `#[alloc_error_handler]`，OOM 钩子暂以 trap 桩占位。
  - R-4 thread_local：url_rs 有 1 处 base-URL 缓存；单线程解析先去依赖，将来多线程再做 TLS 运行时（loader 已支持 PT_TLS）。
  - R-5 C ABI 桥接：上游 12 个 `ns_rs_*` 导出（HTML/URL 解析）需接到 CatOS 自己的 sink/分配回调。
  - R-6 工具链形状依赖：闭环用预编译 `i686-unknown-linux-musl` rlib；自建 `i686-catos-none` target 需从 rust-src 构建 core/alloc（nightly 或 self-built rustc），自定义 target JSON 占位在 `rust-target/i686-catos-none.json`。
- **上游事实**：Northstar（northstar-web-browser，commit 5902bb1）是纯 C、0 个 .rs；Rust 解析器在 Nordstjernen sol-browser（20 .rs：html5_rs/url_rs/parsers_rs C ABI 边界）与 Southstar（1933 .rs）。解析代码零 OS 直连，外部效应全经 FFI 回调；主体 core+alloc 级别。
- **构建/链接易错点**：stable rustc 对 musl 目标会自动塞 self-contained crt1.o/crti.o/crtbegin/crtend/crtn（引用 `main`/`__libc_start_main`），必须 `--emit=obj` 后手工 ld；预编译 alloc rlib 缺 `__rust_no_alloc_shim_is_unstable_v2`/`__rust_alloc_error_handler`/`_Unwind_Resume`/`rust_eh_personality`/`strlen`，桩在 `rust-target/src/shim.asm`。当前 ELF 1.12 MiB（整 CGU 拉入），loader 单文件上限 2 MiB，上量前需 `--gc-sections` 瘦身或改 CE 静态库形态。

### v2.97 跟进：Rust 第二轮推进（exp/rust-target，基线 01bf7ac4，2026-12-26）

- **R-1 可增长分配器（brk 通路）PASS**：静态 bump → `BrkAlloc`（brk(45) bump + first-fit 自由链表回收 + realloc 新拷旧放 + alloc_zeroed）。客态 run4 校验：Vec A 32B sum=0xDF0、Vec B 256B sum=0x7F80（多次 realloc 增长/旧块回收），手算一致。证据 `artifacts/review/v296-rust/logs/run4/`。
- **R-1b mmap2 匿名映射 PARTIAL（内核侧待核，非 Rust 缺陷）**：run3 内核返回基址 `0x2802000`；run4 修复 asm 桩后 mmap2 返回 `-12`(ENOMEM)。`vma_lx_mmap_anon`（vma.c:290）描述符/帧容量需在 integ 回归时复核。brk 通路不受影响。
- **R-2 BTreeMap 容器 PASS**：`alloc::collections::BTreeMap` 16 对折叠 sum=0x150、get(7)=0x16，客态一致。上游 stack.rs 的 4 处 std HashMap 替换（hashbrown/BTreeMap）仍在 P1。
- **R-3 std→alloc 子集验证 PASS**：`url_rs/percent.rs`（String/Vec）补 `extern crate alloc` + alloc use 即可 no_std 编成 i686 obj；Cow/CString/全 crate 替换未做。
- **R-4 thread_local**：本轮样例不引入；上游 `url_rs/bytes.rs` 那处缓存待移植该文件时改普通 static。
- **R-6 自建 target BLOCKED**：stable 1.101.0 拒绝 `-Z build-std`（nightly-only）；本机无 nightly 工具链。`i686-catos-none.json` 占位就绪，需 nightly rustc 或 self-built rustc 才能从 rust-src 构建 core/alloc。
- **瘦身 PASS**：ld `--gc-sections --strip-all` 后 ELF 1,117,792 B → 21,120 B，UND 0、无动态段。
- **上游子集**：sol-browser `html5_rs/charref.rs`+`entities.rs`、`url_rs/percent.rs` 已编成 i686 对象，UND 符号清单见 `artifacts/review/v296-rust/upstream-rs/`；未定义项均可由现有 alloc/core rlib + BrkAlloc + shim 消解。
- **新踩坑**：asm syscall 桩必须 push/pop ebx/esi/edi/ebp（被调用者保存寄存器），否则返回后踩坏 Rust 活指针；Rust 内联汇编不可用 esi（LLVM 保留），4 参 mmap 包装放 asm；no_std 用 alloc 必须 `extern crate alloc;`。
- **内核待观察（解析器阶段不阻塞）**：线程/同步（Arc/Mutex/thread_local 运行时、futex 类 syscall）、完整 POSIX shim（str 族/abort/时间补全）、cargo workspace 集成、CE 打包形态。

### v2.97 cc 北极星 Tier-0（2026-12-26，分支 exp/cc-chrome；证据 artifacts/review/v296-cc-northstar/）

- **Tier-0 验收通过**：逐字 `src/datetime.c` + `datetime.h`（与只读镜像 diff 一致）在 CatOS cc 下编译，ce_sim rc=91，`RESULT.DAT=d2=20813 ms=45045500`（21 B）；第二个真实验收样例。复现 `sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh`。逐字源与 CatOS shim 分开：驱动 `tier0/src/tier0_main.c`、垫片 `include/cc_std/glib.h`、运行时 `cc_rt.h`。
- **已修 cc 缺口**：G-PP-1（条件编译跳过分支内 `#define`/`#undef` 仍注册宏 → `pp_process()` 包 `if (!pp_cond_skip())` 门控）；G-VA-1（变参 `%s` 指针槽后局部 int va_arg 错位 → va_arg 步进 `step = aptr ? 4 : asz`；勿在 parse_type 星号循环里 `*sz=4`，会破坏 rt_snprintf 单字符输出）。
- **部分打通**：G-FP-1 函数指针数组常量下标 `fa[0](a,b)` 可用；变量下标 `fa[i](a,b)` 仍未通（索引链结束后尾随 `(` 未调度间接调用）。
- **未修阻塞**：G-DI-1 指定初始化器（conformance 405）、G-CL-1 复合字面量（conformance 406）；二者前置依赖 `sizeof` 表达式与 `struct T *` 声明符类型打通。
- **标准头/垫片 v1**：新增 `include/cc_std/string.h`、`stdlib.h`、`stdio.h`（cc_rt 例程宏别名；stdlib 无 qsort/bsearch/exit/strtod，stdio 无 FILE 流）与 `glib.h`（glib-lite v1：标量类型、TRUE/FALSE、g_malloc/free/realloc/strdup/strndup/snprintf、g_ascii_*；无 GString/GPtrArray/GHashTable/GList，受限于 sizeof 与结构声明符）。
- **cc 约束备忘**：单 TU 无链接器；`.c` 内 `#include "x.c"` 会让预处理器递归撑爆缓冲，Tier-0 改用脚本把逐字 .c 文本与驱动拼接成生成物 `tier0_combined.c`；cc 读取本地头依赖相对 CWD 的源文件目录，传绝对路径作 argv[1] 时宿主 shim 的本地 include 探测不到（include not found），编译命令用相对路径。
- **回归基线**：conformance 406 例 PASS=404 FAIL=2（405/406 跟踪项），既有 401 基线不回退；宿主 cc 自解析通过。

### v2.97.0 集成收口（2026-12-26，integ/v2.93-1225；ISO sha256 24ecd37c…17dca0f）

- **合并**：http/cc/clang/northstar/rust 五线首轮 + rust v2 `dff99649` / clang v2 `c866784c` / northstar G3+G7 `c4017a09`+`4b7ee9f0` / cc v2 `981850a9`（10 个 merge commit，见 `artifacts/review/v297-regress/REPORT.md`）。文档类冲突用 `/home/user/wt/resolve_union.py` 两边保留。
- **新 ISO 客态回归（全 PASS）**：`artifacts/review/v297-regress/` — agent bridge 46/46、taskmgr 7/7、gui-fix 2 帧 bad=-、https-verify 15/15、https-sites 15/15。
- **宿主回归（全 PASS）**：cc conformance 406 例 404 PASS / 2 FAIL（跟踪项 405 指定初始化器、406 复合字面量）；G3 `clock_ms` rc=91；G7 非阻塞 RX PASS；cc 线 Tier-0 `run_tier0.sh` rc=91。
- **Links 原生 HTTP（仍 FAIL，第二丢包点已定位，未合入）**：诊断构建 `CATOS_RX_TRACE=1` 面包屑证实响应 456B 已进 `rcv_buf`（`RX:tcp store=0x1c8`），但随后 FIN 把 `tcp.active` 清 0，原就绪判定 `rd = active && rxlen>0` 把仍在缓冲的数据判成不可读 → links 客态在 `select`(142)/`clock_gettime`(265) 紧循环、从不 `read`。修法（select/poll 就绪度 `rd = rxlen>0`，即使 FIN 后）+ links-port `abb20adb` 的 dup/dup2/fd 分类就绪迁入在 `fix/http-closure` commit `68140ae0`：必要但不充分，release ISO 复测仍 FAIL（4 个期望 token 全缺）。下轮开了 `CATOS_RX_TRACE=1` 再验线索：select nfds/位图是否覆盖 socket 槽、links 是否走 recvfrom(socketcall 12)、`net_poll()` 在 e1000 后端是否每次 select 入口排空。证据 `artifacts/review/v296-http/links-http-trace1/root-cause-evidence.txt`。
- **Rust R-1b mmap2 匿名映射 ENOMEM（内核侧待查，不阻塞 brk 通路）**：`vma_lx_mmap_anon`（vma.c:290）在 `rusthello.elf` 客态 `mmap2(192)` len=4096 prot=3 flags=0x22 返回 0 → task.c:2288 回 -ENOMEM；可能点：`task_space_ensure_pt3` 的 `frame_alloc()` 失败、`vma_new` 的 `kzalloc_frame()` 失败、或 spillover 区 0x2800000–0x2C00000 的 next 扫描把 zone 判满。下轮用带串口的诊断构建单步确认。
