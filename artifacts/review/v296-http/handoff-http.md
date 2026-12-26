# CatOS HTTP / HTTPS 收口交接（v2.96 线，独立分支）

- 工作树：`/home/user/wt/httpfix`（未读写 `/home/user/wt/integ`，未触碰主目录 v2.96 ISO/文档）
- 分支：`fix/http-closure`（基于 `origin/main = 15678ed7` v2.95.0，未带入 v2.96/agentd 改动）
- 基线 ISO：`kernel_v25/catos.iso`，13,969,408 B，sha256 `092e76e0b848fe634f6ab679970983fce9b523637790f0243281dd96134143c3`（与 v2.95 最终 ISO 同一份基线）
- 本轮未向 `main` push；未改动 `kernel_v25/src/gui/agentd.c`、agentd、keyboard/mouse/input/cua/chrome。

## 1. 验收结论总表

| 线 | 探针 | 客态结果 | 证据目录 |
|---|---|---|---|
| HTTPS v2.94 全项（纯/ gzip/deflate/chunked/302/循环/落盘/自签拒） | `tests/v294_https_verify.py` | **PASS 15/15** | `artifacts/review/v296-http/https-verify/` |
| HTTPS 多站点 + 三类负例（self / mismatch / expired） | `tests/v2941_https_sites.py` | **PASS 15/15** | `artifacts/review/v296-http/https-sites/` |
| Links 原生 HTTP（slirp 取宿主本地页） | `tests/links_http_probe.py` | **FAIL（未收口）** | 遗留证据：`/home/user/wt/links-port/artifacts/linux-elf/20261225-links-http-fix2/serial.txt.gz` |

> 说明：HTTPS 两项均在本轮新构建的 `catos.iso` 上实跑（QEMU e1000 + slirp user-net），不是只看旧报告。
> Links HTTP 本轮未在新基线 ISO 上重跑（QEMU 租约被其他代理占用）；FAIL 边界沿用 fix2 轮串口取证，根因定位见第 4 节。

## 2. 复跑命令

环境：`export PATH=/home/user/bin:$PATH`；QEMU 二进制 `/home/user/qemu-root/usr/bin/qemu-system-i386`。
租约：探针内部/外层走 `tools/qemu_lease.sh acquire/release <owner> <min>`；不要嵌套长持。

```sh
cd /home/user/wt/httpfix

# HTTPS v2.94 全项（本地 HTTP 8151 / 本地 TLS 自签 8152 + example.com 真站）
python3 tests/v294_https_verify.py \
    --iso kernel_v25/catos.iso \
    --out artifacts/review/v296-http/https-verify

# HTTPS 多站点 + 负例（example.com / httpbin.org / www.baidu.com；self 8161 / mismatch 8162 / expired 8163）
python3 tests/v2941_https_sites.py \
    --iso kernel_v25/catos.iso \
    --out artifacts/review/v296-http/https-sites

# Links 原生 HTTP（L3 Linux ELF，注入 links-musl.elf 到 /bin，-dump http://10.0.2.2:8123/...）
python3 tests/links_http_probe.py \
    --iso kernel_v25/catos.iso \
    --elf-path kernel_v25/extapp/bin/links-musl.elf \
    --elfname links-musl.elf \
    --out artifacts/linux-elf/20261226-links-http
```

## 3. HTTPS 线证据（新 ISO 实跑）

### 3.1 真实站点（链验证通过）

| 站点 | 串口锚点 | curl 结果 |
|---|---|---|
| https://example.com/ | `TLS:chain ok anchor=alb-outbound-gateway CA` | `[curl] OK status=200 bytes=577 scheme=https trust=verified-root-anchor` |
| https://httpbin.org/ | `TLS:chain ok anchor=alb-outbound-gateway CA` | `[curl] OK status=200 bytes=8632 scheme=https trust=verified-root-anchor` |
| https://www.baidu.com/ | `TLS:chain ok anchor=alb-outbound-gateway CA` | `[curl] OK status=200 bytes=227 scheme=https trust=verified-root-anchor` |

串口文件：
- `artifacts/review/v296-http/https-sites/real-example_com-serial.txt`
- `artifacts/review/v296-http/https-sites/real-httpbin_org-serial.txt`
- `artifacts/review/v296-http/https-sites/real-www_baidu_com-serial.txt`

### 3.2 负例（客态拒绝，不泄漏页面）

