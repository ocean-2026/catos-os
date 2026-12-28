# v2.98 §0 网络线并行开发 — 交付报告

- 工作树：`/home/user/wt/net`　分支：`feat/v298-net`　基线 main：`de74326d`
- 环境：gcc 11.4，无 KVM；代码阶段只跑宿主 `sh tools/fast_check.sh`，不起 QEMU 全量门禁
- 批次：第一批 `30342eea`（浏览器证书拒绝页 / sendmsg-recvmsg iovec / writev socket / SAN KAT）；第二批 `e1dd709c`（readv socket scatter / msghdr 附属字段 / socketpair 共享 FIFO 近似对 / accept4 ENOSYS）；第三批（本批，批次4）：socketpair 全双工双缓冲、msg 作用于 pipe/pair fd 落地、accept4 保持 ENOSYS 复核
- 时间：第一批 2026-12-27 21:18；第二批 2026-12-28 12:58；批次4 2026-12-28 18:28

## 0. 结论速览

| 子项 | 现状 | 结论 |
|---|---|---|
| 浏览器 https 解禁 | 整包 TLS GET 链路已在 netstack；浏览器把 -9 证书拒绝误归泛化抓取失败 | **已补**（第一批）：-9 → err_kind=4，证书拒绝错误页 |
| SAN mismatch 真负例 | 宿主断言用例已写但链接不通、锚点不通 | **已补宿主可跑 KAT**（5/5 PASS，两条主机名不符负例）；客态探针随批次门禁 |
| sendmsg/recvmsg iovec + 附属字段 | 370/372 原 ENOSYS；name/control/flags 未解包 | **已补**：iovec 解包 + addr/control/flags 范围校验；recvmsg 回写零地址长/标志 |
| readv/writev socket | writev(146) 缺、readv(145) 缺 | **已补双向**：146 gather 写出、145 scatter 读入 |
| socketpair(360) | 第二批为共享 FIFO 近似对；单槽单 pidx 模型 | **全双工双缓冲已补**（批次4）：每方向独立缓冲/余量/就绪判定；空读 EAGAIN(-11) |
| accept4(364) | 原 ENOSYS | **保持 ENOSYS**（批次4 复核）：netstack 单例服务端上下文，前置条件不足，证据见 §1.3.3 |
| sendmsg/recvmsg 作用于 pipe/pair fd | 第二批只认 `lx_sock` 槽位 | **批次4 已落地**：pipe 模式 1/2/3 槽位按读/写方向路由到抽出的 pipe 读写辅助 |
| Links 原生 HTTPS 适配层 | 无 SSL 后端、无逐 socket TLS 包装 | **blocked（带证据）**；webdump 内核 TLS 桥已闭环 HTTPS dump |

## 1. 逐项现状与改动

### 1.1 浏览器 https 解禁（第一批）

**核实到的现状**

- `netstack.c` `http_fetch_once` 已有 https 分支：`is_https` 时走 `tls_https_get(peer, port, host, path, ...)`（约 1420–1427），跨 scheme http↔https 跳转保留；整包 GET + `tls_https_last_location()` 链路已通。
- `browser.c` `br_fetch`：https:// 请求经 `net_http_download` 取页；`err_kind` 口径 0 无 / 1 https 阻断 / 2 取页失败 / 3 图过大 / 4 证书拒绝。代码中已无路径再把请求 blanket 置成 `err_kind=1`。
- **缺口**：TLS 信任失败（链解析、SKE 验签、`tls_verify_peer` 锚点/有效期/SAN 拒绝）在 `tls.c` 返回 **-9**；`br_fetch` 的 switch 只把 `-8` 映射到 kind 4，`-9` 落 `default` 泛化 “fetch error”；v2 错误页 `br2_err_page` 表只覆盖 kind 1..3，kind 4 被回退成 kind 2 通用页。

**改动**

