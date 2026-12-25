# Linux ELF L3 — i386 用户态加载器与系统调用层（2026-12-24）

线：`feat/linux-elf-l3-1224`，基线 `297d8e1c`。本文件记录本线内核侧（`task.c`/`dl.c`/`vma.c`/`paging.c`）
为跑静态 i386 musl/glibc 二进制所做的加载器与 ABI 扩面、语义、已知限制与遗留阻塞。

## 1. 地址空间与加载模型

- 用户地址空间（`paging.h`）：
  - PDE8 `0x2000000–0x2400000`：CE 堆/栈；
  - PDE9 `0x2400000–0x2800000`：ELF 镜像 / 匿名 mmap / CSO1；
  - PDE10 `0x2800000–0x2C00000`：Linux 任务匿名 mmap 溢出区（懒分配第三私有页表）。
- ELF 加载路径：`spawn_load_elf()` → `elf_apply_relocs()` → 逐条 REL 调 `dl_reloc_apply()`。
- 重定位基准：ET_DYN 加 0..15 页 ASLR；ET_EXEC 按 `base = USER_EXT_BASE - (min_va & ~0xFFF)`
  滑动（`base` 在 32 位下回绕，运行时 VA 用 `base + 绝对链接 VA` 计算，越界校验必须按链接偏移项做，
  不能拿回绕后的 `base` 做原始 VA 区间比较）。

## 2. 本轮 P0 加载器改动（commit `d199f8d1`）

### 2.1 R_386_IRELATIVE(42) — IFUNC 解析
- 类型号：x86-32 为 **42**（`0x2a`）；报告中“37”是 x86-64 的 IRELATIVE 号，勿混用。
- 语义：符号索引 0，GOT 槽内预置解析器的绝对链接 VA；普通重定位完成后，在当前任务地址空间
  调用 `void *resolver(void)`，把选中实现按 load bias 回写 GOT 槽。
- 实现：`elf_apply_relocs()` 先收集 `(slot, resolver 链接 VA)` 对，普通 REL 处理完后逐条调用；
  解析器偏移越出镜像跨度直接拒绝（绝不跳转到越界指针）。
- 调用方式：当前复用内核既有的 in-image 函数调用惯例（同 `dl_call_array` init_array 路径），ring0 调用。

### 2.2 PT_TLS(7) 静态 TLS
- `spawn_load_elf()` 识别 PT_TLS：匿名页拷 tdata、零填 tbss，块 VA 记到 `task_t::tls_va`，
  由调度切换路径 `tls_apply()` 经 GDT 索引 6 的 TLS 描述符挂到 GS。
- `set_thread_area(243)`：读 `struct user_desc { entry_number, base_addr, limit, flags }`，
  记录 `base_addr` 到 `tls_va` 并立即重写 TLS 描述符；`entry_number==-1` 由内核分配索引并写回。
- 限制：只建模程序的静态 TLS 区，未建模 glibc `struct pthread` 控制块叠加层。

### 2.3 初始栈 auxv（i386 SysV）
- 帧布局：`argc | argv... | NULL | envp=NULL | auxv 对 | AT_NULL(0,0)`。
- 已补：`AT_PHDR(3)/AT_PHENT(4)/AT_PHNUM(5)/AT_ENTRY(9)/AT_PAGESZ(7,4096)/AT_CLKTCK(17,100)/AT_HWCAP(25,0)/AT_NULL(0)`。
- `AT_PHDR` = `base + eh.e_phoff`；`AT_PHNUM/PHENT/ENTRY` 由加载器回填。envp 留空。

## 3. 已派发的 Linux 系统调用（`linux_syscall_dispatch`，int 0x80）

