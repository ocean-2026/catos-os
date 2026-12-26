CatOS[v2.91.1][易错点] kernel_v25 源码表里加/删任何 .c（如诊断用 stackchk.c）都会改变链接布局与载荷 sha（069095b1 → 7c8e02bb），门禁证据随之失效；诊断改动必须回退、删除新增源文件后重编复现原 sha。
CatOS[v2.91.1][易错点] -fstack-protector-all 全局开在 freestanding 内核会 #UD eip=000a0001；只能按文件开，且需自备 __stack_chk_guard/__stack_chk_fail。
CatOS[v2.91.1][易错点] git add -A 碰到 .gitignore 里的 artifacts/delivery/*.iso、artifacts/gate/ 会整条命令失败导致 commit 不产生，要只 add 源文件/文档。
CatOS[v2.91.1][易错点] 后台 pf_repro 占着 `/tmp/catos-qemu.lock` 租约时，静态/文档轮不要起第二个 QEMU、也不要杀后台任务；等 `artifacts/review/v291/pf-repro-b32.log` 出现 `PF repro summary` 摘要行再做实测。
CatOS[v2.91.1][易错点] #243 的 PF:KS 调度帧守卫区间必须覆盖主栈（011f58a0..011f98a0）与启动期 boot 栈/缓冲（ksp=011f9d84 一带），且按 tid/state 过滤占位帧；否则守卫误拒合法初始任务切换、启动卡死成 INVALID done。b32 已把 `CATOS_PF_KSP_GUARD` 置 0（task.c:54）关闭。
CatOS[v2.91.1][易错点] 文档提交前须还原/保持三处证据文件不变：`artifacts/lock-1212/serial-locktest.txt`、`artifacts/net-proof-1214/GATES.md`、`artifacts/play-wav/capture.wav`；只 `git add` 明确的源文件/文档路径，不用 `git add -A`。

CatOS[v2.91.1][易错点] audio_matrix 出 44B 空 WAV / FFT `too few samples (0)` 先加大开机等待和 tone 后 sleep 重跑，别急着判引擎坏；空捕获是开机时序抖动不是 DMA 回归。
CatOS[v2.91.1][易错点] 双盘 bootscan `installs=0` 排查先 `ata_drive_count()` → `part_scan()` 分区枚举 → 再看 `bootscan_discovery` 是否早于 `fs_init/fat_probe` 卷初始化；seeder 盘 install.ok 在 discovery 阶段卷未就绪会读不到。
CatOS[v2.91.1][易错点] 新写 QEMU 探针：`boot()` 后先 `force_text(sock)` 再 `wait_for_prompt`（gfx24 后端不镜像 0xB8000，提示符盲等读不到）；截图 `screendump <ppm>` 后用 PIL 转 PNG，PPM 体积大不入交付。
CatOS[v2.91.1][易错点] bootscan `installs=0` 真根因不是卷未就绪：discovery 早于 `fs_init()`，`fs_ready=0` 时 `fs_read_text`/`fs_resolve_file` 早返回 -1，卷标记读取全失败；ata_scan/part_scan 枚举与挂载正常（日志两次 `probe_volume enter` 为证）。修法：discovery 路径绕开 fs_ready 闸门，经 `fat_lookup_name`/`fat_read_file` 直读活动槽位（bootscan.c `read_local_text()`）。

CatOS[v2.92.4][易错点] 内存识别口径：可用帧随 guest 内存线性增长（无 256MB 硬上限）；32 位 PSE 无 PAE，物理寻址上限 4GiB，未遍历 multiboot mmap 表（PCI hole 以上高区不枚举）。32/48MB 降级不可用，64MB 最小可行，推荐 128–256MB。
CatOS[v2.92.4][易错点] 后台门禁 runner 被环境重置杀掉后，按 `run_g21.sh` 的 `.ok-*` 标记断点续跑；finalize 要求 `build.log` 存在且本轮确定性构建的 kernel.bin 哈希与 booted payload 对齐，否则报 `missing:build`。
CatOS[v2.92.5][易错点] 设置页液态玻璃：半透明/模糊只能放容器层（窗口外壳/侧栏/分组卡片/控件轨道），8px 位图字所在正文、白纸面、输入框必须不透明高对比；低内存/关玻璃只留磨砂面+细边，不逐像素混合。持久化走 `/etc/style glass=on|off`（默认开），无盘 Live 只读 FS 写失败属既有现象。
CatOS[v2.92.5][易错点] 探针 shell 下 HMP 相对鼠标落点会漂移（截图现 8×8 白方块）、开设置页后方向键钩子未挂焦点：真实点击/切页/拖拽不要靠 HP 鼠标硬凑，改用确定性种子盘（预置 `/etc/style glass=off`）出对照态，交互路径由门禁 pixel/drag 分片覆盖。
CatOS[v2.92.7][易错点] 显卡/图形入口：真实 VMware 只有 SVGA II（15AD:0405/0710）、没有 Bochs dispi ID 端口（0x1CE/0x1CF）；QEMU `-vga vmware` 复用公共 VGA 核仍应答 dispi，所以 QEMU 上 24bpp dispi 兜底能成、真机不行——真机兜底只能靠 32bpp SVGA 低档（1024×768/800×600/640×480）。desktop 入口模式失败必须打 `why=` 原因标签（无设备/VRAM/FIFO/LFB map/回读不符），否则只回通用行无法定位。`-vga cirrus` 既无 SVGA 也无 dispi，内核当前无可用后端，失败属预期。
CatOS[v2.92.7][易错点] 桌面回落分支：能播开机动画说明 VBE 模式已成功，回命令行多半在登录流程内部，不在显卡模式层。bootanim 阶段的 Esc/残留 exit_requested 只应跳过动画、清标志后继续进桌面（gui_input_reset），不能直接 return 0；自动登录缺用户时走 请求名→system→root→guest 兜底，全缺落内置 root/CAP_ALL 会话，不能因 user_by_name 为空就静默回 shell。每个退出分支要在串口+屏幕留 why（IB:boot-flow-fail why=）。
CatOS[v2.93.x][易错点] B5 cc.c 结构体赋值/初始化两处光标口径：(1) gen_local_decl 里 accept_op(OP_ASG) 之后光标已落在 RHS 首 token，预判 RHS 形态要用 cur()/peek(1)，不能照搬赋值分支的 peek(1)/peek(2)（赋值分支里 NAME 已被 g_ti++ 消费，光标还在 '=' 上）；(2) 链式赋值外层分支在递归 gen_assign_expr() 编译内层之前必须先 g_ti++ 消费外层 '='，否则内层从 '=' 开始解析报 expression expected / expected ;。结构体按值块拷贝统一走 (size+3)/4 dword 逐字 mov [ecx+4i],[esi+4i]，sret 调用的临时槽地址在 eax。
CatOS[v2.95][易错点] GUI 帧计时：光标阶段必须 hide/show 分别计时求和，不能从 hide 到 show 跨度计时（中间隔着合成/回拷，会把整帧算进光标）；阶段环跳过时不写样本，若不在 `perf reset` 清空阶段环，跳过阶段会保留上一帧陈旧值污染 avg/p95——判稳态帧以整帧 median 为准。
CatOS[v2.95][易错点] 零损伤（静止）帧影子缓冲保留上一帧已合成的玻璃像素，本帧跳过玻璃采样/模糊/高光结果逐像素相同；损伤帧再全窗重算。玻璃 g_on=1 默认对每窗每帧重算全分辨率背景采样+两趟盒式模糊+整窗高光，是静态帧最大开销。
CatOS[v2.95][易错点] 自建 perfbench 夹具：先跑一帧冷帧消化初始损伤再复位计时环，否则 avg 被冷帧拉高；空白桌面扫指针常命中同一背景块、hover 不切换，复现不了 hover 重绘负载，带控件/图标的 hover 场景要单独打点。
CatOS[v2.95][易错点] 8px 粗体位图字：位图函数输出的行数必须与读取端槽位口径一致——`cov_at(slot=1,eight=1)` 只读 a[ty]（ty=0..7），`f8_ascii_bold()` 旧版按 16px 槽写 16 行（每行复制 2 行）导致 8px 粗体只画上半（像被压扁/切半）；修法：直接输出 8 行 out[r]=g[r]|(g[r]>>1)。
CatOS[v2.95][易错点] 8px ASCII 位图字体印不了中文：任务管理器列表若直接印 registry 的 title（如“任务管理器”）会变成一串 '?' 乱码；GUI 行名改用 k_inst_kinds[kind].name 的 ASCII 名（settings/taskmgr/browser/term/files）。
CatOS[v2.95][易错点] GUI demo 探针要钉 light 档，必须加 `gui_probe_light_override`：demo build 的 theme_apply_cfg_token() 会重读持久化 scheme 把探针的 light 覆盖冲掉；且 shot-settings 帧里设置页本体仍按启动时持久化的暗色树画（底层树不重建），别拿它当 light 主题失效的证据——看 app 窗（browser/taskmgr/term/files）的实拍。
CatOS[v2.95][易错点] v295_gui_fix_probe 的 `gui cur-probe` 与桌面同会话时会被桌面键盘吞掉（串口无 CURSOR:shape=），光标形状走查必须独立会话或先走查再进桌面；shot-e3-input 夹具 layout_run() 回流会把输入框甩到 (0,0)（串口 GUI:e3-input rect 0,0,240,28 len=0），输框证据改从真实搜索框/地址栏取。
CatOS[v2.95][易错点] 任务栏顶“灰白条”不是任务栏自己画的：任务栏根块（ROLE_TASKBAR）被 compose.c 的玻璃后处理当浮层做了 glass_capture/glass_apply——blend(body,back,8,2) 把条身 3A3A48 压成 343441，顶缘 band+镜面高光 blend(white, hla≤25) 再提亮 5 行成 666670；修法：玻璃候选跳过 r->st.role_bg == ROLE_TASKBAR（不透明 chrome 条不是浮层窗口）。
CatOS[v2.96][易错点] serial_log.c:ser_putc 的 THRE guard 太小（4000）在 QEMU chardev socket 流控下会丢字节（长响应 screen.capture 的 base64 坏成 Incorrect padding）；已改 SER_GUARD*256
CatOS[v2.96][易错点] kernel_v25/build.sh 加新 .c 要同时改两处清单：for src in ... 与 KERNEL_OBJS="..."，只改前者会 ld undefined reference
CatOS[v2.96][易错点] QEMU 双向串口要 -chardev socket,id=ser0,path=<unix>,server=on,wait=off -serial chardev:ser0，不能用 -serial file:（只写）；agentd 响应行带 @@RPC 前缀，探针按行过滤
CatOS[v2.96][易错点] L3 Linux ELF 客态等在 select(nr=142/82)/poll(nr=168) 上时，task.c 的这两个分支只查 net_tcp_active()/net_tcp_rxlen()，入口必须像内核 net_tcp_recv()/UDP 接收那样 net_poll() 排空 NIC；否则客态紧循环在 select/poll 上时 idle 不被调度，RX 帧滞留在 e1000 环、rcv_buf 恒空。CE 自带 curl/webdump 阻塞在 net_tcp_recv 内循环排空，故内核 TCP 收发 + e1000 收包路径要靠内核侧探针证明，L3 客态路径要单独在 select/poll 入口补排空。
CatOS[v2.96][易错点] cc 预处理器：条件编译被跳过的 `#define`/`#undef` 仍会写进宏表（`pp_process()` define 分支未判 `pp_cond_skip()`，对照 include 分支 1241 行有门控）。判据探针：`#if M==1` 真分支宏被 `#else` 宏覆盖，程序展开取到错误串；修法是把 define/undef 指令也包进跳过门控，过门后复跑预处理 conformance 用例。
CatOS[v2.96][易错点] cc 变参 va_arg 错位的隔离方法：先用全字面量三参用例（359 `%d %s %x` 已绿）排除调用链大错，再逐参换局部变量——定位到 `%s` 指针槽之后的局部 int 读成陈旧槽；两个局部 int 的 `%d %d` 正常。改 `push_args`/`va_arg` 步进前先在 ce_sim 打槽位快照，别凭 cdecl 直觉下结论。
CatOS[v2.96][易错点] 多 subagent 共用同一 worktree 时，`git status --short` 会看到非本任务的源码改动（并行 cc 补丁、别的 review 目录、外部克隆的 .git）。commit 前必须逐个核对，只 `git add` 自己的产物路径；不要 checkout/还原他人未提交的源码改动，也不要把嵌套 .git 目录或他人 review 目录带进 commit。
CatOS[v2.96][易错点] cc 表达式 cast 的括号类型白名单原本只认 char/float/double/int/void/unsigned + typedef 别名；`(long)`/`(long long)`/`(short)`/`(signed)` 会被当成标识符报 `undeclared name [token: id 'long']`。修法：gen_postfix 的 cast 识别块补 long/long long/short/signed，并消费尾随宽度词（int/long/long long/short/char/signed）。i386 ILP32 下 long/short 落 32 位 int cast 路径；long long 的 64 位截宽本轮未做运行验证，conformance 暂无 long-long cast 用例。
CatOS[v2.96][易错点] cc const 口径：`const char *p` 的 const 限定解引用物，指针对象自身仍可变。parse_func 登记形参原来把 pconst 直传 local_new，导致 `p++`/`p =` 被报 `assignment to const object`；修法与局部/全局声明一致，传 `ptr ? 0 : pconst`。
CatOS[v2.96][易错点] cc 的 `#include` 解析目录是相对 CWD（`include/cc_std/`、源文件目录、`/SRC/`），编译探针必须在 worktree 根目录跑 cc_host；在探针子目录运行会误报 `preprocess: include not found`，先换根目录再判头文件缺失。
CatOS[v2.96][易错点] Rust no_std 交叉链：stable rustc 对 musl 目标会自动塞 self-contained crt1.o/crti.o/crtbegin/crtend/crtn（引用 main / __libc_start_main），freestanding 链接直接报 multiple definition `_start` + undefined `main`/`__libc_start_main`；绕法是 `rustc --emit=obj` 出对象，再用 host ld 手工链 rlib（panic_abort/core/alloc/compiler_builtins），不让 rustc 做最终链接。
CatOS[v2.96][易错点] 预编译 i686-musl alloc rlib 按完整 std 工作区编译，no_std 链接缺 `__rust_no_alloc_shim_is_unstable_v2`、`__rust_alloc_error_handler`、`_Unwind_Resume`、`rust_eh_personality`、`strlen`；stable 通道又没有 `#[alloc_error_handler]`，先在 asm 桩里空实现/trap 占位，切 nightly/自建工具链后再替换。
CatOS[v2.96][易错点] Rust 内存原语 shim（memcpy/memset/…）用字节循环写，不要用 ptr::copy_nonoverlapping/write_bytes——编译器可能把它们再折叠成同名 memcpy intrinsic，形成递归链接环。
CatOS[v2.97][易错点] Rust no_std 下引用 alloc crate 必须在 crate 根写 `extern crate alloc;`，光 `use alloc::vec::Vec;` 报 E0433 `cannot find module or crate alloc`；no_std 不像 std 自动挂 alloc。
CatOS[v2.97][易错点] i386 C ABI 的 asm syscall 桩必须保护被调用者保存寄存器 ebx/esi/edi/ebp：栈上先 push、返回前 pop。直接改写 esi/edi/ebp 做 mmap2 参数会在 ret 后踩坏 Rust 调用方持有的活指针，表现为写映射前 page fault（cr2 近 -0x1ba4，eax 却是合法映射基址），根因不在内核也不在 Rust 高层。
CatOS[v2.97][易错点] LLVM Rust 内联汇编保留 esi 作内部寄存器，`in("esi")` 直接报 cannot use register esi；需要第 4 参数走 esi 的系统调用（mmap2 flags）不能用 core::arch::asm!，包装放到 .asm 桩里纯汇编实现，Rust 侧 extern "C" 调用。
CatOS[v2.97][易错点] rustc 1.101.0 stable 不接受 `-C function-sections=yes`（unknown codegen option）；按函数裁剪节只能靠链接器 ld `--gc-sections --strip-all`（本轮 ELF 1.12MiB→21KiB）。
CatOS[v2.97][易错点] stable 通道拒绝 `-Z build-std=core,alloc`（option Z is only accepted on the nightly compiler）；自建 custom target 想从 rust-src 构 core/alloc 必须先装 nightly 工具链或 self-built rustc，stable 上此路不通。
CatOS[v2.97][易错点] `u32::wrapping_xor` 方法不存在；位异或直接 `a ^ b` 即可，XOR 本身不溢出。
CatOS[v2.97][易错点] cc 条件编译门控：`pp_process()` 的 `#define`/`#undef` 分支体必须像 `#include` 分支一样先判 `pp_cond_skip()` 再注册宏；跳过分支里的宏若写进宏表会污染后续展开。`#ifdef/#if/#else/#endif` 本身仍要无条件执行以维护条件栈，不能一起跳过。
CatOS[v2.97][易错点] cc 变参 va_arg 指针槽错位：根因是 `parse_type` 星号循环只递增 `is_ptr` 没改 `sz`，`char *` 的 sz 仍是 pointee 大小 1。**不要**在星号循环里直接 `*sz=4`（会破坏 rt_snprintf 只写出首字符），正确修法只在 va_arg builtin 步进处取 `step = aptr ? 4 : asz`（指针槽按 4 字节）。
CatOS[v2.97][易错点] cc 宿主 shim 解析本地头依赖 argv[1] 的相对路径目录：`g_src_dir` 取 argv[1] 末个 `/` 前缀，file_read 对绝对路径探测不到，传绝对路径作源文件会误报 `preprocess: include not found`。跑 cc_host 一律在 worktree 根目录用相对源/相对输出路径。
CatOS[v2.97][易错点] 标准头/垫片注释里不能写 `*/`：块注释中 `FILE*/fopen` 的 `*/` 会提前闭合注释，后面的标识符被当代码解析，报 `lexer: bad character`。写头文件注释避免在单词间用星号。
CatOS[v2.97][易错点] cc 单 TU 无法在 `.c` 里 `#include "x.c"`：递归 include 撑爆预处理缓冲（preprocess buffer full）。可验收做法是构建脚本把逐字 .c 文本与驱动文本拼接成生成物 combined.c（逐字源不动），而不是改源文件。
