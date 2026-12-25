# Links 2.30 → CatOS Linux-ABI 缺口报告（2026-12-24）

- 线：`feat/links-port-1224`（基线 `297d8e1c`）
- 目标：把 Links 2.30 静态 i386 二进制打进 CatOS，用 `links -dump` 做探针，产出
  内核 syscall / 加载器缺口清单。本线**不改内核**；下列缺口转交 linux-elf-l3 线。
- 结论先行：
  - **第一轮（glibc 静态）**：二进制已构建并注入种子盘，但被 ELF 加载器在进入
    用户态之前拒绝（`spawn fail=-8`）。阻塞点是加载器不支持
    `R_386_IRELATIVE` 重定位，尚未到达任何 Linux syscall。
  - **第二轮（musl 路径，见 §7）**：自构建 i386 musl 工具链，出了两个二进制——
    非 PIE 静态 `links-musl.elf`（无任何重定位、无 PT_TLS、812 KiB）和 PIE
    `links-musl-pie.elf`（ET_DYN、16010 条 `R_386_RELATIVE`、0 IRELATIVE、
    947 KiB）。两者都**仍未进入 main、未触达任何 syscall**，但卡在两个新的
    加载器缺口上（见 §7.4 / §7.5）：非 PIE ET_EXEC 的绝对地址重基问题，以及
    PIE 重定位表 128 条上限。l3 线已落地 IRELATIVE resolver / PT_TLS / syscall
    扩面（`d88a0d2d`、`b45b4b28`），本线已用其补丁做过测试合并（未提交跨线改动）。

## 1. 复现与产物

### 1.1 源码
- 上游：`https://links.twibright.com/download/links-2.30.tar.bz2`（HTTP 200，6,569,493 B）
- sha256：`c4631c6b5a11527cdc3cb7872fc23b7f2b25c2b021d596be410dadb40315f166`
- 清单：`tools/links/SHA256SUMS`；下载/校验：`tools/links/fetch.sh`
- 解包目录：`third_party/links/links-2.30/`（tarball 与解压树不入 git，可复现）

### 1.2 构建（宿主 Ubuntu 22.04 / gcc 11.4，32 位静态 glibc）
- 工具链：`gcc -m32 -static`（`gcc-multilib` + `libc6-dev-i386`）。
  **musl-tools 在本宿主只带 x86_64 crt，`musl-gcc -m32` 缺 i386 crt1.o/crti.o，无法出 32 位
  静态二进制**，故按任务预案退回 glibc 静态链接（差异见 §6）。
- 配置：`--without-ssl --without-zlib --without-bzip2 --without-x --without-fb
  --without-directfb --without-svgalib --without-pmshell --without-windows
  --without-atheos --without-haiku --without-grx --without-gpm --without-libjpeg
  --without-libtiff --without-librsvg`；`-Os -fno-stack-protector`。
- 瘦身：`tools/links/trim_intl.py` 把内嵌的 33 语言 UI 翻译表裁到仅 English（`language.inc`
  只留 `translation_english`，`N_LANGUAGES 33→1`），否则静态 ELF 超过内核 2 MiB 文件上限。
- 一键脚本：`tools/links/build_links.sh`（fetch → trim → configure → make → strip → 落盘）。

### 1.3 二进制标识（`kernel_v25/extapp/bin/links.elf`）
| 项 | 值 |
|---|---|
| 格式 | ELF32, EXEC (ET_EXEC), EM_386, statically linked, stripped |
| 入口 | `0x08049a90` |
| 程序头 | 8（≤ 内核 `ELF_MAX_PHDR=16`） |
| 节头 | 27（≤ 内核上限 32） |
| 大小 | 1,816,980 B（内核 `ELF_MAX_FILE = USER_EXT_SIZE/2 = 2,097,152 B`，余 280,172 B） |
| sha256 | `b54d5dda877f6f4a5e6631d7ffb2779544c9e701f3eb39bed9af748771dcd8be` |
| INTERP | 无（`readelf -l` 无 PT_INTERP，符合静态二进制预期） |
| 虚拟跨度 | min `0x08048000` → RW 段末 `0x08229884`，跨度 ≈1.93 MiB，落入重定位后
  `USER_EXT_BASE 0x2400000` 起的 4 MiB 扩展 arena（`< 0x2800000`），arena 容量可行 |
