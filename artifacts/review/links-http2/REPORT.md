# v298-links-http2 §0 Links 原生 plain-HTTP 收口 — 阶段报告（未闭环，BLOCKED 于 links 用户态解析/EOF 语义）

- 日期：2026-12-27
- 分支：`feat/v298-links-http2`（从 main `620e469d` 切出；**未合并 main、未 push、未 commit**，改动留在工作树）
- 红线：未改 `include/ce_abi.h`、未增删 syscall 槽位、未动 `src/` 既有 ABI 语义；无递归/浮点/SSE/libc/GPL；未抬升任何 MAX 上限；未做 LICENSE/README/建仓/description/版本号 bump/ISO 打包。
- 现状探针：`tests/links_http_probe.py` **仍 FAIL**（4 token 全 MISSING）。本轮把线从「请求发不出去」推进到「请求/响应双向 wire 全通、456B 完整响应已交付用户态」，剩余卡点在 links 用户态状态机（收到完整响应后未进入渲染/输出）。

## 1. Trace 重建（round1/round2，`CATOS_RX_TRACE=1`）

证据：`artifacts/review/links-http2/trace/round1/serial.txt`、`round2/serial.txt`、`FINDINGS.md`。

### 1.1 fd / syscall 序列（fd=3+slot）
1. `pipe(42)` → fd3/4（自管道 pidx0）。
2. `socketcall(1)` AF_INET6 → fd5 slot2；随即 `close(fd5)`（IPv6 放弃）。
3. `pipe(42)` → fd5/6（pidx1）。
4. 配置文件探测 9 轮：`open(5)` → fd7 slot4（`/etc/links.cfg` 等），`read(3) fd7` 返 -5 EIO，`close(fd7)`。**fd7 是普通配置文件槽，不是 socket**（旧 ROOTCAUSE 的「fd7 错位」假设被否定）。
5. 清掉临时管道；`socketcall(1)` AF_INET2/SOCK_STREAM/IPPROTO_TCP6 → fd5 slot2。
6. `socketcall(3) connect(fd5,…)` 返 0，TCP ESTABLISHED；`socketcall(15) getsockopt(SO_ERROR)` 返 0。
7. 基线死循环：`select(142)` → `clock_gettime(265)` → `read(fd3)` 返 -11 EAGAIN。

### 1.2 发包 syscall 核对
- 基线 connect 之后无任何 write/send/sendto/sendmsg/writev/recvmsg。Links 客态 HTTP 发送走 `write(wb->sock,…)`（connect.c:1019 注册 `write_select`），接收走 `read_select` → `read(…)`。
- 本探针发包走 **write(4)**、收包走 **read(3)**；trace 未出现 sendmsg/recvmsg/独立 9-12/writev，按「不臆造」原则本轮未补这些调用号。

### 1.3 基线根因（候选 B，已证实并已修）
poll/select 就绪位取自全局 `tcp.active/rcv_buf_len` 且只遍历 socket 槽；管道槽/未用槽/文件槽的位图位既不评估也不清空。空自管道 fd3 读位留在 readfds，Links 有序派发（select.c:1081-1110）按 fd 升序、按返回计数 `n` 消费：fd3 先命中 `clear_events_ptr`，`n→0`，永远轮不到 fd5 的 `write_select`。

## 2. 本轮实现改动（task.c / build.sh / netstack.c）

### 2.1 按槽判就绪 `lx_slot_ready()`（task.c）
- socket 槽：**可读 = `net_tcp_rxlen() > 0`**（缓冲有未读字节即报可读，即使对端已 FIN/`active=0`；`net_tcp_recv` 排空缓冲本就不依赖 active）；可写 = `net_tcp_active()`。
- 管道读端（`lx_pipe==1`）：可读 = `(plen-poff)>0`；管道写端（`lx_pipe==2`）：可写 = `plen < LX_PIPE_CAP`；未用槽/普通文件报不可读不可写。

### 2.2 select(142/82) / poll(168) 按槽重算
- 遍历 0..LX_FD_SLOTS-1，逐槽 `lx_slot_ready`；未就绪位从用户 fdset 清回写，只统计真正就绪位。空管道/未用槽/文件槽陈旧位不再被误报。
- **等待路径补 RX 泵入**：两个 case 入口、评估就绪位之前各补一次 `if (net_up()) net_poll();`。RX 排空原本只在 `net_tcp_recv` 阻塞轮询内发生；select/poll 纯等待期间 NIC 帧堆在 e1000 环里进不了 `rcv_buf`。沿用 `net_poll()` 既有 ≤4 帧节流口径，未放大接收突发。

### 2.3 socket alias 末引用才 reset（`lx_close_slot`）
原一见 `lx_sock` 即 `net_tcp_reset()`；改为先扫其它已用槽是否仍有 `lx_sock` 别名，无其它引用才 reset（与管道「无其它槽引用 pidx 才释放缓冲」同套规则）。

