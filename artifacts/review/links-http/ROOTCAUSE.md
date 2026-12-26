# CatOS §0「Links 浏览器 plain-HTTP 不通」只读静态根因定位报告

- 日期：2026-12-27
- 范围：仅静态阅读源码与既有现场记录；**未改动任何内核源码、未构建 ISO、未跑 QEMU、未做 git 写操作**。
- 仓库：`/home/user/work/catos-os`；内核源码 `kernel_v25/src/`，头文件 `kernel_v25/include/`。
- 现场记录：`artifacts/linux-elf/20261225-links-http/NOTES.md`（下称 NOTES）。
- 硬红线（本报告建议均受此约束）：CE ABI append-only；内核栈 8 KiB；freestanding，无 libc / 递归 / 浮点；不引入 GPL。

---

## 1. 结论摘要

**最匹配的断点是候选 D：`dup/dup2` 未实现 + fd 与内核槽位 1:1 直映射导致的 fd-槽生命周期错位。**

排序（匹配度从高到低）：

| 排名 | 候选 | 判定 | 一句话依据 |
|------|------|------|------------|
| 1 | D | **最可能主因** | NOTES 实测：握手成功的 socket 在 fd5，后续 read 却被派发到 fd7（槽 4），写回调从未进派发集合；内核侧 `dup(41)/dup2(63)/dup3(330)` 在 dispatch 中无 case，落 default 返回 `ENOSYS`，且 `lx_fd_slot` 是 `fd = LX_FD_BASE + slot` 的直减法，没有客态 fd→槽的独立映射。 |
| 2 | B | 次要缺陷，非本轮阻塞 | `poll/select` 就绪位取自全局 `tcp.active/rcv_buf_len` 而非按 fd；但 NOTES 记录本轮 select 可写位正确回写、`ready=1`，就绪判定没有隐藏 socket，写路径没被派发是 fd 错位的下游表现。 |
| 3 | A | 排除为主因，待 live trace 复核 | `sendmsg(370)/recvmsg(372)` 确实返回 `-LX_ENOSYS`，但 NOTES 观测到的事件循环里没有出现 370/372，请求帧计数为 0，卡点在任何 sendmsg 尝试之前。 |
| 4 | C | 排除 | `net_poll` 每轮 4 帧是 **RX** 节流；本轮请求帧一次都没上 TX 线，RX 突发上限不可能造成 TX 饥饿。 |

> 残留疑点（必须 live trace 才能闭环，见 §6.4）：fd7 的确切出生时刻。NOTES 快照时刻 fd6/7 均空闲，而 read(fd7) 返回的是 `-EAGAIN(11)`，该返回路径只存在于管道读端（task.c:2017–2030），说明 read 发生时槽 4 已被管道语义占用——connect 快照之后槽位分配发生过偏移，具体序列需串口面包屑逐帧确认。

---

## 2. links-musl 原生 HTTP 客户端的典型 syscall 序列

Links（musl i386 静态链接）走自身 socket 客户端时，单连接 GET 的典型 CE ABI 调用序列（按客态 i386 调用号）：

```
socket(2/1, 1, 0)              → 359  或 socketcall(1, …)
fcntl(fd, F_SETFL, O_NONBLOCK)→ 55/221（若客户端切非阻塞）
connect(fd, &sa, 16)           → 362  或 socketcall(3, …)
getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) → 365 / socketcall(15, …)
poll/select(fds)               → 168 / 142(82)
  可写：write(fd, buf, n) 或 send/sendto/sendmsg → 4 / 9·11·169·369 / 370
  可读：read(fd, buf, n) 或 recv/recvfrom/recvmsg → 3 / 10·12·371 / 372
close(fd)                      → 6
```

musl 在 i386 上历史上通过 `socketcall(102)` 统一派发 socket 族操作；直连调用号（9/10/11/12）在当前内核里**没有独立 case**（见 §3.3）。

分流口径（shell.c）：

- `shell.c:4530`：`https://` 由内核 `net_http_download`（TLS 走 tls.c）落 `/tmp/WEB.HTML`，再交 links-musl 渲染本地文件（shell.c:4533–4549）。
- `http://`：不做内核抓取，直接 `spawn_ce_redirect("/bin/links-musl.elf", "-dump", local, …)`（shell.c:4552–4559），即断点所在路径。

