# CatOS 网络栈与 HTTP 客户端只读审计 —— 浏览器 v2 网络能力边界

- 审计时间：2026-12-06 11:34 (+08:00)
- 审计方式：只读静态阅读，未运行 QEMU / 门禁 / 压测，未修改源码，未做任何 git 操作。
- 仓库 worktree：`/home/user/work/catos-os`（分支 gui4-fix，工作树脏，未 checkout/commit/stash）。
- 主文件：`kernel_v25/src/netstack.c`（1599 行，全文读完）；辅助：`net.c`、`e1000.c`、`crypto.c`、`inflate.c`、`png.c`、`tls.c`、`tls_aes.c`、`browser.c`。
- 行号均为当前工作树真实行号；未能从代码确认的项标注“未确认”。所有墙钟时间均为估算，代码里的等待循环以“迭代次数”为界，不是 tick/秒级超时。

---

## 1. HTTP 客户端 API 全集

| 项 | 证据（文件:行号） | 现状语义 | 结论/风险 |
|---|---|---|---|
| `net_http_get(url, out, max)` | `netstack.c:1349-1355`；声明 `net.h:46` | 文本 GET；整段 body 拷入 `out`，成功后在 `out[n]` 写 NUL（`netstack.c:1353`）；`max<=0` 返回 -1。 | 无回调、无分块；body 必须一次性装进调用方缓冲。 |
| `net_http_download(url, out, max)` | `netstack.c:1360-1362`；声明 `net.h:49` | 二进制安全 GET（给 .catpkg 用）；不写 NUL，原样拷贝，返回精确长度。 | 同样整段缓冲，无流式回调。 |
| `net_http_download_stream(url, range_from, sink, ud, status_out, total_out)` | `netstack.c:1431-1591`；类型 `net_stream_sink_t` 见 `net.h:54`；声明 `net.h:55-57` | 流式 GET：每段 body 到达即回调 `sink(ud, p, len)`，`sink` 返回 0 继续、非 0 中止（`netstack.c:1408`、`1550`）；`range_from>0` 时带 `Range: bytes=<n>-`（`netstack.c:1477-1488`）；`status_out` 回写 HTTP 状态码，`total_out` 回写累计字节。 | 这是唯一支持分块回调的入口；回调在网络阻塞循环内执行，见 §5、§8。 |
| 附加状态读取 | `netstack.c:1053-1057`；`net.h:47-48` | `net_http_last_status()` / `net_http_last_location()` 回写最近一次 3xx 的状态码与 `Location`。 | 全局单例，非线程/实例隔离。 |
| 底层 TCP 钩子（TLS 用） | `netstack.c:280-335` | `net_tcp_connect / net_tcp_send / net_tcp_recv`，供 `tls.c` 复用；`net_tcp_recv` 带 `ticks` 轮询上限。 | 与 HTTP 共用同一个全局 client TCP 上下文。 |

### 1.1 返回值 / 错误码语义

共享核心 `http_fetch()` 的注释见 `netstack.c:1316-1319`；头文件注释见 `net.h:64-69`、`net.h:50-60`。

| 错误码 | 含义（代码依据） | 触发位置 |
|---|---|---|
| ≥0 | 成功：body 字节数（`net_http_get` 为文本长度，`net_http_download` 为二进制长度，stream 为总字节） | `netstack.c:1336`、`1351`、`1588` |
| -1 | 参数非法 / NIC 未就绪（`!net_ready \|\| !url \|\| !out \|\| max<=0`） | `netstack.c:1321`、`1434`、`1211` 路径；`net.h:65` |
| -2 | DNS 解析失败（主机名既不是点分十进制，`net_dns_lookup` 返回 -1） | `netstack.c:1152`；DNS 实现 `netstack.c:871-952` |
| -3 | TCP 连接失败/超时（SYN 后未收到 SYN+ACK，或 RST） | `netstack.c:1237`、`1461`、`299`；RST 置 `tcp.err` 见 `368-372` |
| -4 | HTTP 状态非 2xx（4xx/5xx/畸形状态行）；3xx 在非 stream 路径先以 -4 返回再由上层重定向 | `netstack.c:1285`、`1283`、`1521`、`890`(TLS) |
| -5 | 无响应（连接关闭但缓冲为空） | `netstack.c:1268`、`1535`、`883`(TLS) |
| -6 | 发送/握手失败（头文件注释列为 send failed；实际在 TLS 握手/记录读写失败处返回） | `tls.c:607`、`696`、`700`、`716`、`720`、`725`、`762`、`767`、`799`、`804`、`817`、`825`、`839`、`878`；`net.h:67` |
| -7 | HTTPS 不支持 / 目标为 HTTPS 跳转；TLS 握手期“分片头部 / 超长握手消息”也复用 -7 | 见 §6 全链路 |
| -8 | 重定向循环（跳满 `hop<=6` 仍未落地） | `netstack.c:1345`、`1590` |
| -9 | chunked 帧格式错误（流式增量解码器） | `netstack.c:1398`、`1413`；`net.h:52` |
| -10 | sink 回调拒绝（中止下载） | `netstack.c:1408`、`1550`；`net.h:52` |
| -11 | 截断 / 超时（FIN 提前但 `remain>0`，或外层循环跑满） | `netstack.c:1576`、`1580`；`net.h:53` |
| -12 | 对端 RST（peer reset） | `netstack.c:1558`；`net.h:53` |
| -13 | 长连接空闲且尚有未收字节，需调用方带 `Range: bytes=<have>-` 续传 | `netstack.c:1563-1569`；`net.h:59-60` |

