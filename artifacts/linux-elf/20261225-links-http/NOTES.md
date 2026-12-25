# Links HTTP 探针现场（2026-12-25，仍阻塞，未通）

## 现状
- 基线：slirp 用户网 e1000，`netcfg dhcp` 正常，拿到 10.0.2.15 / gw 10.0.2.2 / dns 10.0.2.3。
- `links-musl.elf -dump http://10.0.2.2:8123/test.html`：argv 已完好（frame 计数修复后 argv[1]="-dump"、argv[2]=完整 URL），
  进入网络阶段；`socket` → `connect(10.0.2.2:8123)`，`net_tcp_connect` 返回 0（netstack 记为 ESTABLISHED）。
- 之后 Links 进入 `select(142)` + `clock_gettime(265)` 紧循环，**始终没有发出 sendto/write**（无 HTTP 请求帧），
  页面内容未取回，探针断言全部 MISSING。

## 已落地的内核侧改动（task.c / netstack.c / net.h）
- socketcall(102) 15 子调用分发；直连号 socket359/connect362/sendto369/recvfrom371；read3/write4/close6 对 socket fd 路由。
- `getsockopt`（直连 365 + socketcall 15）：向 optval 写 0、optlen 写 4（原来只返 0 不写 optval，Links 读未初始化 `err` 会误判连接错误重试）。
- poll(168)/select(82/142)：按全局 TCP `active`/`rxlen` 回写 POLLOUT/POLLIN 就绪位，非就绪位清出 fdset，返回就绪数。
- `net_tcp_active()` / `net_tcp_rxlen()` 只读访问器。

## 待定位的四个核对点（父代理提示，按优先级）
1. **connect 返回值 / errno 语义**：我们的 `net_tcp_connect` 阻塞到 ESTABLISHED 后返 0，`lx_connect` 成功返 0。
   Links `connect.c try_connect()`：`rs==0` 直走 `connected()`；`rs<0` 且 errno=EINPROGRESS/EALREADY 才注册
   write 处理器等 write 就绪。现场 select 在等 writefds=fd5 就绪，说明 Links 走的是 EINPROGRESS 分支；
   需确认我们是否应在非阻塞 socket 下先返 -EINPROGRESS，让 Links 经 select 唤醒后再走 SO_ERROR→connected_callback。
2. **select 回写用户 fdset**：确认可写/可读位是否正确写回 Links 读到的 fdset（Links 读回 writefds 非空才调 write 回调；
   若回写错位或把所有 fd 都保留/清掉，Links 会空转）。现场 fdset：`n=6 readfds=0x8(fd3) writefds=0x20(fd5)`。
3. **fd 号 ↔ 槽位映射**：fd 3/5 与 `lx_fd_slot`（fd-LX_FD_BASE，LX_FD_BASE=3，8 槽）是否一致；
   两次 socket 都落在 slot2/fd5（第一次 AF_INET6 尝试 close 后复用），需确认持久 TCP socket 的槽位与 Links `threads[]` 索引对齐。
4. **getsockopt SO_ERROR**：确认 Links `connected()` 读到 optval=0（无挂起错误）后继续到 `connected_callback()` 发请求。

## 关键源码位置
- `task.c` `lx_connect/lx_sendto/lx_recvfrom/lx_getsockopt`；`linux_syscall_dispatch` 中 select/poll/getsockopt/socketcall 分支。
- `netstack.c` `net_tcp_connect`（SYN 轮询 3000000 次）/ `net_tcp_send` / `net_tcp_recv` / `net_tcp_reset`。
- Links 源码（只读，links-port）：`connect.c try_connect()` / `connected()` / `connected_callback()`；`select.c select_loop()`。

## 备注
- 本地 `-dump /TEST.HTML`（ET_EXEC 与 PIE）已 PASS，仅 HTTP 网络路径阻塞。
- 串口证据已按体积治理截断；完整 hang 循环串口不入库。