| nr | 名称 | 语义 / 限制 |
|---|---|---|
| 1 | exit | 退出任务 |
| 252 | exit_group | 同 exit |
| 3/4 | read/write | 经 fd 表 / 控制台 |
| 5/6 | open/close | open 忽略 O_CREAT 等；fd 槽位固定 |
| 19/140 | lseek/_llseek | 偏移读写 |
| 13/78/403 | time/gettimeofday/clock_gettime64 | 时间戳；无 RTC 时回落固定值 |
| 265 | clock_gettime | 单调/实时 |
| 122 | uname | 填 utsname 桩 |
| 355 | getrandom | RNG |
| 20/64/49/50 | getpid/getppid/geteuid/getegid | 标识桩 |
| 33/183 | access/getcwd | 权限/工作目录 |
| 106/107/108 | stat/lstat/fstat | FAT 结构桩 |
| 195/196/197 | stat64/lstat64/fstat64 | 结构布局待按 `asm/stat.h` 校正 |
| 295 | openat | 忽略 dirfd |
| 145/146 | readv/writev | iov 上限 16 |
| 192/90/91/125 | mmap2/mmap/munmap/mprotect | 匿名映射 PDE10；mprotect 不强制权限 |
| 180 | pread64 | 读 |
| 243/258/311 | set_thread_area/set_tid_address/set_robust_list | 见 §2.2 |
| 174/175 | rt_sigaction/rt_sigprocmask | 仅返回 0，未做信号投递 |
| 54/55/221 | ioctl/fcntl/fcntl64 | 桩：ENOTTY / 0 |
| 168/82/142 | poll/select/_newselect | socket fd 按全局 TCP `active`/`rxlen` 回写 POLLOUT/POLLIN 就绪位；非就绪位清出 fdset；返回就绪数 |
| 359/362/369/371/373 | socket/connect/sendto/recvfrom/shutdown | 全局单例 tcp |
| 365 | getsockopt | 向 optval 写 0、optlen 写 4（SO_ERROR 无挂起错误）；366 setsockopt 桩 0 |
| 102 | socketcall | 子功能分派：socket/connect/sendto/recvfrom/getsockopt/… |
| 45 | brk | bump 堆 |

### 3.1 未实现 / 已知限制（P1，见 Links GAP.md §4）
- fd 表固定 8 槽（fd 3..10）；待扩 ≥16/32 或动态。
- 缺：dup(41)/dup2(63)/pipe(42)/mremap(163)/nanosleep(162)/sched_yield(158)/sysinfo(116)/
  unlink(10)/mkdir(39)/rmdir(40)/rename(38)/readlink(85)。
- 文件型 mmap 忽略（只匿名）；stat64 结构偏移待校正；openat 相对路径未处理；
  ioctl 固定 ENOTTY；fcntl 返回 0；未实现真信号投递。

## 4. 实测证据（2026-12-24）

- 基线手汇夹具（位置无关，无绝对地址引用）：
  - `--fixture hello`：`HELLO_LINUX_ABI_ELF` PASS，`exit(0)`。
  - `--fixture file`：`LINUX_FD_READ_OK` PASS。
  - `--fixture sys`：串口 `[lx] nr=` 共 43 条，覆盖 brk/mmap2/munmap/open/fstat/stat/access/
    getcwd/clock_gettime/gettimeofday/uname/getrandom/set_thread_area/set_tid_address/
    rt_sigaction/rt_sigprocmask/ioctl/fcntl/poll/socket/writev；早期标记因 80x25 滚动未留存屏幕，
    以串口 breadcrumb 为准。
- 宿主静态 glibc i386 夹具（`tests/host_fixtures/ig.elf`，14 条 IRELATIVE）：
  串口 `[ELF] IREL count=0000000e`，第一条解析器 `res=02418910` 被进入；随后内核 #GP。

## 5. 遗留阻塞（打通 main 之前必须先解决）

**静态非 PIE 镜像的绝对地址未被重定位。** 当前加载器把 ET_EXEC 段滑动到 PDE9，但
ig.elf / links.elf 这类静态 glibc 非 PIE 二进制内保存的是链接期绝对 VA（如解析器内
`mov $0x80f0be0,%ecx`），二进制自身不含 R_386_RELATIVE 重定位项（`readelf -r` 仅 IRELATIVE），
滑动后这些立即数指向未映射地址。解析器进入后即 #GP/缺页，main 尚未到达。

可选方向（需父线/架构决策，本线不擅自动）：
1. 把静态非 PIE 段映射到链接基址 `0x08048000`（需把用户页表覆盖扩到该区间）；
2. 改用静态 PIE 构建（relocatable base 0，绝对引用经 GOT/RELATIVE 修复）；
3. 若保留滑动加载，需对镜像内绝对地址做 load-bias 修复（缺 RELATIVE 项时无法静态识别哪些字是地址）。

次要待解：ring0 调 in-image IFUNC 解析器是否缺少用户栈/段上下文（`dl_call_array` 既有惯例
是否等价）；可按父线建议改为用户态 trampoline 逐条调用 resolver。

## 6. 2026-12-24 晚追加：Links 2.30 静态 musl i386 端到端 `links -dump /TEST.HTML` PASS

探针：`tests/links_probe.py --iso kernel_v25/catos.iso --elf links-musl.elf --disk-name links-musl.elf`
（links-port 线提供 812,188 B ET_EXEC、0 重定位的 musl 构建），屏幕输出标题/段落/实体/链接/表格，`exit(0)`。
本轮为打通 main 追加的修复（均在 task.c / task.h）：