| 重定位 | 仅 `.rel.plt`，**23 条全部 `R_386_IRELATIVE`（类型 37）** |
| 证据 | `artifacts/links/20261224/links.elf.readelf-{h,l,r}.txt`、
  `links.unstripped.symtab.txt`（未裁剪符号表，含下列 syscall 包装器证据） |

### 1.4 客态探针
- 脚本：`tests/links_probe.py`（复用 `linux_elf_probe.py` 的 FatImage 播种 + `qemu_driver`）。
- 种子盘：内置 `gen_builtin` 文件 + `/bin/links.elf` + 根目录 `/TEST.HTML`（标题/段落/实体/链接/表格）。
- 命令（guest shell）：`/bin/links.elf -dump /TEST.HTML`
- 实测屏幕（`screen.txt`）：
  ```
  system@catos:/$ /bin/links.elf -dump /TEST.HTML run: cannot load '//bin/links.elf' (-8)
  system@catos:/$
  ```
- 串口（`serial.txt`）：`[CE] spawn fail=-8 //bin/links.elf`
  （`//bin/...` 是 shell 拼路径的显示双斜杠，不是失败原因。）
- 探针未触达 Links 主体，无 dump 文本，进程未进入 `exit(0)`。

## 2. P0 阻塞：加载器拒绝 R_386_IRELATIVE（必须先修）

### 2.1 现象与证据链
- 内核加载路径 `spawn_load_elf()`（`kernel_v25/src/task.c:3264`）→ `elf_apply_relocs()`
  （`task.c:3199`）→ 逐条 REL 调用 `dl_reloc_apply()`（`kernel_v25/src/dl.c:92`）。
- `dl.c:101-117` 仅接受：`R_386_32(1)`、`GLOB_DAT(6)`、`JMP_SLOT(7)`、`PC32(2)`、
  `RELATIVE(8)`；其余类型落到 `default: return DL_ERR_RELOC`。
- `task.c:3256-3258`：`dl_reloc_apply() != DL_OK` → 返回 `-8`，经 `[CE] spawn fail=-8` 上报。
- 本二进制 `.rel.plt` 的 23 条全是 `R_386_IRELATIVE(37)`（IFUNC，GOT 槽指向 glibc 的
  `memcpy/memset/memmove/strcmp/strlen/...` 运行时解析器），加载器不识别 → `-8`。

### 2.2 这不是 Links 专属问题
- 旁证夹具：`/tmp` 编译的最小 glibc 静态 i386 hello（仅 `write(1,...)` + `return`），
  `readelf -r` 同样有 **14 条 `R_386_IRELATIVE`**。证据 `artifacts/links/20261224/
  glibc-hello-g.relocs.txt`。
- 结论：**当前加载器无法加载任何静态 glibc i386 二进制**（glibc x86-32 用 IFUNC 选优内建
  函数）。在打通 IRELATIVE 之前，linux-elf 线只能跑手工汇编、无重定位的 fixture（如
  `gen_lxhello.py`/`gen_lxfile.py`）。

### 2.3 期望行为（供 L3 实现参考）
- `R_386_IRELATIVE`（ELF 类型 37）：符号索引为 0，槽内 addend 是 IFUNC 解析器函数地址。
  加载器需在重定位阶段：取出 `base + addend`（解析器 VA），在**当前任务地址空间内调用该
  解析器**（解析器原型 `void *resolver(void)`，返回选中的实现函数地址），把返回值写入 GOT 槽。
- 注意事项：
  - 解析器是 ring3 代码，需在 ELF 映射完成、栈/堆就绪后、跳转 `e_entry` 之前调用；
  - x86-32 IFUNC 解析器通常只读 CPU feature 位返回默认实现，CatOS 尚无 CPUID/AT_HWCAP 时
    可先让解析器按默认路径走；若短期不调用解析器，退化为“槽内写默认实现地址”需要内核知道
    每个内建函数的默认 impl，代价更高，建议直接支持 resolver 调用；
  - 同步确认 `R_386_JMP_SLOT(7)` 对无 dynsym 的静态镜像的处理（本镜像无 `SHT_DYNSYM`）。

## 3. 加载器 / ABI 层面的其它观察（非 syscall，但影响 glibc 启动）