### 1.2 Buffer 上限

| 项 | 证据 | 上限 |
|---|---|---|
| 调用方输出缓冲 | `netstack.c:1351`、`1310`、`1312` | 由调用方 `max` 决定；`net_http_get` 预留 1 字节 NUL。 |
| 非流式 TCP 接收缓冲 | `netstack.c:227-230`（`tcp.rcv_buf[65536]`） | 整个响应（头+body）先落 64 KiB 缓冲再解析；超出部分在 `tcp_handle` 入队处被截断（`netstack.c:395-399`）。 |
| 流式 TCP 接收缓冲 | 同上 `netstack.c:227` | 缓冲仅作“滑窗”，body 由 sink 边到边抽干（注释 `netstack.c:227-230`、`1364-1369`）。 |
| TLS 解密响应缓冲 | `tls.c:863`（`static uint8_t resp[20480]`）；握手缓冲 `tls.c:42`（`rbuf[20480]`） | 走 TLS 的 body 上限 20 KiB，与调用方 `max` 无关；超出即截断（`tls.c:879`）。 |
| 浏览器 HTML 缓冲 | `browser.c:27-28`（`BR_MAX_PAGES=72`，`BR_HTML_CAP=288 KiB`）；sink 超限返回 -1 `browser.c:201` | 浏览器侧硬上限 288 KiB，超出 sink 中止。 |

---

## 2. 请求构造

| 项 | 证据（文件:行号） | 现状语义 | 结论/风险 |
|---|---|---|---|
| URL 解析 | `netstack.c:1129-1155` | 可选 scheme：`https://` / `http://` 前缀可省略（裸主机名按 http 处理，注释 `1126-1128`）；主机名截取到 `:` `/` `?` 为止（`1139-1141`）；端口从 `:port` 解析，范围 1..65535（`1143-1149`）；路径：`/` 开头取剩余，否则补 `/`（`1150`）。 | 裸 `host?query`（无 `/`）时查询串被丢弃，路径固定为 `/`；未确认是否有调用方依赖该形态。 |
| Host 头来源 | `netstack.c:1246-1249`、`1467-1468`；TLS 侧 `tls.c:855-856` | Host 头填 URL 里的主机名字符串（DNS 只用于把名字解析成 IP 去连，`netstack.c:1151-1153`）；若端口非 80，追加 `:port`（`1250-1255`、`1469-1473`）。 | 不支持把 Host 头硬编码为 IP；IP 字面量直连时 Host 就是该 IP。 |
| 非 80 端口 | `netstack.c:1143-1149`、`1250-1255` | 支持显式端口；默认 80，HTTPS 默认 443（`1136`）。 | 端口仅写进 Host 头与 TCP 目的端口；无端口协商。 |
| 路径 / 查询拼接 | `netstack.c:1244-1245`、`1466` | 路径原样拼到 `GET <path> HTTP/1.0`；查询串作为路径一部分随 URL 传入。 | 未做 URL 编码/转义；路径长度在请求缓冲内截断（`n<470`，`1245`）。 |
| User-Agent | `netstack.c:1256`、`1474`；TLS `tls.c:857` | 固定 `User-Agent: CatOS-curl/1.0`。 | 无浏览器 UA 标识。 |
| 其他请求头 | `netstack.c:1256-1257`、`1474-1475`；TLS `tls.c:857-858` | `Accept: */*`；`Accept-Encoding: identity`；`Connection: close`。 | 显式声明不接受压缩；无 Cookie、无 Referer、无 Authorization 头。 |
| 请求方法 | `netstack.c:1242`、`1465`；全仓 grep 仅 `GET` | 只实现 GET；无 HEAD/POST/PUT。 | 表单提交、上传、API POST 均不可用。 |
| 协议版本 | `netstack.c:1246`、`1467`；TLS `tls.c:855` | 请求行写 `HTTP/1.0`，`Connection: close`。 | 不支持 HTTP/1.1 keep-alive、管线化。 |