---

## 3. 逐调用号在内核派发中的实现核对

派发函数：`linux_syscall_dispatch()`（task.c:2001–2508）。错误码：`LX_ENOSYS=38`（task.c:1831），`LX_EBADF=9`（task.c:1824），`LX_EAGAIN` 以 `-11` 直接返回（task.c:2020）。

### 3.1 已实现 / 有对应 case 的调用号

| 功能 | i386 号 | task.c 位置 | 实现与返回值 |
|------|---------|-------------|--------------|
| read | 3 | 2011–2033 | 按槽分发：socket → `lx_recvfrom`（1901–1910）；管道读端空 → `-11(EAGAIN)`；其余走文件读。槽空/未用 → `-LX_EBADF`。 |
| write | 4 | 2034–2064 | fd1/2 走 VGA；socket → `lx_sendto`（1890–1899，内部 `net_tcp_send`，netstack.c:316–319）；管道写端入队；文件写。槽空 → `-LX_EBADF`。 |
| close | 6 | 2084–2099 | socket 调用 `net_tcp_reset()`（netstack.c:355–360）；管道尾端释放管道缓冲；清 `lx_used/wr/sock`。**槽位被释放后可被后续 socket/pipe/open 重新取走。** |
| pipe / pipe2 | 42 / 331 | 2100–2102 → `lx_pipe_new`（1980–1999） | 取两个最低空闲槽，返回 fd=BASE+slot。 |
| socket | 359 | 2434–2436 → `lx_socket`（1867–1876） | 取最低空闲槽，置 `lx_sock=1`，返回 `LX_FD_BASE + i`；满 → `-LX_EMFILE(24)`。 |
| connect | 362 | 2451–2453 → `lx_connect`（1878–1888） | 校验 `lx_sock[s]`，拷 sockaddr（16 B），`net_tcp_connect`；`cr==0` 返 0，否则 `-LX_ENOSYS`。注意：`net_tcp_connect` 内部忙等至 ESTABLISHED（netstack.c:308–312），**当前是阻塞语义**。 |
| sendto | 369 | 2454–2456 → `lx_sendto` | 拷用户缓冲 → `net_tcp_send(PSH|ACK)`，返回 len。 |
| recvfrom | 371 | 2457–2459 → `lx_recvfrom` | `net_tcp_recv`（netstack.c:321–349）拷回用户态。 |
| getsockopt | 365 | 2449–2450 → `lx_getsockopt`（1912–1919） | 恒写 optval=0、optlen=4，返 0（配合阻塞 connect 无挂起错误）。 |
| bind / listen / getsockname / getpeername / shutdown / setsockopt | 361/363/367/368/373/366 | 2442–2448 | 一律返 0（no-op）。 |
| socketcall | 102 | 2460–2491 | call 1 socket / 3 connect / 9 send / 11 sendto / 10 recv / 12 recvfrom / 2 bind / 4 listen / 6 getsockname / 7 getpeername / 13 shutdown / 14 setsockopt / 15 getsockopt 均有映射；call 5 accept、8 socketpair → `-LX_ENOSYS`；default → `-LX_ENOSYS`。 |
| poll | 168 | 2380–2400 | 见 §3.4。 |
| select / _newselect | 142 / 82 | 2402–2429 | 见 §3.4。 |
| fcntl / fcntl64 | 55 / 221 | 2378–2379 | **no-op，恒返 0**；`O_NONBLOCK` 没有任何状态落盘。 |
| ioctl | 54 | 2376–2377 | `-LX_ENOTTY(25)`。 |
| readv / writev | 145 / 146 | 2232–2250 / 2251–2283 | **显式拒绝 socket**：readv 命中 `lx_sock[s]` 即 `-LX_EBADF`（2235）；writev 同理（2270）。若 Links 对 socket 用 iovec 写，当前必然失败。 |

### 3.2 未实现、返回 `-LX_ENOSYS` 的调用号