| # | 项 | 现状（基线 297d8e1c） | 对 Links / glibc 的影响 | 建议 |
|---|---|---|---|---|
| A1 | TLS / 线程局部存储 | 加载器未识别 `PT_TLS` 段（本镜像：vaddr `0x081ea0a4`，tdata 0x14 / tbss 0x40），也未设置 TLS；glibc 启动需 `set_thread_area(243)` 指向 TLS 块 | `__libc_setup_tls` 拿不到 TLS，errno/线程变量无法初始化 | 加载器按 PT_TLS 拷贝 tdata、零填 tbss，提供 TLS 块并 `set_thread_area(243)`；或先内建最小 TLS 注册 |
| A1b | RELRO / 栈权限 | 镜像带 `PT_GNU_RELRO`（需重定位后改只读）与 `GNU_STACK` RW（非可执行栈）；加载器当前统一按映射页权限处理，未做 RELRO 收口 / 栈 NX | 不阻塞启动，但安全性与 glibc 预期不符；RELRO 段当前可写 | 重定位完成后把 GNU_RELRO 段改只读；栈页置 NX（低优先） |
| A2 | 初始栈 auxv | SysV 栈只给 `argc/argv/NULL/envp=NULL/AT_NULL`（`task.c:4427-4436`），无 auxv 条目 | glibc 读 `AT_PHDR/AT_PHENT/AT_PHNUM/AT_ENTRY/AT_HWCAP` 可能缺失；`getenv("LANG")` 环境为空（可接受，回落 English） | 至少补 `AT_PHDR/AT_PHENT/AT_PHNUM/AT_ENTRY/AT_PAGESZ/AT_CLKTCK`；envp 可留空 |
| A3 | 堆 | 仅 `brk(45)`  bump，`USER_HEAP_MAX=2.75 MiB`；无 mmap | glibc `malloc` 大块分配、Links 缓存/HTML 树可能超过 brk 堆；`decide_maybe_mmap` 路径需要 `mmap2` | 见 S 表 mmap2；堆上限/arena 容量需随浏览器类应用评估 |
| A4 | fd 表 | 固定 4 槽（fd 3..6），无 `openat`、无 `dup2` | Links 同时打开 HTML/CSS/缓存/下载/连接 >4 文件时会 `EMFILE(-24)`；标准输入输出重定向需要 `dup2` | 扩 fd 表或动态分配；补 `openat(295)`、`dup2(63)` |
| A5 | 进程标识 | `getpid(20)` 返回 tid，`getppid(64)=0`，`getuid/gid/euid/egid` 返回 `t->uid` | 基本可用；glibc 不强制 | 低优先 |
| A6 | 路径解析 | `open(5)` 只读/写/O_TRUNC；无 `stat64/lstat64/openat` | Links 判断文件存在/大小/目录、读 `/etc/passwd`（getpwuid）会失败 | 见 S 表 |

## 4. S 表：缺失 syscall 清单（按优先级）

编号对照 `asm/unistd_32.h`（已在宿主 `/usr/include/x86_64-linux-gnu/asm/unistd_32.h`
核对）。“包装器证据”来自 `links.unstripped.symtab.txt`（静态链接进镜像的 glibc 符号）。
“触发点”为 glibc 启动或 Links `-dump` 本地文件路径；网络类为后续 HTTP 探针需要。