### 2.4 诊断打点（`CATOS_RX_TRACE`，默认 0，交付前须清零）
- task.c 顶部 `#define CATOS_RX_TRACE 0`；netstack.c 同名宏默认 0；`build.sh` 新增 `RX_TRACE=1 → -DCATOS_RX_TRACE=1` 诊断构建开关（默认不设）。
- 打点全在 `#if CATOS_RX_TRACE` 内，只读 COM1，不改控制流/返回值：
  - task.c：dispatch 入口参数、socketcall call/参数、read/write/close/dup/open/connect/send/recv 槽状态、pipe fds、open 路径、select 入口/出口 r/w 位图。
  - netstack.c：`net_rx_dispatch` 以太网 type/len；`tcp_handle` dport/sport/flags/seq/ack/state/rcv_next/rcv_buf_len/active；RX 段头尾十六进制；`net_tcp_send` TX 帧头 64B；`lx_vga_write`  stdout 头 64B（round10 核标题用）。

### 2.5 EOF / 半关闭语义（round10）
- netstack.c 新增 `net_tcp_eof()`：`tcp.state == TCP_FIN_WAIT`（已收到对端 FIN/半关闭）。与「从未连接（CLOSED）」「RST（CLOSED+err）」区分，不误报空闲 socket 可读。
- `lx_slot_ready` socket 可读条件：`rxlen>0 || net_tcp_eof()`；可写仍 `net_tcp_active()`。EOF 态 select(142/82)/poll(168) 保留 fd5 读位。
- `lx_recvfrom`：`net_tcp_recv` 排空后 `!active` 返 -1；若 `net_tcp_eof()` 则在 syscall 层映射为 **0**（Linux EOF 约定），其它失败（RST/错误）保留负 errno。`net_tcp_recv`/`net_tcp_recv_nb` 内部返回值与 TLS `reader_fill` 路径**未改**，不回归内核自有 HTTP/TLS 栈。

## 3. 复测证据（round4–round11）

### 3.1 已推进到位的事实
| 轮次 | 结论 |
|---|---|
| round4 | 补 poll/select 泵入后，rcv_buf 仍恒 0；增加 eth/tcp 帧打点。 |
| round5 | 抓到 5 帧：ARP、SYN+ACK、ACK、PSH|ACK（响应体）、FIN|ACK。**响应帧到达 netstack 并被接收**。 |
| round6 | 就绪 rd 去掉 active 门控后，`read(3 fd5)` **返 456**（响应全文交付用户态）。 |
| round7 | RX 段头 48B 解码 = `HTTP/1.0 200 OK\r\nServer: BaseHTTP…`，头部完好。 |
| round9 | TX/RX 头尾对照：TX `GET /test.html HTTP/1.1\r\nHost: 10.0.2.2:8123\r\nUser-Agent: Links …`（规范）；RX 456B 头 `200 OK`、尾 `</table>\n</body></html>\n`，**头尾完好、长度 456**。 |
| round10 | EOF 语义落地后：`read fd5=456` 后**再一次 `read fd5=0`（EOF）**，`close fd5`，客态 `exit(0)`。屏幕渲染正文：`LINKS_HTTP_OK 12345 … https://example.com/next-page … TableRow123 alpha beta`。**3/4 token 命中**。 |

### 3.2 标题 token 定性（已拍板：非内核缺口，放宽探针期望）
- round10 证据：`[tx] vga` 打点显示 stdout 单次写 len=135，内容为 31 空格 + `LINKS_HTTP_OK 12345\n\n  See https…`，**标题串未进入 stdout**。
- 源码核对（links-2.30 `html.c:1315-1319 html_title()`）：`<title>` 块被置 `html_top.invisible=INVISIBLE`；`html.c:667/763` 文本入流前判 `!html_top.invisible`，标题文本不进文档 fragment，-dump 文本流不输出 head `<title>`（标题只进窗口标题栏/书签）。属上游 links dump 行为，**非 CatOS 内核收发/EOF 缺口**。
- 拍板（用户/工程口径，2026-12-27）：放宽本仓自有探针 `tests/links_http_probe.py` 的 body 遍历断言，去掉 `CATOS_LINKS_HTTP_TITLE`，保留 3 个 body token；PAGE 的 `<title>` 原样保留；不改 elf、不重编译 links-musl.elf。
- 报文/连接侧已全部排除：TX 规范、RX 456B 完整、read 456 交付、EOF read=0 收尾、连接正常 close。基线旁证：`artifacts/net-proof-1214/host-http.log` 内核自有 `net_http_get` 同 slirp 取 `/HELLO.TXT` 200。

### 3.3 round11 复测：探针 PASS（3/3 body token，exit 0）
- 期望放宽后复测 `tests/links_http_probe.py`，证据 `trace/round11/`：DHCP `10.0.2.15`；`read fd5=456` → `read fd5=0`（EOF）→ close → `[task 1 'links-musl' exit(0)]`。
- 屏幕：`LINKS_HTTP_OK 12345 See https://example.com/next-page for the next step. TableRow123 alpha beta`；`missing: none`，**RESULT: PASS，probe rc=0**。
- 次要 syscall 缺口（round11 尾段出现，未阻断本轮）：`nr=38 rename`、`nr=10 recv` 返 -38 ENOSYS；`fork(2)` 返 -38 ENOSYS。登记 §1 进程/文件线，按需补 dispatch。
- 假设②头部解析 / 假设③用户态堆/字符串：本轮正文 h1/p/table 均正常渲染，未见静默 abort；暂无证据，不继续深挖。