| 功能 | i386 号 | task.c 位置 | 返回 |
|------|---------|-------------|------|
| socketpair | 360 | 2437–2441 | `-LX_ENOSYS(38)` |
| accept4 | 364 | 2437–2441 | `-LX_ENOSYS` |
| sendmsg | 370 | 2439–2441 | `-LX_ENOSYS`（msghdr/iov 未解包） |
| recvmsg | 372 | 2440–2441 | `-LX_ENOSYS` |
| **dup** | **41** | **无 case，落 default 2505–2506** | **`-LX_ENOSYS`** |
| **dup2** | **63** | **无 case，落 default 2505–2506** | **`-LX_ENOSYS`** |
| **dup3** | **330** | **无 case，落 default 2505–2506** | **`-LX_ENOSYS`** |
| accept（socketcall） | 102/5 | 2485–2487 | `-LX_ENOSYS` |

### 3.3 直连调用号缺口（静态阅读发现，NOTES 未单列）

`socketcall` 之外，独立的 `send(9) / recv(10) / sendto(11) / recvfrom(12)` 在 dispatch 中**没有 case**，与 41/63/330 一样落 default（task.c:2505–2506）返 `-LX_ENOSYS`。当前若 musl 走 socketcall 则不受影响；需在 live trace 中确认客态实际使用的调用号。

### 3.4 poll / select 就绪判定实现（候选 B 的源码依据）

- `poll`（task.c:2380–2400）：
  - `rd = net_tcp_active() && net_tcp_rxlen() > 0`（2384）；`wr = net_tcp_active()`（2385）；两者来自**全局单连接** `tcp.active/rcv_buf_len`（netstack.c:362–363）。
  - 逐 fd 读 `struct pollfd`，仅当槽位 `lx_sock[s]` 为真才回写 `POLLOUT/POLLIN`（2393–2396）。
- `select`（task.c:2402–2429）：
  - 同样先算全局 `rd/wr`（2405–2406），再遍历 `LX_FD_SLOTS`，按 fd 位检查 r/w fdset；未就绪位被清出位图（2418、2425）。
- 即：**就绪状态是全局共享的，不跟踪每个槽位自己的 active/readable 状态**；多连接或 socket 与管道并存时，全局标志可能把非目标槽位误判为就绪（或反向）。

### 3.5 fd 表模型（候选 D 的源码依据）

- `task.h:75–77`：`LX_FD_BASE=3`、`LX_FD_SLOTS=8`、`LX_FD_MAX=11`（排他）。
- `lx_fd_slot`（task.c:1833–1836）：`slot = fd - LX_FD_BASE`，**纯减法直映射，无第二张 fd→槽查找表，无引用计数，无客态 fd 编号独立跟踪**。
- 分配：`lx_socket`（1867–1876）、`lx_pipe_new`（1980–1999）、`open(5)`（2072–2080）、`openat(295)`（2222–2228）全部取最低空闲槽。
- 释放：`close(6)`（2084–2099）清槽后不保留任何映射；后续分配可复用同一槽号。
- 所有 socket 元数据只有一份全局 TCP 上下文（netstack.c:294–247 的单例 `tcp`），内核本身就只支持单连接；fd 层也没有 per-fd 状态。

---

## 4. NOTES 现场证据与候选断点的对照

### 4.1 已成立的事实（NOTES 摘录，行号对应 NOTES.md）

1. TCP 握手成立：`net_tcp_connect` 返 `cr=0`，netstack ESTABLISHED，`lx_connect` 返 0（NOTES:10）。
2. `getsockopt(SO_ERROR)` 调 1 次，optval=0、optlen=4，Links 未报挂起错误（NOTES:11）。
3. `select(142)` 内核返回 `ready=1, act=1, rx=0`，可写位保留在 writefds（NOTES:12）。
4. 事件循环序列：`select(142) ret=1` → `clock_gettime(265) ret=0` → `read(fd) ret=-11(-EAGAIN)` → `clock_gettime`（NOTES:13）。
5. **关键异常**：被派发的 read 回调 fd 是 **7**（-EAGAIN），握手成功的 TCP socket 是 **fd5**；`threads[5]` 的写回调未触发，`write_to_socket` 注册的 write 处理器没有进派发集合（NOTES:14）。
6. connect 时刻 fd 表：fd3 slot0 管道读、fd4 slot1 管道写、fd5 slot2 TCP socket、fd6/7 空闲（u=0）（NOTES:16）。
7. 请求帧计数：`sendto/write` = 0，一次未发（NOTES:5）。
8. 已排除：argv 初始栈帧、netstack 握手、select 位图回写、clock_gettime（NOTES:19–23）。