### P0 — glibc 启动即触发（不通则 main 进不去）
| syscall nr | 名称 | 包装器证据（符号表） | 触发点 | 期望行为 |
|---|---|---|---|---|
| 243 | `set_thread_area` | （glibc TLS 启动路径，raw syscall） | `__libc_setup_tls` 注册 TLS 段 | 把用户态 TLS 指针写入线程描述符，返回 0 |
| 258 | `set_tid_address` | （glibc 启动） | 线程 TID 地址注册，供 futex 死亡通知 | 入参为用户态地址，返回当前 TID |
| 192 | `mmap2` | `__mmap`、`decide_maybe_mmap` | 栈/TLS/大块 malloc、可加载段 | 匿名可读写映射，返回 VA；配合 `munmap(91)`、`mprotect(125)` |
| 91 | `munmap` | `__munmap` | 释放映射 | 按地址/长度解除映射，返回 0 |
| 125 | `mprotect` | `__mprotect` | 改页权限 | 按 prot 改权限，返回 0 |
| 265 | `clock_gettime` | `__clock_gettime` / `__clock_gettime64` | 启动计时、超时判断 | 返回单调/实时时间；无 RTC 时可回落固定值 |
| 78 | `gettimeofday` | `__gettimeofday` | 时间戳/连接超时 | 填 timeval，返回 0 |
| 122 | `uname` | `__uname`、`__gethostname` | 系统信息/hostname | 填 utsname，返回 0 |
| 174 | `rt_sigaction` | `__sigaction` | glibc 信号安装（SIGPIPE/INT/…） | 安装处理器，返回 0；未实现信号投递时至少返回 0 不报错 |
| 175 | `rt_sigprocmask` | （glibc 阻塞信号） | 屏蔽/解锁信号 | 返回 0 |
| 54 | `ioctl` | `__ioctl`、`__tcgetattr`、`__tcsetattr`、`__isatty` | 终端查询/控制（-dump 下可能走 stdout，但 glibc 初始化会探测 tty） | 至少对 tty 相关 ioctl 返回合理默认；未知 ioctl 返回 -ENOTTY |
| 197 | `fstat64` | `__fstat64` | 探测 fd 0/1/2 与打开文件类型/大小 | 填 stat64，返回 0 |
| 183 | `getcwd` | `__getcwd` | 取当前目录 | 填 cwd，返回长度 |
| 140 | `_llseek`（lseek64） | `__lseek64` | 64 位偏移定位 | 按 whence 定位，返回偏移 |

### P1 — 本地文件 `-dump` 路径需要
| syscall nr | 名称 | 包装器证据 | 触发点 | 期望行为 |
|---|---|---|---|---|
| 195 | `stat64` | `__stat64` | 判断文件存在/大小/类型 | 填 stat64，不存在返回 -ENOENT |
| 196 | `lstat64` | `__lstat64` | 符号链接/目录判断 | 同上 |
| 295 | `openat` | （glibc 相对路径打开） | 相对目录打开文件 | 按 dirfd + 路径打开，返回 fd |
| 55 | `fcntl` | `__fcntl` | fd 标志/复制 | 支持 F_GETFD/F_SETFD/F_DUPFD |
| 41 | `dup` / 63 `dup2` | `__dup`、`__dup2` | 标准句柄重定向 | 复制 fd，返回新 fd |
| 42 | `pipe` | `__pipe` | 内部管道/后台下载 | 创建管道，返回两端 fd |
| 33 | `access` | `__access` | 文件可访问性检查 | 按 mode 返回 0/-EACCES |
| 10 | `unlink` / 39 `mkdir` / 40 `rmdir` / 38 `rename` | `__unlink`、`__mkdir` | 缓存/临时文件管理（-dump 本地可能少用） | 常规文件操作 |
| 85 | `readlink` | `__readlink` | 符号链接解析 | 填链接路径 |
| 163 | `mremap` | `__mremap` | 大块重定位 | 移动/扩展映射 |
| 168 | `poll` / 82 `select` | `__poll`、`__select` | 连接/超时等待 | 等待 fd 集，返回就绪数 |
| 162 | `nanosleep` | （定时器/退避） | 短暂休眠 | 按时间休眠，剩余时间回填 |
| 158 | `sched_yield` | `__sched_yield` | 主动让出 | 返回 0 |
| 116 | `sysinfo` | `__sysinfo` | 内存/负载信息 | 填 sysinfo，返回 0 |
| 118 | `fsync` / 148 `fdatasync` | （写缓存） | 落盘 | 返回 0 |

### P2 — 网络 HTTP 探针（`links -dump http://...`）需要
> x86-32 glibc 不直接调 `socket/connect` 等独立号，全部经 **`socketcall(102)`** 多路复用。
| syscall nr | 名称 | 子功能（socketcall arg1） | 包装器证据 | 期望行为 |
|---|---|---|---|---|
| 102 | `socketcall` | `SOCKET(1)` | `__socket` | 创建 AF_INET/TCP 套接字，返回 fd |
| 102 | `socketcall` | `CONNECT(3)` | `__connect` | 连接宿主:80，成功返回 0 |
| 102 | `socketcall` | `SENDTO(6)` | `__sendto`、`__sendmsg` | 发 HTTP GET 请求 |
| 102 | `socketcall` | `RECVFROM(7)` | `__recvfrom`、`__recvmsg` | 收响应体/头 |
| 102 | `socketcall` | `SETSOCKOPT(14)` | `__setsockopt` | TCP 选项/超时 |
| 102 | `socketcall` | `GETSOCKOPT(15)` | `__getsockopt` | 取套接字选项 |
| 102 | `socketcall` | `BIND(2)`/`LISTEN(4)`/`ACCEPT(5)`/`SHUTDOWN(13)` | `__bind`/`__listen`/`accept`/`__close_socket` | 服务端/关闭链路（探针暂不需要） |
| 102 | `socketcall` | `SOCKETPAIR(8)` | （本地内部通道） | 可选 |
| — | 地址解析 | （getaddrinfo 经文件 `/etc/hosts` 或 DNS；当前无 resolver syscall） | `getaddrinfo` 路径 | 短期探针可直连 IP（`http://10.0.2.2/...`），跳过 DNS |