## 4. 校验（宿主侧快验已过；QEMU 门禁按批次节奏延后）

### 4.1 宿主侧快验（本轮已跑，均通过）
| 项 | 命令 | 结论 |
|---|---|---|
| cc conformance | `python3 tests/cc_conformance/run.py` | **439/439 PASS**（FAIL=0） |
| bootstrap 固定点 | `sh tools/verify_bootstrap.sh --host` | **PASS CC2==CC3**（size/md5/sha256/逐字节一致，宿主固定点成立） |
| Tier-0 Northstar | `sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh` | **PASS rc=91**，RESULT.DAT `d2=20813 ms=45045500` |
| 默认编译 | `sh build.sh kernel`（`RX_TRACE` 未设） | **clean，无新增告警**；仅基线既有 gui/locale 告警；layout OK |

### 4.2 打点清零复核
- `CATOS_RX_TRACE` 在 `task.c`/`netstack.c` 默认 `#define 0`；`build.sh` 仅在 `RX_TRACE=1` 时加 `-DCATOS_RX_TRACE=1`，默认关。
- 所有诊断面包屑（fd/args/select/socketcall/open/close/pipe/vga/eth/tcp/data/TX）均包在 `#if CATOS_RX_TRACE … #endif` 内；默认关构建下编译裁剪，无遗留无条件临时计数/断点串口打印。`net_tcp_recv`/`net_tcp_recv_nb`/TLS `reader_fill` 内部返回值未改。

### 4.3 延后到批次验收（本轮不跑）
- 按 2026-12-27 批次门禁节奏：开发期不触发 QEMU 全量门禁。`gate_all.sh` 21/21、`gate_install_boot.sh --no-build` 留待两条线定稿合入集成分支后，由独立子代理统一跑批次门禁 + 只读审查。
- 本轮未出 release ISO；下列为**默认关参考构建** sha（非批次交付口径，批次验收将重新干净构建）：
  - kernel.bin `f00f974c7909c5185b5ed9b0330daa021fb57fa6991b57489c5519ccf1e3d3a9`
  - kernel.pe `3fce6fadddebf35cd3d6605fdec0840863698b271fe96f80304195c8ac160ff3`
  - catos.iso `6309c79b982b9bcd61a68d766773b6c6eca7efbce254b2b50d474177edc6f3cc`

## 5. 遗留 / 未闭环清单

- 内核 socket/HTTP/EOF 路径已闭环，探针 round11 PASS 3/3；标题 token 归属上游 dump 行为，已按拍板放宽探针期望（非内核遗留）。
- sendmsg(370)/recvmsg(372) 仍 `-LX_ENOSYS`；独立 send(9)/recv(10)/sendto(11)/recvfrom(12) 无 dispatch case；writev(146) 对 socket 仍显式拒绝；`nr=38 rename` ENOSYS。本轮 trace 客态未走这些路径，未补；后续若 Links/其它 ELF 走 iovec/sendmsg 再按 trace 补。
- `fork(2)` 返 -38 ENOSYS（links 进程内一次），未阻断本轮连接，留 §1 进程线。
- `fcntl64(221)` O_NONBLOCK 为 no-op；connect 阻塞到 ESTABLISHED 返 0，links 走同步 `connected()` 分支；非阻塞/EINPROGRESS 语义遗留。
- 基线既有 `int=00000007 err=0 eip=080a08a4`（#GP，brk 后 rt_sigprocmask 前）：cc3-post 基线同位置存在，非本轮回归，待单独核。
- §1 内存/进程线（R-1b mmap2 -ENOMEM、COW fork、MAX_TASKS 16→32）未动。
- BLOCKER-1（links-musl.elf GPLv2 嵌入镜像）归线 A 许可口径；本线未动 `gen_builtin.py`/二进制。

## 6. 改动文件

- `kernel_v25/src/task.c`：`lx_slot_ready`（含 EOF 可读）、select/poll 按槽就绪 + RX 泵入、close 末引用 reset、recvfrom EOF→0 映射、RX_TRACE 打点（含 vga stdout，条件块内）。
- `kernel_v25/src/netstack.c`：`net_tcp_eof()` 访问器；RX eth/tcp/data/TX 打点（RX_TRACE 条件块内）。
- `kernel_v25/include/net.h`：`net_tcp_eof()` 声明。
- `kernel_v25/build.sh`：`RX_TRACE=1` 诊断开关（默认关）。
- `tests/links_http_probe.py`：期望去掉 `<title>` token，保留 3 个 body token；注释说明上游 dump 隐藏 `<head><title>`；PAGE 原样。
- 报告/证据：`artifacts/review/links-http2/REPORT.md`、`trace/FINDINGS.md`、`trace/round11/`（round1–10 为排查过程，未入库）。