| 负例 | 端口 | 客态拒绝锚点 | 串口 |
|---|---|---|---|
| 自签（无受信锚点） | 8161 | `TLS:cert no trusted root anchor` + `[curl] FAIL rc=-9` | `N-self-curl-serial.txt` / `N-self-webdump-screen.txt` |
| 主机名不匹配（SAN=other.example，自签叶） | 8162 | `TLS:cert no trusted root anchor` + `[curl] FAIL rc=-9` | `N-mismatch-curl-serial.txt` / `N-mismatch-webdump-screen.txt` |
| 过期（validity 2000–2005，自签叶） | 8163 | `TLS:cert expired/not-yet-valid` + `[curl] FAIL rc=-9` | `N-expired-curl-serial.txt` / `N-expired-webdump-screen.txt` |

**口径说明（边界，不是新回归）**：
- mismatch 叶是自签，客态先在“无受信根锚点”被拒，SAN/主机名匹配这一步在客态未走到；主机名匹配由宿主 KAT 覆盖。若要客态验证主机名不匹配，需要一张“受信锚点签发但 SAN 与访问主机不符”的叶证书（当前内置根表未签发这类测试叶）。
- 过期负例走有效期窗口拒绝（`cert expired/not-yet-valid`），与锚点拒绝是两条独立分支。

### 3.3 v2.94 本地解码项（https-verify 15/15）

- F/gzip、G/deflate、G2/chunked、H/302 相对 Location 跟随、I/重定向循环 `(47)`、J/`curl -o` 落盘、K/落盘文件 webdump 复渲染，均在 `artifacts/review/v296-http/https-verify/` 各 `*.txt` 屏幕取证。
- 自签 TLS 端点 8152：curl `(60) TLS certificate rejected` + 串口 `[curl] FAIL rc=-9`；webdump `HTTPS fetch failed: (60)`。

### 3.4 P-384（secp384r1）边界 —— 未实现，明确记为限制

- 现状：SPKI 公钥解析 `tls.c spki_parse()`（约 tls.c:538–553）只认 `OID_SECP256R1`；其它 EC 命名曲线（含 secp384r1）在 `pt==0x06` 分支直接 `return -1`，握手以通用拒证结束（`[curl] FAIL rc=-9`），**没有**专门的 “P-384/secp384r1 不支持” 串口诊断。
- 密码学侧：vendored micro-ecc（uECC）只编进 secp256r1；P-384 曲线点运算/标量乘未实现。
- 边界结论：本轮**未实现 P-384**；在补曲线实现之前，握手对 P-384 叶按“不支持的 EC 曲线”拒证是预期行为。建议下一轮二选一：①在 uECC 侧补 secp384r1 曲线参数与点运算；②在 `spki_parse` 识别 secp384r1 OID 时打明确诊断（如 `TLS:cert EC curve P-384 (secp384r1) unsupported`）并在本清单写明。
- 已覆盖的算法（基线，未变）：ECDHE secp256r1；AES-128-CBC/HMAC-SHA256、AES-128-GCM、ChaCha20-Poly1305；RSA PKCS#1 v1.5 SHA-1/256/384/512；ECDSA P-256 SHA-256/384 验签。

## 4. Links 原生 HTTP 线（FAIL，未收口）

### 4.1 遗留失败现象（fix2 轮串口，links-port 分支 abb20adb）

探针：`/bin/links-musl.elf -dump http://10.0.2.2:8123/test.html`（QEMU user-net slirp，DHCP 10.0.2.15 / gw 10.0.2.2）。

串口 L3 syscall 序列（`[lx] nr=…`）：
- `nr=0x66`(102 socketcall)：`socket()` → fd 5；`connect()` → 0；`getsockopt(SO_ERROR)` → 0。
- `nr=0x4`(4 write)：HTTP 请求 534 B（ret=`0x216`）写进 socket fd 5。
- 之后：`nr=0x8e`(142 select) ret=0 与 `nr=0x109`(265 clock_gettime) 紧循环；**再也没有 read/recvfrom 上 socket**，响应段始终没进 `rcv_buf`。

遗留串口：`/home/user/wt/links-port/artifacts/linux-elf/20261225-links-http-fix2/serial.txt.gz`（同目录 `NOTES.md`、`run.log`、`screen.txt`）。

### 4.2 已确认的主线路径缺口（静态核对 mainline task.c）