### 现状已实现（基线，供对照，避免误报）
`exit(1)`、`exit_group(252)`、`read(3)`、`write(4)`、`open(5)`、`close(6)`、`lseek(19)`、
`time(13)`、`getpid(20)`、`getuid(24)`、`getgid(47)`、`geteuid(49)`、`getegid(50)`、
`brk(45)`、`getppid(64)`。未知号当前返回 `-38 ENOSYS`。

## 7. 第二轮：musl 工具链与两个 musl 二进制（2026-12-24 晚）

### 7.1 musl 工具链（自构建，i386 静态）
- 上游 musl release tarball 当日不可达（musl.libc.org 404/503），改用 GitHub 镜像
  `https://github.com/esmil/musl`，钉住 commit `194f9cf93da8ae62491b7386edf481ea8565ae4e`
  （`tools/links/build_musl.sh` 记录）。**非 release 1.2.x tarball，无官方 sha256**，
  复现以 commit 为准。
- 配置：`./configure --target=i386-linux-musl --prefix=third_party/musl-i386
  --disable-shared CC="gcc -m32"`；`make -j1`（`-j2` 在本机 OOM 被 SIGKILL 137），
  `make install` 产出 `lib/libc.a`（1,749,366 B）+ `crt1.o/crti.o/crtn.o/Scrt1.o` +
  全套头文件。
- 驱动包装：`tools/links/musl-i386-gcc`（非 PIE，crt1.o）、
  `tools/links/musl-i386-pie-gcc`（PIE，Scrt1.o + `-pie -fPIE`）。
- 宿主前置：`sudo apt-get install -y gcc-multilib libc6-dev-i386`（会话间会被环境重置，
  重跑前需重装；缺时报 `bits/libc-header-start.h` 缺失 / `cannot find crt1.o`）。

### 7.2 产物 A：`links-musl.elf`（musl 非 PIE 静态）
路径 `kernel_v25/extapp/bin/links-musl.elf`，证据
`artifacts/links/20261224/links-musl.elf.*`。

| 项 | 值 |
|---|---|
| 格式 | ELF32 **ET_EXEC**, EM_386, statically linked, stripped |
| 入口 | `0x08049139` |
| 程序头 / 节头 | 7（≤16）/ 14（≤32） |
| 大小 | 812,188 B（< 1 MiB，远低于 2 MiB 文件上限） |
| sha256 | `491d7b5b32845ceccfac944ee5a6aa7363ea98394f5fe533ce1fc3f802ff1da8` |
| INTERP / PT_TLS | 无 / 无 |
| 重定位 | **`readelf -r`：There are no relocations in this file**（0 条，无 IRELATIVE） |

### 7.3 产物 B：`links-musl-pie.elf`（musl PIE / ET_DYN）
路径 `kernel_v25/extapp/bin/links-musl-pie.elf`，证据
`artifacts/links/20261224/links-musl-pie.elf.*`。

| 项 | 值 |
|---|---|
| 格式 | ELF32 **ET_DYN**（PIE）, EM_386, stripped |
| 入口 | `0x00020139` |
| 程序头 / 节头 | 11（≤16）/ 20（≤32） |
| 大小 | 947,620 B（< 1 MiB） |
| sha256 | `8fe902058402d48843626bd2f7845ca9bebb76b60ecaa6d075db1c02c62f074e` |
| 重定位 | `.rel.dyn` **16010 条 `R_386_RELATIVE(8)`**，0 IRELATIVE |
| PT_TLS | 无 |
| PT_INTERP | 有（`/lib/ld-linux.so.2`，gcc `-pie` 默认带出；内核加载器只处理 PT_LOAD，忽略 INTERP） |

