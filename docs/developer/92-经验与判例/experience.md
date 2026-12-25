# experience.md - 开发经验记录

格式：[所属项目][经验]内容

- [ot][经验] 黑盒探测优先于猜测：execve 实现前用 argv_probe.c 实测内核 CE 调用约定（argv@0x0147c500/字符串@0x0147c540/esp/ce_main@0x02000000/api 表@0x0101c280），所有常量来自实测而非文档推导
- [ot][经验] 裸函数（naked）内无操作数 asm 用**单 %** 寄存器，扩展 asm（有操作数）用 **%%**；混用报 "bad register name"（exec_tramp 踩过）
- [ot][经验] QEMU sendkey 数字参数（0xNN）语义在 QKeyCode/PS/2 扫描码间不可靠（实测 0x2d 时 x 时 v），**键名模式（sendkey c）更稳定**；长 hold 参数（sendkey o 1000）不改善 CatOS 接收率
- [ot][经验] 跳板/桩代码用 `__attribute__((naked))` + 纯汇编 + `exec_tramp_end` 取长度差拷贝，避免内联函数地址问题；用 objdump 反汇编核对每条指令机器码再进 VM
- [ot][经验] exec 场景（覆写自身镜像）的调试节奏：先在宿主侧完成全部静态验证（CE01 头解析、跳板寄存器契约、反汇编），VM 只做最终确认，减少对脆弱键盘通道的依赖
- [ot][经验] 内核栈 8KiB 限制下，跳板/argv 区选在探测到的固定安全区（0x0147c500-0x0147c800），避开镜像（0x02000000）与内核栈（esp≈0x0147e658），先算布局再写代码
- [ot][经验] 镜像预算管理三原则：① bss 不占镜像（static 大缓冲随意用，如 4KB 分配器池/2.5KB 快照缓冲）；② text/rodata 才占镜像，入镜像前先算余量（65536 减当前体积）；③ 余量不足时优先外置 /BIN/*.csc 脚本（自动注册机制已有，calc/wc/time 已验证），或写设计文档延后（L3/⑩ 即此策略）
- [ot][经验] 键盘失效（#34）时的验证分层：① 静态（构建+bss/镜像体积核验）② 符号（objdump -t 核验新函数入镜像）③ 反汇编行为（objdump -d 核验关键逻辑如递归下降求值器）④ VM 交互（键盘好时才做）；③④ 都可覆盖时如实汇报验证方式，不长时间卡键盘
- [ot][经验] 复用小机制胜过新机制：swap 直接复用 csc_save_shards（512B 分片写）+ csc_snapb（分片读回重组），仅 +56B 就打破 save 512B/cat 8KB 双限制；改造现有原语而非另写文件 IO
- [ot][经验] 大 rodata 资产外置省镜像：像素画 banner（~460B）移到 /BIN/BANNER.TXT 由 cmd_banner 读文件渲染（复用 csc_index_lines/csc_fetch_row 逐行输出），缺文件时降级纯文本标题——净省 ~288B 镜像，且用户可编辑 banner；外置边界：启动路径依赖磁盘（缺文件有降级即可）
- [ot][经验] swap 旧分片残留绕行：CE 无 delete API 无法清旧 .A0x 文件，改为 swapin 按 RAM 页表 g_swap_n 只读主文件+前 N-1 片（起始片 .A00 对应 page1），陈旧分片被边界自然忽略——用状态计数代替文件清理
- [ot][经验] L3 子程序帧栈放 bss 不占镜像：8 帧 × (10×40B argv + 4B argc + 4B ret) ≈ 3.2KB 全在 bss（静态），实现 func/call/ret 代码仅 ~700B 入镜像；$ret 返回值直接复用变量表（csc_set("ret")）零新增展开逻辑
- [ot内核v2.5][经验] 大文件读写绕行 FS_DATA_MAX：新增独立 syscall（SYS_FILE_READ/WRITE/DELETE）走 FAT 链簇定位，不经 512B save 上限；offset 读 = offset/簇大小 跳链 + 簇内偏移，写 = mode0 截断/mode1 从链尾续接（fat_append_file）
- [ot内核v2.5][经验] CE 镜像上限提升套路：CE_MAX_IMAGE/BSS 常量提升 + 移除内核临时大缓冲（ce_bounce）+ spawn 改为"读首簇解析 header + 沿 FAT 链直写已建立页的映射"（避免整镜像进内核缓冲），256KB 镜像成本=页表页数
- [ot内核v2.5][经验] 管道 EOF 语义：read 读到空但 writer 仍开 → 阻塞；读到数据读空即返回（不因 got<max 死等）；writer 关闭（open_w=0）→ read 空时返 EOF（got=0）——"有数据即返回 + 无数据等" 两态正确实现避免死锁
- [ot内核v2.5][经验] 内核调试三件套：objdump -t 找崩溃 eip 符号 → objdump -D -b binary 看指令（pop gs=0f a9）→ 比对 cpu.s 源码理解帧布局；QEMU monitor sendkey + screendump + tesseract OCR 全自动回归
- [node解释器][经验] 微型解释器调试三层递进：token 流 → AST dump → 求值追踪；AST dump 与运行时错误点打印**节点地址+op**，地址对比可直接区分"解析建错节点"vs"运行期节点被污染/链表越界"（本轮 callee-op 2→3 之谜最终是 tok_kw 前缀误判，n_new 垃圾节点是另一族）
- [node解释器][经验] 解释器 bss 预算：大头 = token 数组(2048×16B) + arena + srcbuf；递归 fib(10) 每调用分配 scope ~144B，两遍调用 ~50KB → arena 按最坏脚本路径留量（96→160KB）；TOK_MAX 4096→2048 省 32KB；CE bss 控制在 256KB 内（当前 0x32180=205KB）
- [ot内核][经验] FAT 共享介质一致性：#48 根因=整扇区重写抹掉宿主注入表项；修法=脏表项 journal + 脏扇区 RMW（先读盘再补丁）+ 分配前核对磁盘真 0；教训：FAT 表是"多写者共享"资源（宿主工具+内核），任何整块覆写都必须基于磁盘真值而非内存缓存
- [ot内核/FAT32][经验] BPB 的 `BPB_FSInfo` 是**卷内相对扇区**，不是绝对 LBA：DBR 在 LBA1、FSInfo 在 LBA2 时必须写 1；FSInfo 结构签名是 `0x61417272`（字节 `72 72 41 61` = `rrAa`），尾部是 `00 00 55 AA`。三处任一写错，Linux/Windows 挂载器会指向全零扇区或报 dirty；用 `tests/fat_bpb_probe.py` 对生成镜像做字段级断言，比只看内核能挂载更早暴露问题
- [node解释器][经验] 错误恢复健壮性：递归下降解析器每个循环（p_stmt_list/实参/声明符）都要有 token 前进不变量，否则任何 perr 路径都可能变成无限分配；加 ti0 对比 + 强制推进是通用保险
- [ot内核v2.5/工具链][经验] 单一真值源治常量漂移：构建脚本不要复制内核常量，运行时解析 `include/ce.h` 的 `#define CE_MAX_IMAGE/CE_MAX_BSS`（找不到头文件时回退内置值），再用回归测试断言「脚本读到的值 == 头文件值」+「两份副本字节相同」；以后提升上限只改一处
- [ot内核v2.5/工具链][经验] 把加载器校验前移到构建期：内核 `task_spawn_ce` 的三条早退（image / bss / api_offset）在 mkce.py 同步实现，报错直接给出违反的上限和来源头文件；QEMU 不可用的环境下，构建期能拦住的错误不要留到实机再排查
- [ot内核v2.5/工具链][经验] 重复脚本必然腐烂：同一构建链出现 `extapp/build_ce.sh` 与 `tests/build_ce.sh` 两份副本后只有前者被持续维护，后者路径全失效；修法是让后者成为薄包装（解析源文件绝对路径 + exec 转发），并在注释里写清产物落点
- [ot内核v2.5/工具链][经验] 边界值要用真实产物校准：新增 api_offset 校验时先跑一遍真实 `spawn_fail.ce`，发现 `api+4 == image_size` 恰好相等，因此判定必须用 `>` 而非 `>=`；先测真实产物再定边界，比凭代码生成逻辑推断可靠
- [ot内核v2.5/工具链][经验] 构建工具的校验允许「比内核更严」但不允许更松：内核 `task_spawn_ce` 用 `uint32_t` 算 `api+4`，`api=0xFFFFFFFC` 回绕成 0 会绕过校验并在映射区外写 API 表指针；mkce.py 用无限精度整数并显式拒绝 `api > UINT32_MAX-4`。发现内核侧缺陷时先记入问题清单、明确交给主工作树合流处理，不在隔离分支擅改他人活跃文件
- [ot内核v2.5/工具链][经验] 复核要专门验证「测试能不能失败」：新回归套件写完先做独立只读复核，重点问「如果被测机制完全失效，这条断言还会不会绿」；本次正是靠这个提问抓出回退值假阳性，比再加十条正常路径用例更有价值
- [CatOS/#90][经验] **逐字节同构复刻内核 mkfs 到宿主工具**是免改内核的应用解耦路径：`mkdisk.py` 复刻 `fat_mkfs()` 布局 + import `gen_builtin.py` 的文件清单保单一来源，内核 `fat_probe()` 只认 DBR 字段所以零改动即挂载；比 GRUB module + multiboot info 解析简单一个数量级，且绕开了"本机无 GRUB 工具链"的硬约束
- [CatOS/#91][经验] **能力检查放内核 syscall 分发处，不放 shell 层**：shell 可以被绕过（直接写 CE 程序调 syscall），只有分发处强制才构成安全边界；代价是零——现成 prologue 加一行判断。配套需要探针区分「-1 硬件缺失」vs「-13 能力拒绝」（captest.ce 打印原始返回码），否则拒绝会被误诊为没硬件
- [CatOS/#86][经验] **用户指针的统一心法是"快照进内核"而不是"校验后裸写"**：逐边界补页校验（validate 1 字节）靠人手维护、漏一处就是停机级故障；`copy_from_user()` 页表拷贝天然对跨页/未映射页健壮。字符串这种未知长度场景用 `u2k_str()` 内核快照，按真实上界校验而不是按 1 字节
- [CatOS/#91][经验] 权限语义重构时保留旧默认行为作底：新 Unix 三段位 ACL 查不到表项时回退到旧白名单（/home、/tmp 可写），老应用（perms.ce）合同不变，回归不用重写——重构兼容层的验证成本由此减半
- [CatOS/流程][经验] 每轮交付后**同步问题清单状态列**是硬约定：清单是后来者的唯一事实源，代码改了状态不改，「待修复」会误导下一轮重复排查（#75 的教训）；API.txt 与 apps.list 同理，改 ABI/应用集必须同轮同步文档
- [CatOS/v2.14][经验] **收编老项目的原则是"内核已有的从 ot 去掉，没有但有价值的内核态实现"**：ot 的 30 个与 shell 重复命令直接从命令表删除（而不是留着兼容），独有价值（脚本引擎/文件管理器/十六进制编辑/搜索/版本控制）保留；当年在用户态做 workaround 的根因（无非阻塞按键、无文件四件套）在内核态补齐后，应用侧 hack 一行不留
- [CatOS/v2.14][经验] **修用户态 hack 要修到 API 层而不是给 hack 发护照**：adofai 屏蔽 IRQ1 + 直读 0x64/0x60 的"解法"本质是 ring3 篡改中断控制器；正确路径是内核补 slot 64 `pollkey()`（`kb_getkey_timed(0)`，nargs=0 沿用单参 thunk），游戏删光 IMR/端口代码——能力进内核，应用只管调用
- [CatOS/v2.14][经验] **测试 flaky 先怀疑测试节奏再怀疑内核**：ot_regress 三处 FAIL 手动复现全部成功，根因全是测试侧（y 没跟 Enter、format 后等 2.5s 不够、读屏竞态）；诊断方法是手动脚本逐步二分"哪一步之后 faultinfo 有记录"，定位后修测试而非内核
CatOS[经验] UHCI 轮询式 HID 键盘驱动最小实现：PIIX3 UHCI（BAR4 I/O）+ 4KB 帧表全指向单 QH + 单中断 IN TD，10ms 定时器轮询 TD status，免 EHCI/OHCI 复杂度即得 USB 键盘；控制传输（SETUP/IN/OUT 深度链）仅用于枚举三步，之后设备地址固定，无需 SET_IDLE/SET_PROTOCOL。
CatOS[经验] 判定"内核某路径是否真的执行"：不要相信源码里有调用就等于运行——先核实调用点是否处于可达路径（CatOS case 0 教训），再用一次性串口 breadcrumb（static flag 打一次日志）做存在性验证，成本远低于反复推断。
CatOS[经验] 审查 ring0 shell 权限面的高效手法：按 fs_touch/fs_mkdir/fs_write_raw_mode/fs_copy_file/fs_delete/fs_rmdir 全量 grep shell.c，逐个确认该命令在写盘前是否经过 perm_write_on_parent 或 fs_perm_check；未经过的就是 syscall 层守卫罩不住的缺口（本轮由此定位 touch 漏网）。
CatOS[经验] QEMU UHCI 热插拔时序：monitor device_add usb-kbd 后，内核靠 100 tick 轮询挂起 pending_attach、由键盘等待循环里的 usb_service() 触发扫描+端口复位；枚举/复位需要 1~2s 窗口，探针延迟太短会读到 "no device found" 误判为驱动缺陷。端口状态 bit7(0x0080) 在 QEMU 实连时置位，可作端口有效位判据。
CatOS[经验] 终端现代主题整改的最低风险路径：以 16 色 CLUT 为唯一语义映射层——bg=#0C0C0C、正文=#DCDCDC、次要=#8B949E、强调绿=#7EE787、路径蓝=#60A5FA、语义红=#F85149/黄=#E3B341/青=#39C5CF/成功绿=#56D364，分别映射到 CON_BLACK/LIGHT_GREY/DARK_GREY/LIGHT_GREEN/LIGHT_BLUE/LIGHT_RED/YELLOW/LIGHT_CYAN/GREEN；shell 侧提示符/错误/成功只引用索引，不改硬编码 RGB，换肤只需改一张表。
CatOS[经验] 帮助/清单两列对齐：写一个 help_row(cmd,desc) 小助手，先把命令左对齐补齐到固定宽度（24）再写分隔与描述列（第 26 列起），比在超长静态字符串里手工数空格稳健；命令超宽时补齐循环自然跳过、描述退一格不崩溃。
CatOS[经验] 扩展恒等映射覆盖范围时，把“映射上界”和“分配器上界”分开维护：PSE 尾块可整块映射（沿用旧 16-PSE 行为），但分配器只发 < mem_top 的帧，尾块内不存在的 RAM/hole 永远不会被触达；任务目录镜像要复制全部 1024 个内核 PDE（不能只拷前 16 个），高 LFB PT PDE 随 kdir 一起镜像且保持 supervisor-only（无 US 位），ring3 仍不可触达。
CatOS[经验] 排查内存类回归先画探测链路再动手：GRUB mbi.mem_lower/mem_upper → kernel.c 透传 → hw_mem_boot/hw_num 显示 → paging_init 的 PMM 上界；逐段确认有无二次截断（本轮截断点在 hw.c 总量钳到 63MiB、paging.c top 钳到 64MiB 两处），其余消费方（shell mem 命令直读 mbi、hwinfo/top 走 hw_num）无需改。
CatOS[经验] 区分“既有环境问题”与“新引入回归”的最快办法是 A/B：git stash 源码改动 → 重建 iso → 同一条回归脚本跑基线 → 比对失败集合；本轮 size_regress 三档 band 在基线同样 FAIL，根因是检测色值常量滞后于现代主题配色，与内存改动无关。
CatOS[经验] 为新二进制格式写内核加载器时，先在宿主侧用 Python 按磁盘偏移逐字段解包并跑一遍全部边界校验，再对照内核 C 结构体；字段错位这类问题在宿主模拟器里能立刻暴露，比反复实机重编译截图定位快一个数量级。
CatOS[经验] 跨 guest 会话持久化 FAT 卷的稳妥模式：fresh 磁盘 → 拷到本地 /tmp 暂存 → guest 格式化 → 退出前把暂存盘拷回原始磁盘 → 宿主注入工具写原始磁盘 → 再拷回暂存盘起第二遍；既绕开工作区 fs 的 flock 限制，又保证两遍之间卷状态连续。
CatOS[经验] 给内核加第三条二进制轨道（CE01/ELF32 之外的 PE32）时，分派点先按魔数三分支，再把"镜像/bss/api 槽位注入"这类旧轨道专属条件用 !is_elf && !is_pe 排除；新轨道的段映射/VMA 标记在各自 loader 内部完成，避免污染既有 CE/ELF 路径的页表与 API 槽写入。
CatOS[经验] 多卷 FAT 内核的最小改造路径：几何参数按卷存上下文结构体，FAT 缓存/写日志作为活跃卷共享（避免每卷再占一份 4 MiB 静态缓存撑大 BSS），切卷时从磁盘重载该卷 FAT #1；接口上只加 activate/mount/release 三个动作，旧的 fat_* 操作签名不动，上层 fs 调用方几乎零改。
CatOS[经验] Linux 挂载语义在 VFS 层的落点：路径解析做最长前缀匹配，命中挂载点即切到对应卷再解析剩余相对路径；盘符后缀只在列目录展示时按“父路径/名字”反查挂载表追加，目录本身不改名，umount 后原名自然恢复，无需额外的改名/还原逻辑。
CatOS[经验] 无 sfdisk/mtools 时，宿主 Python 可直接构造双分区 FAT32 测试盘：镜像内核 mkdisk 的 DBR/双 FAT/根目录写入器，按分区 LBA 落盘，MBR 填两个 0x0C 表项（起始 LBA + 扇区数）；分区内预置一个标记文件即可在 guest 里验证跨分区读，cp 一个已有文件进去即可验证跨分区写。
CatOS[经验] ring0 shell 内建是彩蛋类功能的最低成本路径：无需走 CE 编译链（extapp/build_ce.sh + builtin_apps.inc 嵌入），在 shell.c 加分发分支即可；逐帧动画用 task_sleep_ticks(6)（tick=10ms，约 60ms/帧），可中断轮询用 kb_getkey_timed(1)，收到 0x03（Ctrl+C）即退出。
CatOS[经验] 日历实现：星期几用 Sakamoto 公式（t[12]={0,3,2,5,0,3,5,1,4,6,2,4}，3 月前年份减一），闰年判定 (y%4==0 && y%100!=0) || y%400==0；全年 3 列布局先把每月填进 rows[7][22] 缓冲，再按行拼接三块并补齐到固定宽度，避免边打印边对齐错位。
CatOS[经验] 命令纠错建议：微型 Levenshtein（命令词 ≤15 字符，16×16 栈表足够）+ 前缀命中降权（输入是命令前缀时距离记 1），阈值距离 ≤2 才给 "did you mean"，避免对无关命令乱提示；内置命令名单独维护一张表，新增命令同步登记。
CatOS[经验] echo 加开关参数（-n 无换行 / -c 颜色）时，先循环剥离开关再打印；颜色用 con_get_fg() 存旧前景、打印后 vga_set_fg(old) 还原，不要写死恢复色，否则会覆盖用户当前主题色。
CatOS[经验] 包管理器框架复用既有嵌入机制：gen_builtin.py 除 builtin_files[] 外再发一张 pkg_meta[]/pkg_files[] 表，开机播种 /pkg/ 与 PKGS.TXT；pkg install 解包到 /bin，pkg remove 只删 /bin 副本、保留仓库副本，安装状态由 /bin/<name>.ce 是否存在推导，无需额外状态文件。
CatOS[经验] 容器包格式定长头 + 原始负载：头字段 NUL 填充、小端长度；安装器先校验 magic 与 头长+负载长==文件长，再按头内 cmd 名落盘 /bin/<cmd>.ce；未来更换负载格式（ELF/压缩）只需扩展头部并在安装器按 magic 分派。
CatOS[经验] 并行分片 QEMU 端口隔离：本分片独占 4740-4749；回归脚本默认 4444，并发跑多个分片时必须显式 --port，避免撞 monitor socket。
CatOS[经验] 实机验证前先做镜像内容自检：strings kernel.bin | grep 新命令串，确认代码真的链接进内核；再核对 catos.iso 内嵌副本与 kernel.bin 一致，避免把"舞台镜像陈旧"误判成编译/代码问题。
CatOS[经验] 合并后全量回归分层跑：qemu 基础帧 → fsrec/caps/user/disk/env/heap/size 逐域 → ce_sim 主机侧；ce_sim 未建模 opcode（0x6a/0x08/ff /6 等）的 FAIL 不代表真机回归，同一应用在 QEMU 实机步骤 PASS 即可判定功能正常。
CatOS[经验] 测试报 FAIL 先分层定性：让受测应用直接 `run` 一遍，能跑通即目录条目/加载路径正常，问题在前端列举可见性或断言位置；再决定改测试还是改内核，避免把基建假阴性当内核缺陷修。
CatOS[经验] 多卷挂载去重应按「ATA 驱动号 + 分区 LBA」遍历全部卷槽（含根卷槽 0）判归属，而不是只扫附加挂载表的设备名；否则根分区可被二次绑定，两个 FAT 缓存覆盖同一 LBA 留下分叉风险。
CatOS[经验] 整文件读缓冲路径：空文件要在解析成功后直接返回 0（区别于读取错误），缓冲在申请长度 +1 处留尾 NUL，避免恰好读满缓冲时 tool_buf[rd]=0 越界写。
CatOS[经验] 终端审美整改的最小闭环：先截图取证建评分表（对照 Campbell/eza），再按「收集→排序→分列着色→右对齐」改列举类命令；表格类输出统一「标签深灰 / 主键强调色 / 次键灰 / 状态按语义着色」四层，列宽固定后视觉立刻整齐。
CatOS[经验] 提示行语义色分层：错误整行红，相邻的纠错建议用黄做次级提示、建议命令名用蓝高亮；问号紧贴命令词，不要留 `help ?` 这种空格。
CatOS[经验] 提示符三段配色惯例：用户@主机强调绿、路径蓝、权限标记（#/$）另用强调绿或白，不要让标记继承路径色；路径与标记之间不留多余空格。
CatOS[经验] 审美化改动也要过功能回归：本轮 ls 排序、df 对齐、pkg 分列均未改 API；唯一需要同步的是测试断言中隐含的顺序假设，先把断言改成与新排序无关的稳定条目/计数，再跑 qemu/fsrec/caps/user/disk/env/heap/size 套件。
CatOS[经验] 探测类自旋等待对空设备/开放总线应加「稳定无信号采样」跳出：状态恒定 0x00/0xFF 连续 N 次即判空槽返回，再配迭代兜底；避免无设备端口上跑满百万级空转。本轮 ATA 空槽由 10M 迭代/槽降到 256 采样即退，内核启动省约 1.65s。
CatOS[经验] 启动耗时诊断先打点拆分 pre-kernel（BIOS/GRUB/ISO 加载）/kernel markers/post-marker 三段，区分固件引导开销与内核开销；GRUB 菜单倒计时属于 pre-kernel，组装期 timeout 替换比内核侧优化收益更大（本轮 5s vs 内核 1.65s）。
CatOS[经验] did-you-mean 一键确认用三态状态机最稳：arm（主循环给出建议时缓存命令名+原始参数，脚本模式 g_script_mode 下不 arm）/ consume（裸 y/Y 且无尾随参数回放后立即清）/ cover（任意其他主循环行派发前清掉）。回放复用既有 `shell_exec()` 路径，补全表、argv 拆分、重定向语义与用户直接输入完全一致；回放前用 `-> <line>` 黄/蓝回显实际执行行，与原始 `y` 输入区分。问询上下文不持有该状态，故无需在每个确认点额外豁免。
CatOS[经验] 目录项写侧跨簇失败回滚：写入前记录每个已触碰簇号与槽位区间（起始槽+计数），中途 ATA 失败/链越界时按记录逐簇读回、把已写槽位墓碑为 0xE5 再写盘，避免悬挂半截 LFN run 被读侧误聚合；目录链尾追加新簇失败必须先解链（父簇指回原尾标记）再释放新簇，否则留孤儿链项。短条目 ntres(lcase) 字节按原始名大小写写：词干全小写置 0x10、扩展名全小写置 0x08，混合/全大写清零；LFN 别名恒大写、ntres=0。
CatOS[经验] CE 用户态 libc 雏形第一步取"头文件 inline 包装 + 单 .c 槽定义 + 构建脚本多链一个 .o"，比 ar 归档/独立 crt0 改动小：字符串/控制台辅助写成 static inline（优先走内核 vsyscall 槽，槽空回落 freestanding 实现），不产生跨 app 重复符号；真正的 libc.a 归档与启动代码分离留作后续小设计。
CatOS[经验] 递归文件操作语义分层：对外命令（rmdir）走严格内核校验（非空拒绝），对内递归清空器（rm -r）走 force 变体；后序遍历已自行删完所有后代，无需在内核侧重复非空扫描。cp 目标归一化先判 DST 是否已存在目录，是则拼上 src 基名（合并语义），否则原样作为覆盖/改名目标。
CatOS[经验] 口令摘要加宽保持可演进：旧混合函数保留下来仅用于校验旧记录，新记录走新格式；登录成功后原地重算新格式即透明升级，无需离线迁移工具。多车道摘要用独立 IV 种子 + 逐轮跨车道异或扩散，避免四条独立可并行碰撞的弱拼接。
CatOS[经验] 调度类死锁用串口时序打点最快定位：`-serial file:/tmp/ser.log` + 内核侧 btime_mark()（自带 ms 时间戳），在 signal 投递/wait 进入/wake-parent/reap 四个点打标，一次运行即可看出「wake-parent 有、reaped 无」这类「被唤醒但永不调度回来/等待条件永不满足」的竞态，比反复抓屏猜测高效得多。
CatOS[经验] 附加组最小落地不必给每个任务/用户凭据挂 supplementary 数组：内核维护一张常驻组库（内存表 + 持久化 /etc/group，行格式 name:gid:member,...，成员按名存、加载期解析 uid），权限检查在「主 gid 未命中」后用 uid 反查组库即可命中任一附加组。老单 gid 记录与空组库天然向后兼容；每任务附加组凭据缓存留作后续优化。
CatOS[经验] 守护原语最小落地复用后台作业管线：task_t 加一个 daemon 标志 + spawn 复位 + jobs 加 D 列即可，事件等待复用既有 delay（timer 唤醒）/子退出/键入三唤醒源，不新增调度类、不引入 POSIX 会话/信号表；自启服务用 /etc/autoexec 行首 @ 前缀走同一 daemon 管线（uid=root）。示范守护（memlog 堆水位）周期写捕获 ring，log TID 读回、kill TID 停止，全部交互走 v2.51 既有命令。
CatOS[经验] 二进制字体格式解析层最稳的落地路径：先用宿主侧脚本（fontTools）把参考字体的轮廓点/advance 生成 C 期望表入仓，再写 C 解析层逐点 diff；内核路径全定点 F2Dot14（raw/16384，四舍五入），每个多字节访问都过边界校验，截断/垃圾/空缓冲用例纳入单测。最易出错三处：cmap 子表偏移相对表起点而非文件绝对偏移；loca 表 short(×2)/long 双格式；简单字形 REPEAT 展开计数与 X/Y_SAME 零 delta 占 0 字节分支。
CatOS[经验] 对抗测试闭环按红/白/蓝分工最清晰：红队一律磁盘副本隔离跑动态攻击（基础盘不污染），白队只读静态审查出条目并续号，蓝队按"有界写入/权限闸门/属主校验"优先修可落地项；改动面大或需专项设计的编号登记 deferred，不硬塞进本轮。findings 与证据目录归档，问题清单条目与 commit message 双向可查，收官报告按任务/版本链/统计/状态对照分层汇总。
CatOS[经验] 自包含崩溃屏的最小可行分层：①绘制只走 vga_* facade（set_color/clear/write_at/write_at_utf8），不触堆/FS/shell/字体加载/console 后端；②进屏前先 `con_force_text()` 应急切回 80x25，切失败时前端自动退化到当前后端最小绘制；③键盘绕过 shell/IME/keyboard.c 解析栈，直轮询 8042 端口 0x64/0x60，忽略 break code（0x80 置位）；④超时用 TSC（cycles/秒 = MHz×1e6）或 PIT tick；⑤崩溃动作（reboot/halt）走缓存模式 `/etc/panicmode`，soft 测试钩子 `--no-reboot` 清屏回 shell，便于回归真机触发而不真复位。STOP 代码用固定向量映射表（#DE→DIVIDE_BY_ZERO、#UD→INVALID_OPCODE、#GP→IRQL_NOT_LESS_OR_EQUAL、#PF→PAGE_FAULT_IN_NONPAGED_AREA、其余→UNEXPECTED_KERNEL_MODE_TRAP），ring3 异常仍只记录+杀任务，只有 ring0 致命异常进蓝屏。
CatOS[经验] 启动显示模式配置分三层落地最稳：解析层（32B 缓冲、token 16B 上限、跳过空白/控制字节、未知值与畸形字节一律回落默认 gfx24，不 panic）；切换层走既有 con_request_mode(CON_ORIGIN_KERNEL)，后端 enter 失败时 switch_backend 自动还原旧后端，再用 con_force_text() 兜死路；文案层按 CON_ENODEV（无 VBE/SVGA）/CON_EINVAL/其他初始化失败分级给原因。运行时 `text` 命令的物理 Y consent 通道保持不变，内核启动请求不要求用户确认。
CatOS[经验] 崩溃屏符号化用构建期生成的内建符号表最稳：宿主脚本 nm 取 T/t 符号 → 去前导下划线 → 按地址排序 → 生成 .rodata 静态数组；运行期二分查「地址 ≤ 目标」的最近符号 + 偏移，崩溃路径不触 FS/堆。干净树首构时 build.sh 先临时链接一个 PE 取符号再正式链接，避免首次编译缺表。同一数组导出给 shell 事后诊断（crashlog）复用，避免两套符号机制漂移。
CatOS[经验] 事后诊断与崩溃路径解耦：panic 时只把最小元数据（tick/向量/EIP/CR2/ERR/EFLAGS/ESP/栈顶 5 帧/版本/原因）写进 bss 固定区（magic 校验），不写 FS、不分配堆；落盘/转储延后到下次正常启动由内建命令读取并符号化。摘要页默认只给核心字段，全量寄存器/栈全文/内存映射/全核状态做成按键翻页（整屏重绘，不做增量滚动），敏感原始片段需显式 `--full` 才出并附策略提示。
CatOS[经验] 分级崩溃策略按 ring 与可恢复性分三档最清晰：L0 ring3 异常只杀任务 + 一行消息 + 退出码，不蓝屏；L1 受控返回码终止相关任务（非异常路径）；L2 ring0 致命异常（#PF/#GP/#UD/双重故障/看门狗）才进全屏。分发入口先判 panic 护栏（嵌套直接硬停），再按 ring/向量落档；分级表与代码分支一一对应写进 docs，评审时逐条核对。
CatOS[经验] 回溯滚动最稳的实现是**线性视口逐行位移**：归档环 + 进入历史时保存的活屏快照 live[] 构成一条序列 arch[count-1]..arch[0] live[0]..live[rows-1]，视口偏移 v 下网格行 y 取 arch j=v-y-1（v-y>0）否则 live[y-v]。一次 Ctrl+↑ 整屏行下移一行（逐行 memmove），顶行从序列补入；Ctrl+↓ 反向。禁止 cell_blank 全屏清空+整屏重画，也不要占用一行画恒定反色提示条。新补入行必须把该行 painted_valid 清 0，否则脏跟踪器匹配旧像素跳过绘制、归档行上不了帧缓冲。页翻动 = 循环 N 次单行位移，N=con_rows()-1。测试断言按「连续 K 次后视口行 y == 基线行 y-K」逐行比对，比整屏 hash 能抓出搬移方向/off-by-one 错误。
CatOS[经验] ISR 只做排水/组包/入事件环，选择、滚动、粘贴等控制台工作全部留在正常上下文由 readline 轮询消费；ISR 内不碰 console 重绘，避免重入与调度竞态。
CatOS[经验] 快捷键/绑定清单做单一数据源最稳：内核里建一张集中描述表（解码键码数组、标签、分组、作用、场景、限制），键盘分发分支引用同一批 KB_* 码，`keys` 命令遍历该表分组渲染；以后加键位只改表一处，命令输出与文档自动同步，避免手抄第二份清单漂移。分组渲染时同动作的兄弟键合并一行，标签列定宽（22 格），描述+场景+限制压在 80 列内；无分页器时逻辑行数控制在 25 行内，超长兄弟键合并到一行。
CatOS[经验] 控制台分页器最稳的实现是「几何 + 前瞻」：不记账行数、不做除法，只用 `con_get_cursor()` 判断光标是否落到 `con_rows()-1`，落到就只 arm 一个 pending 标记，下一行到来再 park。这样 0 行/1 行/正好一屏/超一屏一行四种边界天然正确，也不存在 #DE 风险。
CatOS[经验] 分页动作键的语义要在实现里分开建模：Space 授一次「整屏配额」（`screenful()-1` 行免 park），Enter 不给配额（下一行必 park）。把两种键都交给几何判定就会退化成单行。
CatOS[经验] 大块并行开发时，把「测试读屏断言」和「产品交互」分开定性很关键：本次 9 个假 FAIL（disk/badname/guess 共 14 条断言）全部是分页器接管 `ls`/`help` 后的读屏截断，不是代码回归。判据：失败文本里能看到 `-- More` 条或输出尾部缺失，就优先怀疑分页吞键，先 drain 再复跑。
CatOS[经验] 逐行视口滚动的正确性靠"行 memmove + 顶行补入"就够了，但性能上每次按键会对每一行都 `sb_paint_row(y)`（等于全屏重绘）。若后端 `be->scroll` 支持硬件整屏平移（VGA 可用起始地址偏移、VBE 可用 LFB 偏置/双缓冲翻页），理想做法是：只重绘新补入的那一行 + 一次 pan 平移，其余行落进 dirty 跟踪之外，可省掉每键一整屏的像素写。主仓当前逐行位移语义正确、帧率不构成用户可见问题，登记为后续优化项。
CatOS[经验] 离屏合成（影子缓冲）治露出区残影最稳的结构：运行时堆一张与屏同尺寸的离屏缓冲作为合成落点，每帧先把全部可见块按 layer/z/树先序重合成进影子，帧末只把本帧损伤矩形（+光标 old/new 精灵区）回拷 LFB；后端所有像素落点（putpx/rect/blit/getpx 取底色）加统一 sink 开关路由到影子或 LFB。影子保留下层旧像素，配合损伤矩形内全树重合成，露出区由真背景/下层补齐，避免「旧位置与露出下层只铺底色」的残影。分配失败降级小缓冲，再失败回退直写 LFB 保持基线行为。回拷按损伤矩形逐行做，兼容 24bpp stride3 与 32bpp packed4 两种物理布局。
CatOS[经验] 软件光标准离屏缓冲要成对处理 old/new：移动时先把旧精灵区在影子里从保存的底图恢复、再在新位置存底并画箭头，最后把旧、新两个 12×12 矩形都回拷 LFB；只回拷新位置会在旧光标位留下箭头残像。
CatOS[经验] 内核里的纯解析/光栅化模块，先在宿主侧搭 ASAN/UBSAN 桩测最省时间：把 fs_resolve/fs_read_at、kvmalloc/kvmfree、ser_write 用 malloc/memcpy/printf 打桩，内存文件表喂截断 XML、未知元素、超 64KB 源、超 64×64 输出与 12 条不同路径灌缓存，一轮跑完就能区分「越界（ASAN 报）/ 死循环（后台挂住、残留 fuse 二进制）/ 零墨迹（量纲或几何 bug）」三类问题，比每改一处重开 QEMU 快一个量级；内核实机只在桩测通过后做像素断言与门禁回归。
CatOS[经验] GUI 几何双轨收口：事件/组件路径只经 `gui_set_pos`（pos_x/pos_y+moved）/ `gui_set_geom`（req_w/req_h）写声明属性并标脏，绝不落绝对 x/y/w/h；绝对几何统一由下一帧 layout_run 落——STACK/叶子分支对 moved 块读 `pos_x/pos_y` 落绝对位置，跨帧保持。drag_bounds 夹紧只在 set_pos 内单次收敛，输入路径不就地二次夹。这样声明属性（跨帧持久/级联回读）与绝对几何（本帧绘制/命中）各有唯一写入者，探针直写与生产 setter 路径可静态 grep 区分。
CatOS[经验] 层叠归属的取证优先级要倒过来：截帧取色是**最贵且最不稳**的路径（要两块在重叠区颜色可判别、还要过标脏/双提交/流式布局三关），而把 `sort_paint()` 输出的绘制顺序表按 `seq/id/layer/z/x/y/w/h` 打成串口行是**只读、零副作用、一次跑通**的等价证据——`before A=12/B=13 → after A=13/B=12、其余 18 块次序不变、Bz 恒定` 同时证明了「合成确实按 (layer,z,id) 排序」和「抬块只改目标块」。以后凡是要证明「谁在谁上面」，先问能不能导出绘制序列表，别先想着截帧。
CatOS[经验] 给自举编译器加语言特性时，把"预算自检"做成固定动作比事后猜错值钱：先跑 `sh tools/verify_bootstrap.sh --host`（宿主 20 s 出 CC2==CC3 判定 + code/data/token 实测），再跑 `python3 tests/cc_conformance/run.py`（300 例 ~60 s 出 PASS/FAIL 与逐例镜像），两条都是纯宿主、不抢 QEMU 租约。实测路径是"用例红 → 补特性 → 一致性 300 绿 → 固定点仍绿 → 抬预算 → 再全绿"，每一步都有确定判据，不需要起虚拟机就能判定语言面是否退化。
- CatOS[经验] 内容动画的「逐子 stagger」不必造时间轴：容器一个 `anim_stagger`（i×stagger×16ms）给直接子块的槽写 `delay`，延迟期只落一次起始帧 + 内部 `HELD` 位只标一次脏，剩下复用既有 16 槽缓动帧表；槽满时不建档直接落终态，行为确定可断言，整套零新结构、零堆分配。
- CatOS[经验] 给既有 GUI 加「开屏/登录」这类前置流程时，只挂无参入口（`gui`/`desktop`），所有带参探针 `gui <probe>` 在探针分派块内就返回、完全绕过新流程——这是让新增前置流程不破坏既有 20 门门禁的最小侵入法；只有少数用无参 `gui` 的旧门禁需要按新用户流补一次 Enter（等串口锚点 `GUI:login ready` → `ret` → 等 `GUI:desktop ready`），比给门禁加白名单开关干净。
- CatOS[经验] 开机动画+登录界面这种「一次性全屏页」用块树复用 `BLK_FREE` 根 + `anim_stagger` 入场 + 静态渐变背景色带即可，不另造合成器：动画只加在叶子块（底片/字形/文字/进度/指示），进度/百分比由探针帧号 f 计算后 `gui_set_pos`/改文本再 `dirty_layout=1`；reduced-motion 不建槽直接布终态 f=83 只提交 1 帧；交互态（shake/输入/时钟刷新）走 `gui_set_key_hook` 常驻回调 + `bu_login_step` 每帧轮询推进，Esc 返回 0 交既有 `exit_requested` 退出路径。
- CatOS[经验] 需要逐帧截屏的新动画，给探针一个「停帧自旋」模式（算完第 N 帧后只 `task_sleep_ticks` 不再 `gui_frame`，串口打 `*-hold f=N ...` 锚点），配合独立 `tests/*_shots.py` 在宿主侧等锚点后 HMP screendump：既拿到确定的第 N 帧，又不把慢截图动作塞进产品路径的门禁里。
- CatOS[经验] 加了「开屏/登录」这类前置全屏页之后，要复查所有「不走完整桌面构建」的分支（wizard-first / 探针直开窗口）：它们原本依赖模式切换后的干净帧缓冲，旧页面块树释放不会擦屏，残影只有肉眼过截图才看得见——自动化断言全绿不等于画面干净，新流程的每一张门禁取证帧都要人工过目。
- CatOS[经验] **给自举编译器补浮点，字面量折叠和整型常量初始化都用“4×16-bit limb + 32 位整数算术”**：cc 自身没有 64 位整数、也没有宿主 FPU 可用（host 与 guest 同一份源码），所以把 int32 折成 IEEE bits 只需 `mag`（`v<0 ? -v : v`，INT_MIN 的 `-v` 位型仍是 0x80000000）拆成两个 16 位 limb，找最高位 k，`m64_shl(m, 53-k)` 让最高位落到 bit52（隐含 1），取 bits32..51 作高 20 位尾数、`exp=1023+k-1`、符号放 bit31；float 再走既有 `f64_to_f32` 舍入。比在解析期引 x87 或小数文本回扫简单得多，且与 `fp_parse_double` 位型完全对齐。
- CatOS[经验] **自举链路“宿主固定点”与“客态固定点”要成对报数**：`verify_bootstrap.sh --host` 20s 出 CC2/CC3（宿主 gcc 编 cc_host → CC2；ce_native32 跑 CC2 → CC3），`tests/cc_bootstrap_driver.py` 经 QEMU 真跑 `/bin/cc.ce → CC2 → CC3` 并回读 md5；两者 md5 一致才是强证据（本轮均为 253,497 B / md5 `45fcca54…`）。只报宿主容易被质疑“guest 没跑”，只报 guest 又太慢。
- CatOS[经验] **“压缩 zero-init fallback 静态数组”是让自举镜像卡进 CE 上限的最小改动**：编译器把未初始化 static 数组都放进 data 段（输出全 0），而它们在堆分配成功时永远不会被用到；用 Python 解析 `.ce` 的 `api_offset`/`image_size` 看 data 区 zeros 占比即可确认膨胀源，缩到仅够兜底的容量（4K/256 tokens/24 syms/48 macros）即可腾出 30K，不必改内核 CE 装载上限，也不触碰 20 门里对 0x40000 的硬编码校验。
- CatOS[经验] **给 GUI 加“开屏/登录”后的视觉精修的验收，要按“改动面清单 → 截图逐像素量 → 与同类系统对照评分”三步走**：审美子代理给出 7.7/10 但明确 ACCEPT（无 P0；5 条 P1 列为下一轮迭代：口令框/按钮 2px 对齐、卡片整体下移 60–80px、框内底对比 1.13、开机品牌组与进度组 108px 脱节、按钮白字 3.2:1 边界；底色 1 级差 #1D1D25 vs #1E1E26 是 `bu_lerp_rgb` 整数截断），全部登记为 v2.90 候选而非临时改代码——改 GUI 像素会导致整 ISO/全门禁重跑，非阻断项不混进本轮收口。
- CatOS[经验] **“双审 + P1 必修”节奏要预留一次整 ISO 重建 + 全量门禁重跑的时间**：本轮功能审在门禁跑到第二片时回报 2 个 P1（全局 FP 整型初始化），只能停掉运行中的门禁 runner（kill 真 qemu pid + gate_all 进程），改完 cc.c 重新 `build.sh iso` 后所有已绿分片作废重跑。排程上先让功能审尽早开始、门禁延后到 P0/P1 修完后再跑，可省约 30 分钟；若已开跑则按“commit 修复 → 重建 → 清目录 → 全量重跑”执行。
- CatOS[经验] **阴影/接触环与块体共用一份圆角几何**：在 paint.c 导出 `gui_block_radii()`（判定顺序与 body_fill 相同：cap2 声明角 → calm 自动角 → 方角）与 `gui_round_sdf2()`（2 倍坐标圆角矩形有符号距离，整数 isqrt），`sh_paint` 逐像素按 SDF 线性衰减投影（轮廓内满强度、向外到 0，无硬边），`paint_halo` 用「外轮廓覆盖率−内缩 1px 轮廓覆盖率」画同心圆角接触/投影环；方角块保留原直角快速路径以保像素零漂移。
- CatOS[经验] **固定帧率软件光标的去抖法**：给后端加只读 `mouse_cursor_still()` 查询（不改变任何状态），合成器只在「箭头已画在当前位置 && 本帧 damage 集合与箭头矩形无交集」时整帧跳过 hide/show；一旦鼠标移动或任何控件重画压到箭头区域，仍走原 hide→合成→show 路径，静止帧 LFB 零写入。
- CatOS[经验] **全局闪烁相位要「先翻相位并打脏，再收快照/损伤」**：`gui_caret_poll()` 放在 `gui_frame()` 里 `collect/snap` 之前，翻相位时统一给所有带光标的控件 `gui_mark_dirty`；各组件只保留一份薄薄的 `*_caret_mark()` 且 inactive/closed 时 no-op，避免各组件自建定时器。

- CatOS[经验] 跨组件对齐先分清轴：`align_cross` 对父 COLUMN 是横向、对父 ROW 是纵向；一个容器块只有先决定“自己在父里的对齐”，再决定“子块各自的对齐”，必要时给子块单独设 align_cross，不要拿容器自身字段兼顾两端。
- CatOS[经验] 圆角浮层的透明角只能靠“不在不透明离屏 surface 里画”实现（compose 每根 surface 清 panel 色）；需要真透明圆角的顶层根要么跳过 surface，要么 surface 带 alpha 掩码。
- CatOS[经验] **「默认圆角」最省事的实现是建块期按尺寸写形状档 + 绘制期让形状档真正生效**：`desc.c create_block` 按 `req_h` 给按钮/输入框/带边框内嵌控件写 `st.corner_radius`（8/12/16），`paint.c auto_corner_radius()` 让 `st.corner_radius` 参与 cap2 判定（仅排除 root / bleed / 顶层窗口浮层 / HC / `corner_mode=1`）。一套改动让全部按钮、输入框、卡片内嵌框同时圆角，且不触碰顶层窗口/浮层的离屏合成路径（它们仍须显式声明，像素基线可控）。
- CatOS[经验] **全屏「电影感」开机动画用 4 个自绘小块 + 标量时间轴比全屏逐帧重绘省得多**：把画面拆成 猫眼 / 猫头 / 字标 / 页脚 四个 `BLK_FREE` render 块，每帧各自按 `t = f*50ms` 的 `bu_ramp / bu_ease` 重画自己那一小块（只有这几块进损伤矩形），整屏淡出用一个全局 `s_boot_dim` 乘进混色函数 `bu_mix_bg()`；84 帧 × 50ms 的墙钟由 `task_sleep_ticks(5)` 定拍，reduced-motion 直接落终态 1 帧，探针 `gui boot-anim run|<N>|reduced` 可逐帧 / 停帧取证。

- CatOS[经验] **首启初始化状态做成「事务化标记 + 完成条件收口」而非一次性开关**：`/etc/init.state` 记 `phase=pending|done`，先写 staging 文件再交换终态标记，中途断电/重启仍留 pending，下次开机重演首启流程；完成条件=存在非内置账号且某账号已设口令，在 `useradd/passwd` 后 `maybe_complete()` 收口，避免把"设过口令"误当成"初始化完成"。
- CatOS[经验] **内置特权账号的可见性模型用两级判定**：记录位 `hidden` + 调用方权限（root / CAP_ALL 才可见）；列表枚举、按名解析、登录三条路径都过同一 `user_visible_for` 闸，隐藏账号对低权限不可见、不可登录、不可查找。普通账号也可自隐，遵守同一规则。
- CatOS[经验] **电源收口要以中央入口为唯一闸门**：`sys_shutdown()` 集中做首启拒绝、脏记事本守卫、FS/设备卸载与 ACPI/8042 复位；所有旁路（SAK 面板/文本 SAK）禁止裸 8042 复位，必须走中央入口，否则闸门可被旁路绕过。
- CatOS[经验] **开机动画柔光背光预计算覆盖率图**：`bootui.c` 原来每帧画 8 层大盘 `gui_fill_round_rect`（逐像素 SDF + 混合）是最大热点。构建期按最大呼吸半径算一张 uint8 覆盖率图（各环 permil 叠加），逐帧按当前 R 定点缩放采样并 `gfx24_putpx` 直接混色；QEMU 实测 84 帧 avg 59ms→39ms、total 4970ms→3290ms（约 -34%），84×50ms 契约与 bootlogin 门禁口径不变。
- CatOS[经验] **安装向导放大字号的正确姿势**：正文/选项行直接 `gui_draw_text_utf8(..., 2)` 自绘（干净 2×）；标题/按钮若走 `b_text/b_button` 用 `blk_spec.scale=2` 需先修 `draw_line` 的 4 重绘制 bug；窗口/行高/按钮尺寸按 800×600 重算（680×510、行高 46、按钮 150×40），长句要缩短避免 2× 越界。

CatOS[v2.91.1] 门禁续跑模式：宿主会周期性清理长进程，全量 21 门单次跑不完时，把 gate_all.sh 的 pixel 循环做成按组断点续跑（读已 PASS 的组跳过），runner 用 `>> runner.log` 追加并复用 `.ok-<shard>` 标记；install-boot 三段按新产品口径（wizard-first 免密直入桌面：无 `GUI:login ready`；已装盘 `BOOT:autostart desktop`+`GUI:login auto`+`GUI:desktop ready`）更新期望，且 IB: 里程碑用 wait: 而非 need:（异步打点竞态）。最终 g8：21/21 logs verified、log content OK、pixel all PASS、install-boot GREEN（build.log 为 --no-build 分片时缺失，补跑一次确定性构建落 build.log 即可）。
CatOS[v2.91.1] build.sh iso 是确定性的：同源码重编 kernel.bin/catos.iso sha 完全一致（3635f2d7…/290992f7… 复现），因此可用重编产物补 build.log 而不改变被门禁验证的载荷。

CatOS[v2.91.1] #243 栈帧定位法：崩溃栈上的内核代码地址用 `nm -n build/kernel.pe` 符号化即可得到调用点；`0x10227bf` 落在 `_kb_getkey_timed` 内 `call _con_blink_pump` 之后，配合 `objdump -d` 看到 `con_blink_pump` 尾跳 `_blink_apply`，从而把概率性 #PF 定位到任务上下文的文本 blink 重绘路径。GUI 会话（PF:MC2 `own=1`）里该路径毫无意义，直接早退即可止血。
CatOS[v2.91.1] gate pixel 续跑陷阱：`stamp pixel` 用 `>` 截断日志，续跑逻辑必须改成「已有 pixel.log 且首行 sha 匹配就保留不重 stamp」，否则会把已 PASS 组全抹掉。runner.log 若含历史 RED 行会被 finalize 内容扫描抓到（logcontent:[runner.log:RED …]），重跑成功前先把旧 runner.log 移到 $OUT 外的历史目录，避免旧红拖累最终 SUMMARY。

CatOS[v2.91.1] #243 长压测取证要点：pf_repro_mouse.py 的 no-crash 轮数不足以宣称根治（b13 上 2 好 1 坏）；崩溃 esp 固定(011f8d94)、ksp=011f8e34 只差 0xA0，说明故障在浅栈处（大量栈未用），结合崩溃前最后一条业务日志(`GUI:frame`/`corner cap2`/`SURF:stat`)可缩小到对应渲染函数的局部缓冲溢出或坏函数指针，而不是深递归。

CatOS[v2.91.1] -fstack-protector-all 在 freestanding 内核里全局开要慎重：会与手写 ISR/栈切换打架（#UD eip=000a0001）；只能按文件局部开（需要提供 __stack_chk_guard 全局与 __stack_chk_fail 端口打印）。另外 kernel_v25 的 source 列表里加任何新 .c 都会改变链接布局与载荷 sha（069095b1 → 7c8e02bb），诊断改动必须回退后重编复现原 sha 才能保住门禁证据有效性。

CatOS[v2.91.1] DER 解析通用判例：der_child() 是游标式（入口=TLV起点，出口=TLV末尾）；读取某个 SEQUENCE 的子项前必须 `off = vo` 回到内容起点。SPKI 的 EC 公钥算法 OID 是 id-ecPublicKey(1.2.840.10045.2.1)，曲线 OID secp256r1(1.2.840.10045.3.1.7) 只是参数；两者混淆会让所有 ECDSA 证书解析失败。

CatOS[v2.91.1] #243 主栈浅链定位法：概率 #PF 崩溃先按 esp/ksp 落在哪段栈区分——`_stack_bottom/top`（16KiB 主栈 011f58a0..011f98a0）与 `_task_kstacks`（01300b80..0133eb80）分开；esp 距顶仅 0xB0C 是浅栈非溢出。崩溃栈字用 `nm -n build/kernel.pe` 符号化回溯调用点，可把野跳转定位到 `kernel_main 主栈 → gui_pump_input → kb_getkey_timed → con_blink_pump → blink_apply → _paint` 这条链，再审计 `_paint` 内 `call *(reg+off)` 虚表间接调用与对象偏移 0xc 函数指针。

CatOS[v2.91.1] 调度帧守卫（PF:KS）启发式陷阱：在 `schedule_to` 里用区间校验 ksp 时，启动早期 tid=ffffffff/0 的占位帧与合法初始任务帧 ksp（如 011f9d84，落在主栈 stack_top 之后的另一段 boot 栈/缓冲）极易漏判；守卫若直接 `KSREFUSE` 拒绝切换会误伤启动、卡死成 INVALID done。要么区间先补全主栈/启动期栈并按 tid/state 过滤，要么改为「只记录不拒绝」（打 PF:KS 不改 state、不拒切）。b32 因误伤已把 `CATOS_PF_KSP_GUARD` 关闭（task.c:54=0）。

CatOS[v2.91.1] #243 回调指针校验判例：`blink_apply` 入口对 `be->draw_cell/draw_cursor/scroll` 做 `.text` 落点校验（非法打 BLINK-BAD-CB 跳过），b33 6 轮 6/6 CRASH 全程未触发该校验 → 坏值**不在** be 这三个函数指针上。排障方向应排除 be 钩子后，转向 `_paint` 内其余间接调用、对象偏移 0xc 槽位被写、主栈某槽位被污染；不要把“be 指针校验没报”当成 be 链路干净的唯一证据。

CatOS[v2.91.1] audio_matrix 空捕获判据：WAV 仅 44B（只有头、无样本）时 FFT 报 `too few samples (0)`，这类 FAIL 先判为开机/串口时序抖动（音色没进 DMA 就 quit），不要直接记成声卡引擎回归；排查时加大 boot 等待与 tone 后 sleep，重跑仍空再查 DMA/IRQ。

CatOS[v2.91.1] 多盘 bootscan 排查顺序：`BOOTSCAN: installs=0` 时先看 `ata_drive_count()` 是否认到第二块盘、`part_scan()` 是否枚举出 FAT32 分区，再看 discovery 是否早于 `fat_probe()` 卷初始化（`shell_run` 里 `bootscan_discovery` 在 `fs_init` 之前）；seeder 盘虽种了 `/etc/install.ok`，但 discovery 阶段卷未就绪会读不到标记。

CatOS[v2.91.1] 启动期预初始化代码访问文件系统的判据：任何在 `fs_init()`/`fat_probe()` 之前跑的 discovery/扫描逻辑，不能走 `fs_ready` 闸门后的 `fs_read_text`/`fs_resolve_file`（未就绪即早返回 -1）；应直接用 fat 层原语对已挂载活动槽位做路径遍历。判别信号：日志里 `probe_volume enter` 出现、卷挂载成功，但 `install.ok`/`passwd` 内容读不到 → 先查 fs_ready 闸门，而非第二块盘漏枚举。

CatOS[经验] #243 崩溃几何恒定：pre-fault esp = ksp − 0x7c（int_frame_t 布局：f = ksp−0x90，E = &f->esp = ksp−0x7c），0x2612??0c 是被踩帧里的野栈字（低字节恒 0x0c）。
CatOS[经验] 归因用「对照实验」：同一源码只差一组探针（带探针 5/6 崩 vs 摘探针 10 轮连续 no-crash）比单看崩溃现场更能定因；诊断钩子写串口会改变时序/热路径，本身可能是故障源。
CatOS[经验] 崩溃现场取符号/地址必须每次重建后现跑 `nm -n kernel_v25/build/kernel.pe`，旧地址作废。

CatOS[经验] 用户说「shutdown 没效果」先分三问：串口有没有 `SHUTDOWN: result=refused reason=…`（被闸门静默拒绝，屏上无提示）→ 有没有 `stage=done … result=poweroff`（发出了但固件没断）→ 还是根本没到 `sys_shutdown`（入口没接）。本次是 v2.91 `initstate_pending()` 闸门静默拒绝；事务化 initstate 本来允许 pending 断电，闸门可删。
CatOS[经验] 「开机自动进桌面」要按启动状态矩阵取证：无盘 Live / 已装盘 pending / 已装盘 done / 带 /etc/TEXTBOOT 或 /etc/autostart 的夹具盘 / wizard-first。用串口锚点 `BOOT:autostart …` `IB:desktop-up` `GUI:bootanim done` `GUI:login auto system (init pending|autologin)` / `GUI:login ready`（卡片）`GUI:desktop ready` 逐条对，截图只做旁证。
CatOS[经验] 32MB 内存核算顺序：`nm -S kernel.pe` 看 `.bss` 与 `_bss_end` → `frames_count=(mem_top-_bss_end)/4096` → 扣 GUI shadow（串口 `GUI:shadow mode=1 … bytes= heap_after=`）→ 看 `SURF:stat alloc_fail/deg/pool_peak` 与 `SB:alloc fail` 降级行。判断「够不够」以 `deg=0 && alloc_fail=0 && pool_peak≈4MB` 为准，不看开机是否成功、帧率数字（降级直画时帧率反而更高）。
CatOS[经验] 宿主侧音频验收最小集：`-audiodev wav,id=snd0,path=…` + `-device es1370,audiodev=snd0`（或 `AC97`），guest `sndtest 440 600 44100 1 2 70 0`；宿主 wav 读 RIFF 头（ch/sw/rate/nframes）、算 peak/RMS/非零占比/左声道向上过零主频，再和串口 `[sndtest] frames= native= back=` 交叉核对。

CatOS[易错点] **`task_yield()` 自调度也会走 `cpu_switch_to`**：`pick_ready()` 从 `(cur+1)%MAX` 扫到 `MAX` 会把当前任务自己作为兜底返回；`schedule_to(self)` 调用 `cpu_switch_to(&prev->ksp, next->ksp)` 时第二个实参先求值拿到旧 `ksp`，save 写入新值后仍跳到旧帧槽（已被后续栈使用复写）→ 要么被 b43 VK 守卫拦住误报、要么恢复出野 RA。做法：`schedule_to` 入口 `if (next == prev) { next->state = T_RUNNING; return; }`，不要靠"守卫跳过"掩盖。
CatOS[易错点] **驻留型探针（hold）必须继续 `gui_frame()`**：`for(;;) task_sleep_ticks(n)` 不画帧时，全局 caret/动画相位虽在推进但帧缓冲静止，screendump 恒为同一帧；要采亮灭交替/动画帧，hold 循环里每 5 ticks 调一次 `gui_frame()`（或按相位显式 force 一帧）。
CatOS[易错点] **运行时切档探针要分 before/after 两段串口锚点**：`gui e1shot` 先打印 `E1:phase=before` 停 8s 供宿主 screendump，再走真实 `gui_probe_pref_set()`+`gui_desktop_icons_rebuild()`，打印 `phase=after` 后进 idle；只写 `setpanel-b` 那种短探针会在 `gui_end()` 后回到文本 shell，截到的是文本屏而非桌面。

CatOS[经验] 内存容量实测判据：不要只看"能否开机/帧率"，以串口 `SURF:stat alloc_fail=0 && deg=0` 为准；物理帧数量看 `GUI:shadow init free_frames=`，堆占用看 `SURF:stat heap=`。低内存降级会直画（帧率反而更高），所以高帧率不能当作内存充足的证据。
CatOS[经验] 帧门控节流做交互优化时，区分"门控延迟"与"渲染吞吐"：缩短待处理输入时的门控 tick 数只降低响应延迟，帧率上限仍被单帧渲染耗时（本机 ~19ms）和既有节流卡住；短窗口合成空桌面移动很难测出帧率抬升，要量化得用真实拖拽/菜单场景并记录帧号时间戳。
CatOS[v2.92.5][经验] 液态玻璃落地范式：不推倒全局玻璃算法，只在设置页容器层加「磨砂面色（向白/边框轻调）+ 顶部 1px 镜面高光 + 底部 1px 内阴影 + 细描边」三条固定直线装饰，随卡片脏位增量重绘、不随鼠标重算模糊；主题色由 tokens 派生，低内存/关闭时降级为纯色+细边。
CatOS[B5自举cc][经验] 给自举 cc 写 freestanding 运行时：头放 `include/cc_std/` 才能被 cc 的 include 搜索目录（`include/cc_std/`、源码目录、`/SRC/`）解析，源码目录相对路径 `../runtime/xxx.h` 在宿主 shim 下 file_read 找不到；运行时函数全部 `static` 随单翻译单元摄入，避免 cc 单模块链接模型重复定义。可变参层 `va_list` 在 cc 侧是编译器内建（va_start/va_arg/va_end 由词法层直接识别），头里只给 typedef；宿主 gcc 要复用同一头时用 `#ifdef __GNUC__` 包 `#include_next <stdarg.h>` 取平台真实 va_list 与宏，cc 不预定义 __GNUC__ 会整段跳过，两套链路互不污染。
CatOS[B5自举cc][经验] 运行时纯函数（memcpy/memset/memmove/memcmp/strlen/strcmp/strncmp/strcpy/strncpy/strchr/strrchr/strstr/atoi）用字节级循环即可被 cc 子集编译并在 ce_sim 跑出确定返回值；格式化层 rt_vsnprintf 写调用方缓冲、rt_snprintf 做可变参转发，先按位置断言 out[i] 字符，最后再整串 strcmp（cc 下对格式化缓冲的整串 strcmp 偶发误判，位置断言更稳）。
CatOS[L3-20261224][经验] 验证 cc 自举产物不必先上 QEMU：`tests/ce_sim.py` 是宿主 i386 CE01 模拟机，可用 `--file host 客态名` 喂文件字典、`--dump-dir` 回收产物；把 cc 编出的 `.ce` 当普通子进程跑，逐段与 gcc 链产物比对 SHA-256，再跑最终 `.ce` 断言 banner/rc，即可在 ABI 级闭环自宿主链（as→packce→CE 运行）。命令封装见 `tests/l3_selfhost_test.py`。
CatOS[L3-20261224][经验] 移植 C 程序到 cc 子集时，先拿最小探针（结构体数组成员、指针形参、一维数组下标、api->调用）在宿主 cc_host 上跑通，再整体搬；报错行号常滞后于真正出错的声明（typedef 失败会在后续函数形参处才爆），遇到 `name expected`/`expected ]` 先回查上面的类型声明与数组尺寸。
CatOS[linux-elf-l3][经验] 扩 ELF 加载器重定位前，先用 `readelf -r` 落盘真实二进制的类型分布（ig.elf/links.elf 全是 IRELATIVE，无 RELATIVE），再对照 `elf.h` 编号；槽内预置值是绝对链接 VA 还是相对偏移要逐条看 dump，不能照搬共享库 PIC 的 RELATIVE 假设。
CatOS[linux-elf-l3][经验] 客态探针早期标记会被 80x25 滚动冲掉屏幕，取证以串口 breadcrumb（每号 `[lx] nr= ret=`）为准；探针脚本要保留串口落盘，不能只看 screen.txt。宿主 `-m32 -static` 头文件随环境重置会丢，缺 `bits/wordsize.h` 时重装 `gcc-multilib libc6-dev-i386`。
CatOS[经验] 第三方二进制落地评估顺序：先 readelf 静态体检（类型/机种/INTERP/重定位/段数/大小/跨度），再做最小客态探针播种盘跑一次抓 `[CE] spawn` 行与串口；加载层被拒（reloc/容量）和 syscall 层缺口要分开记，不要混在一张表里。Links 2.30 裁掉 33 语言翻译表（language.inc 只留 english、N_LANGUAGES 33→1）后静态 ELF 从 2.16MiB 降到 1.73MiB，才进得了 2MiB 文件上限；多语言 UI 表是静态二进制体积的大头之一。
CatOS[links-port][经验] 给自研加载器移植第三方 C 静态 ELF，工具链选型顺序：先 musl 替代 glibc 消掉 IFUNC/IRELATIVE（musl 静态无重定位、体积更小、无 TLS 段），再按加载器支持的镜像形态选链接模型——现有重基模型只对 ET_DYN/PIE 成立（靠 RELATIVE 槽重定位），非 PIE ET_EXEC 的 baked 绝对地址在重基后无处可指。验证形态是否匹配：`readelf -h` 看 Type(EXEC/DYN)、`readelf -r` 看重定位类型与条数、`readelf -l` 看 PT_LOAD 跨度与 INTERP/TLS。
CatOS[L3-20261225][经验] 校验两个汇编器编码对等时，用 `tests/l3_as_coverage_test.py` 把同一组 `.s` 分别喂给宿主 gcc 版与 cc 版 `as.ce`（ce_sim 模拟机）做逐字节比对，比逐指令人工读码更能暴露 modrm/rel32/立即数宽度差异；50 样例覆盖 mov/lea/算术逻辑/cmp/imul/neg/not/jcc/间接寻址/数据定义。
CatOS[v2.93][经验] 窗口 surface 复用判据：用独立 `valid` 位标记“完成过一次完整绘制”的缓冲，且仅在“同尺寸纯位移 + 子树无 snap/dirty + surface valid”时跳过重绘；玻璃后处理作用于 shadow 而非 surface 本体，因此复用不会残留旧背景。
CatOS[v2.93][经验] 松开命中要覆盖“未进入 drag_block 的普通控件”：按下后位移阈值跟踪必须在无 drag_block 的移动分支也执行，并按按下坐标与松开坐标双重复核，才能在按钮内拖动 20px 仍不误触 click。
CatOS[linux-elf-l3][经验] 定位客态 argv 丢失时，先比对进 load_into 前内核侧各 argv 指针的地址间距（差=串长+1）判断内核侧 argv 是否完整；若内核侧指针/长度都对、客态栈上串首字节却是 0，覆写者在初始栈 frame/auxv 布局，而不是 shell 解析或 argv 深拷贝。串口逐字符打印必须用 ser_putc(char c)；ser_write 入参是 const char*，把 char 当字符串传进去会被当错指针，导致诊断显示的串本身为空，别被假空串误导。
CatOS[B5自举cc][经验] sret 调用结果做深层成员链 `f().i.u`：dot 循环不能每个成员都 `e_ld_eax_ptr()`，要维护当前结构体类型索引 `cur_st`（初值=返回类型 stidx）：成员是指针→解引用并结束链；是数组→保留地址、结束链；是嵌套 struct/union（mst>=0）→ eax 加偏移后保留基址、cur_st=mst 继续下一环；只有标量叶才从 `[eax+off]` 载入值。这样两层/三层嵌套链与「内层兄弟 + 外层标量求和」都能正确取到（用例 395–397）。判成员类别用 st_member 回填的 mptr/marr/mst，别只看偏移。
CatOS[linux-elf-l3][经验] 第三方事件驱动程序（Links/libevent 类）在最小内核上跑网络，fd 编号必须与内核槽位一一对应：set_handlers 用客态 fd 索引 threads[]，select 回写的位图也按客态 fd 位运算；只要存在 dup/多连接复用而内核 fd 表不独立跟踪，就会出现“socket 已握手但写回调派发不到”的假死。排查时在 read/write/select 分支按 fd 打一次性标记，比单看 netstack 握手状态更快定位错位层。