### 4.2 证据到候选的映射

**D —— 与证据 5/6/7 直接吻合：**

- socket 在内核槽 2（fd5），客态事件循环持有的却是 fd7（槽 4）。write 回调注册在 socket 对应的连接对象上，而派发循环按客态 fd 查槽：fd7 落到的槽位不是 socket（NOTES:17 描述为「空/管道语义」），`lx_sock[4]=0`，于是写路径永远进不了 `lx_sendto`，`sendto/write` 计数恒为 0。
- 机制上有两条可能路径，当前静态阅读无法区分，需 trace：
  - **路径 i**：Links/musl 对 socket（或自管道/辅助描述符）调用了 `dup/dup2`，客态期望第二编号，但内核返 `ENOSYS`，客态内部 fd 记账与内核槽位脱节；
  - **路径 ii**：连接对象在某次 close/reopen 后，客态缓存的旧 fd 号被内核槽位复用给了管道/新 socket，直映射下没有任何机制发现编号已错位。
- 旁证：`close` 释放槽后即参与最低空闲分配（§3.5），8 个槽位下自管道（fd3/4）+ socket（fd5）之后，任何第二次 pipe/open 都会拿走 fd6、fd7；槽位生命周期一旦与客态预期不一致，错位立刻可见。

**B —— 与证据 3 不构成因果：**

- NOTES:12 明确记录 select 可写位按全局 `net_tcp_active()` 回写、未就绪位已清出 fdset，返回值与位图符合预期。本轮只有一条 socket 连接，全局 `tcp.active=1` 与该 socket 的真实可写状态一致，就绪位没有误伤。
- 但 B 是真实 latent defect：全局标志不区分槽位，fd7 若是管道读端，`poll` 在 `wr=1` 时仍可能把它标记为可写（task.c:2393 仅校验 `lx_sock`，管道槽不进 rev，但 `rd` 侧同理）。多连接时必然放大问题，应在 D 修完后跟进。

**A —— 证据 4/7 不支持其为主因：**

- 观测循环（NOTES:13）只有 select / clock_gettime / read，没有 370/372；`sendto/write` 计数为 0，说明客态根本没走到发送族调用。若卡点是 sendmsg ENOSYS，前面应先出现 socket/connect/select 成功后的 sendmsg 调用，面包屑（task.c:2518–2519）会留下 `nr=370 ret=38`。
- 待复核：Links 是否在 `http_send_header` 里用 `writev` 或 `sendmsg`；若是，writev 拒绝 socket（§3.1）或 sendmsg ENOSYS 都会是 D 修好之后的下一个拦路点。

**C —— 证据 7 直接排除：**

- 请求帧未上 TX 线，`net_poll` 的 RX 4 帧节流（net.c:683–688）只影响入站；且基线 `net_http_get` 走同一 TCP 栈、同一 poll 节拍可用（NOTES:21）。

---

## 5. 候选排除依据汇总

| 候选 | 匹配点 | 排除/降级依据 | 残留风险 |
|------|--------|---------------|----------|
| A sendmsg/recvmsg ENOSYS | 370/372 确为 ENOSYS（task.c:2439–2441） | NOTES 事件循环无 370/372；发送计数为 0，卡点更早 | 若 Links 用 sendmsg/writev 发包，D 修完后会立刻撞上；需 trace 确认发包 syscall。 |
| B 全局就绪判定 | poll/select 读全局 `tcp.active/rcv_buf_len`（task.c:2384–2385、2405–2406） | 本轮 select 位图正确回写（NOTES:12）；单连接下全局标志与 socket 状态一致 | 多 fd 并存时误判就绪；属第二阶段修复项。 |
| C net_poll 4 帧上限 | net.c:688 `burst < 4` | RX 节流；TX 从未发起；基线同栈可用 | 入站大响应分批送达时可能影响回包解析，与本轮不通无关。 |
| D dup/dup2 缺失 + 直映射 | fd5 socket vs fd7 派发（NOTES:14/16）；41/63/330 落 ENOSYS；`lx_fd_slot` 纯减法（1833–1836） | ——（主因） | fd7 出生序列未闭环；dup2 返 ENOSYS 按理应让客态报错退出，需确认 Links 是否在 close 后复用旧 fd，或 musl 层另有复制描述符路径。 |