### 7.4 客态结果：非 PIE musl 卡在 **ET_EXEC 重基绝对地址缺口**（新 P0）
> 状态更新（2026-12-25）：e356737f / 597145ff 已按链接基址加载修复，非 PIE
> `links-musl.elf` 客态 PASS；实测见 §8.1。
分别在**基线内核**与**合入 l3 补丁的内核**上跑 `tests/links_probe.py`（种子盘
`/bin/links-musl.elf -dump /TEST.HTML`），两次故障现场完全一致：

```
[CE] spawn pid=1 //bin/links-musl.elf
[intr] exc page fault
int=0e err=7 eip=02457851 cr2=0813178c cr3=036a2000 cs=1b efl=246
eax=0813178c ecx=0 edx=023fffdc ebx=024c3000 ebp=0 esi=023fffb4 edi=023fff60 esp=01328b74
```

- 证据目录：`artifacts/links/20261224/baseline-musl/`、`.../l3-musl/`（screen/serial）。
- 反汇编故障指令（链接态 vaddr `0x0809f851`）：
  ```
  809f84b: mov $0x813178c,%eax
  809f851: mov %esi,(%eax)      # 写 baked 绝对地址 0x0813178c
  ```
- 根因：加载器 `spawn_load_elf()`（`task.c` ELF 路径）把 ET_EXEC 的最低页重基到
  `USER_EXT_BASE 0x2400000`（`base = USER_EXT_BASE - (min_va & ~0xFFF)`，
  task.c:3654-3664），段映射到扩展 arena；但**静态 ET_EXEC 代码里的全局变量引用是
  链接态绝对地址（0x0804xxxx）**，镜像内没有可重定位项，加载器也没有按 delta 修正这些
  绝对指针。`0x0813178c` 落在链接态 RW/bss 段内、未被映射到 arena → 用户态写只读/未映射
  页，`err=7`（P=1 写 U=1）#PF。
- 关键点：这与 IRELATIVE 无关（musl 二进制已无重定位）；即使 l3 补完 IRELATIVE/TLS/syscall，
  **只要加载器把静态 ET_EXEC 重基到 arena 而不改绝对地址，任何静态 C 编译的 ELF 都会在
  启动早期同样 #PF**。现有能跑的探针（`hello.elf` 等）都是手工汇编、ET_DYN 或地址已按
  目标排布。
- 期望行为（供加载器线参考，二选一）：
  1. **ET_EXEC 按链接态 vaddr 加载**：把 ring3 页表窗口扩到覆盖 `0x08048000` 一带，
     PT_LOAD 直接映射到 `p_vaddr`，不做重基（标准 Linux 对 ET_EXEC 的做法）；或
  2. 仅当镜像为 ET_DYN/PIE 时才重基到 arena；ET_EXEC 保持链接态地址。
  - 注意方案 1 需要确认 `0x08048000` 区间在 ring3 可达页表内，当前用户窗口只有
    `USER_IMAGE_BASE 0x2000000 .. USER_EXT_END 0x2800000`（PDE 9）。

### 7.5 客态结果：PIE musl 卡在 **重定位表 128 条上限**（新 P0）
> 状态更新（2026-12-25）：597145ff 已做 PIE 重定位分块；PIE 版能加载 / 重定位 /
> TLS 就绪并干净退出，但尾随 URL 未送达，实测见 §8.2。
在合入 l3 补丁的内核上跑 `/bin/links-pie.elf -dump /TEST.HTML`：

```
[CE] spawn fail=-5 //bin/links-pie.elf
```

- 证据目录：`artifacts/links/20261224/l3-pie/`（serial）。
- 根因：`elf_apply_relocs()`（`task.c:3603`）对每个 `SHT_REL` 段硬编码
  `if (n == 0 || n > 128) return -5;`，`relbuf[256]`（128 条 REL）、
  `dynsym_buf[128]`。PIE 的 `.rel.dyn` 有 **16010 条 `R_386_RELATIVE`**，远超 128 →
  直接 `-5`。段范围本身在 arena 内（RW 段末 `0x10a97c`，重基后 `0x250a97c < 0x2800000`），
  不是越界拒绝。