- `browser.c` `br_fetch`：新增 `case -9`：`is_https` 时 `why="certificate rejected"/"证书校验失败"`、`b->err_kind=4`；非 https 泛化 fetch error。
- `browser.c` `br2_err_page`：标题/正文/中英文表扩到 index 4（Certificate rejected / 证书校验失败；自签、过期或主机名与 SAN 不符），回退区间放宽到 `1..4`；调试行补 `4=cert`。
- `netstack.c`：更正 `http_parse_url` 上方 stale 注释（-7 仅保留在 redirect hop / streaming 无 TLS 通道路径；纯注释，无行为改动）。

### 1.2 SAN mismatch 客态真负例（宿主可跑优先）

**核实到的现状**

- `tests/host/host_cert_test.c` 已有两条主机名不符断言：case 3（`leaf_mismatch.der` SAN=other.example vs host example.com）、case 5（good chain 错主机 evil.com）。
- 客态设施：`tests/tls/gen_test_chain.py` 产 P-384 测试根 + leaf-ok/leaf-mismatch，`tests/v298_tls_chain_probe.py` 随 QEMU 门禁验证。
- 宿主 KAT 此前链接不通：构建命令缺 `tls_p384.c` / `tls_roots.c` / `inflate.c`；缺 `net_tcp_reset`、`kvmalloc/kvmfree`、`memcmp` 桩；生成的随机 CA 不在 115 内置锚点，正例无法锚定。

**改动**

- `tests/host/gen_cert_vectors.py`：产物目录新增 `tls_test_root.h`（CA DER、长度、Subject Name content SHA-256、CN），注入口径与客态 `CATOS_TLS_TEST_ROOT` 一致——哈希对 Name SEQUENCE content（剥外层 tag+len），与内核 `name_extract` 对齐。
- `tests/host/host_cert_test.c`：补 `net_tcp_reset` / `kvmalloc` / `kvmfree` / `memcmp` 桩；构建命令补全三个源文件与 `-DCATOS_TLS_TEST_ROOT -I<vecdir>`。
- **宿主实测**：`RESULT: PASS`，5/5：锚定正例 0；自签拒 -1；**主机名（SAN）不符拒 -1**；过期拒 -1；good chain 错主机拒 -1。第二批重跑无回退。

### 1.3 事件循环残余（逐项核对，未重复已修项）

| 项 | 现状 | 处置 |
|---|---|---|
| socket alias 末引用 refcount（dup/dup2/dup3 链） | **已通**：`lx_close_slot` 遍历别名，无别名才 `net_tcp_reset` / 关文件；dup/dup2/dup3 复制槽位 | 未改 |
| sendmsg / recvmsg iovec 解包（370 / 372） | 原 ENOSYS | **已补**：iovec 解包，逐段走 sendto/recvfrom |
| sendmsg/recvmsg addr/control/flags 解包校验 | 原全部忽略 | **已补**：见 1.3.2 |
| 独立 9/10/11/12 socketcall | **已通**：send/recv/sendto/recvfrom 与 `lx_sendto`/`lx_recvfrom` 口径一致 | 未改 |
| writev(146) socket gather | 原对 socket 一律 `EBADF` | **已补**（第一批） |
| readv(145) socket scatter | 原对 socket 一律 `EBADF` | **已补**（第二批） |
| poll / select 按 fd 就绪 | **已通**：poll(168) / select(23) 逐 fd 走 `lx_slot_ready` | 未改 |
| socketpair(360) / socketcall 8 | 原 ENOSYS | **最小可行实现**（第二批），见 1.3.1 |
| accept4(364) | 原 ENOSYS | **保持 ENOSYS**，见 1.3.3 |

#### 1.3.1 socketpair(360) — 全双工双缓冲（批次4）