---

## 3. 响应解析

| 项 | 证据（文件:行号） | 现状语义 | 结论/风险 |
|---|---|---|---|
| 状态行解析 | `netstack.c:1271-1275`；流式 `1509-1511`；TLS `887-888` | 假定 `HTTP/1.x` 前缀，状态码取固定偏移 9/10/11 三个数字位；畸形状态行 code=0。 | 对非标准状态行（如无版本前缀）容错差；未校验 reason phrase。 |
| Header 解析范围 | `netstack.c:1070-1097`（`http_hdr`） | 跳过状态行后逐行大小写不敏感匹配 `Name: value`，值去首尾空格；只在“已缓冲到的字节”里找头。 | 头部分片跨缓冲时未读全；不解析多行折叠头；无 `Set-Cookie` 存储。 |
| Content-Length 模式（非流式） | `netstack.c:1305-1309` | 解析 CL 整数；`cl < avail` 时按 CL 截断，否则取缓冲内可用量；再受 `max` 限制（`1310-1313`）。 | CL 大于实际到达量时静默截断；CL 缺失则按连接关闭边界取缓冲内容。 |
| Content-Length 模式（流式） | `netstack.c:1525-1529`、`1546-1555` | `remain=cl`；逐段抽干，`remain==0` 完成；`remain<0`（无 CL）按 close-delimited 处理（`1573-1578`）。 | 同上；CL 不匹配时以 FIN 为准并报 -11。 |
| chunked 模式（非流式，批量解码） | `netstack.c:1101-1124`（`http_dechunk`）、`1297-1304` | 十六进制块长 + 块数据 + CRLF；容错：畸形/截断返回已解码部分，不整体失败（`1099-1100`、`1117`）。 | 仅在 64 KiB 缓冲内解码；不支持 chunk 扩展参数外的 trailer 校验。 |
| chunked 模式（流式，增量状态机） | `netstack.c:1381-1429`（`http_stream_chunked`） | 状态机：0=块长行 / 1=块数据 / 2=数据后 CRLF / 3=trailer / 4=完成；跨记录分片可续。 | 帧错 -9；trailer 仅跳过不校验。 |
| gzip / deflate 解压 | 全仓 grep：`netstack.c`/`tls.c` 无 `Content-Encoding`/`gzip`/`deflate` 解析；请求发 `Accept-Encoding: identity`（`1257`、`1475`、`tls.c:858`）；`inflate.c` 仅被 `png.c:465` 调用 | HTTP 层没有解压通路；`inflate.c` 是 PNG zlib 解压专用（`inflate.c:2`、`png.c:19`）。 | 任何返回 gzip/deflate 内容编码的页面都无法正确解码；未确认服务端是否会因 identity 回退明文。 |
| 重定向 3xx | 非流式：`netstack.c:1276-1284`；核心循环 `1330-1345`；流式：`1512-1520`、`1582-1586`；Location 重组 `1166-1199` | 跟随最多 7 跳（`hop<=6`，`1330`、`1440`）；支持绝对 `http://`、协议相对 `//host/`、绝对路径、相对路径；跳满仍未落地 -8。 | 仅 http→http 跟随；跳到 https 目标返回 -7（`1167`、`1341`）；不校验循环以外的策略；`Location` 缓冲 192 字节（`1054`、`1331`、`1497`）。 |
| 响应体拷贝（非流式） | `netstack.c:1312` | 头/体边界按 `\r\n\r\n` 定位（`1289-1292`）；找不到边界返回 0（头-only，204/304）。 | 边界扫描只在已缓冲字节内进行。 |

---

## 4. 阻塞模型与超时