- 期望行为：把 REL 条数 / 缓冲改为按镜像大小动态分配（或提到数千~数万条量级），并核对
  `R_386_RELATIVE(8)` 的批量重定位在大表下正确（`dl_reloc_apply` 按 `base + addend` 写槽）。
  另需确认 `R_386_RELATIVE` 无符号索引、addend 取自槽内现状（PIE 惯例）。

### 7.6 l3 线落地复核（只读观察，未改其代码）
- l3 worktree 基线之上两个提交：`d88a0d2d`（L3 syscall 扩面 + PDE10 匿名 mmap + lxsys
  探针）、`b45b4b28`（探针重定位/opcode/可写段修正，全量退出 0 零缺页）。
- `task.c` 已见：IRELATIVE resolver 收集与跨度检查（3619/3648/3678）、`tls_apply()`
  （PT_TLS / GS_BASE）、`set_thread_area(243)`、`recvfrom(371)`、socket 选项
  365/366/361/363/373、`mmap2/mmap(192/90)`、`mprotect(125)`、`poll(168)`、`futex(240)` 等。
- 本线按授权把 `297d8e1c..HEAD` 的 `kernel_v25 tests` 导成补丁，在本 worktree `git apply`
  做测试合并、重编 iso 跑探针；**验证后已反向回退，未把跨线改动提交到本分支**。
- 即便合入 l3 补丁，§7.4 / §7.5 两个加载器缺口仍在（本次故障现场与基线一致）；l3 的
  syscall 扩面本轮**未被触达**（两个 musl 二进制都在进 main 前被加载器拦下）。

## 8. 对 l3 597145ff 的实测状态（2026-12-25）

测试合并：`git -C /home/user/wt/linux-elf-l3 diff 297d8e1c..HEAD -- kernel_v25 tests`
→ 本 worktree `git apply` → `sh build.sh iso`。l3 HEAD `597145ff`（前序
`e356737f` WIP：ET_EXEC 链接基址加载 + PIE 重定位分块 + GS/TLS 选择器；
`d199f8d1` IRELATIVE/PT_TLS/auxv）。**内核改动验证后已反向回退，未提交进本分支。**

### 8.1 非 PIE `links-musl.elf` —— 客态 PASS（l3 证据）；本线内置镜像复测待租约
- 命令：`run /bin/links-musl.elf -dump /TEST.HTML`（l3 线 `20261224-l3-links-musl/statfix`
  证据：屏幕渲染出标题/段落/实体/链接/表格，`[CE] exited pid=1 code=0 name=links-musl`）。
- 本线已把 `links-musl.elf` 加进 `gen_builtin.py` OPTIONAL 并重编：`kernel.bin`
  2,921,780 B（+812 KiB）、ISO 13,688,832 B，`check_link_layout` OK；内置镜像上的
  客态复测因 QEMU 租约被 l3-selfhost 占用而排队，证据待落 `artifacts/links/20261225/embedded/`。
- 进入用户态后触发的 syscall 序列（l3 报告 + 串口）：
  | nr | 名称 | 结果 | 备注 |
  |---|---|---|---|
  | 243 | `set_thread_area` | ret=0 | base=0x081317c0；GS/TLS 注册 |
  | 258 | `set_tid_address` | ret=1 | TID 地址注册 |
  | 340 | `prlimit64` | **-38 ENOSYS** | 缺口；见 §8.3 |
  | — | `brk` / `mmap2` / `read` / `write` / `open` / `close` / `lseek` / `stat64` 等 | 正常 | 本地文件渲染路径跑通 |
- 结论：§7.4 ET_EXEC 重基缺口、§7.5 中阻塞非 PIE 的加载器路径在 597145ff 已打通；
  非 PIE 静态版已内置进镜像（gen_builtin OPTIONAL）。

### 8.2 PIE `links-musl-pie.elf` —— 加载/重定位/TLS 就绪，argv 未送达（未 PASS）
- 命令：`/bin/links-musl-pie.elf -dump /TEST.HTML`，证据 `artifacts/links/20261225/pie/`。
- 串口：`[CE] spawn pid=1 //bin/links-musl-pie.elf` → `[CE] exited pid=1 code=3
  name=links-musl-pie`；无 #PF、无 ENOSYS、无缺页。