- 设计：一对占两条独立 256B 缓冲（`pa`=A→B、`pb`=B→A）；槽 `ia` 读 `pa` / 写 `pb`，槽 `ib` 读 `pb` / 写 `pa`。
- 槽位字段避让（未改 `task.h`）：读端 pidx 挂既有 `lx_pidx[]`；mode-3 对的写端 pidx 暂存在空闲的 `lx_off[]` 槽位（pipe/socket 槽不用文件偏移字段），不新增 per-slot 结构字段。
- 抽出 `lx_pipe_read` / `lx_pipe_write` 两个辅助函数，plain read/write 分派与 sendmsg/recvmsg scatter 路径共用；读路径判读缓冲余量，写路径判写缓冲余量；poll/select 就绪位 rd 判读缓冲、wr 判写缓冲，两方向独立判定。
- 空缓冲读回 `-EAGAIN(-11)`（与 pipe 读端一致）；写满即止；`close` 时同时释放读 pidx 与写 pidx（mode 3 经 `lx_off` 别名），释放前遍历其它槽位确认无别名引用。
- 分派：直连 360 → `lx_socketpair_new(t, a3)`；socketcall 8 → `lx_socketpair_new(t, av[3])`。
- 容量：`LX_PIPES=4`、`LX_PIPE_CAP=256`，一对双缓冲后最多 2 对；fd 槽位 `LX_FD_SLOTS=8`。
- **限制**：本对为本地流通知/数据报通道；UDP 报文边界、OOB/PEEK/DONTWAIT 等标志仍不支持。`domain/type/protocol` 参数接受并忽略。

#### 1.3.2 sendmsg/recvmsg 附属字段解包与校验

- 新增 `lx_msghdr_unpack`：i386 32-bit msghdr 布局 `msg_name(0) / msg_namelen(4) / msg_iov(8) / msg_iovlen(12) / msg_control(16) / msg_controllen(20) / msg_flags(24)`，七个字段全部解包。
- 校验：`msg_name` 非空时 `namelen` 须在 2..16（sockaddr_in 家族+端口+地址+零填充）；`msg_control` 非空时 `controllen ≤ 256`；`iovlen ≤ 16`；越界返回 `-LX_EINVAL`，指针不可达返回 `-LX_EFAULT`。
- `msg_flags`（OOB/PEEK/DONTWAIT 等）解包但本栈不动作；注释标明未支持。
- `lx_recvmsg` 回写：共享 TCP 上下文不跟踪对端地址，`msg_name` 非空时回写零 `namelen`，`msg_control` 非空时回写零 `controllen`，`msg_flags` 回写 0。
- **批次4 落地**：`lx_sendmsg` 对 pipe 写端（mode 2/3）路由 `lx_pipe_write`，`lx_recvmsg` 对 pipe 读端（mode 1/3）路由 `lx_pipe_read`；socket 槽位仍走 `lx_sendto/lx_recvfrom`。
- **未做**：fd 绑定的 UDP 数据报收发。UDP 现有路径走专用 CE UDP syscall（`SYS_NET_UDP_SEND/RECV`），fd 槽位模型里没有 UDP socket；`msg_name` 目前只做长度校验，未转成 `net_udp_send` 目标。

#### 1.3.3 accept4(364) — 保持 ENOSYS，前置条件不足

评估结论：**不在本批实现**，保留 `-LX_ENOSYS`（批次4 复核结论不变；socketcall 5 accept 同一缺口）。

证据与前置条件：

1. netstack 服务端只有单一共享监听上下文 `tcps`（`net_tcp_saccept` 阻塞约 2s 等一条 ESTABLISHED，`ssend/srecv/sclose` 都作用于这同一全局上下文）；`tcps` 结构虽已捕获 `peer_ip[4]/peer_port`，但只对应当前这一条已接受连接，没有 per-accepted-session 会话表，第二个被接受的连接无法被跟踪。
2. accept4 需要把对端 `sockaddr` 写回用户 `addr/len`；现 fd 模型没有把 `tcps.peer_ip/peer_port` 按槽位回写的路径。
3. 监听 socket 尚未与 fd 槽位绑定（`bind(361)/listen(363)` 目前是 no-op 返回 0），accept4 没有可关联的 listener fd。
4. 服务端收发不经 fd：sshd 流程直接调 `ssend/srecv`；即便 accept4 返回新 fd，后续 send/recv 仍走 `lx_sendto/lx_recvfrom` 的 TCP 客户端上下文，服务端上下文与该 fd 不隔离——硬凑会返回一个无法做 I/O 的 fd，故不硬凑。
5. 实现最小可用 accept4 需要：per-fd/per-socket 会话状态表、对端地址捕获与按槽位回写、listener fd 绑定、服务端上下文按 fd 收发隔离；属 socket 子系统扩面，超出本批范围。