| 项 | 证据（文件:行号） | 现状语义 | 结论/风险 |
|---|---|---|---|
| NIC 模型 | `net.c:677-690`（`net_poll` 每轮最多抽 4 帧）；`e1000.c:363`（`IMC_ALL` 屏蔽全部中断，poll 模式；`e1000.c:63-64` 注释：RX 完全走 poll 循环） | 网卡中断被屏蔽，收包靠代码主动 `net_poll()` 轮询；栈内注释亦说明“polled NIC”（`netstack.c:3`）。 | 没有异步中断推数据；不收 poll 就没有新数据。 |
| 中断开关 | 全文件 grep：`netstack.c`/`tls.c` 无 `cli`/`sti`；HTTP 循环未显式关中断 | 等待循环里仍开着中断（PIT 计时、键盘 USB 轮询在 ISR 里跑，`task.c:450-471`），但栈本身不依赖中断收包。 | 阻塞期间 ISR 存活，内核调度行为见 §5。 |
| 连接握手等待 | `netstack.c:294-299`（`net_tcp_connect`）、`1232-1237`、`1457-1461` | 忙等循环上限 3,000,000 次迭代；收到 `tcp.err` 提前退出；非 ESTABLISHED 返回 -3。 | 迭代计数≠秒；参照 `netstack.c:509` 注释把 3,000,000 称为“~2s 空闲窗口”，墙钟为估算。无 TCP 重传（`netstack.c:6` 注释：no retransmission）。 |
| 非流式响应等待 | `netstack.c:1262-1268` | 忙等上限 15,000,000 次迭代；FIN 或缓冲满即退出；缓冲为空返回 -5。 | 无分段级空闲超时；丢包时靠循环跑满后 -5。 |
| 流式响应等待 | `netstack.c:1499` | 外层循环上限 40,000,000 次迭代；空闲计数 `idle` 超 250,000 且 `remain>0` 且非 chunked → -13（`1563-1569`）；FIN 提前 `remain>0` → -11（`1576`）；外层跑满 → -11（`1580`）。 | -13 是“可续传”信号而非硬失败；chunked 模式不触发 idle 阈值（`1565` 条件 `!chunked`）。 |
| DNS 解析等待 | `netstack.c:899-950` | 最多 3 次尝试；每次忙等上限 1,500,000 次迭代；收到应答按 UDP 源端口/ID 校验（`905-907`）；NXDOMAIN（`ancount==0`）立即 -1（`909`）。 | 每次尝试 1.5M 迭代×3；墙钟未实测，属估算。DNS 缓存仅单条最近结果（`850-852`、`875-883`）。 |
| ARP 解析等待 | `netstack.c:146-168` | 最多 3 次请求；每次忙等 300,000 次迭代；缓存命中直接返回。 | 同样无 tick 超时；ARP 条目 TTL 6000 ticks=60s（`86`、`114-116`）。 |
| DHCP 等待 | `netstack.c:792-796`、`810-815` | DISCOVER/REQUEST 各忙等 1,500,000 次迭代；首用惰性触发 `net_dhcp_ensure()`（`828-832`、`1322`）。 | 静态 `netcfg` 配置可跳过 DHCP（`841`）。 |
| 丢包/损坏表现 | 乱序段直接丢弃等待（`netstack.c:384-393`）；IP 校验和错丢帧（`1029`）；UDP 校验和错丢弃（`629-640`）；无链路层重传、无 TCP RTO 退避 | 接收侧容错以“丢/等”为主；发送侧不重传。 | 弱网/丢包环境下表现为超时类错误（-3/-5/-11/-13），不会自动恢复；永久卡死的窗口存在于循环跑满之前，跑满后必然返回。 |
| 超时基准时钟 | `intr.c:117`（`timer_hz_v=100`）、`intr.c:312`（PIT 100 Hz）；`netstack.c:86` 注释 60s=6000 ticks | 系统 tick 为 100 Hz，但上述网络等待循环均未用 tick 判超时。 | 代码中不存在“N 秒超时”的显式常量；所有延迟估算需实测校准。 |

---

## 5. 单连接约束（并发可能性）