- 屏幕：`URL expected after -dump`，exit(3)。
- 现象：PIE 镜像加载、16010 条 RELATIVE 分块重定位、TLS 均就绪，进程进入 Links
  `main` 并走到参数解析；但尾随 URL 未到达 `u`（`parse_options` 返回空串），
  Links 判定缺 URL 以 `RET_SYNTAX(3)` 退出。
- 待核对（加载器侧）：ET_DYN 初始栈 argc/argv 布局是否与 ET_EXEC 一致；PIE 下
  `g_argc/g_argv` 拿到的参数个数 / 指针是否正确。非 PIE 同命令 argv 正常，差异在
  镜像类型。
- 其它：`.rel.dyn` 16010 条 RELATIVE 已被分块重定位接受（未再触发 §7.5 的 128 条
  `-5`）；PIE 版暂不内置。

### 8.3 仍缺失 / 待补 syscall 与缺口
| nr | 名称 | 触发点 | 期望行为 | 状态 |
|---|---|---|---|---|
| 340 | `prlimit64` | 启动读 RLIMIT（堆/文件句柄上限） | 填 rlimit（软/硬限），返回 0；无内核限额时给宽松默认 | **ENOSYS，待补** |
| 75 | `getrlimit` | 同 rlimit 路径（32 位） | 同上 | 待核是否被 340 覆盖 |
| 343 | `getcpu` / 其它探测 | 视 libc 启动路径 | 未在本轮现场观测到；若后续出现 ENOSYS 补登 | 待观测 |
| 网络 | `socketcall(102)` / `socket(359)` / `connect(362)` / `sendto(369)` / `recvfrom(371)` | `links -dump http://...` 在线抓取 | 建 TCP 连接、收发 HTTP | 内核线进行中；本线 `-net none` 未测 |
- 注：340/75 未阻塞非 PIE 本地 `-dump`（Links 在 ENOSYS 后回落默认限额继续跑通），
  但属应补的启动期 syscall。

## 5. 未完成 / 阻塞项

1. **客态运行仍未达 main**：第一轮 glibc 卡在 IRELATIVE(-8)；第二轮两个 musl 二进制分别
   卡在 §7.4 ET_EXEC 重基绝对地址 #PF 与 §7.5 重定位表 128 条上限(-5)。均未采集到真实
   syscall 返回值 / 挂死点；S 表（§4）为静态符号 + libc 启动需求推断，编号已对照
   unistd_32.h，触发顺序需在加载器打通后由 `tests/links_probe.py` 复核。
2. **网络探针未跑**：`qemu_driver.boot` 默认 `-net none`；待 socketcall 可用后再加 e1000/slirp
   参数与宿主 HTTP 服务（参考 `tests/net_dhcp_probe.py`）。
3. **未改任何内核文件**：`task.c`/`task.h`/`posix*` 均保持基线；本线只动了 `tools/links/`、
   `tests/links_probe.py`、`kernel_v25/extapp/bin/`（构建产物）、`artifacts/links/`。
   l3 补丁仅在测试合并期间临时 apply，验证后已反向回退。
4. **工具链现状**：i386 musl 已在本线自构建（`build_musl.sh`，钉 commit `194f9cf`），
   产出非 PIE 与 PIE 两个二进制；瓶颈不在工具链体积/重定位类型，而在 §7.4/§7.5 两个加载器缺口。
   后续可选：待加载器放开 128 条上限并支持 PIE 重基后，优先用 `links-musl-pie.elf` 探针
   （ET_DYN 是加载器现有重基模型支持的形态）。

## 6. 附：关键路径
- 构建脚本：`tools/links/fetch.sh`、`tools/links/build_links.sh`（`LINKS_MODE=glibc|musl|musl-pie`）、
  `tools/links/build_musl.sh`、`tools/links/trim_intl.py`
- musl 驱动：`tools/links/musl-i386-gcc`、`tools/links/musl-i386-pie-gcc`
- 探针：`tests/links_probe.py`（`--elf/--disk-name` 可选 ELF 与盘内名）
- 证据目录：`artifacts/links/20261224/`（glibc 首轮 readelf/serial；musl 两轮
  `baseline-musl/`、`l3-musl/`、`l3-pie/` 子目录，及两个 musl ELF 的 readelf/sha256）
- 内核加载/重定位（只读对照，未改）：`kernel_v25/src/task.c` ELF 装载路径、
  `kernel_v25/src/dl.c:92`（REL 类型分派）