---

## 6. 最小修复建议

按「先恢复单连接 HTTP 闭环，再补 per-fd 状态」的顺序；所有改动需保持 CE ABI append-only、8 KiB 栈、freestanding 约束。

### 6.1 第一优先：补齐 dup/dup2（候选 D，最小闭环）

**目标**：让客态复制描述符时拿到与内核槽位一致的新 fd，且两条引用共享同一 socket/管道/文件。

建议改动（均在 task.c fd 层，不碰 netstack 单连接模型）：

1. 新增 `dup/dup2/dup3` case（41/63/330）：
   - 校验源 fd：`lx_fd_slot` 命中且 `lx_used[s]`；源未用 → `-LX_EBADF`。
   - 目标 fd（dup2/dup3）若已占用，先按 close 语义释放，再复制；
   - 取一个新的最低空闲槽，把 `lx_used/lx_wr/lx_sock/lx_pipe/lx_pidx/lx_off/lx_path` 从源槽复制过去，返回新 fd = `LX_FD_BASE + new_slot`。
2. 可选但更稳的方向：在 task 内加一张客态 fd→槽的间接映射（当前直映射下 dup 复制后两条 fd 本来就指向不同槽，只要元数据复制一致即可工作；间接表是后续多连接的前置条件）。
3. `close` 语义同步核对：dup 出的第二条引用关闭时，不应提前 `net_tcp_reset()` 直到最后一条引用关闭——当前 `close` 一见 `lx_sock` 就 reset（2087），dup 后需要 per-fd 引用计数或「最后一个引用才 reset」判定。

**风险**：
- fd 槽位只有 8 个（task.h:76），dup 会更快耗尽；建议同步把 `LX_FD_SLOTS` 评估上调，或确认 Links 实际峰值 fd 数。
- freestanding 约束：复制 `lx_path[160]` 用循环 `memcpy`，不得引入 libc；栈上避免大缓冲。
- 不改 `net_tcp_connect` 的阻塞语义之前，dup 层先保证编号一致即可。

**需 live trace 确认**：
- Links `socket_and_bind`/`make_connection`/`set_handlers`（NOTES:28）是否对 socket 做了 dup2 或保留第二 fd；
- 客态持有的 fd5 与 fd7 分别对应哪次 socket/pipe/dup 调用。

### 6.2 第二优先：就绪状态按 fd 落地（候选 B）

1. 为每个 socket 槽位记录自己的 active / readable 标志（或在 fd 层缓存最近一次 `net_tcp_active/net_tcp_rxlen` 快照），poll/select 改读槽位状态而非全局 `tcp.active/rcv_buf_len`。
2. 短期兜底：在 `poll/select` 里对管道槽不参与 socket 就绪判定（当前 `lx_sock` 校验已部分覆盖，需复核 `rd` 侧）。

**风险**：内核 TCP 仍是单例（netstack.c:294），per-fd 状态只是 fd 层记账；真正多连接需要 netstack 上下文数组，属后续工程，不在本轮最小修复内。

### 6.3 第三优先：发送族 syscall 补齐（候选 A，视 trace 结果）

1. 若 trace 确认 Links 走 `sendmsg(370)`：解包 `msghdr`（拷 `msg_iov`/`msg_iovlen`），按 iovec 循环复用 `lx_sendto`；`recvmsg(372)` 对称实现。
2. 补齐独立调用号 `send(9)/recv(10)/sendto(11)/recvfrom(12)` 的 dispatch case（或在客态确认 musl 始终走 socketcall 后留空）。
3. 若 Links 对 socket 用 `writev(146)`：放开 2270 的 socket 拒绝，按 iovec 聚合后走 `net_tcp_send`。
4. 非阻塞语义（NOTES:29 遗留）：当前 `fcntl(F_SETFL, O_NONBLOCK)` 是 no-op（task.c:2378–2379），connect 阻塞到 ESTABLISHED；若后续切非阻塞，`lx_connect` 应在未完成时返回 `-EINPROGRESS(115)`，由 select 唤醒后经 SO_ERROR 走 connected 回调。