| 项 | 证据（文件:行号） | 现状语义 | 结论/风险 |
|---|---|---|---|
| 全局单例 client TCP | `netstack.c:216-233`（单个 `tcp` 结构体：`active/peer_ip/local_port/peer_port/seq/rcv_next/state/err/rcv/rcv_buf`） | 全内核只有一个客户端 TCP 上下文；新连接在 `1220-1229` / `1450-1455` / `281-291` 直接复位该上下文。 | 不能同时存在两条客户端 TCP 连接；后一次发起会冲掉前一次状态。 |
| 全局单例 UDP 上下文 | `netstack.c:588-596`（`udp` 结构体：单 `rx_data[2048]`、单源端口/源地址） | 注释明确“single UDP client / resolver instance… this slot is reused one datagram at a time”（`584-587`）。 | DNS/ UDP 回显不能与其它 UDP 流并发；应答按单槽覆盖。 |
| 服务端上下文独立 | `netstack.c:241-253`（`tcps`，sshd 专用单挂起连接） | 服务端监听是另一套状态机，按目的端口路由（`352-355`）。 | 不改变客户端单连接事实；服务端也只接受一条挂起连接。 |
| 浏览器侧并发声明 | `browser.c:8`（注释：“单条阻塞连接，导航中只允许一个请求在飞”） | 浏览器 v0 设计上就只允许单请求在途；`br_navigate` 内直接同步调 `br_fetch`（`browser.c:1075`）。 | 没有预取队列、没有并发标签页加载。 |
| 阻塞期间 UI 能否重绘 | 调度模型：`task.c:4-5`（内核非抢占，用户态可被 tick 抢占）；ring0 代码 tick 只置 `need_resched` 不立即切换（`task.c:474-478`）；主动让步门槛 `task_maybe_yield` 每 60000 次调用才 `task_yield()`，且 syscall/ISR 上下文直接返回（`task.c:431-438`） | HTTP 等待循环每轮调 `net_poll()` + `task_maybe_yield()`（如 `netstack.c:1233-1234`、`1263-1264`、`1500-1501`）；浏览器是内核内组件（`browser.c:1-7`），抓取在当前 ring0 任务上下文同步执行。 | 现实上：阻塞请求期间其它任务/输入不会被调度跑；GUI 不会在抓取中途重绘。证据链：ring0 不被 tick 抢占（`task.c:474-478`）+ yield 有 60000 次门槛（`task.c:433-437`）+ 浏览器 fetch 同步调用（`browser.c:1075`）。 |
| 抓取中途的界面反馈 | `browser.c:1049-1058`（先 `br_close_subtree` + `br_build_ui`）→ `1075` 同步阻塞；状态条在返回后才 `br_compose_status`（`1084`）；sink 只写 HTML 缓冲不触发重绘（`197-213`） | 请求发起前没有“加载中”状态落盘/标脏；sink 回调只追加字节，不调 GUI 标脏或重绘。 | 用户在等待期看到的是抓取前的静态画面；spinner/进度条在现有结构下无法随网络进展刷新。 |
| 中止请求能力 | `browser.c:1164-1169`（停止按钮只回显“停止：v0 单请求”）；网络层无 abort/取消 API（`net.h:45-69` 无对应入口） | 没有从 UI 中断正在进行的 HTTP 循环的通路；sink 返回非 0 可中止下载（`netstack.c:1408`、`1550`），但浏览器 sink `br_stream_sink` 不检查任何中止标志（`browser.c:197-213`）。 | 现实可行的中止只能等当前循环跑完/超时；不能中途掐断。 |

---

## 6. HTTPS：443 路径与 -7 全链路

### 6.1 两条 HTTP 入口的不同行为

| 路径 | 证据 | 行为 |
|---|---|---|
| `net_http_get` / `net_http_download` → `http_fetch` → `http_fetch_once` | `netstack.c:1216-1218` | 识别 `is_https` 后**整体转交** `tls_https_get(peer, port, host, path, out, max, status_out)`；明文 HTTP 解析循环不参与。 |
| `net_http_download_stream` | `netstack.c:1446-1448` | 流式入口在解析出 https 后**直接返回 -7**，注释：“Streamed HTTPS is not implemented: the TLS client returns a body it has already buffered”（`1446-1447`）；此时尚未发起 TCP 连接。 |
| 重定向到 HTTPS | `netstack.c:1167`（`http_make_next` 见 `https://` 前缀返回 -7）；传播点 `1339-1341`（非流式）、`1583-1585`（流式） | 3xx 的 `Location` 是 https 时，下一跳 -7；浏览器把 -7 显示为“阻止跳转 https”（`browser.c:854`）。 |

### 6.2 `tls_https_get` 现状（`tls.c:584-907`）