- **ET_EXEC 不再滑动**：PT_LOAD 按链接基址（0x08048000 起，PDE 32/33）映射；ET_DYN 仍重基到 USER_EXT_BASE。
- **set_thread_area(243) 返回 entry_number=6**（原返回 3 → musl 自算 selector `(3<<3)|3 = 0x1b` =
  CatOS ring3 代码段，base=0 → `mov %gs:0,%eax` 缺页 cr2=0）。Linux i386 约定 GDT 6..8 为 TLS，
  6 即我们的 SEL_TLS(0x33)；非 6 返回 -EINVAL。
- **prlimit64(340) / getrlimit(75)(191)**：返回固定合理 rlimit（STACK 8 MiB、NOFILE 1024/4096、其余无限）。
- **pipe(42) / pipe2(331)**：每任务 4 个 256 B 环形小缓冲 + 双 fd；read 空返回 -EAGAIN。
- **mkdir(39)/mkdirat(296)/chmod(15)/fchmodat(306)**：返回 0（Links 配置目录 `/bin/.links` 假成功）。
- **stat64 结构布局修正**：改为 i386 Linux `struct stat64` 120 B 布局（st_mode@16、st_size@44、st_ino@112…），
  原 64 B 布局把 st_mode 写在偏移 8，Links 判定既非 S_IFDIR 也非 S_IFREG → "Unknown file type" exit 1。
- 未验证：`links-musl-pie.elf`（ET_DYN，16010 条 RELATIVE）尚未跑；`-dump http://` 网络路径未测。

## 7. 2026-12-25 追加：初始栈 frame 计数修复 + PIE 本地 dump PASS

### 7.1 初始栈 argv frame 少算 1 个 dword（根因，已实测修复）
`ce_load_into` Linux 分支初始栈 frame 词数旧公式 `an + 2 + 2*naux`，漏算 envp NULL 那 1 个 word。
实际需要：argc(1) + argv(an) + argv NULL(1) + envp NULL(1) + auxv(2·naux) = **an + 3 + 2·naux** words。
旧公式少 1 word，最后一条 auxv（AT_NULL 的 val=0）越界写 4 字节，覆盖最长 argv 串首字节：
短参 `/TEST.HTML` 落在对齐间隙无害 → PASS；长参（32 个 A / URL 32+ 字符 / PIE argv[0] 长 23）越界 dword 正好压到 argv 首 3 字节 → 首字节为 0 → `u=""` →
"URL expected after -dump" / "Unknown option?" exit(3)。三个现象（长参数、URL、PIE）全部吻合。

修复：字符串先从 `USER_STACK_TOP-0x10` 向下放置；frame 留在其下方，`need_words = an + 3u + naux*2u`，
`usp = (sp - need_words*4u - 16u) & ~15u`（16B 余量 + 16B 对齐）。

### 7.2 本轮实测（2026-12-25 ISO，证据 `artifacts/linux-elf/20261225-*`）
- `links-musl.elf -dump /TEST.HTML`：标题/段落/实体/表格渲染，`exit(0)`，**PASS**（`20261225-links-local/`）。
- `links-musl-pie.elf -dump /TEST.HTML`（ET_DYN，16010 RELATIVE）：同页面渲染，`exit(0)`，**PASS**（`20261225-links-pie/`）；
  此前 PIE 的 "URL expected after -dump" 即同一 argv 越界，frame 计数修复后通过。
- 基线夹具回归：`hello` PASS（`HELLO_LINUX_ABI_ELF` exit(0)）、`file` PASS（`LINUX_FD_READ_OK` exit(0)）、
  `sys` 与基线一致（屏幕 80×25 滚动冲掉早期标记，后期 OK 标记 + exit(0) 与 `20261224-l3-exec/sys` 屏显相同，属探针取屏限制，非回归）。

### 7.3 网络 HTTP 路径（仍阻塞，未通）
`socket/connect/sendto/recvfrom` 已分派，read/write/close 对 socket fd 路由；`getsockopt` 写零 optval/optlen；
poll/select 按 TCP 状态回写就绪位。slirp DHCP 正常（10.0.2.15 / gw 10.0.2.2），`connect` 报 ESTABLISHED（`net_tcp_connect` 返回 0），
但 Links 进入 `select`/`clock_gettime` 紧循环，**始终未发出 sendto/write**（无 HTTP 请求发出，未收到页面）。
待定位：① connect 返回值/errno 语义（非阻塞 socket 下是否应返 -EINPROGRESS 让 Links 等 write 就绪，而非阻塞到 ESTABLISHED 后直走 `connected()`）；
② select 回写用户 fdset 的可写/可读位是否与 Links `threads[]` 索引一致；③ fd 号 3/5 与 `lx_fd_slot` 槽位映射；④ getsockopt 后 Links 是否读到 optval=0。
详见 `artifacts/linux-elf/20261225-links-http/NOTES.md`。

