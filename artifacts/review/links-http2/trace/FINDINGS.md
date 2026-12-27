# v298-links-http2 第一轮 trace 结论（round1/round2，RX_TRACE=1）

## 现场
- 分支 main 基线 `620e469d`；探针 `tests/links_http_probe.py` 仍 FAIL，4 token 全 MISSING。
- 证据：`artifacts/review/links-http2/trace/round1/serial.txt`、`round2/serial.txt`（含 select fdset 打点）。

## 重建的 fd / syscall 序列（socketcall 号十进制，fd=3+slot）
1. `pipe(42)` → fd3/4（自管道，pidx0）。
2. `socketcall(1)` AF_INET6(10)/SOCK_STREAM/0 → fd5 slot2；`close(6) fd5`（IPv6 尝试放弃）。
3. `pipe(42)` → fd5/6（pidx1）。
4. 配置文件探测：`open(5)` `/etc/links.cfg`、`/etc/.links.cfg`、`/bin/.links/links.cfg` … 共 9 次，均返 fd7 slot4；`read(3) fd7` 返 -5 EIO（文件不存在/不可读）后 `close(6) fd7`。fd7 是普通配置文件槽，**不是 socket**（旧 ROOTCAUSE 关于 fd7 错位的假设由本轮 trace 否定）。
5. `close fd5`（slot2 管道读 pidx1）、`close fd6`（slot3 管道写 pidx1）。
6. `pipe(42)` → fd5/6；随即 `close fd5`、`close fd6`（第二次临时管道清掉）。
7. `socketcall(1)` AF_INET(2)/SOCK_STREAM/IPPROTO_TCP(6) → fd5 slot2。
8. `socketcall(3) connect(fd5, addr=0x23ffc24, len=16)` → 返 0，TCP ESTABLISHED（net_tcp_active=1）。
9. `socketcall(15) getsockopt(fd5, SOL_SOCKET, SO_ERROR, …)` → 返 0，err=0。
10. 此后进入死循环：`select(142) n=6` → `clock_gettime(265)` → `read(3) fd3` 返 -11 EAGAIN → …

## 发包 syscall 核对（关键）
- connect 之后**没有任何** write(4)/send(9)/sendto(11/369)/sendmsg(370)/writev(146)/recvmsg(372)。
- links 的 HTTP 发送路径是 `write_to_socket()` → `write(wb->sock,…)`（connect.c:1019 注册 `write_select`，http.c `http_send_header` 收尾调 `write_to_socket`）；接收走 `read_select` → `read(…)`。
- 即：本探针客态发包用 **write(4)**，收包用 **read(3)**，两者派发已接 `lx_sendto/lx_recvfrom`；不需要补 sendmsg/recvmsg/独立 9-12/writev（trace 未出现，不臆造）。

## 卡点定位（派发前还是派发后）
- 卡在**派发前**：fd5 的 `write_select` 回调从未被事件循环派发，请求帧一次都没上 TX 线。
- round2 select fdset 打点（每轮一致）：
  - 入口 `r=0x00000008 w=0x00000020`：r bit3 = fd3 自管道读端；w bit5 = fd5 socket 写。
  - 出口 `r=0x00000008 w=0x00000020 ready=1`：内核只处理了 socket 槽，**空自管道 fd3 的读位没有被清**，原样留在 readfds。
- links 派发逻辑（select.c:1081-1110）：按 fd 升序扫描，`n` 为 select 返回的就绪 fd 数；fd3 先被扫到，`threads[3].read_func=clear_events_ptr` 存在，调 `read(fd3)` EAGAIN，`n-- → 0`，循环终止，**永远轮不到 fd5 的 write_select**。

## 根因（候选 B，本轮 trace 证实）
`poll/select` 就绪位取自全局 `tcp.active/rcv_buf_len` 且只遍历 socket 槽；管道槽/未用槽的位图位既不评估也不清空。空自管道读端被误报为可读，其位在 links 有序派发中抢先消费掉 select 计数，影子屏蔽了同轮真正就绪的 socket 写位。

## 次要观察（非本轮阻塞，留报告）
- `fork(2)` 返 -38 ENOSYS（links 进程内一次），未阻断连接建立。
- `fcntl64(221)` O_NONBLOCK 为 no-op；connect 阻塞到 ESTABLISHED 返 0，links 走 `connected()` 同步分支，本轮可接受。
- 基线既有 `int=00000007 err=0 eip=080a08a4`（#GP）出现在 brk 之后、rt_sigprocmask 之前；cc3-post 基线同位置存在，非本轮回归。
- socket alias 引用计数：本轮无 dup/alias 调用；close 一见 lx_sock 即 `net_tcp_reset()` 的 latent 缺口仍在，按最后引用才 reset 规则一并修。