| 项 | 证据 | 现状 |
|---|---|---|
| 传输层 | `tls.c:602` 经 `net_tcp_connect` 连到 `peer:port`；失败 -3 | 443 能走到 TCP 三次握手，不是“连 443 直接 -7”。 |
| 握手版本 | `tls.c:616-617`、`702` | 仅 TLS 1.2（`0x0303`）；无 TLS 1.0/1.1 回退，无 TLS 1.3。 |
| 协商套件 | `tls.c:625-630`；`709-716` | 列出 ECDHE-ECDSA-CHACHA20-POLY1305(0xCCA9)、ECDHE-ECDSA-AES128-GCM(0xC02B)、ECDHE-RSA-CHACHA20-POLY1305(0xCCA8)、ECDHE-RSA-AES128-GCM(0xC02F)、ECDHE-RSA-AES128-CBC-SHA256(0xC027)；不匹配 -6。 |
| 握手扩展 | `tls.c:634-690` | supported_groups(secp256r1)、signature_algorithms(40 项)、SNI、ec_point_formats、session_ticket 空、ALPN(http/1.1、http/1.0)、renegotiation_info。 |
| 证书校验 | `tls.h:12-16`（安全注释：**不做证书链校验、不做主机名校验**；ServerKeyExchange 签名读取后丢弃，仅取临时公钥；仅加密，抗 MITM 能力缺失）；`tls.c:719-722` | 证书消息被解析但不验链；ECDSA 叶子公钥缓存（`cert_extract_ecdsa` `467`、`cert_parse_message` `491`）。 |
| SKE 签名 | RSA 套件：签名被跳过（`tls.c:724-735` 注释 “skip signature”）；ECDSA 套件：`ske_verify_ecdsa` 校验失败仅告警继续（`tls.c:741-758`，`511` 用 `uECC_verify`） | 签名验证不是信任锚；RSA 路径无签名校验。 |
| 密钥派生 | `tls.c:773`、`781`、`786`、`790`、`811`、`844` 调 `tls_prf`（P_SHA256，`tls_aes.c:39`） | PRF 已实现；master secret / key block / finished verify 派生齐全；Finished verify_data 做比对（`845-847`）。 |
| 记录保护 | CBC：`tls_aes.c:19-32`；GCM 辅助：`tls.c:189-264`（GF128/GHash/GCM tag/CTR）；ChaCha20-Poly1305：`tls_aes.c:114`、`258`、`296`、`308` | 三种记录保护路径在代码内存在；CBC MAC 在记录层校验（`tls.c:351-423`）。 |
| 应用数据回收 | `tls.c:865-882` | 最多读 60 条记录；解密后并入静态 `resp[20480]`（`863`）；alert(21) 结束；加密握手消息(22) 静默消费。 |
| TLS 响应解析 | `tls.c:886-905` | 仅取状态码、找 `\r\n\r\n` 边界；**不做 chunked 解码**（`902` 注释 “very small chunked support omitted”）；CL 按缓冲可用量取（`901-903`）。 |
| TLS 侧 -7 | `tls.c:543`（分片头部：记录内剩余 <4 字节）、`tls.c:553`（握手消息超长 > scratch） | 握手期 -7 表示记录分片/畸形；与“scheme 是 https”的业务性 -7 复用同一码值。 |

### 6.3 “直接 -7” 完整代码路径

1. **URL 是 https（流式入口）**：`net_http_download_stream`（`netstack.c:1431`）→ `http_parse_url` 置 `is_https=1`（`1133-1137`）→ `1448` 直接 `return -7`；不连 TCP、不发握手。
2. **重定向目标是 https**：`http_fetch_once`/流式解析 3xx 取 `Location`（`1278`、`1514`）→ `http_make_next` 见到 `https://` 返回 -7（`1167`）→ 上层 `1341`/`1585` 把 -7 透传给调用方。
3. **非流式 URL 是 https**：不停在 -7，而是进入 `tls_https_get`（`1217`）；后续失败按 §1.1 表映射 -3/-6/-5/-4/-1，只有记录分片/超长才 -7（`tls.c:543`、`553`）。
4. **浏览器侧展示**：`br_fetch` 收到 -7 → `browser.c:854` 文案“redirect https blocked / 阻止跳转 https”。

### 6.4 两条路线成本评估

#### 路线 (a)：保留阻断 + UI 层明确“本站需要 HTTPS，CatOS 浏览器不支持”页