### 6.4 最小修复顺序建议

1. live trace 一轮：记录客态每次 socket/pipe/dup/dup2/close 的 fd 号与返回值，闭环 fd5→fd7 错位链。
2. 实现 dup/dup2（6.1）+ close 最后引用才 reset。
3. 复测 plain-HTTP；若卡在 sendmsg/writev，按 6.3 补齐发送族。
4. 再排 6.2 的 per-fd 就绪判定。

---

## 7. 交付前需清零 / 确认的诊断打点位置

以下位置为静态阅读枚举；NOTES:6 称本轮实验性调试打印已回滚、工作树干净，交付前应逐项复核确认不存在残留。

### 7.1 task.c 内常驻/可触发打点

| 位置 | 内容 | 处置建议 |
|------|------|----------|
| task.c:2332–2334 | `[lx] set_thread_area ptr=/ent=/base=/lim=/flg=` 三行 `ser_write/ser_hex` | 常驻串口输出；确认是否随调试遗留，交付前删除或包进编译开关。 |
| task.c:2518–2519 | `[lx] nr=… ret=…` 持久面包屑（每次 Linux ABI syscall 落 COM1） | 该打点当前无条件生效；确认是否为 L3 既定 breadcrumb，若非必须则加开关。 |
| task.c:353–363、749–752、2541–2542、4839–4840、5006–5007、5082–5083、5292–5294 | `CATOS_SPAWN_TRACE` 条件内的调度/故障/ spawn 打点 | task.c:46–47 默认 `CATOS_SPAWN_TRACE=0`；核对 build.sh/编译命令未加 `-DCATOS_SPAWN_TRACE=1`。 |
| task.c:115–116、3889–3908、4745–4746、4825–4829、5108–5114、5258–5259 | GUI 拒绝 / ELF IREL / 线程 / spawn 等 `ser_write` | 逐一确认是否为既定诊断输出；spawn 成功路径上的常驻打印建议静音。 |

### 7.2 net.c / netstack.c

| 位置 | 内容 | 处置建议 |
|------|------|----------|
| net.c:690–691 | `!pnet_layout` 时逐帧打印 RX 18 字节头 | 确认不属于常态串口噪声；必要时改条件编译。 |
| netstack.c | 静态阅读未发现常驻 `ser_write` 发送/连接打点；若本轮临时加过 sendto/write 计数或 fd 日志（NOTES:5 提到计数=0），需确认已从源码回滚。 | —— |

### 7.3 shell.c 分流路径

| 位置 | 内容 | 处置建议 |
|------|------|----------|
| shell.c:4539、4550 | `[webdump] FAIL rc=` / `https fetched bytes=` 常驻 `ser_write` | 属业务状态输出；确认交付版本保留与否。 |

### 7.4 交付前核验动作（只读，不触红线）

1. 核对 task.c / netstack.c / net.c / shell.c 无本轮临时计数、fd 打印、断点日志；
2. 确认编译产物未带 `CATOS_SPAWN_TRACE`；
3. 串口面包屑（7.1 第二项）若保留，需在发布说明中标注其持续输出 syscall 号的开销。

---

## 8. 源码引用清单（行号均来自当前工作树）

- fd 模型：`kernel_v25/include/task.h:75–84`；`kernel_v25/src/task.c:1833–1836`、`1867–1876`、`1878–1888`、`1890–1910`、`1912–1919`、`1980–1999`、`2011–2064`、`2084–2099`、`2215–2231`、`2232–2283`。
- 派发：`kernel_v25/src/task.c:2001–2006`、`2376–2379`、`2380–2400`、`2402–2429`、`2434–2459`、`2460–2491`、`2505–2506`。
- TCP 栈：`kernel_v25/src/netstack.c:294–313`、`316–319`、`321–349`、`355–363`。
- RX 轮询：`kernel_v25/src/net.c:677–696`。
- 分流：`kernel_v25/src/shell.c:4523–4559`。
- 现场：`artifacts/linux-elf/20261225-links-http/NOTES.md:5,10,11,12,13,14,16,17,19–23,26–30`。

> 本报告全部结论基于静态阅读；标注「需 live trace 确认」的条目在取得串口逐帧记录前不得视为已闭环。