### 1.4 Links 原生 HTTPS 适配层（尽力项 — blocked，带证据）

**结论：blocked，不留半成品进 main。**

证据：

1. `tools/links/build_links.sh:84`：configure `--without-ssl --without-zlib --without-bzip2 …`，产物 `links-musl.elf` 无任何 SSL 后端。
2. 内核 TLS 仅暴露整包 `tls_https_get`（一次性 GET + `tls_https_last_location`）；全仓 grep `tls_attach` / `tls_read` / `tls_write` / `tls_wrap` / `tls_session` **零命中**——没有逐 socket 的 TLS 会话包装接口。
3. `shell.c` `cmd_webdump`（4530–4551）已有桥：`https://` 由内核 TLS 抓正文落 `/tmp/WEB.HTML`，Links 只渲染本地文件；`http://` 仍走 Links 原生 HTTP 客户端。

阻塞原因：

- **方案 A（Links 链接 TLS 库）**：内核侧无用户态 TLS 库；freestanding 红线 + 不新增 GPL 链接；musl 工具链无 OpenSSL/mbedTLS 可用。
- **方案 B（内核逐 socket TLS 包装）**：需在 netstack/task 新增 per-socket TLS 会话状态机，connect/send/recv 对 443 通道拦截包装，属新功能面；按红线不改 ABI 槽位，且需客态全量门禁验证，工作量超本批次。

已闭环：webdump 层面 HTTPS 正文 dump 由内核 TLS 取正文 → Links 渲染本地文件完成；Links 原生客户端直连 https 保持 blocked，待后续批次立专项。

## 2. 改动文件清单

批次4（本批提交）：

| 文件 | 性质 | 摘要 |
|---|---|---|
| `kernel_v25/src/task.c` | 行为改动 | socketpair 全双工双缓冲（双缓冲 + off 别名写端 pidx）；抽出 `lx_pipe_read/lx_pipe_write`；plain read/write 与 370/372 scatter 共用；close/poll 就绪路径按双缓冲更新；msg 路由 pipe 模式 1/2/3 |
| `artifacts/review/v298-net/REPORT.md` | 文档 | 本报告批次4 状态、证据、缺口登记 |

第二批（已入 `e1dd709c`）：

| 文件 | 性质 | 摘要 |
|---|---|---|
| `kernel_v25/src/task.c` | 行为改动 | 145 readv socket scatter；370/372 msghdr 附属字段解包校验；360/socketcall-8 socketpair 本地对；mode 3 读/写/就绪路径 |

第一批（已入 `30342eea`）：

| 文件 | 性质 | 摘要 |
|---|---|---|
| `kernel_v25/src/gui/browser.c` | 行为改动 | -9 → err_kind=4；错误页表扩 kind 4 |
| `kernel_v25/src/task.c` | 行为改动 | `lx_sendmsg`/`lx_recvmsg` iovec；370/372 分派；146 writev socket |
| `kernel_v25/src/netstack.c` | 注释更正 | stale 注释，无行为改动 |
| `tests/host/host_cert_test.c` | 测试设施 | 补桩 + 构建命令；SAN 不符负例宿主可跑 |
| `tests/host/gen_cert_vectors.py` | 测试设施 | 产物 `tls_test_root.h` |

闸门再生产物（`tests/cc_conformance/results.md`、`artifacts/.../tier0.ce`）不入库，提交前已还原到 HEAD。

未改动：`include/ce_abi.h`、`task.h`、`cc.c`、glib、标准头、`ahci.c`、`part.c`、`ata.c`、`fat.c`、`vma.c`、`paging.c`、`posix_proc.c`、`browser.c`（第二批未触）。

## 3. 红线自查表