| 维度 | 评估 |
|---|---|
| 现状差距 | 网络层已会返回 -7；浏览器已有 -7 文案映射（`browser.c:854`），但文案语义是“跳转 https 被阻止”，且非流式入口实际会尝试 TLS 握手，结论口径不一致。 |
| 改动量（估算，未动手实现） | 浏览器侧：错误页模板 + i18n 文案（`br_build_error_page` `browser.c:1031-1047` 现有结构可复用）；若要口径统一为“明确不支持 HTTPS”，可在 `http_fetch_once` 入口把 `is_https` 短接为 -7（单点，`netstack.c:1216-1218` 附近）。量级：数十行级，集中在 UI/文案，不动密码学。 |
| 风险 | 现有 `tls.c` 已能对部分站点完成握手；短接为 -7 会放弃这部分可用能力；需决定是“全部 HTTPS 阻断”还是“TLS 能通才放行、不通报 HTTPS 不支持”。 |

#### 路线 (b)：把 TLS1.2 做到可信可用

**现存原语（实际实现，按文件核对）**

| 类别 | 已实现 | 证据 |
|---|---|---|
| 哈希 | SHA-256（一次性 + 流式）、SHA-512；HMAC-SHA256 | `crypto.c:69`、`110-145`、`646`、`156`；声明 `crypto.h:26-47` |
| 对称 | AES-128-CTR（crypto.c）；AES-128-CBC 加/解密（tiny-AES 封装，tls_aes.c）；ChaCha20 + Poly1305 seal/open；AES-GCM 辅助（GF128/GHash/CTR/tag，tls.c 内） | `crypto.c:351-362`；`tls_aes.c:15-32`、`114`、`258`、`296`、`308`；`tls.c:189-264` |
| 非对称（DH/ECDH） | X25519；secp256r1 ECDHE（uECC 第三方库 `third_party/uecc/`） | `crypto.c:517`、`569`；`tls.c:606`、`767`、`third_party/uecc/uECC.c` |
| 非对称（签名） | Ed25519 密钥对/签名（无 verify 导出）；ECDSA-secp256r1 verify（uECC `uECC_verify`） | `crypto.c:771`、`788`；`tls.c:511` |
| KDF/PRF | TLS 1.2 PRF（P_SHA256） | `tls_aes.c:39`；调用点 `tls.c:773` 等 |
| 随机源 | `crypto_random`：rdtsc 混参 + xorshift，注释自述“demo-grade entropy” | `crypto.c:833-851`；`crypto.h:72-73`；TLS 钩 `tls.c:27-31` |

**缺口（要做真可信 TLS 必须补的）**

| 缺口 | 现状 | 说明 |
|---|---|---|
| RSA 密码学 | 全仓无 RSA 加解密/签名验证实现（grep `rsa` 仅套件名与注释） | RSA 证书链路径无法验签；RSA SKE 签名当前被跳过。需要 RSA PKCS#1 v1.5 / PSS 验签、大数运算，或限定只支持 ECDSA 证书站点。 |
| X.509 证书解析与链校验 | 仅提取叶子 ECDSA 公钥（`tls.c:467-499`）；无签发者链、有效期、基本约束、密钥用法校验 | 需要 DER 遍历、名称匹配、链构造、吊销检查（OCSP/CRL 可延后）。 |
| 主机名校验 | 明确未做（`tls.h:12-16`） | 需 SAN/CN 匹配逻辑。 |
| 信任锚存储 | 无内置 CA 根证书区 | 需要根证书装载/固化通路。 |
| 熵源 | rdtsc + xorshift 演示级 RNG（`crypto.c:833-851`） | 无硬件熵源/熵收集；密钥材料不可视为密码学安全。 |
| 证书/套件覆盖率 | 仅 TLS1.2；无 TLS1.3；套件集合有限 | 现代站点偏好 1.3 与 ECDSA；长期需评估。 |
| TLS 流式与大响应 | TLS body 限 20 KiB 静态缓冲（`tls.c:863`），无 chunked 解码（`902`） | 要支持浏览器页面/资源，需把流式 sink 接到解密记录层。 |

**量级判断（估算，非承诺）**：记录层、握手消息、PRF、对称与 ECDHE 已落地，剩余主要是“信任链”而非传输密码学；最大新增量在 X.509 链校验 + RSA 验签 + 可信锚装载，属千行级新代码与大量边界用例；风险集中在证书解析正确性、吊销/有效期策略、熵强度，以及与现实 CDN/边缘节点的互通回归。未给实现方案。

---

## 7. 并发边界：单连接阻塞下可接受的浏览器行为集合