- CE 自带 `curl`/`webdump` 走内核 `net_tcp_recv()` 阻塞循环，循环内 `net_poll()` 持续排空 NIC（`netstack.c net_tcp_recv`）；这条路径到 example.com / 本地 10.0.2.2:8151/8152 本轮均实测通过（见第 3 节），**内核 TCP 握手/发送/接收 + e1000 收包路径是通的**。
- L3 客态（Linux ELF）等在 `select`(nr=142/82) / `poll`(nr=168) 上；mainline `task.c` 的这两个分支只按 `net_tcp_active() && net_tcp_rxlen()>0` 算就绪，**入口没有调用 `net_poll()` 排空 NIC**（对照 idle 循环 `task.c:495` 与 UDP 接收 `task.c:2929` 都有 `net_up()`/`net_poll()`）。客态紧循环在 select/poll 上时，idle 不被调度，RX 帧留在 e1000 环里没进 `tcp_handle` → `rcv_buf` 为空。
- links-port `abb20adb` 已在 select/poll 入口加了 `net_poll()` 排空，但 fix2 串口里 `rxlen` 仍为 0；**说明排空之外还有第二个收包丢弃点尚未定位**（候选：响应段未进 `tcp_handle`（dport/状态机）、seq/ack 错位被乱序修剪、出站段 seq/ack/校验和导致 slirp 不回包、slirp→宿主回环映射）。

### 4.3 本轮未做 / 阻塞点

- 本轮未在新基线 ISO 上重跑 `links_http_probe.py`：QEMU 租约被 v2.96 验收 / 其它代理占用，按租约约定未抢起第二个 QEMU。
- 第二个收包丢弃点尚未定位：现有串口在 e1000 路径上没有 RX 面包屑（旧 `[net] RX len=` 只覆盖 pcnet LANCE），无法判断响应帧到底停在 e1000 环、`net_rx_dispatch`、还是 `tcp_handle`。

### 4.4 下一步（下一轮定位清单）

1. 在收包路径加轻量面包屑并重建：
   - `net_rx_dispatch`：入帧 type/proto/len/dport/sport；
   - `tcp_handle`：`active`/`local_port`/`dport`/state/seq/rcv_next/丢弃原因；
   - `e1000_recv`：描述符 DD/len、入帧计数。
2. 复跑 `links_http_probe.py`，按面包屑判断响应帧是否到 e1000 环、是否进 `tcp_handle`、是否被乱序/校验和丢弃。
3. 若定位为 select/poll 未排空：把 `abb20adb` 的 select/poll `net_poll()` 排空合入 mainline 后回归；若定位在 netstack TCP 状态机/校验和，按面包屑修 netstack。

## 5. 改动文件列表（本轮）

- 本轮**未修改任何内核/驱动/应用源码**；`git status` 仅含本目录采集的证据与本文档。
- 证据新增：
  - `artifacts/review/v296-http/https-verify/`（v294 verify 15/15 屏幕/串口取证）
  - `artifacts/review/v296-http/https-sites/`（v2941 真站 + 负例 15/15 取证）
  - 本文档 `artifacts/review/v296-http/handoff-http.md`

## 6. 父代理集成建议

- **`kernel_v25/build.sh` / 源码列表**：本轮无源码改动，无需改源码列表或 build.sh。
- 若下一轮合入 select/poll 排空补丁：只动 `kernel_v25/src/task.c`（L3 syscall dispatch 的 poll nr=168 / select nr=142/82 两个分支入口加 `if (net_up()) net_poll();`），不涉及 build.sh 源文件清单；合入后需在 QEMU 客态复跑 `links_http_probe.py` 验证响应进 `rcv_buf`。
- 集成隔离：本线与 v2.96 agent bridge 改动隔离；未改 GUI/agentd/输入/显示相关文件。

## 7. 复跑后判据（PASS 口径）

- HTTPS：`v294_https_verify.py` SUMMARY 15/15；`v2941_https_sites.py` SUMMARY 15/15；三真站 `trust=verified-root-anchor`，三负例 `[curl] FAIL rc=-9`。
- Links HTTP（收口目标）：`links_http_probe.py` 屏幕出现 `LINKS_HTTP_OK 12345` / `TableRow123` / 页面标题；串口 `net_tcp_recv` 读到响应体，无卡在 select/poll 紧循环。
