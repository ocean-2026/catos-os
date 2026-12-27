# 客态前移盘点：L3 POSIX 语义项（v298-efficiency）

- 基线 main：`620e469d`；分支 `feat/v298-efficiency`（未合 main、未 push）。
- 范围：把原本只能进 QEMU 客态回归的 POSIX/L3 int0x80 语义项，逐项盘点能否先在
  宿主 harness 上前移验证；标注「可宿主前移」与「留客态」。
- 涉及代码：`kernel_v25/src/task.c` 的 Linux i386 int 0x80 分派（`linux_syscall_dispatch`），
  fd 槽位表 `lx_*`；CE 64 槽 ABI（`include/ce_abi.h`）不含这些 POSIX 接口。
- 可用宿主 harness 形态（现状）：
  - `tests/host_shim.c` + `gcc -DCC_HOST`：宿主真实文件系统支撑的 CE 应用构建/运行；
  - `tests/ce_sim.py`：指令集级 Python 模拟器，只建模 CE 64 槽 API 表，**不建模 L3 ABI**；
  - `tests/ce_native32.c`：32 位原生 .ce 运行器，CE API thunk；
  - `tests/host/*.c`：宿主 gcc 直编的纯算法/加密单测；
  - L3 ELF 探针（`tests/elf_host_probe.py` / `tests/links_probe.py` / `linux_elf_probe.py`）：
    **必须 QEMU**，ring3 ELF + int0x80 + 真实 NIC/控制台。

判据：只依赖内核内纯数据结构/位运算/记账逻辑、后端可注入 fake 的项 → 可宿主前移；
依赖真实 NIC、控制台帧缓冲、跨任务阻塞唤醒、ring3 并发交错的项 → 留客态。

## 盘点表

| # | 项（Linux nr） | 现状（本树代码事实） | 可宿主前移部分 | 留客态部分 | 建议 harness 形态 |
|---|---|---|---|---|---|
| 1 | **dup / dup2 / dup3 别名**（41 / 63 / 330） | 已实现：`lx_copy_slot` 拷贝 used/wr/sock/pipe/pidx/off/path 元数据；`lx_close_slot` 里 socket 别名在末引用（其余槽无同名 socket）才 `net_tcp_reset()`，管道 peer 末引用才释放缓冲（task.c:2049-2055）。 | 槽位元数据拷贝一致性、两槽读写同源、close 原槽不影响别名、pipe buffer 最后引用才释放 —— 可用宿主模型先验。 | socket 别名与真实 TCP 上下文生命周期、ring3 下 dup/close 交错、CLOEXEC 标志（330 flags 当前忽略）。 | -m32 freestanding C 单测（仿 `tests/host/*.c`），task 槽数组 + fake 后端注入；不触 NIC。 |
| 2 | **select / poll 就绪判定**（142 / 82 / 168） | 已实现：socket 可读 = 接收缓冲非空或对端 FIN/半关闭（EOF），可写 = TCP active；管道读端按余量、写端按容量回写就绪；非就绪位清出 fdset；返回就绪数。未用槽/普通文件槽不报告就绪；**timeout 参数未消费**；poll 限 nfds ≤16。 | fdset 位置位/清位/计数、就绪布尔组合、nfds 边界校验 —— 喂 fake 状态表（rd/wr 布尔）即可在宿主断言回写。 | 真实 NIC rxlen/active 轮询、阻塞与超时唤醒、与 Links `threads[]` 索引对齐、文件/管道就绪源。 | 宿主纯函数 harness：fake fds 状态表 + 位掩码输入，断言输出掩码与计数。 |
| 3 | **sendmsg / recvmsg iovec**（370 / 372） | **ENOSYS**（task.c:2506-2508 与 socketpair/accept4 同组桩）。 | 尚未实现；msghdr/iov 解析循环可参照 readv/writev 先在宿主模型上做设计与字段布局校验；落地后 iov 拷贝段可宿主 harness 化。 | 真实 socket 报文边界、辅助控制 Ancillary data（SCM_RIGHTS 等）、带外数据。 | 实现后补：先宿主 iov 解析单测，报文语义留 QEMU。 |
| 4 | **writev / readv 分散聚集 IO**（146 / 145） | 已实现：iovcnt ≤16，零长 iov 跳过，部分写/读中断累计总量；fd 1/2 走 VGA；socket 槽走 EBADF；单条 iov 上限 16 KiB。 | iov 遍历、边界（iovcnt 上下限）、零长跳过、部分量中断与总量记账 —— fake user buffer + fake 后端可宿主覆盖，结构与 write/read 同构。 | VGA 实际帧缓冲输出、文件系统真实落盘、socket 后端行为。 | -m32 freestanding 或 ce_sim 扩展 fake 后端；VGA/FS 后端留客态回归。 |
| 5 | **EOF=0 映射**（read 返 0 语义） | 文件读 EOF：`fs_read_at` 返回 0 → read 返 0（已覆盖）。**LX 管道**：写端关闭置 `open_w=0` 并唤醒等待读者；读端排干后 read 返 0（EOF）；read 就绪位按缓冲余量，EOF 由 read 返回 0 表达。 | 管道槽位 + open_w 标志状态机（close → EOF 迁移、排干后返 0）可宿主模型先验；文件 EOF 路径已有 file fixture 覆盖。 | 跨任务管道：读端阻塞唤醒、写端退出/崩溃后的 EOF 传播、与 waitqueue 交互。 | 宿主状态机单测验标志迁移与返回值；阻塞唤醒与跨任务生命周期留 QEMU。 |

## 小结

- **可直接补宿主 harness 的前移项**：#1 槽位别名/释放规则、#2 fdset 就绪位运算、#4 iov 遍历记账、#5 管道 EOF 状态机（标志位落地后）。
- **必须留客态**：一切绑定真实 NIC、VGA 帧缓冲、跨任务阻塞唤醒、ring3 并发交错的语义。
- **登记为后续实现项**：#3 sendmsg/recvmsg（当前 ENOSYS，先设计后实现，不进本轮产物口径）。
- 本轮不改 ABI/槽位/MAX/栈/freestanding 红线；以上 harness 形态均为后续建议，本轮未新增探针代码。
