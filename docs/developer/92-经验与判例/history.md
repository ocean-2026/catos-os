# history.md - 易错点记录

格式：[所属项目][易错点]内容
判定准则：只要是因为管理不当或非技术原因导致的、细心就能避免的意外，就算易错点（2026-10-24 用户定稿）。

- [ot][易错点] execve 加载 CE 时 image 必须**跳过 16 字节 CE01 头**从 fb+16 拷入 0x02000000；若连头一起拷，0x02000000 处是 'CE01' 魔数数据，ce_main 实际在 +16 处，call 0x02000000 执行垃圾指令导致输出乱码（v1.9 乱码根因，已修）
- [ot][易错点] QEMU 新启动实例的 PS/2 键盘注入可能**完全失效**（HMP sendkey / QMP input-send-event / 长 hold 均 0% 成功率，实测 12+ 新实例全丢），仅长时间运行的老实例部分正常；VM 交互测试前先发单键探测键盘，不可假设键盘可用
- [ot][易错点] `pkill -f qemu-system` 会匹配 bash -c 包装进程的命令行导致**误杀自身 shell**（exit 137）；杀 QEMU 用 pidfile 或 `ps aux | grep "[q]emu" | awk '{print $2}' | xargs -r kill -9`
- [ot][易错点] exec_launch 用 i386 固定寄存器约束（S/D/c/a/d/b 共 6 个）触发 GCC "asm operand has impossible constraints"（32 位仅 8 个寄存器）；参数改走栈（"m" 内存操作数 push + push 立即数 + ret 跳转）
- [ot][易错点] QEMU monitor 是行式交互，新连接会先收到欢迎横幅（"type 'help' for more information"），脚本解析响应时勿把横幅当命令回显
- [ot][易错点] vga.py 的 q_cmd 超时 1s 会截断 xp 大输出（2000 字 dump 需 ~10s），monitor 命令积压拖垮后续 sendkey；读屏超时应 ≥10s
- [ot][易错点] v1.9 exec 跳板需完全位置无关（拷贝到固定区 0x0147c800 执行），跳板内引用外部符号地址（如 g_csc_fb）会导致跳板内容含绝对地址失效；用寄存器传递/自我计算替代
- [CatOS双线开发][易错点] 多项目并行共享同一 QEMU 环境时，用 `pkill -f qemu` / `pkill qemu` 全量清理会**连坐杀掉另一项目正在运行的 VM**（ot 链周期清理时游戏链 VM 被误杀 3 次）；正确做法：① 各项目用独立磁盘副本（adofai/disk-test.img）+ 独立 monitor socket（catos-mon.sock vs catos-mon2.sock）；② 清理只按自身 pidfile 精确 kill 或按 socket 文件归属匹配，禁止全杀；③ 共用 disk.img 时改盘前先确认对方未在用
- [ot][易错点] C 函数参数名遮蔽全局函数：my_readline(char *out, ...) 的参数 out 遮蔽了全局 out() 输出函数，函数体内调用 out() 报 "called object 'out' is not a function or function pointer"；参数名避免与全局函数重名，或改用 outln/out_int/直接 api->write0
- [ot][易错点] QEMU sendkey 长 hold 参数（sendkey o 100）会触发按键重复风暴，对已处于 #34 键盘失效的实例产生大量乱码注入（屏幕出现 0x13a14511 类内存 dump 乱码），实例即废；键盘失效时勿再用 hold 强化重试
- [ot][易错点] **`gcc ... | head -N` 管道会吞掉错误信息，且 `$?` 取的是 head 的退出码不是 gcc 的**：编译失败时旧 .o 文件保留，ld 仍用旧对象产出"新"产物 → 改码后产物不变（本轮回放：ACL 删除后 ocntools.ce 仍含 su/whoami 就是此坑）。判编译成败用 `gcc ...; echo $?`（无管道）或 `&&` 链；改码后必须核对产物内容/时间戳（strings/grep 产物关键字）
- [ot][易错点] qemu-img convert 在无 flock 支持的文件系统（hpvs_fs /home/user）报 "Failed to get resize/write lock"：目标路径换到 /tmp（overlay 支持锁），或 QEMU 磁盘镜像放 /tmp 再启动
- [ot][易错点] FAT32 目录项是 11 字节 8.3 名（无点）：注入脚本匹配名字要 `b'OCNTOOLSCE '`（名 8 字节 + 扩展 3 字节），写 `b'OCNTOOLS.CE '` 会匹配失败
- [ot][经验] Catos_Better_better 新内核 CE API 表：`ls` 带回调（ce_ls_cb：is_dir/name/size/ud），FS_DATA_MAX=512 未变、cat≤8KB 未变、无 delete/append/seek/swap；内核态有 uid 权限系统（perm 表，SYS_SAVE 强制检查）；用户态"重复实现"排查应以此 API 面为基线
- [ot][易错点] sed 替换串含 `&` 时 `&` 是"整个匹配"特殊符，替换文本里的 & 必须写 `\&`，否则 C 字符串被破坏（"save&quit" 两次被 sed 改写坏，最终用 Edit 工具精确替换修复）；同样地，build.sh 内联 python 正则若匹配已删除的源码数组（BANNER[] 外置后）会报 `AttributeError: 'NoneType' object has no attribute 'group'`，改版删除源码数据时要同步改检查脚本（build.sh banner width check 已改读 scripts/BANNER.TXT）
- [ot][易错点] push_files 内联参数必须填真实文件内容，不能填占位符后"再覆盖"——占位符会真的推上去（本次 audit/aesthetic/README/scripts 全被 PLACEHOLDER 覆盖过一轮，需二次推送真实内容修正，浪费一次 commit）
- [ot内核v2.5][易错点] QEMU 环境每轮重置：qemu-system-i386/qemu-img/磁盘都会消失，开工先 `sudo apt-get update && apt-get install -y qemu-system-x86 qemu-utils`，重建 4G 稀疏盘 + QEMU 内 `format` 命令**需二次确认 y** 才真正格式化
- [ot内核v2.5][易错点] 注入脚本 8.3 名必须与内核查询名完全一致：`minimal_ce.ce` 注入为 `MINIMAL_CE.CE` 时名字段截断为 `MINIMAL_`（10 字符超 8），内核查 `/bin/minimal.ce` 生成 `MINIMAL CE ` 不匹配 → err -2；注入用与查询一致的 `MINIMAL.CE` 即可
- [ot内核v2.5][易错点] shell 管道右侧**不能带 run 前缀**：`run /bin/gen_ce.ce | run /bin/sink_ce.ce` 会把右侧整串当命令路径（file2="run"）→ err -2；正确 `run /bin/gen_ce.ce | /bin/sink_ce.ce`
- [ot内核v2.5][易错点] cpu_switch_park_and_resume 保存 prev 为**协程上下文**（push ebp/ebx/esi/edi+esp），恢复 prev 必须走 cpu_switch_to；prev->resume_frame 不清 0 会误按 ISR 帧格式弹栈（pop gs 弹垃圾段 GP）——**调度让出方必须清 resume_frame，trap 入口清 t->resume_frame**
- [ot内核v2.5][易错点] tasks[] 是静态数组，task_spawn_ce 复用槽位时新字段（out_pipe/in_pipe/out_file/out_append）残留旧值 → pipe_task_cleanup 误释放管道；**任务创建必须显式初始化所有重定向字段为 -1/0**
- [node解释器][易错点] **tok_kw 用 token 长度当比较长度**：1 字符标识符 'f'/'n' 与 "false"/"null" 首字符相同即误判关键字命中 → 函数名 f 被解析成布尔字面量（"not a function"）、参数 n 被解析成 null（"bad binary op"）；关键字匹配必须：词元长度==关键字长度 && 全词 str_eqn
- [node解释器][易错点] **n_new 只初始化 op 字段**：链尾 next / 未用 a/b/c/body/flag/num/sp 全是 arena 垃圾 → 语句链/声明符链/实参链遍历读幽灵节点（报 callee-op=3 类"not a function"、非确定 OOM）；Node 分配必须全字段清零
- [node解释器][易错点] **解析错误恢复死循环**：perr 后 p_stmt 不消费 token，p_stmt_list 无限循环分配 AST → arena 耗尽"out of memory (lex)"（且非确定）；错误恢复必须"无进展强制 tadv 推进"
- [node解释器][易错点] **单字符 '<' '>' 词法器存原始字符(60/62)，求值器期望 OP_LT=3/OP_GT=6** → "bad binary op"；parser 层要把单字符比较符映射到 OP_* 常量（'=='/'<=' 等双字符已有映射，单字符漏了）
- [node解释器][易错点] `typeof x`（无括号）解析成相邻两标识符 → perr "expected )"；实现 `typeof` 为 unary 关键字（转 E_CALL 内建）即可支持两种写法
- [node解释器][易错点] 宿主侧验证命令：`gcc -O2 -w -I extapp -o /tmp/node_test extapp/node.c extapp/host_stub.c`；CE 构建 `sh extapp/build_ce.sh node.c`（从内核根目录、文件名不带路径，带路径会 cc1 找不到文件）；改 node.c 后两步都要跑
- [node解释器][易错点] 数组越界访问返回 VAL_UNDEF → `total + arr[i]` 报 "+ needs numbers/strings"（demo 曾用 `i<5` 配 3 元素数组自踩）；脚本边界与解释器严格报错行为要区分
- [ot内核v2.5/工具链][易错点] **构建工具与内核常量各自硬编码会漂移**：内核 v2.5 把 `CE_MAX_IMAGE` 从 64 KiB 提到 256 KiB（`include/ce.h` 0x40000），但两份 `mkce.py` 仍按 `0x10000` 拒绝镜像；自举产物 CC2.CE≈82KB 在宿主构建阶段就被拒，表现为「编译器正常、镜像出不来」。旧版对 80 KiB 镜像实测输出 `error: image too big (81920 bytes, max 65536)`；修法 = 运行时解析 ce.h 作唯一真值源 + 两份副本字节一致断言
- [ot内核/合流][记录] 2026-11-07 master 合流完成：render-split v2.7..v2.10（VMA P0、TD-01 修复、mmap/munmap slots 55/56、ELF32 PIE+ASLR 加载器、CE 回归套件 ce_regress.py、渲染前后端分离、拼音 IME）经 `662e7b3` 并入 master，并发 WIP 先以 `31cc3ed` 快照保护；工具链分支 `workbuddy/todo-20261106-1906`（mkce.py 上限运行时对齐 include/ce.h、构建期前移加载校验、tests/build_ce.sh 薄包装、test_mkce.py 48 例）经 `46b11d3` 并入；合并后 master 上 test_mkce 48/48 通过。此后以 D:/CatOs master 为唯一主线，D:/CatOs-render-split 仅作工作克隆
- [ot内核v2.5/工具链][易错点] `tests/build_ce.sh` 是 extapp 脚本的旧副本，却按 `tests/` 拼 `ce.ld` / `ce_stub.c` / `$ROOT/build/mkce.py`，三者全不存在，实测 exit 127 从未可用；改为薄包装委托 `kernel_v25/extapp/build_ce.sh`，只保留一套真实工具链
- [ot内核v2.5/工具链][易错点] 构建期不校验 bss / api_offset，错误只在 QEMU 里以 `task_spawn_ce` err -5 暴露；把加载器三条早退判定（img>CE_MAX_IMAGE、bss>CE_MAX_BSS、api+4>img）前移到 mkce.py。注意 `api+4 == img` 是合法边界（实测 spawn_fail.ce：image=4408 / api_off=4404），写成 `>=` 会误伤真实产物
- [ot内核v2.5/工具链][易错点] 本机跑 MinGW 构建脚本须显式给工具链 PATH 与 `PYTHON`（`PATH=/c/msys64/mingw32/bin:/usr/bin:/bin PYTHON=<python> sh tests/build_ce.sh ...`）；只设 PATH 会因 python 不在 PATH 报 `ERROR: no python found`，不设 PATH 则 gcc 以 127 失败
- [ot内核v2.5/工具链][易错点] **回退值与头文件恰好相等会让测试变假阳性**：`load_limits()` 找不到 ce.h 时回退内置 256 KiB，而 ce.h 当前也是 256 KiB，只断言「脚本读到的上限 == 头文件上限」在相对路径完全失效时照样全绿；必须连第三个返回值 `source`（是否指向真实 ce.h 路径）一起断言
- [ot内核v2.5/工具链][易错点] 失败用例复用同一个输出文件路径时，「拒绝后不应产出文件」的断言会被上一次成功用例的残留文件误伤；每个拒绝用例运行前先删除输出文件，再判 `not os.path.exists(out)`
- [CatOS/合流后][易错点] **构建必须 `(cd /d/CatOs/kernel_v25; env -i ... sh build.sh iso)` 子 shell**：会话工作目录可能停在旧工作树（`master-87a3e1a0`），直接跑会在旧代码上构建出旧 ISO，症状是"改了不生效"且不报错；cwd 永远显式声明
- [CatOS/合流后][易错点] MinGW 不在 PATH 时 gcc **静默 exit 1 且零输出**（不报 command not found 也不报编译错）；构建命令必须显式 `PATH=/d/msys/mingw32/bin:/usr/bin:/bin`，失败时先查退出码再查输出
- [CatOS/合流后][易错点] git ignore 规则是 **last-match-wins**：`*.iso` 的否定规则必须放在 `*.iso` **之后**；且 `git check-ignore` 对**已跟踪**文件不做检查，必须加 `--no-index` 才能验跟踪文件的 ignore 状态
- [CatOS/合流后][易错点] Python heredoc（`python - <<'EOF'`）做多行字符串替换在本机不可靠（替换静默不生效）；文本替换一律用编辑工具精确匹配，批量同构替换才用 python 脚本文件
- [CatOS/#90 mkdisk][易错点] bytearray 切片赋值会**自动扩容**：`d[0:11] = 22字节` 把 32 字节目录项撑成 43 字节且不报错；dent() 必须加 11 字节长度断言
- [CatOS/#90 mkdisk][易错点] `pe = mbr[446:]` 是切片**拷贝**不是视图——往 pe 写分区表等于写进副本，MBR 全零；要么用内存视图要么回写
- [CatOS/#90 mkdisk][易错点] FAT 表只在 write_metadata 落盘一次、alloc() 后未回写 → 目录项指向的簇在 FAT 里全 0，`ls` 能看到文件但 `run` err -4（"文件系统看着正常"的假象）；verify() 必须从**镜像字节**读 FAT 走链，不能信内存镜像
- [CatOS/共享机器][易错点] `taskkill /F /IM qemu-system-i386.exe` 会杀掉全机器所有人的 guest；只能按 PID 杀（`tests/qemu_driver.py` 的 `kill_qemu(proc)`），每个回归驱动用自己的 monitor 端口
- [CatOS/QEMU][易错点] `-soundhw` 在 QEMU 7.1 已移除，SB16 只能 `-device sb16,...,audiodev=snd0` + `-audiodev wav,id=snd0,path=<Windows 绝对路径>`；wav 输出的 RIFF/data 长度字段不可信（`quit` 不保证触发 `wav_fini_out` 回填），解析时自己 patch 长度再用 `wave` 模块复验
- [CatOS/内核][易错点] **syscall 跑在调用者 CR3 不是 kdir**：任何高 PDE 内核映射（如 VBE LFB）必须镜像进每个任务页目录，否则只在 ring0 上下文测试通过、ring3 一跑就 triple fault；VBE LFB 的 PTE 保持无 US 位即可不破坏"用户不可访问 VRAM"
- [CatOS/内核][易错点] `validate_uaddr(t, addr, 1)` 后按 n 字节裸写用户指针是 P0 惯犯模式（#78/#86 同根因）：第 2 页未映射时 ring0 #PF 直接停机；统一做法是按真实上界校验 + `copy_to_user()`/`copy_from_user()` 页表拷贝，未知长度字符串走 `u2k_str()` 内核快照
- [CatOS/v2.14 ocntools][易错点] 老 zip 里的 CE 应用三处时代残留缺一不可全修：入口必须在 `.text.ce_entry` 段（新构建链按段找入口）、API 指针必须是**全局** `__ce_api`（nm 提取要求 [DR] 符号，`static` 会丢）、`if (!api) { api->write(...) }` 是 NULL 解引用（正确写法是打印常量后 return -1）
- [CatOS/v2.14 回归][易错点] shell `format` 的确认输入走 `kb_readline`——**发 y 之后必须发 Enter**，否则确认读不完、后续所有键入被吞（表现为"format 后内核卡死"，实际是测试驱动没发回车）
- [CatOS/v2.14 回归][易错点] format 成功后内核要**重装内置应用到磁盘**，耗时数秒；期间键入全部丢失——必须轮询屏幕出现 "Installed missing built-in" 再发下一条命令，固定 sleep 2.5s 不够
- [CatOS/v2.14 回归][易错点] FAT `ls` 显示的是 8.3 目录项里**原创建时的大小写**（写 `C1.TAD` 删后显示 `c1.tad`，大小写转换取决于创建路径），文件名断言必须做大小写不敏感匹配
- [CatOS/v2.14 回归][易错点] HMP `screendump` 异步落盘 + 读屏折叠空格，关键断言前先做一次"沉淀读"（读屏只为触发等待）再取值断言；否则偶发读到半更新屏造成 flaky

## 2026-11-14 跨夜任务（v2.22 轮）易错点
- [CatOS][易错点] Windows 打包的 CatOs.7z 快照文本文件是 CRLF，Linux dash 下 sh 脚本报 "set: Illegal option -"：解包后先 dos2unix 归一 build 关键文件（v2.19 先例：归一前后 kernel.bin 字节一致）。
- [CatOS][易错点] /home/user 挂载为 hpvs_fs（不支持 QEMU 需要的 OFD 文件锁），QEMU 直接打开镜像报 "Failed to get write lock"：qemu_driver.boot 已统一把 iso/disk 暂存到 /tmp 再启动。
- [CatOS][易错点] QEMU 6.2 HMP `xp` 输出 16 位地址（00000000000b8000:），旧测试脚本按 8 位地址正则匹配全空导致 wait_for_prompt 全挂：正则已放宽为 ^[0-9a-fA-F]{8,16}:。
- [CatOS][易错点] 改内核后必须 sh build.sh iso 重打包；只 build kernel.bin 时 QEMU 仍引导旧 ISO，会得出"改动没生效"的假结论。
- [CatOS][易错点] /etc/passwd 旧格式第 7 字段是 uint32 passhash，"0" 表示无口令；v2.22 迁移为字符串 pw 字段时必须在 user_db_init 里把 legacy "0" 归一为空串，否则旧盘上 root 被当成"已设未知口令"锁在门外。
- [CatOS][易错点] env_expand 首版在扫描 key 前没跳过 '$' 本身，"$A" 因 '$' 非合法 key 字符而 k=0 → 死循环把 256 字节缓冲灌满 '$'（QEMU 上表现为 "run $A" 变 200 个 $ 的路径）。教训：解析变量引用时先显式 i+1 越过 '$' 再扫 key，且这类纯函数先用宿主 gcc 单测复现再上实机。
- [CatOS][易错点] 宿主 ce_sim（Python CE 模拟器）只认 MinGW gcc 的指令编码，Linux gcc 产物报 unsupported opcode 0x6a（push imm8）等：宿主快速回归在 Linux 上需先扩 ce_sim 的 opcode 表，FAIL 不代表内核问题。
CatOS[易错点] QEMU monitor screendump 偶发不产文件或 socket BrokenPipe（guest 三重故障 -no-reboot 直接退出）：测试脚本必须对 screendump 做 3 次重试并先删旧文件；断管时先怀疑 guest 崩溃而非脚本。
CatOS[易错点] 像素断言不能读 0xB8000（仅文本模式有效）；vbe24/gfx 模式断言一律走 screendump PPM。定位"输入行是否在屏幕中部"可用提示符前景色（LIGHT_GREEN=0x55FF55）的像素行带 + 从底部向上取连续绿带，避免屏上方残留旧 prompt 干扰 min_y。
CatOS[易错点] useq() 相等返回 1（*a==*b），从 strcmp 迁移比较条件时 `==0` 会反转语义（实机表现为 preset 'viewer' 匹配到 'admin' caps=0xFFFFFFFF）；改造比较逻辑时必须按返回值语义重写条件。
CatOS[易错点] `format` 是交互式确认命令（Proceed? y/n），回归测试用它做"门是否打开"探针时，后续命令会被 y/n 提示吞掉；探针后必须显式应答 n，或改用无副作用命令。
CatOS[易错点] Bash 里 `pkill -f qemu-system-i386` 会自杀（-f 匹配到自身命令行文本），用 `pkill -x qemu-system-i386` 按进程名精确匹配。
CatOS[易错点] UHCI 的 QH element pointer 是硬件 scratch 寄存器：控制器每完成一个 TD 就把 TD[0]（next 指针）写回 QH[1]；轮询式驱动每次重排 TD 必须同时重写 QH[1]，否则队列被 TERM 后永远沉默。
CatOS[易错点] UHCI FRBASEADD 是 32 位 I/O 寄存器，用 outw 只写低 16 位（帧表基址变成 0，控制器读中断向量表当帧表、FRNUM 照常走但永无传输）；4 字节寄存器一律 outl。
CatOS[易错点] CatOS 的 IRQ0 真入口是 cpu.s _irq_0 → task.c sched_timer_tick()；intr.c isr_irq 的 case 0 是永远不可达的死代码，往那里挂每 tick 钩子会静默失效（本次 usb_poll 中招 2 小时）。
CatOS[易错点] QEMU -usbdevice keyboard 附加后 sendkey 的键盘事件只进 USB HID 设备，PS/2 i8042 收不到任何键——测试 USB 键盘时类型注入必须走 USB 路径。
CatOS[易错点] QEMU PIIX3 的 UHCI 在 PCI dev1.fn2（8086:7020），PCI 扫描必须遍历 function，只扫 fn0 会漏掉。
CatOS[易错点] build.sh 的链接失败信息是 "undefined reference"（不含 "error" 字样），用 grep error 过滤构建输出会把链接失败漏判成成功；应过滤 'error|undefined' 并检查产物 mtime。
CatOS[易错点] QEMU 6.2 的 monitor device_add 设备名是 usb-kbd，-usbdevice keyboard 的别名 usb-keyboard 会报 "not a valid device model name"。
CatOS[易错点] QEMU 有 USB 键盘设备时 sendkey 事件只路由给 USB 设备（PS/2 收不到）；无 USB 键盘时 sendkey 走 PS/2——测试键盘路径前先确认当前 QEMU 设备构成。
CatOS[易错点] tick 上下文（IRQ0 处理路径）里不能跑带 usb_delay_ticks 忙等的代码：deadline 依赖 timer_ticks 前进而 tick 本身不返回，死循环；热插拔要用"tick 置标志 + 任务上下文消费"两段式。
CatOS[易错点] task_block(T_WAIT_KB) 无唤醒源时会永远睡死（USB 收割前 feed_report 才唤醒）——需要在等待循环里周期性调用 usb_service() 的场景应改 task_sleep_ticks 轮询。
CatOS[易错点] fsrec 回归必须带 -drive 硬盘（disk= 参数），无盘时 format/挂载路径行为完全不同——复现 fs 相关问题先确认盘是否存在（#116 教训）。
CatOS[易错点] ata.c 各等待循环上限 10M 次迭代（每次 inb+yield，秒级）：底层超时返回错误后，上层必须检查返回值，否则"有界等待"叠加成用户眼中的死循环。
CatOS[易错点] FAT32 驱动里 max_clus 是 FAT 表条目容量（fat_sz*512/4），不是数据区簇数；数据簇号上界必须用 vol_clusters+2，否则小卷上越界分配/统计翻倍（#118）。
CatOS[易错点] 新增跨模块调用（如 keyboard.c 调 usb_service）必须同步 #include 头文件，否则隐式声明默认返回 int 编译不报错但留下 ABI 隐患。
CatOS[易错点] qemu_driver.type_text 的特殊字符映射不全时（如反斜杠、@、#）字符会静默丢失——测试输入含符号的字符串前先确认映射表覆盖。
CatOS[易错点] Ubuntu 环境可能随时重置：qemu-system-i386 等已装工具会消失，表现为所有回归 FATAL "shell prompt never appeared"——排查顺序：which qemu-system-i386 先确认工具存在，再怀疑代码；重装用 sudo apt-get update && sudo apt-get install -y qemu-system-x86。
CatOS[易错点] git checkout <old-commit> -- kernel_v25 会静默回滚源码——排查环境问题时回滚验证后必须立刻恢复 HEAD 版本。
CatOS[易错点] 环境重置后 /usr/bin/qemu-system-i386 可能消失：真实可用入口是包装脚本 /home/user/bin/qemu-system-i386（内部 export LD_LIBRARY_PATH=/home/user/qemu-root/usr/lib/x86_64-linux-gnu:/home/user/qemu-root/lib/x86_64-linux-gnu 与 QEMU_MODULE_DIR，再 -L /home/user/qemu-bios 启动 /home/user/qemu-root/usr/bin/qemu-system-i386）；直接调裸二进制缺 libpmem/libfdt/librdmacm 等库起不来。回归/探针务必 --qemu 显式传包装脚本。
CatOS[易错点] ring0 shell 直调 fs_touch/fs_mkdir/fs_copy_file 时 ACL/fs_perm_check 不生效（守卫只在 syscall 层和 shell 显式调用点）；每新增一个"创建/删除目录条目"的 shell 命令，必须在命令层补 perm_write_on_parent（父目录写权限），#112 补了 mkdir/cp -r，#121 漏网的 touch 本轮补上。
CatOS[易错点] 覆盖已有字符串表项前必须先把旧缓冲清零再拼接：strcat_b 是追加语义不是替换；alias 表项重复赋值未清空旧值会得到旧值+新值的拼接串（#120）。
CatOS[易错点] 整屏 read_screen 会残留上一行 "permission denied"：判定新命令被拒/允许时，先 clear 再用 ls 结果（文件是否列出）复核，不要只在整屏文本里 grep denied，否则会把允许误判成拒绝（#121 探针虚惊）。
CatOS[易错点] v2.37 改终端主题只动 render.c clut_init() 的 vga16 表即可三端联动（text 后端据此编 DAC、vbe/vbe24 真彩后端直接取 CLUT RGB），不要逐后端找色值；但 gfx24 demo 是直接写 LFB 的固定诊断图，其方块/渐变/色条/底色被 tests/gfx24_regress.py 逐字节 eq_px 断言，改 demo 任何颜色必须同步改该套件期望值，否则 gfx24 回归挂。
CatOS[易错点] v24_set_scale 只改网格 cols/rows/字号不清 LFB，切换 size 档位后旧 demo 像素会残留在新网格外；必须在 set_scale 布局完成后整帧 gfx24_clear(主题底色)。
CatOS[易错点] fsrec_regress 偶发 exit 143（SIGTERM）多为上一个 qemu 进程没退干净、占用磁盘镜像，并非内核回归；先 pkill -x qemu-system-i386 再重跑即过，勿误判成新缺陷。
CatOS[易错点] 端口段：本代理独占 4570-4585，4444-4539 与 4586-4599 是并行审美代理保留段；gfx24_regress 硬编码 4462 落在保留段，本轮冒烟不要启动它，避免撞 monitor。
CatOS[易错点] 云端 Ubuntu 主机 cgroup memory.max≈4GiB、总内存 3.9GiB，QEMU `-m 4096` 启动即 "Cannot allocate memory"；实测可行上限约 3840MiB，且客户机 multiboot mem_upper 仍被 PCI hole 截到 ~3071MiB。大内存验证按主机余量降档（256/1024/3840），不要照搬 -m 4096，也不要把 mem_upper 小于 -m 标称值当成内存泄漏。
CatOS[易错点] 32 位内核做 KB→字节换算：mem_upper_kb<<10 在近 4GiB 会 uint32 回绕；必须用 uint64 中间量 `(uint64_t)kb*1024ull` 算完再截到 32 位物理地址，4GiB 本身不可表示，封顶到 0xFFFFF000。
CatOS[易错点] `pkill -f qemu-system-i386` 或 `pkill -f 端口号` 会匹配 `bash -c` 包装进程自身的命令行，把自己 shell 杀掉（exit 143）；清理 guest 只按 PID kill_qemu(proc)，不要用 -f 全命令行匹配。
CatOS[易错点] env_regress.py / size_regress.py 第一个位置参数是 catos.iso 路径，`--qemu` 是其后选项；把 --qemu 放首位会被当成 iso 路径，报 FileNotFoundError。
CatOS[易错点] size_regress.py 的绿带检测常量 GREEN=(0x55,0xFF,0x55) 是旧主题值；现代主题强调绿已是 #7EE787=(126,231,135)，基线（未改源码）跑同样 normal/compact/large-band FAIL。遇到该脚本 band 失败先 A/B 对照基线，勿误判成新回归；/etc/size 持久化检查在无磁盘镜像的 size_regress 流程里也会失败，属脚本未挂盘的既有现象。
CatOS[易错点] PE/COFF 段头（section header）开头有 8 字节 Name 字段，内核镜像结构体 pe_section_t 不能省：漏写 Name 后 VirtualSize/VirtualAddress/SizeOfRawData/PointerToRawData 整体错位 8 字节，字段读出全错、边界校验直接返回 -5，且编译期不报错；解析二进制格式时结构体字段顺序/偏移必须与磁盘布局逐字段对齐，最好用 objdump -h 与 Python 解包双重复核。
CatOS[易错点] qemu_driver._stage_image() 把 iso/磁盘拷到 /tmp/catos_qemu_stage 并在进程退出后删除，跨两遍 guest 的格式化/注入写入不会落回原始磁盘；自己写两遍驱动必须把磁盘暂存到本地 /tmp 目录，并在阶段间显式拷回原始磁盘再注入。工作区文件系统（hpvs_fs）不支持 QEMU image flock，直接在工作区路径起 guest 会报 "Failed to get write lock"，磁盘镜像必须放本地 /tmp。
CatOS[易错点] shell 交互询问可能是多步（PE->CE 先问 y/n，再问保存文件名，回车用默认）；自动化驱动必须对每一步提示各发一次按键，漏掉第二问会卡在文件名 readline，后续命令全部丢失。format 命令同理需要 y 后再回车。
CatOS[易错点] 并行分片共享 /tmp 暂存目录时，_stage_image 按同一 basename 拷贝镜像，QEMU 的 OFD write lock 会拒绝第二台 guest（"Failed to get write lock"，monitor 起不来，脚本误报 "could not reach the QEMU monitor"）；暂存目录必须按 PID（或分片 id）建独立子目录，磁盘副本也要用不同文件名。
CatOS[易错点] 用 C 宏把旧全局几何变量映射到卷结构体字段时，结构体成员名不能与宏同名——否则成员声明 `uint32_t part_start;` 会被预处理展开成 `uint32_t (V()->part_start);` 这类非法表达式；结构体字段改用 d_ 前缀（d_start/d_fatsz...），宏再映射过去。
CatOS[易错点] shell 自定义负数返回码不能撞 fs.h 既有 FS_ERR_* 段（NOENT=-1/NOTDIR=-2/INVAL=-3/FULL=-4/EXIST=-5）；否则 switch 出现 duplicate case value。mount/umount 的细分错误码从 -10 起避让。
CatOS[易错点] qemu_regress 启动时会清空 SHOTS/*.png，跨分片或跨轮次连续跑回归会把上一轮的证据截图一并删掉；验收截图必须在所有回归跑完之后再生成最后一轮，不要提前留存。
CatOS[易错点] 回归脚本硬编码 monitor 端口，并行分片各占一段；端口被占表现为连接 refused / "could not reach monitor"，不是内核故障。给 disk_regress、fsrec_regress 补 --port 覆盖，用本分片端口段（4720-4729）。
CatOS[易错点] shell.c 新增命令函数若调用了文件中靠后定义的静态 helper（如 atoi_），编译器先按隐式非静态声明处理，后面 static 定义会报 "static declaration follows non-static declaration"；要么补前置声明，要么在新函数内手写数字解析，不要直接复用后置静态函数。
CatOS[易错点] 给 shell 命令参数做临时分词（插 NUL 截断）时，形参必须是 char*（可变）；写成 const char* 后 *q=0 会报 "assignment of read-only location"。
CatOS[易错点] qemu_regress.py 启动时会 glob 删除 tests/qemu_shots/*.png，探针后生成的截图会被回归步骤清掉；正确顺序是先跑回归、最后再截探针图，或把探针截图放到独立目录。
CatOS[易错点] fortune 类随机源若只取 RTC 秒/分，同一秒内连续调用会落到同一格言；熵要混入 timer_ticks（10ms 刻度）与单调递增序列计数器（乘 2654435761 散列）。
CatOS[易错点] 80 列文本终端里气泡/格言文案超过约 72 字节会折行，折行段丢失左右边框；内置长文案按字节长度裁剪，中文 UTF-8 每字 3 字节要计入宽度。
CatOS[易错点] 前台 Bash 跑长 QEMU 探针偶发 exit 143（SIGTERM）且无输出；改 nohup 后台跑 + 日志文件即可复现，不是内核或探针逻辑崩溃。
CatOS[易错点] .catpkg 定长头 MAGIC 槽位宽度必须与实际字节数一致：mkpkg.py 声明 magic[8] 却只写了 7 字节（"CPKG01\0"），打包断言 len(header)==HEADER_SIZE 直接失败；定长头字段要在打包/解包两侧用同一常量核对，新增字段先改头布局再改两侧。
CatOS[易错点] 包构建顺序：gen_builtin.py 嵌入 .catpkg 之前，build.sh 必须先跑 mkpkg.py 生成容器；顺序反了会嵌入旧负载或缺文件，gen_builtin 直接 ERROR 退出。
CatOS[易错点] FAT32 无 LFN，包名/命令名/容器扩展名必须 8.3 友好（stem≤8、ext≤3）；P4 容器扩展名取 .catpkg（CAT），命令名 bc/stats/rps 均在 8 字符内。
CatOS[易错点] shell 内建工具整文件读缓冲要按最大目标文件预留：API.TXT 约 34.9 KiB，16 KiB 缓冲会误报 "file too large"；bss 静态缓冲不占镜像体积，可放大到 48 KiB。
CatOS[易错点] 并行分片共用 qemu_driver._stage_image 的 /tmp/catos_qemu_stage 目录，文件名固定 catos.iso/qemu_disk.img，并发 agent 互相覆盖；本分片曾因此启动别人陈旧内核，shell 新增命令全部报 "unknown command"。端到端驱动必须用私有舞台目录（/tmp/catos_p4_stage），iso 与磁盘两份都要私有复制。
CatOS[易错点] QEMU OFD 写锁：舞台目录若放在工作区 hpvs_fs（/home/user/...）上，文件系统不支持 flock，镜像一打开即 "Failed to get write lock"，qemu rc=1 退出；即使是私有目录也不能放工作区，舞台必须落在 /tmp（overlay，支持 flock）。
CatOS[易错点] 诊断"命令表加了命令却 unknown command"：先 strings 核对本地 kernel.bin 与 catos.iso 是否真含新命令串；镜像含串而 guest 不认，基本是舞台目录被并发覆盖（陈旧内核），不是内核代码缺陷。
CatOS[易错点] 整目录 `ls` 条目数超过 25 行文本屏后，早期安装的条目会滚出可见帧缓冲；回归若靠整屏抓名字做断言会假阴性（heap_regress ls-bin 踩过）。查单文件存在性走 `ls -l /bin/<file>` 单条目分支（每条一行不滚动），不要依赖整屏可见列表。
CatOS[易错点] 屏幕回显断言不能用 `text.rstrip().endswith(值)`：命令执行后尾随重绘的 shell prompt 会占末行，把值顶掉（size_regress size-persisted 踩过）。按命令回显位置用正则取值，例如 `/etc/size\s+0(?!\d)`。
CatOS[易错点] 回归驱动的 Python stdout 是块缓冲落盘，分步 PASS 行滞后于 guest 实际状态；日志短时不刷新不等于卡死，判读以进程退出码和汇总行（steps=/PASS=）为准。
CatOS[易错点] 探针清屏前的旧回显会留在 25 行网格里：umount 后 ls /docs、umount 后 df 这类"目录已空/行已消失"断言，若不先 `clear`，substring 会匹配到上一屏残留文本造成假阴性；清屏后再抓当前帧。
CatOS[易错点] mount 要求挂载点目录已预建：目录不存在时先返回 "target directory not found"，走不到去重/非空/占用判定；测重复挂载、根卷重绑前先 mkdir 各测试点。
CatOS[易错点] 控制台回滚查看器只画最近 rows-1 条存档行：help 顶部彩蛋行滚出后无法在真机回看，help 是否登记要靠源码 help_row 调用点 + kernel.bin rodata 字符串交叉取证，不能只看可见帧。
CatOS[易错点] `strings` 默认最小长度 4，2~3 字符命令名（sl/wc/df）抓不到；核对短串用 `strings -n 2`。
CatOS[易错点] 文本模式调色板：改了共享 CLUT 不等于文本后端生效——`be_text.c` 的 DAC 仍要在 `text_dac_reset()` 里从 `render_clut(i)` 重新写一遍 6-bit 寄存器；否则 text↔gfx 往返后文本模式会吃到 gfx 遗留的 256 色 DAC。
CatOS[易错点] `render_rgb_to_vga` 阈值量化会把 `#60A5FA` 蓝判成青色槽（b/g 都≥128）；主题色要先在 CLUT 0..15 做最近邻匹配，命中就直接用槽号，别再走 3-bit BGR 阈值。
CatOS[易错点] shell 内建树遍历/多行换行不要在栈上放大缓冲：`names[24][FS_NAME_MAX]` 再加递归前缀串和三行换行缓冲，在当前 shell 栈容量下会刷出同串 `?` 乱码并污染后续帧；条目收集应走静态 bss 或堆上缓冲，递归连接器同理。
CatOS[易错点] 排序后回归断言不能再依赖 FAT 序的尾部条目：`disk_regress ls-bin` 原先抓 `node.ce`/`syn.go`（FAT 序尾部），字母序排序后尾部变为 zhdemo；断言要换成字母序末位或计数行，否则假阴性。
CatOS[易错点] 框线长度要用显示宽度而不是字节数：UTF-8 CJK 一字三字节两列宽，按 slen 算边框会偏短、右侧竖条错位；写一个 disp_width() 按 lead 字节判 1/2 列宽。
CatOS[易错点] 启动计时探针 read_screen 固定 2.0s 等待，会把 S9 之后的 harness 轮询粒度误判为内核耗时（约 2.15s 墙钟）；内核就绪必须以 S9 uptime 为准，墙钟三段拆分时要把 post-last-marker 单独标注为探测脚本 artifact，不能计入内核启动时间。
CatOS[易错点] 全量回归一键脚本在 600s 前台预算内会被 SIGTERM（exit 143），size 套件环境侧 PPM 解析/monitor 往返慢（每步约 2 分钟）；长套件必须后台 nohup + 轮询日志，且按日志时间戳确认是本轮新鲜产物——旧基线日志（Nov16）不能复用，被中断的套件只跑了前几个检查点，重跑要数全 PASS 条数。
CatOS[易错点] `screen_text()` 只转储当前 25 行可视区：回放/提示后紧跟长列表（ls 18 条、/bin 三十余条）会把 shell 刚打印的 `-> <cmd>` 回显行滚出屏幕，断言回显标记会假阴性。选单行输出的建议目标（date/whoami）做回显断言；长列表用例改断言列表条目内容（如注入的 pesample.exe），不要追滚动中的提示行。
CatOS[易错点] `pkill -f qemu-system-i386` 会匹配到执行该命令的自身 `bash -c` 命令行（串里含同样的二进制名），把当前 shell 一起杀掉，后台任务瞬间 exit 1、子进程群被连带回收；清残留要先 `pgrep -x qemu-system-i386` 按 PID 精确杀，或命令行里规避该子串。
CatOS[易错点] pending 类交互状态（did-you-mean 待确认）的识别只能挂主提示符循环：命令内部的 y/n 问询（PE->CE offer、format 闸门、gfx consent、useradd wizard）走各自 `kb_readline`/`kb_getkey`，不经主循环，天然隔离；切勿把「输入是 y 就回放」下沉到 readline 全局层，否则会污染所有问询上下文。
CatOS[易错点] extapp/build 残留半成品中间件会让全量重建在某应用上挂掉：上次被中断的 .exe 留下残缺 PE，下次 ld 覆盖前 nm/objdump 报 "file format not recognized"，继而 "ce_main not at image offset 0"；单独重编该 app 又能过，假象是偶发。整盘重建前先清 `extapp/build/*.exe *.o *.bin *.nobss.exe`。
CatOS[易错点] LFN 条目读回保留原始大小写，只有无损 8.3 短条目路径才统一小写展示；回归断言混合大小写文件名时要分两条路径写期望（8.3→小写，LFN→原样），不能一律按小写 substring 匹配造成假阴性。
CatOS[易错点] 公共层把 __ce_api 槽收编成单个 .c 定义时，若用强符号链接进所有 app，未改造 app 本地的槽定义会撞 "multiple definition"；过渡期公共定义必须标 weak，旧 app 强定义自动覆盖，改造一个迁一个，最后再去掉 weak。
CatOS[易错点] `fs_rmdir` 非空判定回调 `rmdir_cb` 旧条件 `!scmp(name,".") && !scmp(name,"..")` 要求名字同时等于 "." 和 ".."，恒假，计数永远 0，非空目录被当成空目录放行；正确写法是 `scmp(name,".")!=0 && scmp(name,"..")!=0`（跳过两个点条目后计数真实条目）。
CatOS[易错点] 严格化目录非空检查后，既有 `rm -r` 递归清空器暴露出 fat 层嵌套 delete-name 潜在重入问题（见问题清单 #155）；本批把 `fs_rmdir` 拆成 strict（rmdir 命令）/force（rm -r 后序清空器）两条路径，force 保持 v2.24 基线行为，不在本批改 fat 内部。
CatOS[易错点] /etc/passwd 长口令记录在 VGA 按 80 列折行，回归抓屏文本里十六进制串会被换行/空格打断；正则匹配前先 `re.sub(r"\s+","",txt)` 归一化，否则 128 位 digest 的 32 hex 断言假阴性。
CatOS[易错点] 任务退出路径先唤醒 parent 再 maybe_autoreap，父进程被置 READY 后 autoreap 判定「无人等待」把僵尸直接回收成 T_UNUSED；等待方若只认 ZOMBIE（如 task_wait_child_or_stop）就永远等一个已回收槽位死循环。退出路径必须「先 reap 判定（parent 仍在 WAIT_CHILD 才保留僵尸）、后唤醒 parent」，且 wait 类循环要防御性接受 T_UNUSED 作为子任务已退出。
CatOS[易错点] QEMU 开机后立刻 sendkey/type_text，PS/2 控制器自检/初始化残留会产生幽灵按键（屏幕出现 18118128138 一类数字噪声）污染第一条命令；开机后先丢弃性 type 一次或等 1-2s 再开始正式断言输入，否则 argv 里混入垃圾尾巴导致 bg 解析、参数断言随机假阴性。
CatOS[易错点] fs_perm_check 里文件 mode 是经典 octal triad（r=4/w=2/x=1），而 syscall need 是独立 PERM_READ=1/WRITE=2/EXEC=4 位掩码；直接 `(have & need)` 相与会把 4xx 读位误拒、把执行位 1 误当成 READ 放行。取出 triad 后必须先翻译成 PERM_* 再比对（见问题清单 #157）；附加组/组位分支挂在组位判定上，掩码翻译错了组可读访问会整体假阴性。
CatOS[易错点] 附加组成员在磁盘 /etc/group 上按用户名存，加载时才对 /etc/passwd 解析成 uid；权限检查路径只能拿 uid 查组库（user_in_group），不能要求任务凭据里带附加组数组。老记录只有主 gid：组判定先比主 gid，未命中再遍历附加组，缺省组库为空时行为与单 gid 基线一致。
CatOS[易错点] 后台/重定向 CE 应用（如 `hello > file`）是异步任务，chown/chmod 紧随重定向下发时应用可能还在写；抓屏断言要给足命令间隔，且 VGA 旧行残留会让上一条 permission denied 污染下一条断言，读取状态行前先 clear 或只取最后一条 jobs/结果行。
CatOS[易错点] 探针驱动后台任务时，任务寿命必须覆盖全部断言窗口：`daemon memlog 6 500` 3 秒自退，dm-3 的 log 检查在 ~4.5s 必拿「no such task」；`spinner 4 &` 2 秒跑完，fg 到达时已被回收报「fg: no such job」。短寿命自退型任务一律换成 ≥ 断言总耗时的参数（memlog 60x500 / spinner 20），或默认无限循环由探针显式 kill。
CatOS[易错点] 隔离实验 stash/checkout 会把未提交的配套改动一并还原：v2.52 期间为 jobctl 放宽的 spinner 上限 8→60→200（未提交），v2.54 隔离验证后 spinner 回到 60，`spinner 180` 被钳到默认 8 tick 约 1-2 秒退出，jobctl 的 jobs-lists-running 随机假失败。从工作树复跑针对性套件前，先核对探针依赖的未提交源码还在不在（git diff 具体文件），而不是只看 HEAD 提交了什么。
CatOS[易错点] TTF 复合字形变换标志位：0x0100 是 WE_HAVE_INSTRUCTIONS（指令块在所有组件之后），不是 TWO_BY_TWO；三个缩放标志正确值是 WE_HAVE_A_SCALE=0x0008、WE_HAVE_AN_X_AND_Y_SCALE=0x0040、WE_HAVE_A_TWO_BY_TWO=0x0080。标志对错位会把后续组件字段当成 2×2 矩阵读，轮廓点整体错位且不报错。
CatOS[易错点] TTF 复合组件无 CF_WORDS(0x0001) 标志时偏移参数是两个字节（rd8×2，游标推进 2），不是 rd16×2 推进 4；再按 CF_XY_VALUES(0x0002) 决定有符号/无符号，缺该标志属点匹配参数（本批解析层直接拒绝）。字节分支多读 2 字节会让后面所有组件的 gid/变换字段连环错读。
CatOS[易错点] 多分支合并前先把已跟踪的构建产物 stash/移出工作树：带 .ce/.catpkg 本地改动的工作树 `merge --ff-only` 会被"本地修改会被覆盖"挡住；产物噪声不进 docs-only commit，打包时统一排除 */obj/*、*.ppm、*.bin、*/night/* 等目录。
CatOS[易错点] TSC 超时计算的单位倍率：cpu_mhz 是 cycles/1e6 秒（MHz），N 秒超时应读 `mhz*1000000u*N`；写成 `mhz*1000*N` 会把 N 秒缩成 N/1000 秒（30 s → 30 ms），进蓝屏立即判超时退出，按键分支根本走不到。定位手段：BSS 调试字在 enter/drawn/key/timeout 各阶段写不同值，monitor `xp` 读回即可看出落在哪条分支；校准值还要加 `mhz>0 && mhz<10000` 闸门防 bogus 除数。
CatOS[易错点] 崩溃屏不要直写 0xB8000 帧缓冲再混前端写：前端 `render_flush()` 在写入 wide CJK 后若挂 `pending_wide` 会调 `redraw_all()`，`be->clear()` + 按 RAM grid 逐格重刷 VRAM；直写内容不在 grid 里，旧网格（prompt/空格）会把直写行整行盖掉，只有经过前端写的行幸存。紧急屏一律走纯前端路径：`vga_set_color` → `vga_clear()` → 全部 `vga_write_at`/`vga_write_at_utf8`，grid 与 VRAM 自洽。
CatOS[易错点] 单行 ASCII 写接口不要喂 UTF-8 CJK 字节：`vga_write_at` 按单字节单格铺，中文三字节被拆成三个半宽格，后续 ASCII 被错位移到行右半截。含中文的行必须走 `vga_write_at_utf8`；纯英文注记行就不要夹带汉字，两段调用分开（前缀 ASCII 定位 + 后缀 utf8）。
CatOS[易错点] 递归遍历目录树时静态簇缓冲不能跨递归调用复用：子目录 `fat_read_cluster(child, buf)` 会覆盖外层同一个 static buf，返回后外层循环 `b = buf + i*32` 读到的是子目录内容，表现为外层目录只扫到前几个条目就中断、后续坏项全部漏报（本轮 fsck 扫描器实测根目录只进了 DEV 就停）。递归扫描必须按深度分缓冲 `bufs[depth]`；非递归的普通遍历器用单缓冲没问题。
CatOS[易错点] 多 clone 并发跑回归时，部分套件的 monitor 端口是写死在脚本里的（size_regress PORT=4492），另一 clone 占用同端口后，本驱动会连到别人的 monitor，HMP 回复为空、`screendump` 落不了文件，报错看起来像「screendump produced no file」而不是端口冲突。先 `ps aux | grep qemu` 核对端口占用；临时把本 clone 套件 PORT 改到空闲口（4526 等）跑完，提交前还原，不要把端口改动带进 commit。
CatOS[易错点] dispi/LFB 图形模式下 0xB8000 文本平面不是可读镜像：be_text 独占的 VGA 文本窗口在 gfx/vbe/vbe24 后端下，CPU 写 0xB8000 的内容 monitor `xp /4000 0xb8000` 读回仍是空白（QEMU 文本平面在图形模式下与帧缓冲不在同一可观测窗口）。前端给图形后端加一层 0xB8000 文本镜像的方案验证不可行（写入落地但读不回），旧文本读屏测试不能靠内核镜像补救，只能：运行时盲发 `text`+Y consent 切回文本后端，或在磁盘上预置 /etc/videomode=text。
CatOS[易错点] 启动早期打印的回退警告会被后面的 boot_autostart banner 滚出 25 行缓冲：先把警告文案存进全局备注，banner 跑完后再补打一行，否则回退原因在屏幕上不可见，验收时读 0xB8000 抓不到 WARNING。
CatOS[易错点] 开机默认改 gfx24 后，面向文本屏的旧回归套件会在 wait_for_prompt/clean_run 处读空缓冲：驱动侧 force_text() 在 shell 就绪后盲发 `text`、回车、`y`、回车，并轮询提示符（最长 20s），首次 `text` 落在 shell 就绪前被吞掉时自动重发一次；不要把固定 sleep 当就绪判据。
CatOS[易错点] 崩溃屏二次异常护栏的「已在 panic」标志只在硬崩溃路径保持；软测试钩子（`bsod --no-reboot` 按键回 shell）退出蓝屏时必须复位 `g_in_panic`/深度计数/记录，否则本次启动内第二次主动蓝屏会被护栏误判为「蓝屏屏内嵌套致命异常」而直接 cli;hlt，后续隔离/诊断步骤全部落空。护栏标志的生命周期要区分「本次崩溃会话」与「整个启动周期」。
CatOS[易错点] 回归磁盘镜像若是全零（MBR 无 55aa 签名），format 阶段 FAT 探测不出卷，shell 看似就绪但内置应用/CE 装不上，后续 ring3 用例全部 "killed=False"。跑套件前先 `xxd -l 512` 或 python 读 MBR 签名核对镜像是否已格式化；坏镜像用同套件已格式化的有效盘 `cp -a` 做种子。
CatOS[易错点] 崩溃路径上的串口断言要在 boot() 传 extra_args `["-serial","file:/tmp/xxx.log"]`；driver 默认不带 -serial，串口面包屑写进了 QEMU 后端但不落盘，事后无法 grep 向量/EIP。断言文件需在 guest 退出后再读（file: 后端缓冲在进程结束时 flush）。
CatOS[易错点] PS/2 鼠标 8042 初始化末尾必须重新 0xAE 使能键盘：开头 0xAD 禁键盘后若不恢复，所有扫描码被 8042 门控，shell 看不到任何键入。IRQ12 与键盘共用 0x60 数据口，读 0x60 前必须先读 status bit5(0x20) 分流 aux/keyboard，否则鼠标包会被当成按键入队、按键被当成鼠标包解析。
CatOS[易错点] 选择反色高亮不出现的根因是脏矩形跟踪器：选择态在绘制时才交换 fg/bg，而 paint() 的跳过比较发生在交换之前，内容未变就被误判为已画而跳过重绘。选择框重绘前必须先把对应格子的 painted_valid 置 0 失效，强制重绘。
CatOS[易错点] 回溯视图内不能用「键入诊断命令」读 sb_view：readline 过滤块规定任意非回溯键都会退出视图并把 sb_view 复位 0，诊断首字符就把视图清掉。测试断言回溯偏移必须走 monitor `xp` 直读内核符号（nm 解析 PE VMA=物理地址），不能回 shell 打命令。
CatOS[易错点] HMP 鼠标诊断行会在屏幕上残留多行，正则取第一个匹配会读到旧基线行；解析必须 findall 取最后一个。read_screen 定位输出行时要排除带提示符 '#' 的命令行（命令行也含标记子串）。
CatOS[易错点] 栈上字符缓冲拼多行文案后必须显式 NUL 终止：`char cand[240]; int n=0; bar_put(...)` 若某分支只填前缀就传给 `con_write_at_utf8`，缓冲尾部残留上一帧栈内容（旧候选串），写出的行会在短前缀后面拖一段旧文本，表现为候选行右侧残影/旧候选编号。每个提前 return 的分支都要补 `cand[n]=0;`；排查时先转储内核镜像行（而非只看 VRAM），镜像有残留即缓冲未收尾，镜像干净才是增量绘制脏格/宽字对问题。
CatOS[易错点] 两行借用状态栏保存/恢复要覆盖两行：新增固定底部两行候选区时，保存槽、恢复循环、后端切换/清屏/改字号/弹屏等失效点都要同步清 `saved2_valid`，与既有单行 `saved_row` 并存；`off()` 先恢复两行再恢复单行，文本模式恢复后 `redraw_all()` 重建 CJK 字槽，否则旧字槽映射会串字。
CatOS[易错点] 分页器不能用「打印完一行就 park」的后置模型：输出正好一屏时末尾会多出一条 More，而块结束时这条 bar 又会停留在屏幕/被 tee 拷进重定向文件。必须用 pending-park 前瞻（写完一行若光标已落到最后一行，只 arm 标记；下一行到来才 park），并且动作键要区分整屏/单行——把 Space 也走游标几何会退化成「按一次只走一行」，表现为 p-5 一路按空格 20 次仍停在 More。
CatOS[易错点] 分页容量不能缓存 `con_rows()`：text 与 gfx24 行数不同，运行期还能 `size normal/compact/large` 改字号，缓存值会让「还剩几行」算错。用 `con_get_cursor()` 的 y 与当次 `con_rows()` 比较，几何驱动天然跟随模式切换。
CatOS[易错点] 分页器接管 `ls`/`help`/`cat`/`tree` 后，凡是「读最后一屏断言尾部」的旧套件都会假失败，症状还带级联：残留的 More 条会吞掉后续按键，状态机错位后连 prompt 都读不到。所有读屏套件统一加 `drain()`（循环见 `-- more` 就发 `spc`），再判定。
CatOS[易错点] 种子镜像 `kernel_v25/catos_disk.img` 会被 `build.sh` 重新生成，测试里对「磁盘上原有目录内容」的期望会随之消失（badname 套件原期望 6 entries/4 visible，重建后只剩注入的 4/2）。注入式测试必须自己在镜像里造齐断言所需的正常项，不要依赖种子盘的历史内容。
CatOS[易错点] 每跑一次 QEMU 套件都会在 `/tmp` 留一份 `catos_qemu_stage_<pid>/` 镜像拷贝（约 65 MB），几百次下来能堆到 3~5 GB 把根盘挤满，表现为后续套件莫名超时/ConnectionReset。`qemu_driver._stage_image()` 里必须 `atexit` 递归删整个 staging 目录，而不是只删文件。
CatOS[易错点] Windows 侧压缩大于 1GB 的目录不要用 `C:\Windows\System32\tar.exe -czf`：本机实测 1.23 GB 的 trash 目录产出 tar.gz 只写完 262 MB 就报 `Truncated input file`，解压时在第 200 项中断（中文/长路径混合下更明显）。改用 `Compress-Archive` 出 zip（1128 条目可正常读取，1.23 GB→313 MB），压缩率差一点但可靠。另外仓库内受控文件 `nul`、以及带 `&&`/`:` 的垃圾目录，`Remove-Item` 会静默失败，必须用 `\\?\` 前缀的扩展路径才删得掉。

CatOS[交付记录·v2.80 2026-11-25] main/`feat/gui-blocks` HEAD `70df122`，源码/ISO 基线 `502d203`（tree `20e60757…97c39`），其后纯文档。双 ISO 各 12,079,104 B：release `c6ebc9d3…aba9f`、test `1cf2f08e…addd8`；门禁 vprobe 10/10 157.1s、E3 2/2 80.1s、F11 9/9 161.8s、`--strict` RC=0（`gate-*-0930.log`）。ACPI 关机仅 cherry-pick `94f3ba1`（PM1_CNT 偏移/守卫/`poweroff` 别名）；`feat/smp` 未整体合并——merge-base 旧基 `76d0f646` 会回退 TLS 透传 `77f0ec0`/browser v0.1/ring3 US 位修因 `8fea31e`，AHCI 骨架 `6e99d5e` 未带。AHCI D4 实测 `PxTFD=0x130 / PxSIG=0x101 / DMA 全零`，HBA 未响应，🔶 deferred。

CatOS[易错点] 合成顺序：父容器 z 大于子块 z 时，子块被父 panel 底色覆盖（桌面只剩第一项）。修法是父子同 z，靠先序「父底先、子内容后」；排查先用串口打几何确认布局，再看 compose.c/paint.c。
CatOS[易错点] ser_dec 是各模块各自一份 static 副本，跨模块引用会 undefined reference；串口打点统一用 serial_log.h 的 ser_hex(tag, v)。
CatOS[易错点] BLK_ICON 在 layout.c 的 leaf_natural_w/h() 里原本返回 0，新建图标块必须补分支，否则尺寸为 0 不显示。
CatOS[易错点] QEMU 测试脚本靠 shutil.which 找可执行文件，必须 export PATH=/home/user/bin:$PATH，否则 qemu-system-i386 not found；杀进程用 pkill -9 -x qemu-system-i386，别用 pkill -f qemu（会误杀自己）。
CatOS[易错点] gfx24 默认后端下 read_screen 读的是 VGA 文本内存，开机后必须先 force_text(s, settle=10) 再 wait_for_prompt，否则命令全被丢弃。
CatOS[易错点] FAT 目录项 run 跨簇边界时，末端 EOC 不是 overrun：dir_put_run() 在 wi>=per 写满当前簇后，必须先判断当前项是否为 run 最后一项；最后一项落边界直接收尾，只有后面仍有条目才 fat_get() 下一簇，EOC/断链才判失败。否则目录簇一写满，mkfs 标准目录循环（及运行期 LFN 建目录）会在边界上误失败 break，根条目丢失、已分配的孤儿簇被后续文件复用成垃圾；症状是全新 format 后某级目录 ls 报 cannot read directory、同名 mkdir 报 already exists。排查先 host 侧解析镜像 FAT/根目录项，核对目录簇 ./.. 与首簇字段是否落盘，不要先用「跳过 LFN 走短名」降级。
CatOS[易错点] SVG/HTML 属性解析器失配分支必须保证游标单调前进：跳过未知 `attr=value` 时，若推进条件把 `=` 也排除在外，游标会停在 `=` 上原地打转——QEMU 静默挂起、串口停在进入该标签前、无 panic dump。修法：失配时先越过 `=`，再按引号/裸值吃到空格或 `>`。排查先在宿主侧 ASAN 桩测复现（挂起即死循环，越界才报 ASAN），别在 QEMU 上逐次重开机猜。
CatOS[易错点] 定点坐标变换量纲要全篇统一 Q8.8：viewBox→像素映射时 scale 与 ox/oy 必须同一定点档；少乘一个 FIX 会把几何压到子像素缝上，扫描线按行中心取样全部错过交点，图标整块透明、被误判成「解析失败」回落。症状是解析走完、掩码 ink=0；先用宿主桩测 dump 各图元 bbox 确认坐标落在哪一档，再调 scale/ox。
CatOS[易错点] 内核栈仅 8192B：解析器 scratch（边表/点表）这种数 KB 的结构禁止压栈，栈溢出不蓝屏、只表现为后续块不渲染且无串口。一律 kvmalloc 堆分配、失败路径成对 kvmfree。
CatOS[易错点] 自托管 CE / rel8 构建偶发抖动：偶发 `ce_main not at image offset 0` 或 `rel8.nobss.so.elf is empty`，与本轮 GUI 改动无关，重跑一次 build.sh 即过；判断是否真通过看 kernel.bin/catos.iso 时间戳与 `OK ->` 行，不要被单次 RC=1 当成代码回归。
CatOS[易错点] 本机 QEMU 用 `-vga vmware` 时 HMP `screendump` 可能取到陈旧前台缓冲：GUI 窗口已建块（串口 open/focus 打点齐全、块几何 bbox 正常）但截图整屏只剩桌面底色，易误判成「窗口未渲染/损伤收窄漏标」。判据：换 `-vga std` 重截即正常；排查渲染问题前先固定 VGA 后端，别在 vmware 陈旧帧上改 damage/标脏逻辑。
CatOS[易错点] 多实例 GUI 组件：实例可变数组（目录表/标签/行缓冲等数 KB）必须 kvmalloc 堆分配、kvmfree 成对释放，只把「指针池 + active 索引」留 .bss；静态大数组复用到第二实例会读到上一实例残留。关闭实例时清 key hook / 复位 active 指针，否则后续按键落到已销毁实例。
CatOS[易错点] pid 声明文本池 decl_copy_text 水位线只按「最后一个非零字节下标+1」定位下一串起点，未把前串尾随 NUL 计入占用；第二串落地会覆写前串 NUL，导致块文本/图标路径串粘连（串口打印 `路径A路径B...`、本存在的文件被拼成坏路径误判 noent 回落）。修法：扫描到最后非零后，下一串从 used+1（跳过前串 NUL）起；多串同池必须给每串 NUL 留一格。
CatOS[易错点] CE 声明探针 tid 必须落在 0..MAX_TASKS-1（MAX_TASKS=16）；越界 tid 使 ps_get 返回空、commit 回 E_EPERM(-1)，表象是「记录被拒 rc=-1」但与字段合法性无关。新探针选号先避开 cap2 已用的 6/7/8/11/12/13/14/15。
CatOS[易错点] 多开窗口摆放：对 ~396px 宽的窗口用 +24/+24 小步级联等于零错开，后窗几乎全盖住前窗，肉眼判「没多开」。要瓦片横排：水平步长取窗口体宽（第 2 个 x = 第 1 个 x + body_w + gap），纵向同行对齐不错开；先按标题+体+状态栏+padding 算根高，根高超 avail_h(桌面高-40) 会触发 helper 回卷左上角，第二窗叠回原位（POS x 不跳），此时先减行数/体高再谈偏移。越右缘夹紧父块、越下缘回卷左上。
CatOS[易错点] GUI 点击聚焦探针点回被前窗遮挡的后窗时，根块中心点落在前窗体内，注入 press 命中的是前窗 on_click；要点后窗尚未被盖住的可见边缘条（如左缘 x+12），否则串口第二条 FOCUS 仍是前组件、表象像「切不回去」。
CatOS[易错点] 改 .c 后若 build.sh 走条件编译，核对 build/*.o 与 catos.iso 时间戳是否真刷新；.o 滞后于 .c 时重跑一次 build.sh，别拿旧 ISO 的串口/截图当本轮结论。
CatOS[易错点] kvheap extent 大分配：栈上帧 PA 暂存数组旧版固定 `pa_tmp[8]`，成功路径对每个帧都写 `pa_tmp[i]`，need>8 帧（如 800×600×3=352 帧影子缓冲）即越界写穿 8KB 内核栈，表象为首启 GUI 崩溃复位、串口停在 `shadow init need_full=352`。修法：按 `need` 开 VLA `uint32_t pa_tmp[need]`（352×4≈1.4KB 栈内）。判据：小分配 ≤8 帧不触发，别被「小大块都挂」带偏。
CatOS[易错点] kvmalloc 复用空闲 extent 不清零（仅新分配帧逐字节清零）：从堆要一张帧缓冲（影子/离屏层）不能假设内容为零，必须在分配后显式种子拷贝（从 LFB 拷首屏或填底色），否则后续露出区烙上旧堆杂色。
CatOS[易错点] 帧计时打点窗口 t0–t1 内不要放一次性大开销：影子 1.44MB 堆零写/种子拷若落在测量帧内，首帧/拖帧 frame_us 会飙到 11–18ms 顶穿 4000µs 门禁。把大块分配挪到会话开始（gui_begin，帧计时之外），稳态帧只做损伤矩形重合成+回拷。
CatOS[易错点] `kernel_v25/build/` 不是纯产物目录：`apps.list`、`pkg.list`、`mkdisk.py`、`gen_builtin.py`、`patch_work_iso.py`、`catos_work.iso`、`symtab.inc` 都是**被 git 跟踪**的脚本/种子。做 clean 构建时 `rm -rf build` 会一起删掉它们，表象是 `cannot open build/apps.list` / `build/pkg.list`；恢复用 `git checkout -- kernel_v25/build`。正确做法：只删 `build/*.o build/*.pe build/*.bin` 等产物，或直接 `sh build.sh iso`。
CatOS[易错点] 清掉产物后的首轮 `sh build.sh iso` 可能报 `undefined reference to _ce_api`（`extapp/build/blkgen.o` 等）：`ce_app.o` 需要重新生成一轮，**再跑一次**同命令即 RC=0，别当成真 bug 去改链接脚本。
CatOS[易错点] 「机制对但缺打点」在功能审里会被判成未取证：终端贴底跟随当时只有 `top=max_top(61-23=38)` 的旁证，串口里没有字面 `follow=1`（唯一打印 `follow=` 的 dump 只在滚轮/翻页路径触发，探针不滚轮就永远打不出来）。判据：写探针前先问「这个结论能不能被主机直接触发打印」，每个语义状态都要留一个**探针可主动调用的 dump 出口**（如 `gui_term_follow(i)` 拼进摘要行），别指望只有真机交互才走到的路径。
CatOS[易错点] 被 SIGTERM/超时杀掉一轮构建或 QEMU 后，`extapp/build/ce_app.o` 可能留下 **0 字节**截断产物，下一轮 build_ce.sh 即便重编也可能沿用，链接报 `undefined reference to _ce_api/_ce_app`。判据：`ls -l extapp/build/*.o` 见到 0 字节 .o 即先 `rm -f extapp/build/*.o *.exe *.bin *.nobss.exe` 与 `extapp/bin/demo.ce`（暖树陷阱：demo.nobss.exe 为空时一并删）再重建；单纯重跑 build.sh 不一定自愈。
CatOS[易错点] GUI `gui <shot-xxx>` 探针会话进入 `gui_idle_loop` 后**不主动退回 shell**，同一次 boot 内连敲第二条 gui 命令会被 GUI 吞掉、截图仍是上一场景。多场景取证必须每场景独立起停 QEMU（参考 tests/gui_pixel_regress.py 每 group 一次 boot），别在一个 guest 里连续 type 多条 gui 命令。
CatOS[易错点] 几何 setter 只写声明属性并标脏、不落绝对几何后，注入路径上同步回读 `b->x/b->y` 的探针会读到陈旧值：`gui_inject_press/move/release` 之间没有帧泵，setter 写的 `pos_x/pos_y` 要等下一帧 `layout_run()` 才落成绝对 x/y。探针在回读前必须补一次 `layout_run()`（或 `gui_frame()`），否则夹紧/位移断言假性失败；这是探针泵帧，不是断言语义回改。
CatOS[易错点] `hit_allowed()` 的「层高于父级逃逸父框」规则不能连带跳过根屏天花板：WORK(200) 级浮层的父是 BLK_ROOT(LAYER_BG=0)，`b->layer > p->layer` 直接 continue 会把根的屏幕裁剪一并绕过，x<0 半出屏段被误判命中。判据：命中循环里对 `p->kind == BLK_ROOT` 单独按 `[0,GFX24_W)×[0,GFX24_H)` 裁剪，不参与层逃逸。
CatOS[易错点] 内核串口 `ser_dec` 按无符号回绕打印：负坐标 -120 出来是 `4294967176`。主机侧 Python 断言先按 int32 还原（`v - 2^32 if v >= 2^31`）再比 `<0`，直接拿无符号串跟 0 比会误判 `x>=0` FAIL。
CatOS[易错点] 探针里新 `b_rect/b_stack` 挂树的块**不会自己上屏**：帧内绘制按脏位筛选，未标脏的块被整块跳过，几何/z 回读全对但帧里只有桌面底色（RAISE_FLIP 路径一连续两次取样落 DARK_BG 的真因）。做法：出帧前 `mark_subtree_paint(gui_root_block())`。
CatOS[易错点] 同一 tick 内连续调两次 `gui_frame()` 会被双提交门控早退，`sort_paint()` 根本不执行——探针第二帧的绘制顺序表因此为空。做法：两次出帧之间插一次 `gui_force_next_frame()` 把门控拆掉，否则 DRAW_ORDER 行缺失被误判成排序失效。
CatOS[易错点] 探针造块用 `b_stack(0, …)` 直接挂根会走根流式布局，300×220 的面板被内容自动收缩成左上角约 40×40 小框、取点落桌面底色。做法：照 `chrome.c` `shot_e2_z_build` 先 `b_free(0,&fr)` 建全屏包装帧 F，面板用 `b_rect(F,…)` 挂入，设 `x/y/moved=1` 后 `layout_run()`；且 `b_rect` 会把 `spec.z`（默认 0）抄进块，必须再显式 `ui_z_front()` 才拿到层内 max+1。
- CatOS[易错点] 低 64MiB 由 paging.c 做 4MiB PSE 身份映射（e1000.c:27、es1371.c:82 亦注明），**NULL 解引用不触发缺页、进程不崩**；因此禁止用"没崩"证明空指针守卫有效，只能用串口计数断言（如 `active_cnt=1`）或显式 `!t` 分支日志。见问题清单 #230。

- CatOS[易错点] 沙箱里前台/后台工具调用约 6–10 分钟被 SIGKILL，而全量门禁要 11–14 分钟：**必须** `setsid nohup sh tools/gate_all.sh ... > log 2>&1 < /dev/null &` 让 run 脱离调用生命周期，否则跑到一半就被收尸、留下没有 SUMMARY 的半程目录（本轮 092234/102254/103006 三次都是这么死的）。
- CatOS[易错点] C 的 designated initializer（`[INST_KIND_X] = {...}`）**漏项不报编译错误**（其余元素补零），所以"新增 kind 忘了填表"编译期抓不到；必须配运行时自检（`KINDS:missing k=<n>`）+ 门禁断言项数，否则只是把三处 switch 换成一行静默 0。
- CatOS[易错点] 给交付包打 zip 时用 `os.walk(repo)` 会把整个 `artifacts/` 卷进去（本轮膨胀到 6.7GB）：正确做法是 `git ls-files` 清单 + 点名补充未入库证据（`artifacts/gui-p5`、`final-shots`、`gate/<ts>/SUMMARY.txt`），并逐项跳过 `.iso/.img/.pe/.exe/.o/.ppm` 与大文件。
- CatOS[易错点] 门禁份数写死 `EXPECT=13` 却只 `stamp()` 12 份日志，带构建跑必然 `missing-log(12/13)` 假红：份数必须由 `GATES` 列表长度推出（`EXPECT=$(echo "$GATES" | wc -w)`），`build.log` 不进这个计数、单独判 `[ -s ]`。同一条纪律：别让"数字对不对"和"构建有没有跑"共用一个总数。
- CatOS[易错点] **kata 云主机（本 VM）约每 10 分钟整机重启一次**（`uptime -s` 与 `/proc/uptime` 可证；172209/172454/173723 三个半程门禁目录都是被重启连坐清掉，`dmesg` 无 OOM 痕迹）。整轮 `gate_all.sh` 要 11 分钟，**在单次调用里永远跑不完**：`setsid`/`tmux` 都救不了，因为死的是整台机器。做法：`--subset` 分片（单片 ≤4 门、≤4 分钟），跨片复用**同一个 `--out` 目录**，最后 `--finalize` 做"14 个名字齐全 + 每份首行 sha == 镜像载荷 + 载荷 == `verify_iso_payload` 的 `ISO_BLOB_SHA256`"三方一致断言；`PARTIAL`/`ABORTED` 永不构成通过结论、分片不落 `SUMMARY.txt`。
- CatOS[易错点] **前台跑门禁 6~7 分钟被工具调用收尸**：`20261130-1758` 的 7 份日志时间线 17:53:41→18:00:28、`SUMMARY.txt` 里的 `ABORTED` 是脚本 `trap EXIT` 自写的（不是整机切断后残留）。指纹：寿命 6~7 分钟 + trap 自写 ABORTED = 收尸；寿命 ~10 分钟且目录缺文件 = 整机重启。两者根因不同，处置也不同：收尸改成 `setsid nohup ... &` + 独立短 `tail` 轮询（任何调用里不许 `wait`/长 `sleep`），重启只能靠分片。判定前先 `cat /proc/uptime`。
- [catos门禁][易错点] 分组跑者只认最后一段 = 假绿：pixel 门把 10 个断言组顺序写进同一个 pixel.log，各组各打一行 `RESULT=PASS|FAIL`；门禁若只看"进程退出码 + 日志文件在不在 + 首行 sha"，中间某组 FAIL、最后一组 PASS 时整体会判 GREEN（2026-12-09 12:00 `artifacts/gate/20261209-1200` 即此：`st-grow RESULT=FAIL`、`br-grow RESULT=PASS`、SUMMARY 写 `RESULT = GREEN`）。**判据**：判定必须扫**全部** `RESULT=` 行并点名失败组（`tools/gate_logcheck.py`，pixel 段按 `--- pixel group=` 逐段判、少于 6 段也判红），且 `--finalize` 必须做内容校验而不是只数 14 份文件；校验器自身要有反向自测（`tests/gate_logcheck_selftest.py`：中间 FAIL/末尾 PASS 必须判红），否则校验器坏了又是一层假绿。
- CatOS[易错点] **命令名撞名会静默劫持探针**：CUA CLI（v2.85）把首词 `drag`/`hit` 收进注入动词表后，`gui drag` / `gui hit`（P0 起的自检探针，无参跑内核用例、结果走串口 `GUI:` 行）被路由进注入循环——表现是串口只有 `PF:MC2` 帧行、没有任何 `GUI:` 结果行，`drag` 门假红，看着像内核挂死，其实是**命令没进探针**。做法：新增动词表时对照探针名清单做撞名检查；`cua_is_verb()` 对整行只有 `drag`/`hit` 一个词的情况返回 0（交给探针），带参数（`gui drag 10 20 30 40`）才走 CUA。判据：探针无结果行且无 panic/异常行时，先 grep 分发层，再怀疑内核。
- CatOS[易错点] **探针脚本报 `TypeError: expected str ... not NoneType` 不是内核问题**：`tests/qemu_driver.find_qemu()` 找不到 qemu 时返回 `None`，`subprocess.Popen` 直接 TypeError；非交互 shell 不读 `~/.bashrc`，`PATH` 里没有 `/home/user/bin`。做法：跑任何门禁/探针前显式 `PATH=/home/user/bin:$PATH`（`gate_all.sh` 内部已设，手工单跑必须自己设）。判据：`attempt=1 error=TypeError` + 每个子项都失败，先查 PATH，别去读串口。
- CatOS[易错点] **`#define` 行是逐行处理的，注释跨行会把后几行当代码**：`#define SYM_MAX 1152  /* ... 续行说明 ... */` 这种写法在 cc 自己的预处理器里只剥离到行尾，第二行 `* 说明 */` 变成普通 token，报的是几百行外的 `type expected [punct *]`，看着像语法树炸了。做法：`#define` 上一行单独写 `/* ... */` 块注释，`#define` 那一行只许单行尾注释。
- CatOS[易错点] **自举源的符号表是硬顶，新增局部变量也会溢出**：`SYM_MAX` 统计全局 + 每个块级局部，自举源实测已顶到 1,024，加一刀多一个 `uint32_t j` 就 `too many symbols`（错误行号还落在文件末尾，极易误判成解析崩）。做法：预算里给符号表留 128 槽余量（现 1,152）；改大小时同步九项集与 heap slack 注释。
- CatOS[易错点] **一致性用例自己也会坏**：生成器把 `"a\0b"` 写进注释时漏了转义，用例文件里落了一个**真实 NUL 字节**，编译器读到即截断（`no ce_main`）；另有用例把赋值写在文件作用域，`gcc -std=c89` 同样拒绝。做法：新增/修改用例先过一遍 `gcc -std=c89 -pedantic -fsyntax-only`，并断言 `cases/*.c` 里 `b"\x00"` 计数为 0。
- CatOS[易错点] **struct 成员不支持二维数组**：给 `pp_macro_t` 加 `char pn[4][24]` 直接报 `expected ; in struct [token: punct [ ]`，位置指向成员行；改成扁平 `char pn[96]` + `pn + k*24` 定址即过。判据：报错点在 struct 体内且符号是 `[`，先想"是不是多维成员"。全局/局部数组不受此限。
- CatOS[易错点] **`TOK_HEAP` 也会先顶满再报"source too complex"**：自举源 32,207 token 时 `TOK_HEAP=32,500` 只剩 293 个余量，给 cc.c 加约 700 行后报 `lexer: source too complex`（错误信息完全不像容量问题）。判据：`heap:` 行的 `tok` 字段 + 源里 `g_ntok >= g_tok_cap-1` 那条；估算法按"每 3 行源码 ≈ 1 token"抬头寸。处置：抬到 36,000（+84,000 B 走堆）。
- CatOS[易错点] **`#define F(a, b)` 的参数名会被空格吃掉**：老代码 `if (pp_ident(in[xs])) argc++;` 后紧跟"跳到逗号或右括号"的循环，`a, b` 的第二段以空格开头 → 整个 `b` 被跳掉，`argc=1`。只在报错路径用它时不显眼，一旦真做替换就变成"`undeclared name b`"。做法：参数扫描循环**开头先跳空白**再认标识符。
- CatOS[易错点] **`build.sh` 的相对路径以 `kernel_v25/` 为根，必须在 kernel_v25 目录内执行**：在仓库根跑 `sh kernel_v25/build.sh iso` 会先报 `build/apps.list: No such file`、再报 `extapp/build_ce.sh: No such file`（`set -e` 下 exit 2），看着像源码目录被删了，其实是 cwd 错。正确：`cd kernel_v25 && sh build.sh iso`（`tools/gate_all.sh` 也是先 `cd $K`）。判据：报错路径缺 `kernel_v25/` 前缀且都是相对路径 → 先查 cwd，别去 `find` 找丢文件。
- CatOS[易错点] **新建 git worktree 不继承主仓的未跟踪文件**：`kernel_v25/build/`、`kernel_v25/extapp/` 这类靠 `.gitignore` 忽略的工作目录在 worktree 里是空的（`git ls-files build` = 0），构建前要么从主仓拷 `build/apps.list` + `extapp/`，要么直接在主仓构建。2026-12-14 曾因这一点误判"extapp 被删了"。
- CatOS[易错点] **worktree 缺 `catos_disk.img` 会把 `ce` 门打成红**：`tests/crash_attack.py` 直接从 `kernel_v25/catos_disk.img` 拷工作盘，该镜像是构建产物、不在 git 里，新 worktree 里没有 → `FileNotFoundError: .../catos_disk.img`，日志前半段 `RESULT=PASS`、末尾 `RESULT=FAIL`，很容易误判成编译器回归。处置：从主仓 `cp` 一份过去即可（64 MiB）。同类还有 `build/`、`extapp/`。
- CatOS[易错点] **stack 组门连跑第 5 个必出 `rc=2`（`WINDOW_INK=ERROR`），单跑就 GREEN**：`gate_all.sh --subset "stack-stack stack-region stack-flip stack-ztwo stack-window"` 顺序跑下来，最后一个报 ERROR；把 `--subset "stack-window"` 单独跑立刻 GREEN。判定是跨门干扰（monitor 端口/租约/残留客人），不是产品缺陷。做法：栈组门一片最多跑 4 个，或出红后单跑复证再记结论。
- CatOS[易错点] **`alt-t` 在 1280×1024 下本环境开不出终端，别拿 `TERM:open` 当有效运行判据**：`pf_repro_gate.py` 原来用 `--require term`，结果 3/3 全 INVALID；回头查旧 ISO 崩溃现场，`term_open` 同样是 false —— 用 term 做判据会让门永远判不出东西。改成 `--require desktop`（`IB:desktop-up` + 帧数 ≥ 60）后缺陷可稳定判红/判绿。

- CatOS[易错点] **AP trampoline 开 CR0.PG 前必须把 CR4 设成 BSP 的值（PSE bit4 是关键）**：内核 identity map 用 4MiB PSE 页（`kdir[0]=0x83`），AP 经 INIT 复位后 CR4=0，若不拷 CR4 就开分页，4MiB 页被当成页表指针（0x80）走页表 → 开 PG 后第一条取指就 #PF（QEMU `-d in_asm` 报 `Address 0x8047 is out of bounds.`），`-no-reboot` 下整机 triple fault 直接退出。做法：trampoline 多一个 `_smp_tramp_cr4` 槽，BSP 用 `mov %%cr4` 取值后补丁，32 位段 `mov cr4` 先于 `mov cr3`。
- CatOS[易错点] **AP 起核的 INIT/SIPI 间隔不能用 `uptime_ms()` 等时钟**：`uptime_ms()` 靠 PIT IRQ 推进（`timer_ticks*10`），INIT 投递后忙等会卡死；改成 `volatile` 计数忙等（QEMU TCG 约 400k 次/ms，取 `ms*400000`）。
- CatOS[易错点] **`paging_kmap()` 不会拆 4MiB PSE 页**：对已存在的 PSE PDE（`kdir[0]=0x83`）它会 `t=(uint32_t*)(kdir[0]&~0xFFF)=0x80` 直接往低物理地址写 PTE（把 IVT 区写坏）且不生效，所以低 1MiB/已 identity-map 的 RAM 不需要也不能再用 `paging_kmap` 映射；只有装在 RAM 之外的 MMIO（LAPIC `0xFEE00000`、LFB）才用它。
- CatOS[易错点] **`ser_hex()` 输出 8 位十六进制、无 `0x` 前缀**（`00000001`），门禁脚本断言别写 `0x00000001`；`ser_write` 的 `[smp]` 行在一个串口缓冲块内合并输出（`[smp] ap_ipi_sent=... [smp] ap_online=...` 同行），匹配时用子串别锚整行。
- CatOS[易错点] **`qemu_driver.boot()` 默认带 `-net none`，但再追加 `-netdev user,id=n0 -device e1000,netdev=n0` 仍可正常起网卡**：内核 `net_init()` 优先 e1000（`[net] e1000 up, MAC=...`），未显式挂网卡时才打 `[net] FAIL: no PCnet`。guest 侧固定用静态 10.0.2.15/gw 10.0.2.2，访问宿主机回环走 `http://10.0.2.2:<hostport>/`，这是最稳的 net-proof 口径；外网 `curl http://example.com/` 也可通（宿主机有网时）。
- CatOS[易错点] **guest 的 `curl` 走 HTTP/1.0**（`GET /HELLO.TXT HTTP/1.0`），宿主机侧断言别写死 `HTTP/1.1`；`cmd_curl` 成功/失败现在有串口行 `[curl] OK status=N bytes=M` / `[curl] FAIL rc=N`。
- CatOS[易错点] **数组维度不能是表达式**（自举编译器）：`char tmp[PP_EXP + 1]` 在 cc 自己编自己时报 `expected ] [token: punct *]`，错误行号还会被预处理器涨落误导到几百行外的注释块上。做法：维度只写单个标识符或字面量 —— 定义 `#define PP_TMPBUF 385`（= PP_EXP+1）再 `char tmp[PP_TMPBUF]`；struct 内的 `char pn[PP_PARAM_MAX * PP_PARAM_LEN]` 同理改成 `char pn[PP_PN]`。
- CatOS[易错点] **加语言特性会依次撞穿四个预算闸，报错信息全都长得不像容量问题**：① 源 172,961 B / `SRC_MAX` 168 KiB → `source truncated at 172031 bytes`；② 33,732 token / `TOK_HEAP` 32,500 → `lexer: source too complex`；③ code 145,618 B / `OB_MAX` 139,264 → `code buffer overflow`（`save_image` 里才报，编译已"成功"）；④ 字符串池 103,551 B 逼近 `DATA_MAX` 128 KiB。四处都比真实需求少 3–6%。做法：改 cc.c 后先按 "CC2.CE 尺寸 ≈ code+data+24" 与 `heap:` 打点自检四项，抬闸时同步更新文件头九项 heap 预算表与 slack。
- CatOS[易错点] **`#define` 行内联多行注释在自举态必炸，gcc 不报**：把 `#define SRC_MAX (192*1024)  /* 第一行\n  * 第二行 */` 写成跨行块注释后，宿主 gcc 编译完全正常、宿主 300 例套件也全绿，只有"cc 编 cc.c 自己"那一步报 `line 234: type expected [token: punct *]`。这是同一坑的第二次踩（上一轮 `SYM_MAX`），判据固定为：报错 token 是 `*` 且行号落在 `#define` 附近 → 先查该行注释是不是跨了行。
- CatOS[易错点] **函数式宏要"替换 + 一次 rescan"，不能只做文本替换**：`#define F(x) G(x)` 这类必须把替换结果再走一遍 `pp_expand_line()`，否则嵌套宏不展开；rescan 一定要带 `pp_depth`（< 8）保护，`#define A A` 这种自引用会栈溢出成三重故障。另外 `##` 必须显式报错而不是静默丢，否则生成的代码语义悄悄变了。
- CatOS[易错点] **`verify_bootstrap.sh --host` 是自举链最快的回归环**：纯宿主 gcc + ce_native32，一条命令 20 s 内给出 CC2/CC3 的 size/md5/sha256 与字节级比对，完全不占 QEMU 租约；改 cc.c 后先过它，再谈起客人跑门禁。
- CatOS[易错点] **本机 `/tmp` 会被系统整目录清空，长跑脚本和日志绝不能放那儿**：2026-12-16 22:21 左右 `/tmp` 被一次性清掉，正在跑的 `gate_all.sh` 批次（脚本与日志都在 `/tmp`）当场被打断、`nohup` 的 `setsid` 进程消失，连 `/tmp/gate_*.log` 一起没了，只剩 `artifacts/gate/<dir>/*.log` 里已落盘的部分。做法：门禁/长跑脚本与日志一律写在 `artifacts/gate/<批次>/run_rest.sh` + `run.log`（仓内、可追溯），`/tmp` 只放一次性短命令的临时文件。
- CatOS[易错点] **本 VM 会周期性整机重启（约 20 分钟一次），长跑门禁必须做成断点续跑**：2026-12-16 观察到 22:21 与 22:41 两次重启（`uptime` 归零、`/tmp` 清空、所有 `setsid nohup` 进程消失、门禁日志只剩已落盘部分、`run.log` 连 `SHARD RC` 都没写出来）。做法：门禁批次改成"逐门 + 标记文件"（`artifacts/gate/<批次>/.ok-<gate>` 存在即跳过，`run_resume.sh` 每次重启后重跑即可续），不要把 10 门放进一个 shard 长跑；判据：日志末尾缺 `SHARD RC` 且 `uptime` 很小 = 被重启杀掉，不是门红。
- CatOS[易错点] **`block.alpha==0` 的语义是「未声明 ≡ 255」，做淡入起点必须钳到 1**：`paint.c:blk_alpha_of` 把 `alpha==0` 当未声明处理，ENTER_A 起始 `a0=0` 直接写进 `b->alpha` 会让淡入首帧画成全不透明。`anim_pose` 里统一钳 `[1,255]`；探针断言首帧 `a>=1` 且 `a>1` 才证明真在中间态。
- CatOS[易错点] **`layout_run()` 只重排带 `dirty_layout` 的块**：探针里 `b_set_props(id,&t2)` 改 `px_x` 之后不置 `b->dirty_layout = 1` 再 `layout_run()`，`b->x` 仍是旧值（REENTER 探针首版 x 恒 0 就是这个原因）。既有探针的写法是 `b_set_props(...); b->dirty_layout = 1; layout_run();`。
- CatOS[易错点] **`gui_frame()` 在 `timer_ticks == s_last_tick` 时直接 return**：探针里想用 `gui_frame()` 推进一帧动画（每次 `anim_tick(16)`）必须先 `task_sleep_ticks(2)` 让 PIT 节拍前进；否则帧数是 0、动画纹丝不动。停帧取证同理：算完第 n 帧后不再调 `gui_frame`（只 sleep），屏幕就停在那一帧供 HMP screendump。
- CatOS[易错点] **设置页内容有动画后，读块几何的探针要只动 alpha 不动 y**：`st-grow` 的 `st_probe_rects(0)` 读 `st_view` 最后一个子块的 `b->y`（容差 2px），卡片若声明 ENTER_Y(dy=10) 探针会读到位移中的帧值而判红；只淡入（mask=16）则几何不变。
- CatOS[易错点] **逐帧截屏取证用「探针步进到第 n 帧后死循环 sleep」**：`gui anim-settings <n>` 打开设置窗 → 循环 `task_sleep_ticks(2); gui_frame();` n 次 → `for(;;) task_sleep_ticks(6);` 不再画帧；宿主等串口 `GUI:anim-settings-hold` 后 HMP `screendump`，拿到的是确定的第 n 帧（不是墙钟碰运气）。
- CatOS[易错点] **`BLK_RECT` 无论是否声明底色都会 `body_fill`，自定义 `render` 的透明块必须用 `BLK_FREE`**：想在块上画圆/描边/字形又不想让引擎先把整块矩形涂成底色，用 `b_free()`（`BLK_FREE` 容器只在 `declared_bg` 为真时才填底）。v2.88 登录卡片头像圆、口令框、开机动画进度条都走 `b_free` + render。
- CatOS[易错点] **内置字库不含 U+00B7 `·`，渲染出来是 `?`**：font8 只有 ASCII，hz 表只有 ASCII + 常用汉字 + `，`(0xFF0C)/`…`(0x2026)/`—`(0x2014)/全角括号等（无 0x00B7）。v2.88 开屏/登录初版文案里的 `·` 全部在截图上变 `?`。做法：分隔符一律用 ASCII `-` / `/` / 空格；新增文案先截屏看字形，别只看编译通过。
- CatOS[易错点] **文本块自动宽（`req_w<=0`）改了 `b->text` 后不置 `dirty_layout=1`，宽/居中不会重算**：开机动画百分比文本 `0%`→`42%` 时 `req_w` 仍是 `0%` 的自然宽，`%` 被裁掉。改文案后必须 `b->dirty_layout = 1` 再 `layout_run()`（同一坑与 v2.87 `px_x` 改完不重排同源）。
- CatOS[易错点] **`anim_stagger` 按容器的直接子块序计时，背景与舞台不能混在同一容器**：`anim_stagger` 的延迟按 `i×stagger×16ms` 给每个直接子块写 `delay`，若静态背景色带和动画元素同挂一个容器，色带也占序号把节奏拉长。做法：背景 48 条色带单独一个容器（无 stagger），动画元素放另一个 `BLK_FREE` 舞台容器。另外动画槽只作用于叶子块，容器 y 动画不移动子块。
- CatOS[易错点] **`build.sh` 新增 GUI 源文件要改两处：`SRC` 源列表 + `KERNEL_OBJS` 目标列表**：只在源列表加 `src/gui/bootui.c` 不补 `build/bootui.o`，链接报 `undefined reference to gui_boot_login_flow` / `gui_bootanim_probe`；两处都加才过。
- CatOS[易错点] **旧门禁里用无参 `gui` 进桌面的脚本，产品改登录流后会卡在登录界面直到超时**：v2.88 起无参 `gui` 先播开机动画再进登录界面，需要发一次 Enter（root 空口令直通）。`tests/gui_stack_gate.py`（region 基线 / window 产品路径）与 `tools/gate_install_boot.sh`（stepA 首启向导 / stepB 盘启）已改为「等 `GUI:login ready` → `ret` → 等 `GUI:desktop ready`」。判据：门禁日志停在 `GUI:login ready` 或 `bootanim done` 之后再无新行 = 等 Enter。
- CatOS[易错点] **无参 `gui` 的 e2e 门禁别在桌面停太久做 screendump**：v2.88 验证时桌面 idle 数秒会撞基线概率性 `#PF`（`eip=cr2=0x2612x00c`，T-2026-12-13-11 / 问题清单 #236），与本次改动无关；`tests/boot_login_gate.py` 的 e2e 用串口锚点断言并在 `GUI:desktop ready` 后立即 Esc，截图移到独立 `tests/boot_login_shots.py`。
- CatOS[易错点] **VM 重置会清掉 `/home/user/.local/bin/qemu-system-i386` 符号链接**：`artifacts/t31/t31_qemu.py` 里 `QEMU` 路径是写死的，链接一丢 `gate_install_boot.sh` 第一步就 `FileNotFoundError: /home/user/.local/bin/qemu-system-i386`（install-boot.log 只有 SHA 行 + `FAIL rc=1`、三段 serial 全缺）。重建 `ln -sf /home/user/bin/qemu-system-i386 /home/user/.local/bin/qemu-system-i386` 即可（包装脚本自带 LD_LIBRARY_PATH/QEMU_MODULE_DIR/-L）；遇 install-boot 秒红先查这个链接。
- CatOS[易错点] **wizard-first 不铺 demo 桌面时帧缓冲没人清：v2.88 开机动画/登录界面会在安装向导背后留残影**：bootui 的块树释放只归还块表、不擦屏；v2.87 之前切 VBE 后是一片干净底色所以看不见，v2.88 起开机动画的渐变底/登录卡片留在帧缓冲里，向导窗口外全是幽灵像素（install-boot stepA 截图 A1 肉眼可见）。修法：`chrome.c` 的 `wizard_first` 分支补一张全出血 `LAYER_BG` 底色块（与 `gui_demo_build` 的 bg 同款 `spec_panel(LAYER_BG, disp_w(), disp_h(), 0)` + `bleed=1`），不建任务栏/图标。
- CatOS[易错点] **新建块只置 `dirty_layout`，随后的 `layout_run()` 清掉它、下一帧 `gui_frame()` 快照就跳过这块**：只加底色块仍残影的根因。`create_block`→`apply_spec` 几何变化时只置 `dirty_layout=1`；`gui_instwiz_open()` 里的 `layout_run()` 会清 `dirty_layout`（layout.c:462），而 `gui_frame()` 的 snap 取 `dirty_layout||dirty_paint` → 0 → 不进损伤收集、不重绘。修法：建块后显式 `gui_mark_dirty(id)`（`mark_subtree_paint` 置 `dirty_paint=1`，只有真正绘制后 paint.c 才清）。
- CatOS[易错点] **cc.c 自身长到 210 KB 后会连续撞四道新闸，且不能随手抬 CE_MAX_IMAGE**：① `SRC_MAX`/`TOK_HEAP`/`SYM_MAX`/`REL_MAX+CALLMAX`（注意 `#define CALLMAX` 与 enum 两处都要改，只改 enum 会被宏覆盖）；② 字面量 `IMG_MAX` 的 `#define` 与 enum 同名遮蔽，改错一头不生效；③ 最大坑是 `CE_MAX_IMAGE=0x40000`（256 KiB）写死在 `ce.h`/`task.c` 并被多门禁与 `craft_bad_ce.py` 硬编码依赖——cc image（code 177.6K + data 104.8K=282K）超限时不要抬内核上限；查数据区发现 ~100K 是零初始化 fallback 静态数组（`g_tok_static`/`g_sym_static`/`g_mac`/`g_ob/g_pp/g_data_static`），缩小它们后 image 252.2K 过关。做法：`sh tools/verify_bootstrap.sh --host` 先看 `heap:` 与 image 字节数，再用 `python3` 解析 `.ce` 头看 data 里零填充占比定位膨胀源。
- CatOS[易错点] **ce_sim 的 x87 子集漏 `DF /0 (fild m32)` 与 `DF E0 (fnstsw ax)`**：`e_fp_conv` 整数→浮点会发 `DF 04 24`；模拟器把 `DF` 只按 mod=3 `fcomip` 处理就会报 `x87 opcode 0xdf /0 unsupported`。补 `DF /0 = fild dword [mem]`（有符号 32 位）；若将来 codegen 用 `fnstsw ax`（mod=3 rm=0），需写 `ax` 而不能再走 `fcomip`。另：`run_program` 退出时可要求 `len(self.st)==0` 做 x87 栈平衡审计。
- CatOS[易错点] **全局 FP 初始化的两条路径与局部不一致**：`double g = 5;` 全局标量走 `fp_const_at` 只认浮点 token 会报 `bad floating initialiser`；`double a[2]={1,2};` 全局数组 fallback 只写低 4 字节（1.0 变成 0x...0001 非规格化数）。修法：加 `fp_int_bits(v,want,olo,ohi)` 纯 32 位整数折叠（4×16-bit limb → 53 位尾数 → float 经 `f64_to_f32`），两条全局路径都切过去；同时 `fp_const_at` 只有在 `-` 后紧跟浮点 token 时才消费负号，否则会吞掉整型负号。一致性套件要同时覆盖“全局标量/数组 + float/double + 正/负整型”五例（338–342）。
- CatOS[易错点] **`hbuf` 未 NUL 终止会让“无守卫头多次 include”读到旧栈垃圾**：`pp_process` include 分支把文件读进栈上 `hbuf` 后必须 `hbuf[hn]=0;`，否则第二次 include（或 include 后接另一个头）会把上次残留与后方垃圾一起当宏体解析，表现为 `DBL_*` 名称截断/怪字符。判据：只在多 include 时炸、单 include 正常 → 先查 include 缓冲终止符。
- CatOS[易错点] **`gate_all.sh --subset` 分片跑完后中途改 cc.c/重建 ISO，必须整体重跑，不能沿用已绿分片的 `.ok-*`**：`cc.ce` 被内嵌进 `kernel_v25/build/kernel.bin`，任何 cc.c 改动都会改变载荷 sha；`check_final.sh` 会比对每门日志首行 `sha256=` 与当前 kernel.bin 的 payload sha，旧分片全被判 FAIL（`summary` 与 log 对不上）。做法：git 提交 P1 整改后重新 `build.sh iso`，删 `artifacts/gate/v289final` 全量重跑；分片续跑只用于同一份载荷。
- CatOS[易错点] **`ce_bootstrap_driver.py` 的客态 CC2/CC3 验证不等同于“浮点已在 ring3 跑通”**：cc 编译自身只用整数路径（源码内浮点代码最终由宿主 gcc 构建的 `/bin/cc.ce` 执行），必须另用 `tests/cc_float_guest_probe.py` 让 ISO 里的 `/bin/cc.ce` 编出含 double/float 的小程序再运行，看串口 `exit(94)` 才能证明 x87 ring3 真执行。顺手提醒：`cc_bootstrap_driver` 的 `CC2.CE` 与宿主 `verify_bootstrap.sh --host` 产物可逐字节比对 md5 一致。
- CatOS[易错点] **`qemu_window.sh status` 会把“包含 qemu-system 字符串的 shell 自身”算成 BUSY**：`pgrep -f 'qemu-system-i386'` 会匹配到调用它的 bash 命令行（如 `sh ... status` 自身）。判残留要用 `ps -eo pid,comm,args | grep -E 'qemu-system' | grep -v grep` 看 comm 列，或看 `/home/user/qemu-root/usr/bin/qemu-system-i386` 的真进程。
- CatOS[易错点] **`b_text` 只保存字符串指针不拷贝，绝不能传栈缓冲**：开始菜单分组头用 `char g[2] = {grp,0}; b_text(apps_col,&gh,g);`，函数返回后 `g` 悬空，27 个分组头在真机全渲染成 `?`；`b_text` 文本缓冲一律用常驻 `static` 数组（菜单用 `menu_grp_buf[32][2]`）或字面量/持久池。
- CatOS[易错点] **`st.corner_radius/radius4` 不参与绘制判定，圆角只认逐角 `corner_tl/tr/br/bl`**：`resolve_corner/cap2_resolve` 只读 `b->corner_*`；`desc.c` 的 desk_default 回退与各处 `st.corner_radius = 16` 只写声明字段 -> 方角。给块真正加圆角必须写 `blk_spec.corner_tl/tr/br/bl`（或建块后直接写 `b->corner_*`）；阴影/接触环也走 `gui_block_radii()` 同一判定（v2.90）。
- CatOS[易错点] **`gui_menu_open` 把 `mr->req_h` 设成 max_h，`layout_run()` 仍按内容把行根收敛回自然高，而 y 又按 max_h 算 -> 菜单贴顶、底边悬空**：v2.89 实测 1280×1024 `menu-rect 8,8,421,896`（maxh=976、nat=896、taskbar y=992）就是这个组合。正解：`mh=min(menu_natural_h, max_h)` 再 `y=avail_b-mh`，layout 收敛后高度与 y 自洽，底边恰好落在任务栏上方 `MENU_GAP`。验证看串口 `GUI:menu-rect y+h == taskbar.y - 8`。
- CatOS[易错点] **`gui_frame()` 每帧无条件 `mouse_cursor_hide/show`：静止指针也在 33fps 下被擦掉再重画**：hide 直接写 LFB（`sink=0` → `dst_is_shadow()` 假），show 再重采重画，宿主 25Hz 采样就看见箭头闪。v2.90 加可选钩子 `render_be_t::mouse_cursor_still`（be_vbe24 实现：mc_valid&&mc_visible&&!mc_suppressed 且当前鼠标坐标==mc_x/mc_y），compose 把 hide 移到 `dmg_coalesce()` 之后，still 且所有 dmg 矩形都不交箭头矩形时本帧跳过 hide/show。
- CatOS[易错点] **给控件加闪烁 caret 必须同时做"相位翻转打脏"**：只改 render 里 `if (gui_caret_visible())` 不会刷新——`gui_frame()` 只重绘 `dirty_paint/dirty_layout` 命中的块。v2.90 用 compose.c 全局相位（100Hz 下 50 tick 翻转一次）+ `gui_caret_targets_mark()` 在 `gui_collect` 之前对 menu/inputbox/notepad/term/filemgr 的宿主块 `gui_mark_dirty`；按键路径调用 `gui_caret_poke()` 重置为可见相位。

- CatOS[易错点] `align_cross` 一个字段身兼两职：作为父 COLUMN/ROW 的子块时是「自己被父级在交叉轴（COLUMN=水平 / ROW=垂直）如何对齐」，作为父容器时又决定其子块的默认对齐；把 ROW 子块写成 `align_cross=XALN_CENTER` 想垂直居中内容，会让该行在 COLUMN 里只按自然宽居中（86px 不拉满）。要让行横向拉满，行自身必须 `XALN_STRETCH`，行内图标/文字的纵向居中改写它们自己的 `align_cross`。同理左栏 `rail` 要从「在 ROW 里垂直居中」改 STRETCH 才能撑满高度、让内部 grow 弹簧把按钮压到底部。
- CatOS[易错点] `gui_menu_open` 根块声明 `align_cross=XALN_STRETCH` 会被 gui_root 的 STACK 布局在首次 `layout_run()` 里把菜单高直接拉到父内容框高度（1280×1024 下 896），随后 `menu_natural_h = mr->h` 拿到的不是内容自然高，修 `mh=max_h` 也没用。直挂 root 的浮层根块不要声明交叉轴 STRETCH（位置由 moved+pos_x/pos_y 定）。
- CatOS[易错点] 声明了圆角的顶层浮层根（开始菜单等）不能走离屏 surface 合成：surface 主路径先 `gui_fill_rect(r, panel)` 铺不透明底再画块体，圆角外像素会留下一个与块矩形等大的 panel 色方块（探针黑底上肉眼可见 4px 方框角）。修法：`compose.c` 里 `gui_block_radii(root,r)` 非零时跳过 `surf_acquire`，回落到 legacy 直画（损伤矩形已恢复桌面底图，圆角外透出下层）。
- CatOS[易错点] `gui_round_sdf2` 阴影在窗口自身 surface 内绘制时，圆角外露出的是该 surface 清底（panel 色），属正常叠底；判断“方角底色”要区分是 surface 清底（根级问题→跳过 surface）还是块阴影（sh_paint 已改 SDF 跟随圆角）。
- CatOS[易错点] **v2.90 起按钮/输入框/带边框内嵌控件的「默认圆角」来自 `desc.c create_block` 写 `st.corner_radius` + `paint.c auto_corner_radius()` 消费，而不是写 `corner_tl..`**：`create_block` 对 `BLK_BUTTON / BLK_INPUT /（非 BLK_TEXT 且 border_w>0）` 且未显式逐角、未设 `corner_radius`、`corner_mode != 1`、父非 `BLK_ROOT` 的块按 `req_h` 选档（h<32→8，h<48→12，≥48→16；`req_h<=0` 按 24 算）。`auto_corner_radius()` 排除 root / bleed / root 直属窗口浮层 / HC / `corner_mode==1`，所以顶层窗口、菜单、登录卡片仍必须显式写 `corner_tl..` 才会圆；想要方角控件显式 `corner_mode=1`。
- CatOS[易错点] **v2.90 电影感开机动画（`bootui.c`，84 帧 × 50ms = 4.2s）是 4 个 `BLK_FREE` 自绘小块（猫眼 / 猫头 / 字标 / 页脚），render 里直接 `gfx24_putpx`**：自绘块没有块体填底，每帧必须自己把整个块矩形按当前背景重画（所有颜色过 `bu_mix_bg()` 乘 `s_boot_dim`，末 500ms dim 从 1000 降到 0 实现整屏淡出），漏涂的像素会留下上一帧残影；每帧只 `gui_mark_dirty` 这 4 个块 + `gui_force_next_frame(); gui_frame()`，`task_sleep_ticks(5)` 定 50ms 节拍；时间轴一律用 `t = f * BU_F_BOOT` 由帧号推（`bu_ramp(t,t0,dur)` / `bu_ease`），不能读墙钟，否则 hold 停帧与 reduced 终态不可复现；reduced 时直接 `bu_boot_apply(BU_BOOT_FRAMES-1)` 只提交 1 帧。

- CatOS[易错点] **v2.91 新增内核源文件必须同时改两处：`build.sh` 的编译循环 `for src in ...` 列表与 `KERNEL_OBJS` 显式链接对象列表**；只加编译列表，对象会被编出但链接命令不含它，ld 报一串 `undefined reference to`（本轮 `initstate.o/bootscan.o` 即此坑）。排查：`grep -o <file>.o` 两处是否都在。
- CatOS[易错点] **空口令账号的短路校验若 `if (!u->pw[0]) return 0;` 会把“任意输入都放行”当成开放账号**：开放账号只接受空输入，非空口令必须拒（v2.91 修 `user_check_pw` 与 `bu_login_submit` 两处同口径）；口令落库仍走 `$C$`/`$S$` 哈希，不存明文。
- CatOS[易错点] **关机/重启闸门收口必须覆盖绕过 `sys_shutdown()` 的裸复位路径**：SAK GUI 面板与文本 SAK 一度直接 `outb(0x64,0xFE)` 8042 复位，绕过中央首启闸门；收口时这些旁路改走 `sys_shutdown(mode)`，菜单/Shell/系统调用同源才拦得住。
- CatOS[易错点] **用户表持久化加字段要向后兼容**：v2.91 在 `/etc/passwd` 第 8 列加 `hidden` 标志，`load` 按 `>=7` 字段解析、缺省 hidden=0；老文件缺第 8 列不得解析失败。新增特权内置账号 `system`(uid 2, CAP_ALL)，收口后隐藏；可见性判定 `user_visible_for`：隐藏账号仅 root/CAP_ALL 可见，低权限枚举/解析/登录全拦。
- CatOS[易错点] **`st_panel()` 默认写 `role_bg=ROLE_PANEL`，直接把它交给 `b_text()` 会被当成"显式声明底色"**：`b_text` 的"文本叶子不继承父底色"守卫判据是 `!s->bg && !s->role_bg`，于是文字矩形被 `body_fill` 填上一块 panel 色，在卡片/标题条上显成黑底矩形。v2.91.1 在 `settings.c` 加 `st_txt()`（`bg=0; role_bg=ROLE_NONE`）统一收口；给文本建 spec 切勿复用面板 helper 的返回值。
- CatOS[易错点] **`textlayout.c draw_line()` 的 `sc==2` 分支会重影**：该分支 2×2 象限各调一次 `draw_glyph(..., bw, sl->h)`，而 `draw_glyph` 自身已按 cw/aw 缩放，等于把整字叠画 4 份（"CCaaOOss"）。`blk_spec.scale=2` 必须走统一单次 `draw_glyph(b,x,y,idx,wide,g,cw,ch,...)`。
- CatOS[易错点] **内置 system（uid 2, CAP_ALL）不是 uid 0**：`fs_perm_check()` 等旧代码只对 `uid == UID_ROOT` 免检，首启改 system 自动登录后宿主机写 `/` 的探针（vprobe fw）立即失败。特权判定要改用 `user_caps_of(uid) & CAP_ALL`，别写死 uid 0。
- CatOS[易错点] **`boot_autostart()` 的已安装分支曾只回落文本 shell**（要盲打 `desktop` 才进 GUI）：`install.ok` 存在时也必须 `cmd_gui()`；仅保留 preview→preview-desktop、未安装→wizard-first 两个特例。
- CatOS[易错点] **`ib_render()` 空框占位符用 `gui_draw_text` 画会出 `???`**：GB2312/中文占位（"搜索设置"）必须走 `gui_draw_text_utf8`；另 `gui_probe` 流程无登录会话，`gui_session_uid()` 查不到用户，Settings 用户卡要回落 `user_by_uid(UID_SYSTEM)`。
- CatOS[易错点] **Settings 右上角三圆点容器宽 40 装不下 12×3+8×2=52**：被压成细条并裁剪；容器宽改 52 并让 `gui_tbar_dots` 的 `bar_h` 跟随实际标题条高（安装向导 2× 标题条为 34 而非旧的 16）。

CatOS[易错点] 门禁分片 pixel（10 组各起一次 QEMU）在慢机上耗时可超过 15 分钟：`qemu_window.sh run <name> 14` 会把整片 timeout 900s 杀掉（rc=124），即便 pixel.log 所有组已 RESULT=PASS 也不会打印 GREEN。run_v291_gates_final.sh 已给 pixel 26 分钟预算、其它重分片 20–26 分钟。
CatOS[易错点] Bash 里按字符串 kill 进程时，`grep -E "[q]emu_window"` 之类仍可能匹配到自己的命令行（命令文本里含目标名），导致自杀 exit 143/137；改用 `ps -eo pid,args | awk '$2=="sh" && $3 ~ /pattern/ {print $1}'` 仅按 argv 字段匹配。另 Bash 工具的 timeout 默认 120s/最大 300s，轮询 sleep 不要超过 ~230s。
CatOS[易错点] build.sh iso 直接覆盖 kernel_v25/catos.iso，而正在跑的门禁每个分片启动 QEMU 时才读该 ISO；改码后要等门禁杀干净（或换 OUT 目录）再重编，否则分片会读到半写文件。
CatOS[经验] “重启仍花屏/开始菜单左上角彩色噪声”类现象先查后台缓冲种子：`shadow_seed_from_lfb()` 把 LFB（热重启后 VRAM 可能残留上次崩溃帧噪声）当已绘制内容拷入 shadow，damage 未覆盖区会永久保留噪声；种子清零 + 离屏 surface 新分配清零是低风险止血。
- CatOS[易错点] **块化 GUI 绘制三条口径（v2.92 三主题踩坑）**：① `paint_node_r` 旧代码用自身内容框（扣 pad）裁自己的 body，pad>0 的块外框/3D 边框/render 回调会被裁掉——body 口径应是「整块矩形 ∩ parent」，子块帧口才是内容框；② `gui_eff_clip` 对 bleed=1 块（任务栏 pad_l/r=8）也要以整块矩形为自身框，否则两侧露 8px 未上色 gutter；③ `spec_panel()/st_panel()` 对 CHROME/OVERLAY 层默认 `role_bg=ROLE_BAR`，透明行/槽/图标块必须显式 `role_bg=ROLE_NONE`。详见 `CatOS-内核问题清单.md` v2.92 节。
- CatOS[易错点] **液态玻璃 `glass.c keep_collect()` 只保留 `role_bg∈{PANEL,BG,BAR}` 的块**：用显式 `st.bg` 画的不透明面板（自定义配色的菜单/卡片）不在保留区，会被 `blend(body, back, 8, 2)` 混进 20% 模糊桌面而发暗偏色；需要保留请同时给 `role_bg=ROLE_PANEL` 或走本轮修后的「显式 bg 也保留」口径。
- CatOS[易错点] **/tmp 会被周期性清空 + 后台长任务要放 artifacts 日志**：QEMU 探针/编译用 `cd kernel_v25 && export PATH=/home/user/bin:$PATH && (setsid nohup sh build.sh iso > ../artifacts/xxx/build.log 2>&1 &)`，别把日志写 /tmp；轮询用 `grep 'OK -> catos.iso' 日志`。探针前先 `sh tools/qemu_lease.sh status`，owner 用本轮专属名（本轮 `skin292`），避免与其他线的 QEMU 抢租约/端口。
- CatOS[易错点] **门禁分片断点续跑：`>>` 追加的 shard 日志会把上一轮 RED 行留着**——`gate_logcheck.py` 扫 OUT 下全部 `*.log`（除 pixel/build），只要还有 `RED   xxx` 行就继续判红（即使单个门禁日志已 PASS）。重跑前把旧段另存为非 `.log` 后缀（如 `audio-net-run1-RED.txt`）留证，再给 `shard-<片>.log` 只留重跑段，然后 `tools/gate_all.sh --finalize --out <OUT>`。另外 `--finalize` 点名要求 `OUT/build.log` 存在非空：分片模式不重编，把产出该载荷的构建日志复制进去（尾行字节数应与交付 ISO 一致）。
- CatOS[易错点] **QEMU 探针鼠标/像素采样别落在动态区域**：任务栏正中的「当前窗任务栏按钮」高亮带宽度随窗口宽浮动（upstream 设置窗 804 vs 800 就会差几个像素），采样任务栏取 (1000,1012) 之类固定空白段；真鼠标注入先 `mouse_move -1200 -1200` 归零再按绝对坐标走（每步 ≤120 避免 PS/2 ±255 丢步），`gui shot-settings 1 0` 不带 skin 关键字才会走 `cdeconf_skin()` 真实路径（带 `classic|fresh|upstream` 会设 `gui_probe_skin_override`，点卡片不再真换肤）。
- CatOS[易错点] **临时诊断探针进了交付载荷且无条件生效**（b35/b40/b41 在 task.c/intr.c 的 IRQ0/schedule_to 热路径里 ser_write）→ 压力下反复崩（eip 0x2612??0c）；诊断钩子必须 build flag 门控默认关，交付前 grep 串口确认没有 `SW:`/`CSW:` 刷屏。
- CatOS[易错点] **后台压测进程会被同会话的长 Bash 调用/Wait 连坐杀掉（exit 143）**：`setsid nohup python3 -u tests/pf_repro_mouse.py … &` 起的长任务可能在某次长 sleep/等待后静默消失（无 result.json、无 CRASH 标记）→ 改前台 `timeout 285 python3 -u … --runs 1`，或每轮单独起+只短命令轮询；重定向日志要 `python3 -u`（被 SIGKILL 时块缓冲会丢尾）。
- CatOS[易错点] **serial 日志含 NUL 字节**：`grep`/`tail` 前先 `tr -d '\000'`。
- CatOS[易错点] **写回同值 CR3 不刷 TLB**（要换不同 CR3 或 invlpg）；CatOS 原 cpu.s 只设 CR0.PG/PSE，未置 CR0.WP → ring0 写忽略 PTE.RW，想用写保护陷阱诊断必须先置 WP。
- CatOS[易错点] **纯盘启动（`-boot order=c`，无 ISO）跑的是盘里 install 写入的 kernel**：`IB:boot=disk-stage1` 加载盘内 kernel.bin → 拿旧 install-boot 盘测「新源码行为」得到的是旧内核结论。要做「已装盘」实测必须用当前 ISO 重跑 install（`tools/gate_install_boot.sh --no-build --out <dir>`）拿它输出的 `disk.img`（含新 kernel）再测。
- CatOS[易错点] **无盘 Live 改「自动进桌面」后，所有 `disk=None` 门禁的 `force_text()` 盲打 `text/y` 会被 GUI 吞键**：先查 0xB8000 有没有提示符；没有就发 `esc`（桌面/开机动画无浮层时 `esc → gui_request_exit → cmd_gui 返回 → 文本 shell`），再回退原 `text/ret/y/ret`。另外 `_boot_branch()` 要认 `IB:boot-branch=bare-shell`，否则 `wizard_wait` 空等 45 s。
- CatOS[易错点] **QEMU HMP `mouse_move` 相对位移在本机 1280x1024 桌面约 0.962 缩放**：目标面板像素 (54,923) 要发 (56,960) 才落准（截图核对指针白块位置后再点）。上游开始菜单左栏底部依次「重启」(y≈888) /「关机」(y≈923)，点偏一行就是 reboot。
- CatOS[易错点] **`sndtest` 报 `frames=0` 但宿主 wav 有声 ≠ 声卡坏**：ES1371/AC97/CS4231A 分支不写 `snd_last_frames`；宿主 wav 用 size/时长/peak/RMS/非零占比/过零主频交叉核对（QEMU wav 后端固定 44100/S16/2ch，48k 设备会被重采样，主频 440×44100/48000≈404Hz）。
- CatOS[易错点] **32MB 实测：内核 `.bss` 8.5MB（`_bss_end 0x01a82488`，`fat_cache` 占 4MB）导致只剩 5.5MB 帧**；GUI shadow 3.75MB + surface 池 4.05MB 放不下 → `deg=1` 任务栏不画。最小可行 64MB（48MB 仍 alloc_fail 403）。空闲 30fps×15–17ms 与内存无关。

## v2.92.3 快照 2026-12-22 22:4x（审美 P1 + b43 自调度根因 + E1/E10 像素证据 + P2 七项）
- 交付：`artifacts/delivery/catos-v2.92.3.iso` 12,851,200 B sha256 `e86ec6270141376304b0be215c69f483eb2b1c2a7a13f5767435b4173d641149`；载荷 `ee44b6e35cc0f2dbea053223ae1c656f1932b5216536d6ce61f5241229f89a67`（verify_iso_payload MATCH，offset 10,725,376 size 2,084,724）；`CATOS_VERSION "2.92.3"`；报告 `artifacts/review/v2923/REPORT.md`。
- ✅ 审美 P1：chrome.c 上游菜单 4 处硬编码 `font_bold=1`（root/关机/功能行/所有程序）改走 `tok->bold_title` 令牌；三主题实拍 `artifacts/review/v2923/ui/`。
- ✅ b43 VK 守卫误报：真根因是 `task_yield→pick_ready` 自回绕后 `schedule_to(self)` 仍 `cpu_switch_to(&prev->ksp,next->ksp)`，`load_esp` 取旧 ksp；修 `schedule_to` 入口 `next==prev` 原地返回，守卫保持原样。`tests/v2923_vk_selftest.py`（shell `vkprobe`）自调度不误报 + 真坏帧 VK:BAD 仍拒绝，PASS。
- ✅ E1：`tests/v2923_e1_prefs.py`（`gui e1shot 2 2`，真实 `gui_probe_pref_set`+`gui_desktop_icons_rebuild`）3 项种子桌面重建，饱和像素 684→2088、帧差 4370，PASS。
- ✅ E10：hold 循环补 `gui_frame()` 后 `tests/v2923_e10_caret.py` 14 帧 caret ON=7/OFF=7 翻转 8 次，PASS。
- ✅ P2 七项：P2-1/3（非 classic 明暗/强调色整行 inert 灰化+点击拦截）、P2-2（image/calc/taskmgr 16×16 粗轮廓图标）、P2-4（filemgr 状态栏 trs 动态排布+省略；终端 intro 缩短；记事本状态行省略）、P2-5（16×16 向日葵位图头像）已修；P2-6（字号层级，避免回退伪粗 P1-1/像素基线）、P2-7（空桌面提示违反 v2.83 需求 7，三主题壁纸已具备）明确不改并回写 `final-acceptance-v2921.md` 与 `全局待办总表.md`。
- 门禁 g20：`logs 21/21`、`pixel groups=all PASS`、`RESULT=GREEN`，install-boot 额外 GREEN（`artifacts/gate/g20/SUMMARY.txt`）；压测 `pf_repro_mouse --runs 2` 0/2 no-crash，无 VK:BAD/PANIC（`artifacts/review/v2923/pf/summary.md`）。

## v2.92.4 快照 2026-12-23 15:1x（大内存实测 + 寻址上限核实 + 交互节拍 + 内存建议）
- 交付：`artifacts/delivery/catos-v2.92.4.iso` 12,851,200 B sha256 `e37ce2cd418f09872f6fe81e32b7d5d84b99a58ef68b82bd0a23da5620e91880`；载荷 `ef10ca57666da4321e4008b74c722de1bab6283c183f8ff9115504a8d7079b52`（verify_iso_payload MATCH，offset 10,725,376 size 2,084,716）；`CATOS_VERSION "2.92.4"`；报告 `artifacts/review/v2924/REPORT.md`。
- 内存矩阵实测（`tests/v2924_mem_matrix.py`，v2.92.3 基线 ISO，-net none）：32MB 降级（alloc_fail 374 deg=1）；64MB 起 alloc_fail=0/deg=0；256/512/1024/2048 均正常到桌面，可用帧随内存线性增长（2GB→513451 帧）；4GB guest 因宿主 4GB 无法分配（环境限制）。
- 审查结论：无 256MB 硬上限；32 位 PSE 无 PAE，物理上限 4GiB；未遍历 multiboot mmap 表，PCI hole 以上高区不枚举（deferred）。固定大头：堆窗口 32MiB、SB 回滚 8MB、shadow 3.75MB、surface 池 8MB。建议：最低 64MB，推荐 128–256MB，舒适 256MB+。
- 交互节拍：`mouse.c` 加 `mouse_queue_depth()`；`chrome.c gui_idle_step()` 键鼠排队时帧门控 3→1 tick，静止仍 3 tick。空闲吞吐不回归；合成空桌面短窗口活动帧率未见抬升（受 ~19ms/帧渲染吞吐限制），定位为输入门控延迟缩短。
- 门禁 g21：`logs 21/21`、`pixel all PASS`、`RESULT=GREEN`，install-boot 额外 GREEN（`artifacts/gate/g21/SUMMARY.txt`）。#243 压测 3/3 no-crash（511 帧/轮，`artifacts/review/v2924/pf/`）。
- 易错点：环境两次重置杀掉后台 runner，靠 `run_g21.sh` 的 `.ok-*` 标记断点续跑补齐；`build.log` 需为本轮确定性构建且 kernel.bin 哈希与门禁 booted payload 对齐，否则 finalize 报 `missing:build`。

CatOS[v2.92.5][易错点] 设置页液态玻璃：半透明/模糊只能放容器层（窗口外壳/侧栏/分组卡片/控件轨道），8px 位图字所在正文、白纸面、输入框必须不透明高对比；低内存/关玻璃只留磨砂面+细边，不逐像素混合。持久化走 `/etc/style glass=on|off`（默认开），无盘 Live 只读 FS 写失败属既有现象。
CatOS[v2.92.5][易错点] 探针 shell 下 HMP 相对鼠标落点会漂移（截图现 8×8 白方块）、开设置页后方向键钩子未挂焦点：真实点击/切页/拖拽不要靠 HMP 鼠标硬凑，改用确定性种子盘（预置 `/etc/style glass=off`）出对照态，交互路径由门禁 pixel/drag 分片覆盖。
CatOS[v2.92.8][易错点] 探针 TEXTBOOT 种子盘：mkdisk.mkdir 对同一名字会再分配簇并再写一个根目录项，`etc` 只能 mkdir 一次再复用返回值；重复 mkdir("etc") 会让 FAT 根出现两个 etc，内核读到空的那个 → installed=no / wizard-first，命令盲打全部落空。
CatOS[v2.92.8][易错点] 重定向 tee 捕获所有 vga_write：curl 的 `--- url (HTTP 200) ---`、`--- N bytes ---` 横幅会被 tee 进目标文件；需要干净正文的内置命令要在 redirected 时由自己直写文件，并置 g_tee_bypass 屏蔽 tee，失败分支清空 g_redir_len，不把错误文本落盘。
CatOS[v2.92.8][经验] VMware NAT DHCP 可能不给 DNS option 6：内核在无 DNS 时回退到网关（slirp 默认 10.0.2.3 保留）；`netcfg IP GW DNS` 可静态指定。DNS 查询 3 次重试、question/answer 压缩指针已解析。
CatOS[B5自举cc][易错点] 结构体按值传参/拷贝/返回的 codegen 不能只在宿主 gcc + ce_sim 下验证通过就落地：本轮 e_copy_struct 内联 dword 拷贝、push_args 按值推块、整结构体赋值/本地拷贝分支在宿主链路 8B/16B 均正确，但接入后自举固定点立刻退化 CC2!=CC3（259974 vs 263160，指令流结构相同、重定位立即数逐位放大）。回退全部结构体 codegen 后才精确回到基线 257173B/13133893…。结论：改 cc.c 代码生成路径前先守宿主固定点，宿主单过不代表自举成立；结构体 ABI 待专门子代理按 SysV i386 cdecl（≤8B eax:edx、>8B hidden sret、嵌套/union/数组成员）重写并逐次守固定点。
CatOS[B5自举cc][易错点] cc 不接受「函数调用结果再下标」（如 `memset(m,0,16)[0]` 报 `expected ) [token: []`）：运行时/探针里先把返回值存进局部变量再取下标。数组尺寸必须字面常量，不能写 `OPN_MAX*NAME`；一条声明不能并列多个指针 `char *a,*b;`，须拆两行；可变指针去掉 const（const 局部指针做 `s+=2` 误报 assignment to const object）；形参不接受裸 `struct tag *p`，须先 `typedef struct {...} name;` 再用 `name *p`。
CatOS[B5自举cc][易错点] 结构体按值 ABI 现状实测矩阵（ce_sim）：4B 传参 rc=7 正确；8B `{x,y}` 传参 rc=10 是巧合正确——反汇编证实调用方只压首 dword（`push eax`），`y` 读邻接栈残留；16B 四成员 rc=2（应 10）、嵌套 rc=2（应 10）、含数组成员 rc=1（应 6）、结构体值返回 rc=3（应 7）、整结构体赋值 rc=5（应 12），全错。根因定位：`push_args()` 只压首 dword 且 `add esp,n*4` 按 1 dword 清理；末尾全局 dword 反转循环按 dword 换序、不识结构体块边界；`parse_func` 形参 poff 只步进 4。关键护栏：cc.c 自身唯一按值结构体局部是 `cc.c:958 pp_lex_t L;`（逐成员赋值、传 `&L`），无值传参/返回/整赋值；本地整体拷贝分支若命中 958 或判定放宽到指针结构体，会改动 cc.c 自身镜像致固定点退化。诊断与最小落地步骤见 `docs/developer/93-设计规格/kernel/cc-结构体值传递-缺口诊断-2026-12-24.md`。

CatOS[B5自举cc][易错点] 结构体按值 ABI（B5-3）二轮二分：cc.c 自身局部结构体寻址会被固定点拦截。把 gen_lvalue 的「非指针非数组结构体整对象」分支改为把对象地址留在 EAX（不再解引用首 dword）后，宿主单测能编过，但自举固定点立刻退化：CC2=263576B md5 b716cc2d56bb0e7a7f738ccfdb8478a7（code 188935），CC3 在 ce_native32 编 cc.c 时 `cc: line 31: unsupported type or qualifier !"#$%&'` 直接拒绝（stage2 日志 artifacts/cc-bootstrap/20261224-fp/host-stage2.log）。宿主侧加 fprintf 探针回放编译 cc.c，命中的整对象加载：`L`(st=3, sz=1)×46、`g_mac`(st=1,sz=392)×1、`d`(st=5,sz=4)×7、`t`(st=0,sz=1)×1。说明 cc.c 自己的局部/全局结构体符号仍被 gen_lvalue 当成整对象标量读取，且其本地结构体 size 解析已是错的（pp_lex_t 报 sz=1，应为 12）。在补齐「结构体局部布局/成员链类型回落」之前，整对象地址模式不能对 cc.c 自身打开；强行命中会改动 cc.c 自身镜像致固定点不成立。安全护栏：整结构体分支条件必须严格 `!is_ptr && !is_arr && stidx>=0`，且落地前先用宿主探针列出命中符号清单核对无 cc.c 自有结构体。
CatOS[B5自举cc][经验] 本轮守固定点落地的中性改动：push_args 由「LTR 求值 + dword 镜像反转」改为「深度感知切分顶层逗号实参区间、从右到左直接求值压栈」（cdecl RTL 原生压栈，去掉每个调用点的反转循环）；double 实参压栈顺序改为先 edx(高) 后 eax(低)，使低 dword 落在块最低槽（对齐 gcc -m32）；parse_func 形参 poff 为非指针结构体形参按 g_st[pst].size 向上取整到 4 步进（cc.c 自身无结构体形参，该分支当前惰性）。固定点实测 CC2==CC3 250597B md5 bf65efcd238585832f507cf952bb1142，conformance 360/360，check_std 9/9，probe_rc=0。
CatOS[L3-20261224][易错点] cc 子集编译工具链程序时，以下写法会被拒：①二维数组（结构体成员 `char op[8][64]`）报 `expected ]`；②数组尺寸用表达式（`OPN_MAX*NAME`）报 `expected ]`，必须写字面常量；③一条声明并列多个指针（`char *a,*b;`）报 `name expected [punct *]`，要拆两行；④`const` 局部指针做 `s+=2` 被判 `assignment to const object`，局部指针形参去掉 const；⑤函数形参写裸 `struct tag *p` 报 `name expected`，必须先 `typedef struct {...} name;` 再用 `name *p`。
CatOS[L3-20261224][易错点] cc 无 stdio/stdlib/string/ctype：文件读写走 `api->file_read/file_write/fsize`，堆走 `api->alloc`，退出走 `api->exit`；字符串/数字/字符分类（strlen/strcmp/strncpy/strchr/memcpy/isdigit/isalpha/strtoul）必须在工具内自实现，不能 include 系统头。
CatOS[L3-20261224][易错点] 多模块 flat 镜像链接时，模块间 4 字节对齐的填充字节必须保留在输出 blob 里（文件偏移==VMA 偏移）；若把模块紧凑拼接、只在符号表用 rounded 偏移，abs32/rel32 回填与 api_slot 落点都会错位。rel32 回填基准是「指令起始 + insn_len」，不是「补丁字段偏移 + insn_len」。
CatOS[L3-20261224][易错点] cc 子集结构体里不能放「结构体数组」成员：`typedef struct { obj_sym_t sym[32]; ... } mod_t;` 中该嵌套数组之后声明的标量成员不会被注册，访问 `m->nsym` 报 `no such member`。规避：把 per-module 符号/重定位表提成顶层扁平数组 `static obj_sym_t m_sym[256]`，下标 `mod*MAX+k`，mod_t 只保留标量与 code 指针。
CatOS[linux-elf-l3][易错点] R_386_IRELATIVE 在 x86-32 的类型号是 42（0x2a），不是 37；37 是 x86_64 的号。ELF 报告里的类型号必须以 `/usr/include/elf.h` 的 `R_386_*` 为准，别照抄 64 位表。
CatOS[linux-elf-l3][易错点] ET_EXEC 重定位 `base = USER_EXT_BASE - (min_va & ~0xFFF)` 在 32 位会回绕成大值；解析器/符号越界校验必须按"链接 VA - link_base"的偏移项做，不能拿回绕后的 base 做原始 VA 区间比较，否则会把镜像内每个解析器都判成越界。运行时 VA 用 `base + 绝对链接 VA`（同样回绕），不要再减一次 link_base。
CatOS[linux-elf-l3][易错点] 静态 glibc 非 PIE i386 二进制（`gcc -m32 -static`）不含 R_386_RELATIVE 重定位项，代码里保存的是链接期绝对 VA；加载器若把段滑动到别的基址，这些绝对立即数/槽位不会被修复，解析器进入后即 #GP/缺页。要跑这类二进制要么映射到链接基址 0x08048000，要么用静态 PIE 构建。
CatOS[links-port][易错点] 云主机 Ubuntu 环境会在会话之间重置 apt 安装的 32 位工具链：gcc-multilib / libc6-dev-i386 装过后隔一段时间头文件与 crt 消失，configure/make 报 `bits/libc-header-start.h: No such file` 或 `cannot find crt1.o`。重跑前先 `sudo apt-get update && sudo apt-get install -y gcc-multilib libc6-dev-i386`，且 configure→make→strip 要在同一连续窗口完成；musl-tools 只带 x86_64 crt，`musl-gcc -m32` 出不了 32 位静态二进制。
CatOS[links-port][易错点] 静态 glibc x86-32 二进制必带 `R_386_IRELATIVE`(37) IFUNC 重定位（GOT 槽指向 glibc memcpy/memset 等运行时解析器）。CatOS ELF 加载器 `dl_reloc_apply`（dl.c）只认 R_386_32(1)/GLOB_DAT(6)/JMP_SLOT(7)/PC32(2)/RELATIVE(8)，遇 37 返回 DL_ERR_RELOC → `elf_apply_relocs` 返回 -8 → 客态 `[CE] spawn fail=-8`，在进入用户态、任何 syscall 之前被拒。最小 glibc static hello 也有 14 条 IRELATIVE，非 Links 专属。
CatOS[links-port][易错点] 评估第三方 Linux ELF 能否落地，先 `readelf -r` 看重定位类型、`readelf -l` 看 PT_INTERP/PT_LOAD、`readelf -h` 数 phnum/shnum（内核上限 16/32）、量文件大小（ELF_MAX_FILE=2MiB）与虚拟跨度（扩展 arena 4MiB）。静态 glibc 链接前别假设能直接跑，IFUNC 解析器需要加载器在重定位阶段调用 resolver 回填 GOT。
CatOS[links-port][易错点] 自构建 i386 musl：musl.libc.org release tarball 当日 404/503，用 GitHub 镜像 esmil/musl 钉 commit；`make -j2` 在本机 OOM 被 SIGKILL(137)，必须 `make -j1`。产物 `lib/libc.a`+crt1/crti/crtn（非 PIE）与 Scrt1.o（PIE），驱动包装要在 -c 与链接两条路径分开拼 crt/头文件/库路径。
CatOS[links-port][易错点] CatOS ELF 加载器把 ET_EXEC 重基到 USER_EXT_BASE(0x2400000) 扩展 arena，但静态 ET_EXEC 代码的全局引用是链接态绝对地址(0x0804xxxx)，镜像内无可重定位项、加载器也不按 delta 修正绝对指针 → 进 main 前用户态写未映射 bss 页 #PF（err=7，eip 在 arena、cr2=0x08131xxx）。现有能跑的探针都是手工汇编/ET_DYN；静态 C 编译 ELF 在加载器改成“ET_EXEC 按链接态 vaddr 加载”之前跑不起来。
CatOS[links-port][易错点] `elf_apply_relocs()` 对每个 SHT_REL 段硬编码上限 128 条（relbuf[256]/dynsym_buf[128]），超限直接 `return -5`（spawn fail=-5）。真实 PIE C 二进制 .rel.dyn 有上万条 R_386_RELATIVE，必须先把缓冲按镜像大小放开；判断 -5 是越界还是 reloc 超限，先核 PT_LOAD 重基后末址是否仍在 USER_EXT_END(0x2800000) 内。
CatOS[links-port][易错点] 跨线只读复核：l3 补丁用 `git diff 基线..HEAD -- kernel_v25 tests` 导成 /tmp 补丁在本 worktree `git apply` 做测试合并，重编 iso 跑探针后必须 `git apply -R` 回退，不得把跨线改动提交到本分支；注意 /tmp 文件在会话间会被清，补丁要用时再导。

CatOS[B5自举cc][经验] 2026-12-25 语言面小缺口收口（任务 B5-5，固定点守住）：① 数组尺寸改为复用 cexpr_or 折叠常量表达式，`N*M+2`/enum id/字面量/括号均可；② 声明符列表每个声明符前补吃 `*`，`char *a, *b;`（局部+全局）；③ 指针星循环内吞掉尾随 const，`char * const p;` 指针对象可增量赋值。既有的二维数组声明/下标、裸 `struct tag` 形参（按值/指针，免 typedef）经核验本就支持，加回归用例 361–367。门禁：conformance 367/367、宿主固定点 CC2==CC3、9 头 9/9、self-probe rc=0。
CatOS[B5自举cc][易错点] 上一轮 history 记的「数组尺寸必须字面常量、一条声明不能并列多指针、形参须先 typedef 裸 struct tag」三条已被本轮推翻；唯「const 限定在可变指针上会误报 assignment to const object」的根因是尾随 const 未被 parse_type 消费（不是写回 const 标志），消费后局部指针按指针对象处理（local_new 对 ptr 已传 const=0）。
CatOS[B5自举cc][经验] 结构体按值传参（B5-3 传参侧）已安全落地：`push_args` 对「非指针、非数组、stidx>=0」的结构体实参，先把对象地址载入 eax、mov ecx 作基址，再从高 dword 到低 dword 逐块 `mov edx,[ecx+4i]; push edx`，调用方清理 n=dw 总 dword 数。判定条件严格排除指针/数组符号，cc.c 自身所有结构体跨函数均以指针传递，故该分支在自举固定点上惰性不命中。ce_sim 实测：8/12/16/24B 求和、嵌套结构体、含数组成员、union、按值传参不改调用方实参（副本独立）全部正确（用例 368–375）。门禁：conformance 375/375、宿主固定点 CC2==CC3 251369B md5 f80f0071…、9 头 9/9、self-probe rc=0。
CatOS[B5自举cc][易错点] 结构体值返回与整拷贝本轮未做，仍受 §7.3 护栏约束：整对象地址模式若对 cc.c 自身局部/全局结构体符号打开，会在 CC2 自举编 cc.c 时退化（unsupported type）。续做顺序：先补类型模型成员链末端 obj_st=-1 与本地 sz 回落，再发布 g_ex_st；返回侧优先统一走 hidden sret（隐藏指针作最左实参、最后压栈、`[ebp+8]`，被调方把结果存入该槽、eax 返回指针），≤8B 可再优化 eax:edx；整赋值逐 dword 拷贝（向上取整 4），lhs/rhs 均为结构体才启用，避开 `cc.c:958` 的逐成员赋值。每步 verify_bootstrap 必须 CC2==CC3 字节一致，退化立即 `git checkout HEAD -- cc.c` 回退二分。
CatOS[B5自举cc][经验] 整结构体赋值（identifier 路径）安全落地：`gen_assign_expr` 的 TK_ID 分支，当 lhs 符号与 rhs 符号同为「非指针、非数组、stidx>=0、size 与 g_st[st].size 一致」时，按 dword 向上取整 4 做块拷贝——esi 作 src 基址、ecx 作 dst 基址，逐槽 `mov edx,[esi+4i]; mov [ecx+4i],edx`。cc.c 自身结构体跨函数均按指针传递，分支在自举固定点惰性不命中。ce_sim 实测 8B 局部=局部 rc=12、16B 全局=局部 rc=10、嵌套 rc=6、union rc=42、24B rc=12（用例 376–380）。门禁：conformance 380/380、宿主固定点 CC2==CC3 252331B md5 a6d20f5a…、9 头 9/9、self-probe rc=0。
CatOS[B5自举cc][易错点] 本地整体拷贝 `struct S a = b;`（gen_local_decl 标量 else 前插 else-if）两轮接入均致固定点退化：CC2==CC3 同尺寸 253444B、无编译拒绝，但散字节 1-byte diff（host-diff.txt：首差 code+5885，共 12 处 code+7577…46659），像位移/立即数在 host 编译与 cc2 自举编译间算出不同字节，而非整块代码误触发。宿主 fprintf 探针回放 cc.c 编译：非指针结构体局部仅 R、L 两个且均无 `=` 初始化器，理论上该 else-if 不应命中——说明退化触发点不在已识别的 R/L，根因待下轮用 ce_diff 首差偏移反查 cc.c 函数并对照 host-stage2.log 定位。未锁定前，本地结构体初始化拷贝、值返回/sret、链式赋值一律不接入。
CatOS[B5自举cc][易错点] 整结构体块拷贝可用寄存器：esi/edi 在 cc codegen 中未被使用，可安全作 src/dst 基址；modrm 易错——`mov edx,[esi+disp8]`=0x56（0x54 是 ecx 基址，会读错基址致 read32 越界），`mov [ecx+disp8],edx`=0x51，`mov esi,eax`=89 C6，push edx=0x52。
CatOS[L3-20261225][易错点] 链接器 `ldce` 命令行约定是「输出文件在前、输入对象在后」（`ldce OUT.BIN mod1.o32 mod2.o32`）；客态探针把对象写在前、输出写在后时，cc 版会把第一个对象当成输出，随后在缺失的产物名上报 `cannot open object`，极易被误判成“内嵌二进制对象读不出来”。排障先核对参数顺序，再怀疑文件系统/二进制读取。
CatOS[B5自举cc][经验] hidden sret 值返回落地（固定点守住）：返回 struct/union（stidx>=0、非指针/数组）的函数，调用方在当前帧 `g_frame += round4(sz)` 分配临时槽，隐藏指针作最左参数=最后压栈；callee 内隐藏槽在 `[ebp+8]`，普通形参 poff 起始由 8 改 12。`parse_func` 记 `g_ret_st`（-1=标量），`return <struct对象>` 时 `gen_load(rsym,1)` 取源对象地址→esi，ecx=[ebp+8]，逐槽 dword 拷贝，再 `mov eax,[ebp+8]` 返回槽指针；调用点 SY_FUNC 分支识别 `sret`，先分配帧临时槽、压普通实参后 `lea eax,[ebp+temp_off]; push eax`，清理量 `(n+1)*4`；调用结果 eax=槽地址，单层 `OP_DOT` 接收器加成员偏移后 `e_ld_eax_ptr()` 取成员。ce_sim 实测：8B `.x`、16B 首+末、24B 首+末、嵌套外层标量、含数组成员尾部标量、连续两次调用互不干扰（用例 381–386）。门禁：conformance 386/386、固定点 254545B md5 a9d1e776…、9 头 9/9、probe_rc=0。
CatOS[B5自举cc][易错点] sret 取源对象地址必须用 `gen_load(s,1)`（want_addr=1），不能用 `gen_lvalue(s,1)`——后者第二参是 do_load（1=加载值），传 1 会把对象首 dword 解引用进 eax，致 esi 拿到标量、拷贝读错基址（ce_sim 报 read32 outside memory）。调用结果链式成员 `f().i.u` 未支持：首段 `.i` 命中嵌套结构体（非标量）时接收器直接 `[eax]` 取值、丢失结构体地址，需在成员链上传播「当前为结构体基址」状态后才能继续下钻。赋值/初始化接收调用结果 `q=f()`、`struct S q=f()` 未接：gen_assign_expr 的 rhs 仅认 TK_ID 标识符，遇 `mk(` 报 `expected ; [token: (]`；init 拷贝路径未接时产物为垃圾值。
CatOS[B5自举cc][易错点·集成阻断bug] 按值结构体分支只看实参首 token 是 TK_ID 就误判，会把成员表达式 `f(m.disp_sym)` 当成整结构体按值传递：as.c 局部 `mem_t m`，第三实参 `m.disp_sym` 首 token `m`（stidx>=0）命中块推送，`g_ti=ends[a]` 又把 `m.disp_sym` 整段跳过不生成取值代码，产物在 ce_sim 启动即崩（read outside 0xffffffff / 0x3）。修复：三处按值分支生效条件收紧为「裸标识符」——① `push_args` 要求实参区间 `ends[a]==starts[a]+1`（单 token）且该 token 为 TK_ID；② `gen_assign_expr` 整赋值 rhs 标识符后紧跟的 punct 不能是 `.`/`->`/`[`/`(`；③ `return <struct>` 源同理。非裸标识符一律回落原 `gen_assign_expr()`/`gen_expr()` 标量路径。跨线校验：`tools/l3/cc/as.c` 编译 sim rc=0、`image=156 syms=5 fixups=4`，OUT.BIN 与 gcc as386 参考字节一致（用例 393–394）。教训：凡「按首 token 类型判定整对象/整块操作」的分支，都必须再确认该表达式区间是单个裸标识符，不能带 postfix 链。
CatOS[B5自举cc][经验] 赋值接收结构体返回调用 `q = f()` 落地（固定点守住）：gen_assign_expr 识别 rhs 为「返回 struct 的 SY_FUNC 调用」，先把 lhs 地址压栈保存（callee 跨调用破坏 ecx），再编译调用（sret 临时槽地址落 eax），mov esi,eax 作 src、pop ecx 作 dst，逐槽 dword 拷贝。8/16/24B、嵌套、双变量互不覆盖、标量返回调用回归全对（用例 387–392）。
CatOS[B5自举cc][易错点] 初始化接收调用 `struct S q = f()` 在 `gen_local_decl` init 路径第二次接入仍退化固定点（256564B，CC2 md5 76985e10… / CC3 2631ee6f…，同尺寸散字节 1-byte diff、无编译拒绝），与此前本地整体拷贝 `struct S a=b` 退化同一根因（gen_local_decl init 公共路径被波及），已按护栏回退。本地 init 拷贝/初始化自调用在根因锁定前不要再接入。
CatOS[v2.93][易错点] GUI 探针同一 PIT tick 内连续调用 `gui_frame()` 会被 `timer_ticks == s_last_tick` 去重提前返回，导致注入拖拽后看不到 surface 复用/新帧；探针需在每次要提交的帧前调 `gui_force_next_frame()`。
CatOS[v2.93][易错点] 顶层窗口纯位移若仍用 `gui_mark_dirty(win)` 会把整棵子树标脏，surface 复用判据永远不成立；`DRAG_MOVE` 顶层根应只置根 `dirty_paint=1`，由 compose 核验子树干净后跳过重绘。
CatOS[linux-elf-l3][易错点] Linux i386 初始栈 frame 词数必须是 an+3+2·naux（argc 1 + argv an + argv NULL 1 + envp NULL 1 + auxv 2·naux）；旧公式 an+2+2·naux 漏算 envp NULL 那 1 word，最后一条 AT_NULL auxv（val=0）越界写 4 字节，静默清掉最长 argv 串首字节。短参落在对齐间隙无害，长参（32A）/URL 32+ 字符/PIE argv[0] 长 23 才触发；现象是 argv[2] 首字节为 0 → 串变空 → "URL expected after -dump" / "Unknown option?" exit(3)。布局：字符串先从 USER_STACK_TOP-0x10 向下放置，frame 留在其下方，usp=(sp-need_words*4-16)&~15，留 16B 余量。
CatOS[linux-elf-l3][易错点] Links 客态 HTTP 卡住时，先按事件循环 syscall 序列定位被派发的 fd：本轮 select 返 ready=1、可写位在位，但派发的 read 回调落在 fd7（内核该槽为空/管道，返 -EAGAIN），握手成功的 TCP socket 是 fd5，写回调未进派发集合；根因是 fd 表生命周期/dup 模型未独立跟踪（dup41/dup2 63 未实现，socket/pipe 都取最低空闲槽，close 后客态 fd 与内核槽错位）。connect/getsockopt/select 就绪位/clock_gettime 均已验证成立，不是阻塞点。