- [x] **CE ABI append-only**：未改 `include/ce_abi.h`；未增删 syscall 槽位；360 / 364 / 370 / 372 / 145 / 146 复用既有槽位语义，360/364 槽位早已预留，本轮只填实现/保持 ENOSYS。
- [x] **freestanding**：无 libc 调用、无递归、无浮点/SSE/x87；新增栈上仅 uint32 标量局部；无失控静态大数组；未引 GPL 产物。
- [x] **避让其他线**：git diff 清单核对，未触及 cc.c / glib / 标准头 / ahci.c / part.c / ata.c / fat.c / vma.c / paging.c / posix_proc.c / task.h。
- [x] **未抬高无关 MAX**：未新增或放宽任何 MAX_* / LX_PIPES / LX_PIPE_CAP 常量。
- [x] **既有探针未改**：HTTP/HTTPS 探针脚本与预期未动；回归随批次客态门禁。
- [x] **生成物不入库**：KAT 向量与 `tls_test_root.h` 落在 /tmp；闸门再生文件还原未提交。

## 4. 宿主快验证据

批次4 证据目录：`artifacts/review/v298-efficiency/fast_check/20261228-182854/`

| 闸门 | 结果 | 证据 |
|---|---|---|
| cc_conformance 全量 | GREEN | `cases=439 PASS=439 FAIL=0`（conformance.log） |
| bootstrap --host（CC2==CC3） | GREEN | `PASS: CC2 == CC3` 大小/md5/sha256/字节级全一致（bootstrap.log） |
| Tier-0 Northstar | GREEN | `[ce_sim] steps=3987 rc=91`，`TIER0 PASS: rc=91`（tier0.log） |
| 内核 + extapp 编译 clean | GREEN | `warnings-new.txt` 0 行（基线比对无新增警告） |

附加宿主 KAT：重生成向量后 `/tmp/host_cert_test /tmp/catos_tls_vec` → `RESULT: PASS`（5/5：锚定正例 0；自签拒 -1；SAN 不符拒 -1；过期拒 -1；good chain 错主机拒 -1），无回退。

第二批证据目录：`artifacts/review/v298-efficiency/fast_check/20261228-125846/`（4/4 GREEN，conformance 439/439，tier0 steps=3987 rc=91，warnings-new=0）。

## 5. 待客态（QEMU）门禁项

1. `tests/v298_tls_chain_probe.py`：测试 ISO（`CATOS_TLS_TEST_ROOT=…` 构建）chain-ok 锚定正例；chain-mismatch 明确报主机名不符。
2. `tests/v294_https_verify.py`、https-sites、netproof 真站与负例回归。
3. 浏览器 err_kind=4 客态目视：自签 / 过期 / SAN 不符三类来源落到证书拒绝页。
4. 370 / 372 / 145 / 146 socket 散射收发在客态 musl 负载（Links / curl 场景）下回归。
5. 360 socketpair 全双工双缓冲客态冒烟：A→B / B→A 双向 write→read 回环、poll/select 双向就绪位、dup 别名与 close 双缓冲回收。

## 6. blocked / 未闭环清单与剩余工时

| 项 | 状态 | 依据 | 剩余工时估计 |
|---|---|---|---|
| Links 原生客户端直连 https | blocked | 无 SSL 后端 + 无逐 socket TLS 包装；方案 A/B 均受红线/工具链限制 | 专项未立项，估 2–3 批次（方案 B 状态机 + ABI 评审） |
| accept4(364) / accept(socketcall 5) | 保持 ENOSYS | 无 per-socket 会话表、listener fd 未绑定、服务端上下文未按 fd 隔离；硬凑返回不可用 fd | 随 socket 子系统专项，估 1–2 批次 |
| fd 绑定 UDP（sendmsg/recvmsg addr 落地） | 待办 | UDP 走专用 CE syscall，无 fd 槽位 UDP 模型；`net_udp_send/recv` 为全局 one-shot 上下文，无 per-socket 报文队列 | 随 UDP 专项 |
| readv/writev 作用于 pipe fd | 待办 | 本轮 145/146 只补 socket 分支；pipe 读写辅助已抽出，接入 145/146 即可 | ~0.15 批次 |
| msg 标志位（OOB/PEEK/DONTWAIT） | 待办 | `lx_msghdr_unpack` 已解包但本栈不动作 | 随 socket 专项 |
| 客态全量门禁取证 | 待批次 | 本轮按纪律不起 QEMU | 并入批次门禁，~0.5 批次 |