| 可行行为 | 依据代码 | 边界说明 |
|---|---|---|
| 请求发起后冻结地址栏/输入，等待本次返回 | 同步 `br_fetch`（`browser.c:1075`）；ring0 不被 tick 抢占（`task.c:474-478`） | 输入事件在阻塞循环期间不会被消费；UI 层应在发起前禁用输入态。 |
| 展示静态“加载中”占位（抓取前一次性画好） | 现有 `br_close_subtree` + `br_build_ui`（`browser.c:1057-1058`）在阻塞前执行 | 只能画静态文案/骨架；不能做随时间刷新的 spinner（中途无重绘通路，见 §5）。 |
| 不做预取/并发请求；预取队列深度 0 | 全局单例 TCP（`netstack.c:216-233`）、单例 UDP（`588-596`）；浏览器注释 `browser.c:8` | 第二请求会冲掉第一连接状态。 |
| 下载中止：仅“sink 返回非 0”式软中止 | sink 协议 `netstack.c:1408`、`1550` | 现有浏览器 sink 未接中止标志；若要支持停止，需在实例上加中止位并在 sink 内检查；TCP 层本身无 abort 调用。 |
| 续传：靠 -13 + `Range: bytes=<have>-` 重试 | `netstack.c:1563-1569`、`1477-1488`；shell 包下载已有续传调用点 `shell.c:5983` | 浏览器 v0 未接该通路；可作为后续增强。 |
| 单页面串行加载：HTML 先行，图片/子资源留到后续版本 | 浏览器砍项注释 `browser.c:11-13`（内联图片网络拉取留待下一版） | 子资源并发在当前栈不成立。 |
| 错误页就地回退：失败后 `br_build_error_page` + Back/Reload | `browser.c:1080-1083`、`1031-1047` | 现有唯一可靠的失败反馈通路。 |

---

## 8. 网络能力边界一页纸

### 能做（有代码依据）

1. 单线程同步 GET 明文 HTTP（HTTP/1.0，`Connection: close`），支持显式端口、Host 头、UA 固定标识。
2. 域名 DNS 解析（A 记录，UDP 53，单条缓存，3 次尝试）；DHCP 惰性获取地址/网关/DNS。
3. 跟随 http→http 重定向（最多 7 跳，支持绝对/协议相对/相对路径重组）。
4. 响应体两种边界解析：Content-Length 与 chunked（批量解码 + 流式增量状态机）；流式入口带 sink 回调与 Range 续传信号。
5. 部分站点 TLS1.2 握手与记录加解密（ECDHE/AES-GCM/CBC/ChaCha20-Poly1305，PRF、Finished 校验齐全），但不验证书。

### 不能做（代码内不成立）

1. 并发网络连接：客户端 TCP/UDP 均为全局单例，不能两条流并行；浏览器只能单请求在途。
2. 阻塞期间 GUI 中途重绘 / 实时 spinner / 中途取消请求；其它任务在 ring0 阻塞窗口内不被调度。
3. gzip/deflate 响应解压（HTTP 层无通路，`inflate.c` 仅服务 PNG）；不接受压缩内容编码。
4. HTTPS 证书链/主机名/RSA 签名校验；现有 TLS 仅加密不认证，抗 MITM 不成立；流式 HTTPS 直接 -7。
5. POST/HEAD、Cookie、Keep-Alive/管线化、HTTP/1.1 高级语义；大 TLS 响应受 20 KiB 缓冲限制且无 chunked 解码。

### 明确不做（v2 边界内不承诺）

1. 不做多标签页/多资源并发加载与预取队列。
2. 不在 v2 内实现可信 TLS（根证书锚、链校验、RSA 验签、强熵源）；HTTPS 站点以明确错误页告知限制。
3. 不实现弱网重传/动态 RTO；丢包只表现为超时类错误，不做自动恢复。
4. 不把内核网络栈改造为可抢占/可异步中断驱动；UI 反馈以“发起前静态占位 + 返回后错误页”为限。
5. 不在本次审计范围内做性能数字承诺；所有等待时长为迭代计数，墙钟需实测校准。

---

### 附：本次审计未覆盖 / 未确认项

- `net.c` PCnet 后端与 e1000 后端的寄存器级差异未逐行核对；浏览器实际跑在哪个后端由 PCI 探测决定（`net.c:420-427`）。
- 各忙等循环的真实墙钟时长未实测；文中秒数均为按代码注释换算的估算。
- `shell.c` 的 `curl` 命令与 .catpkg 下载流程只核对了调用点（`shell.c:3667`、`5793`、`5983`），未展开其上层错误展示。
- `tls.c` 内 GCM/ChaCha 路径的互通正确性未做运行验证；结论仅基于静态阅读。
