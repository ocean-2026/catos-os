# CatOS Linux i386 ELF ABI 支持（L1/L2，2026-12-24）

## 背景与上游对照
官方上游 `Nothing-Left2024/CatOS-Next` 在 2026-12-22~24 完成：
- `ea7f44e` Linux ABI L1（int 0x80 按任务 ABI 分流）+ L2 ELF32 静态加载器；
- `4101440`/`a90875e`/`0aa2d6e` L3 文件描述符、路径、内存/进程/时间宽系统调用；
- `9ff66a4`~`c88222c` 64 位用户态与 ELF64 PIE 动态重定位（另一条 64 位路线）。

## 本发行版本轮落地（L1 首片 + L2）
- `task_t.abi_linux`：ET_EXEC ELF32 任务标记为 Linux ABI。
- `spawn_load_elf()`：ET_EXEC 将最低 PT_LOAD 页整体重定位到 `USER_EXT_BASE`（支持
  gcc 静态 i386 的 `0x08048000` 绝对地址），ET_DYN 仍走原 ASLR；Linux 任务构建
  i386 SysV 初始栈 `argc/argv/NULL/envp NULL/auxv AT_NULL`，CE 任务帧不变。
- `isr_syscall()`：Linux 任务按经典 i386 编号从 `ebx/ecx/edx/esi/edi/ebp` 取参，
  未知号返回 `-ENOSYS`，不触碰 CatOS syscall 槽位。
- 首批系统调用：`exit(1)/exit_group(252)/write(4)/read(3)/brk(45)/getpid(20)/
  getppid(64)/getuid,gid,euid,egid/time(13)`。

## 验证
- `tests/gen_lxhello.py` 生成 139 B 静态 ET_EXEC ELF32（`0x08048000`，int 0x80
  write+exit）；`tests/linux_elf_probe.py` 注入 `/bin/lxhello.elf` 后客态运行。
- 证据：`artifacts/linux-elf/20261224-l1l2/`，屏幕出现 `HELLO_LINUX_ABI_ELF`，
  `[task 1 'lxhello' exit(0)]`。

## 下一步
1. L3：fd 表 + open/read/write/close/lseek/fstat/mmap2/munmap（对静态 glibc/musl
   二进制逐步补齐）。
2. 浏览器目标：在 B5 语言面（剩余 include 守卫/指针/结构体对齐等）完成后，用自举
   cc 编译自研 HTML/CSS 子集浏览器（不含完整 JS 引擎），先打通 HTTP GET + HTML
   解析 + 块布局 + 滚动 + 链接；TLS/HTTPS 复用内核 curl 能力。

## L3 第一刀（2026-12-24 追加）
- `task_t` 增加 4 槽 Linux fd 表（`lx_path[4][160]`, `lx_off`, `lx_used`, `lx_wr`）；
  fd 3..6 映射 CatOS 的 `fs_read_at` / `fs_write_raw_mode`。
- 新增 `open(5)`、`close(6)`、`lseek(19, SEEK_SET/CUR)`，`read(3)`/`write(4)`
  支持 fd 表；`open` 支持只读/写、O_TRUNC，写模式首次截断后续追加。
- `tests/gen_lxfile.py`（176 B 静态 ELF32）客态执行
  `open("/TEST.TXT") → read → write(1) → close → exit(0)`，屏幕输出
  `LINUX_FD_READ_OK`；证据 `artifacts/linux-elf/20261224-l3-fd/`。
