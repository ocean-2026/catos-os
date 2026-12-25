# Links HTTP 探针现场（2026-12-25 第二轮，仍未通）

## 一句话结论
**HTTP 未通。** TCP 三次握手、`getsockopt(SO_ERROR)=0`、`select` 就绪位回写都已成立；
卡在 Links 事件循环：socket 写回调从未被派发，HTTP 请求帧一次都没发出（`sendto/write` 计数=0）。
本轮内核实验性调试打印已全部回滚，`task.c` 与 HEAD 一致，工作树干净。

## 本轮实测证据（debug 标记临时加、跑完已撤）
- DHCP 正常：`10.0.2.15 / gw 10.0.2.2 / dns 10.0.2.3`。
- `socket → connect(10.0.2.2:8123)`：`net_tcp_connect` 返回 `cr=0`（netstack ESTABLISHED），`lx_connect` 返 0。
- `getsockopt(SOL_SOCKET, SO_ERROR)` 调 1 次，内核向 optval 写 0、optlen 写 4，Links 未报挂起错误。
- `select(142)`：内核返回 `ready=1, act=1, rx=0`，可写位保留在 writefds。
- 事件循环每轮 syscall 序列：`select(142) ret=1` → `clock_gettime(265) ret=0` → `read(fd) ret=-11(-EAGAIN)` → `clock_gettime`。
- **关键异常**：被派发的 read 回调 fd 是 **7**（返回 -EAGAIN），而握手成功的 TCP socket 是 **fd5**；`threads[5]` 的写回调未被触发，`write_to_socket` 注册的 write 处理器没有进派发集合。
- connect 时刻内核 fd 表（8 槽，fd=3+s）：
  - fd3 slot0：pipe 读（pi=1）；fd4 slot1：pipe 写（pi=2）；fd5 slot2：TCP socket（sk=1）；fd6/7… 均空闲（u=0）。
  - 也就是说 fd7 在客态被 Links 当成可读 socket，但内核该槽为空/管道语义，fd 号与槽位生命周期对不上。

## 已排除的方向
- argv 初始栈 frame：上轮已修（`an+3+2·naux`），本地 `-dump /TEST.HTML`（ET_EXEC 与 PIE）均 PASS，不是本轮阻塞。
- netstack 握手：SYN+ACK 置 ESTABLISHED、回 ACK；基线 `net_http_get` 走同一 TCP 栈可用。
- select 就绪位：可写位按全局 `net_tcp_active()` 回写，未就绪位已清出 fdset；本轮返回值与位图符合预期。
- clock_gettime：`{sec,nsec}` 写法正确，`uptime_ms()` 推进。

## 下一步（按优先级，待下一轮）
1. **fd 表生命周期 / dup 模型**（最可能根因）：当前 `lx_socket`/`lx_pipe_new` 都取最低空闲槽，`close` 释放槽；但未实现 `dup(41)/dup2(63)`，也未独立跟踪客态 fd 编号。Links 经 `dup`/多连接复用后，客态 fd 与内核槽位错位（fd7 落到空/管道槽）。
   - 先核对：Links `socket_and_bind`/`make_connection` 是否对 socket 做 `dup2` 或保留第二 fd；在 `lx_socket/lx_close/dup2` 补独立 fd 表，保证客态看到的 fd 与内核槽一一对应。
2. 确认 `c->sock1`/`b->sock` 最终落到的 fd 是否等于 `threads[fd]` 索引；`write_to_socket` 的 `set_handlers(fd, NULL, write_select, c)` 是否被真正调用（可在 `set_handlers` 客态侧加一次性日志，或内核侧记录已派发 fd 号）。
3. 复核非阻塞语义：当前 fcntl(F_SETFL, O_NONBLOCK) 是 no-op，connect 阻塞到 ESTABLISHED 后返 0；Links 走 `rs==0 → connected()` 直连分支。若后续改为非阻塞，connect 应先返 `-EINPROGRESS(115)`，由 select 唤醒后再走 SO_ERROR→connected_callback。
4. 遗留未实现：`sendmsg/recvmsg` 未解包 iovec；`accept/socketpair` ENOSYS；`dup/dup2` 未实现；netstack 全局单客户端 TCP，无独立 close/多连接。

## 证据
- 屏幕：`screen.txt`（全部 token MISSING）；串口原始文件体积过大（>29MB），本轮不入库，关键行见上文摘录。
- 只读 Links 源码：`connect.c try_connect/connected/connected_callback/write_select`、`select.c select_loop/set_handlers`、`http.c http_send_header/write_to_socket`。

## HTTPS 现状盘点（父代理追加问题）
- 内核 HTTP 入口链：`shell.c:4562 cmd_curl` → `net_http_get`（`netstack.c:1390`）→ `http_fetch` →
  TLS 入口 `tls_https_get`（`tls.c:987`）→ 对端校验 `tls_verify_peer`（`tls.c:785`）。
- tls.c 已有：ECDHE secp256r1（micro-ecc）；记录层 AES-128-CBC/HMAC-SHA256、AES-128-GCM、ChaCha20-Poly1305；
  X.509 解析、有效期校验、链签名校验（RSA PKCS#1 SHA256，见 `cert_signed_by` tls.c:717；EC P-256 ECDSA 724/734）、
  主机名匹配（SAN dNSName → CN，通配符）；自签/孤叶拒绝。
- **做不了根锚点验证所缺**：
  1. **没有内置根 CA 存储**：`certs[]` 只存对端链；`tls_verify_peer` 对“无信任锚点的孤叶”直接判 untrusted（tls.c:794-797），
     缺一份打包进镜像的受信根证书列表（PEM/DER 解析后存公钥/名称约束），链验到根即停。
  2. 链验证当前只做相邻 CA 签名逐级校验，未把最上层 CA 与根锚点比对；缺根匹配后才放行。
  3. 签名算法：目前只核 RSA-SHA256 / ECDSA-P256-SHA256；未覆盖 RSA-SHA1（旧站）、ECDSA-P384、SHA384 摘要等。
  4. 未做证书吊销检查（CRL/OCSP）、密钥用法/扩展校验（EKU/keyUsage）。
- Links 重新带 TLS 构建的宿主工具：本机已装 `openssl 3.0.2`、`libssl-dev 3.0.2-0ubuntu1.31`、`libcurl4-openssl-dev`，
  头文件 `/usr/include/openssl` 在位；交叉/i386 静态链接 musl 时还需确认 i386 musl 静态库与 openssl 静态库可用（下一轮核实）。
